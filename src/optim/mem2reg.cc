// mem2reg, turns allocas into ssa values with phis

#include "optim/mem2reg.hh"

#include "optim/dominators.hh"

#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace xiaoyu::optim {
namespace {

using ir::BasicBlock;
using ir::Instruction;
using ir::Opcode;
using ir::Value;
using ir::ValueKind;

// promotable when it's only ever loaded and stored as a whole value
bool promotable(const Instruction &alloca, const ir::Function &function) {
  for (const auto &block : function.blocks) {
    for (const auto &inst : block->instructions) {
      for (std::size_t i = 0; i < inst->operands.size(); ++i) {
        if (inst->operands[i] != &alloca) {
          continue;
        }
        bool load = inst->opcode == Opcode::Load && i == 0 &&
                    inst->type == alloca.allocated;
        bool store = inst->opcode == Opcode::Store && i == 1 &&
                     inst->operands[0]->type == alloca.allocated;
        if (!load && !store) {
          return false;
        }
      }
    }
  }
  return true;
}

// cytron et al. phis go in the iterated dominance frontier of the blocks
// that store to a variable, minus blocks where it's dead (pruned ssa).
// then one walk down the dominator tree renames: a store sets the
// current value, a load is replaced by it, and the successors' phis get
// it before leaving the block. a load before any store reads undef
class Promoter {
public:
  explicit Promoter(ir::Function &function)
      : function_(function), module_(*function.parent), tree_(function) {}

  bool run();

private:
  void find_allocas();
  void clean_unreachable();
  std::unordered_set<const BasicBlock *> live_in(unsigned var) const;
  void place_phis();
  void rename();
  Value *resolve(Value *value) const;
  void finish();

  ir::Function &function_;
  ir::Module &module_;
  DominatorTree tree_;

