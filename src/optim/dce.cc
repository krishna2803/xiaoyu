// dead code elimination. removes unreachable blocks, allocas that are
// only written, and anything no call, store or branch needs. it's mark
// and sweep so dead phi loops go too. calls always stay

#include "optim/dce.hh"

#include <unordered_set>
#include <vector>

namespace xiaoyu::optim {
namespace {

using ir::Instruction;
using ir::Opcode;
using ir::ValueKind;

bool is_alloca(const ir::Value *value) {
  return value->kind == ValueKind::Instruction &&
         static_cast<const Instruction *>(value)->opcode == Opcode::Alloca;
}

// deletes blocks the entry can't reach and their phi entries
bool remove_unreachable_blocks(ir::Function &function) {
  std::unordered_set<const ir::BasicBlock *> reachable;
  std::vector<const ir::BasicBlock *> work{function.blocks.front().get()};
  while (!work.empty()) {
    const ir::BasicBlock *block = work.back();
    work.pop_back();
    if (!reachable.insert(block).second) {
      continue;
    }
    if (const Instruction *terminator = block->terminator()) {
      work.insert(work.end(), terminator->targets.begin(),
                  terminator->targets.end());
    }
  }
  if (reachable.size() == function.blocks.size()) {
    return false;
  }

  for (const auto &block : function.blocks) {
    if (!reachable.contains(block.get())) {
      continue;
    }
    for (const auto &inst : block->instructions) {
      if (inst->opcode != Opcode::Phi) {
        break;
      }
      for (std::size_t i = inst->targets.size(); i-- > 0;) {
        if (!reachable.contains(inst->targets[i])) {
          inst->targets.erase(inst->targets.begin() +
                              static_cast<std::ptrdiff_t>(i));
          inst->operands.erase(inst->operands.begin() +
                               static_cast<std::ptrdiff_t>(i));
        }
      }
    }
  }
  std::erase_if(function.blocks, [&](const auto &block) {
    return !reachable.contains(block.get());
  });
  return true;
}

// an alloca that is only ever stored into, nothing reads it back
std::unordered_set<const ir::Value *>
write_only_allocas(const ir::Function &function) {
  std::unordered_set<const ir::Value *> allocas;
  for (const auto &block : function.blocks) {
    for (const auto &inst : block->instructions) {
      if (inst->opcode == Opcode::Alloca) {
        allocas.insert(inst.get());
      }
    }
  }
  for (const auto &block : function.blocks) {
    for (const auto &inst : block->instructions) {
      for (std::size_t i = 0; i < inst->operands.size(); ++i) {
        bool store_target = inst->opcode == Opcode::Store && i == 1;
        if (!store_target && is_alloca(inst->operands[i])) {
          allocas.erase(inst->operands[i]);
        }
      }
    }
  }
  return allocas;
}

bool is_root(const Instruction &inst,
             const std::unordered_set<const ir::Value *> &write_only) {
  if (inst.opcode == Opcode::Store) {
    return !write_only.contains(inst.operands[1]);
  }
  return inst.is_terminator() || inst.opcode == Opcode::Call;
}

// marks what calls, stores and branches need, deletes the rest
bool sweep_dead_values(ir::Function &function) {
  std::unordered_set<const ir::Value *> write_only =
      write_only_allocas(function);
  std::unordered_set<const Instruction *> live;
  std::vector<const Instruction *> work;
  for (const auto &block : function.blocks) {
    for (const auto &inst : block->instructions) {
      if (is_root(*inst, write_only)) {
        live.insert(inst.get());
        work.push_back(inst.get());
      }
    }
  }
  while (!work.empty()) {
    const Instruction *inst = work.back();
    work.pop_back();
    for (const ir::Value *operand : inst->operands) {
      if (operand->kind != ValueKind::Instruction) {
        continue;
      }
      const auto *used = static_cast<const Instruction *>(operand);
      if (live.insert(used).second) {
        work.push_back(used);
      }
    }
  }

  bool changed = false;
  for (const auto &block : function.blocks) {
    changed = std::erase_if(block->instructions,
                            [&](const auto &inst) {
                              return !live.contains(inst.get());
                            }) > 0 ||
              changed;
  }
  return changed;
}

} // namespace

bool Dce::run_on(ir::Function &function) {
  bool changed = remove_unreachable_blocks(function);
  // deleting a load can make its alloca write only, so go again
  while (sweep_dead_values(function)) {
    changed = true;
  }
  return changed;
}

} // namespace xiaoyu::optim