  std::vector<Instruction *> allocas_;
  std::unordered_map<const Value *, unsigned> index_;
  // phi -> the variable it merges
  std::unordered_map<const Instruction *, unsigned> phis_;
  std::unordered_map<Value *, Value *> replaced_;
  std::unordered_set<const Instruction *> erase_;
};

void Promoter::find_allocas() {
  for (const auto &block : function_.blocks) {
    for (const auto &inst : block->instructions) {
      if (inst->opcode == Opcode::Alloca && promotable(*inst, function_)) {
        index_[inst.get()] = static_cast<unsigned>(allocas_.size());
        allocas_.push_back(inst.get());
      }
    }
  }
}

// unreachable blocks first: their loads read undef, stores are dropped
void Promoter::clean_unreachable() {
  for (const auto &block : function_.blocks) {
    if (tree_.reachable(block.get())) {
      continue;
    }
    for (const auto &inst : block->instructions) {
      bool load =
          inst->opcode == Opcode::Load && index_.contains(inst->operands[0]);
      bool store =
          inst->opcode == Opcode::Store && index_.contains(inst->operands[1]);
      if (load) {
        replaced_[inst.get()] = module_.constant(ValueKind::Undef, inst->type);
      }
      if (load || store) {
        erase_.insert(inst.get());
      }
    }
  }
}

// blocks where `var` is read before it's written, plus the blocks above
// them up to a store. a phi anywhere else would be dead
std::unordered_set<const BasicBlock *> Promoter::live_in(unsigned var) const {
  const Instruction *alloca = allocas_[var];
  std::unordered_set<const BasicBlock *> defines;
  std::vector<const BasicBlock *> work;
  for (const auto &block : function_.blocks) {
    if (!tree_.reachable(block.get())) {
      continue;
    }
    for (const auto &inst : block->instructions) {
      if (inst->opcode == Opcode::Store && inst->operands[1] == alloca) {
        defines.insert(block.get());
        break;
      }
      if (inst->opcode == Opcode::Load && inst->operands[0] == alloca) {
        work.push_back(block.get());
        break;
      }
    }
    for (const auto &inst : block->instructions) {
      if (inst->opcode == Opcode::Store && inst->operands[1] == alloca) {
        defines.insert(block.get());
      }
    }
  }
  std::unordered_set<const BasicBlock *> live(work.begin(), work.end());
  while (!work.empty()) {
    const BasicBlock *block = work.back();
    work.pop_back();
    for (const BasicBlock *pred : tree_.predecessors(block)) {
      if (!defines.contains(pred) && live.insert(pred).second) {
        work.push_back(pred);
      }
    }
  }
  return live;
}

// inserts phis at the iterated dominance frontier where the variable is live
void Promoter::place_phis() {
  for (unsigned var = 0; var < allocas_.size(); ++var) {
    std::unordered_set<const BasicBlock *> live = live_in(var);
    std::vector<const BasicBlock *> work;
    std::unordered_set<const BasicBlock *> queued;
    for (const auto &block : function_.blocks) {
      if (!tree_.reachable(block.get())) {
        continue;
      }
      for (const auto &inst : block->instructions) {
        if (inst->opcode == Opcode::Store &&
            inst->operands[1] == allocas_[var]) {
          work.push_back(block.get());
          queued.insert(block.get());
          break;
        }
      }
    }
    std::unordered_set<const BasicBlock *> has_phi;
    while (!work.empty()) {
      const BasicBlock *block = work.back();
      work.pop_back();
      for (const BasicBlock *join : tree_.frontier(block)) {
        if (!live.contains(join) || !has_phi.insert(join).second) {
          continue;
        }
        auto *target = const_cast<BasicBlock *>(join);
        auto phi = std::make_unique<Instruction>(
            Opcode::Phi, allocas_[var]->allocated, allocas_[var]->name);
        phi->parent = target;
        phis_[phi.get()] = var;
        target->instructions.insert(target->instructions.begin(),
                                    std::move(phi));
        if (queued.insert(join).second) {
          work.push_back(join);
        }
      }
    }
  }
}

// walks the dominator tree replacing loads with the current value
void Promoter::rename() {
  std::vector<Value *> start;
  for (const Instruction *alloca : allocas_) {
    start.push_back(module_.constant(ValueKind::Undef, alloca->allocated));
  }

  struct Visit {
    const BasicBlock *block;
    std::vector<Value *> current;
  };
  std::vector<Visit> stack{{tree_.entry(), start}};
  while (!stack.empty()) {
    Visit visit = std::move(stack.back());
    stack.pop_back();
    auto *block = const_cast<BasicBlock *>(visit.block);
    std::vector<Value *> &current = visit.current;

    for (const auto &inst : block->instructions) {
      if (auto it = phis_.find(inst.get()); it != phis_.end()) {
        current[it->second] = inst.get();
      } else if (inst->opcode == Opcode::Load &&
                 index_.contains(inst->operands[0])) {
        replaced_[inst.get()] = current[index_.at(inst->operands[0])];
        erase_.insert(inst.get());
      } else if (inst->opcode == Opcode::Store &&
                 index_.contains(inst->operands[1])) {
        current[index_.at(inst->operands[1])] = inst->operands[0];
        erase_.insert(inst.get());
      }
    }

    // one phi entry per edge, two switch cases to one block means two
    for (BasicBlock *target : block->terminator()->targets) {
      for (const auto &inst : target->instructions) {
        auto it = phis_.find(inst.get());
        if (inst->opcode != Opcode::Phi) {
          break;
        }
        if (it != phis_.end()) {
          inst->operands.push_back(current[it->second]);
          inst->targets.push_back(block);
        }
      }
    }
    for (const BasicBlock *child : tree_.children(block)) {
      stack.push_back({child, current});
    }
  }

  // edges from blocks nothing reaches still count as predecessors
  for (const auto &block : function_.blocks) {
    if (tree_.reachable(block.get()) || block->terminator() == nullptr) {
      continue;
    }
    for (BasicBlock *target : block->terminator()->targets) {
      for (const auto &inst : target->instructions) {
        if (inst->opcode != Opcode::Phi) {
          break;
        }
        if (phis_.contains(inst.get())) {
          inst->operands.push_back(
              module_.constant(ValueKind::Undef, inst->type));
          inst->targets.push_back(block.get());
        }
      }
    }
  }
}

// a load can be replaced by a value that is itself a promoted load, so
// follow the chain to the end
Value *Promoter::resolve(Value *value) const {
  for (auto it = replaced_.find(value); it != replaced_.end();
       it = replaced_.find(value)) {
    value = it->second;
  }
  return value;
}

void Promoter::finish() {
  for (Instruction *alloca : allocas_) {
    erase_.insert(alloca);
  }
  for (const auto &block : function_.blocks) {
    for (const auto &inst : block->instructions) {
      for (Value *&operand : inst->operands) {
        operand = resolve(operand);
      }
    }
    std::erase_if(block->instructions, [&](const auto &inst) {
      return erase_.contains(inst.get());
    });
  }
}

bool Promoter::run() {
  find_allocas();
  if (allocas_.empty()) {
    return false;
  }
  clean_unreachable();
  place_phis();
  rename();
  finish();
  return true;
}

} // namespace

// promoting one alloca can free another: `store ptr %r, ptr %rr` keeps %r
// in memory until %rr is promoted and that store goes away
bool Mem2Reg::run_on(ir::Function &function) {
  bool changed = false;
  while (Promoter(function).run()) {
    changed = true;
  }
  return changed;
}

} // namespace xiaoyu::optim
