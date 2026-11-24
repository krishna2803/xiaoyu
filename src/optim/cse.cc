// common subexpression elimination

#include "optim/cse.hh"

#include "optim/dominators.hh"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace xiaoyu::optim {
namespace {

using ir::BasicBlock;
using ir::Instruction;
using ir::Opcode;
using ir::Predicate;
using ir::Value;

// everything that makes two instructions compute the same value
struct Key {
  Opcode opcode = Opcode::Add;
  const ir::Type *type = nullptr;
  const ir::Type *allocated = nullptr;
  Predicate predicate = Predicate::Eq;
  std::vector<unsigned> indices;
  std::vector<const Value *> operands;

  bool operator==(const Key &) const = default;
};

// hash for Key
struct KeyHash {
  std::size_t operator()(const Key &key) const {
    std::size_t seed = static_cast<std::size_t>(key.opcode) * 31 +
                       static_cast<std::size_t>(key.predicate);
    auto mix = [&](std::size_t value) {
      seed ^= value + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
    };
    mix(std::hash<const void *>{}(key.type));
    mix(std::hash<const void *>{}(key.allocated));
    for (unsigned index : key.indices) {
      mix(index);
    }
    for (const Value *operand : key.operands) {
      mix(std::hash<const void *>{}(operand));
    }
    return seed;
  }
};

bool is_pure(Opcode opcode) {
  switch (opcode) {
  case Opcode::Alloca:
  case Opcode::Load:
  case Opcode::Store:
  case Opcode::Phi:
  case Opcode::Call:
    return false;
  default:
    return opcode < Opcode::Ret;
  }
}

bool is_commutative(Opcode opcode) {
  switch (opcode) {
  case Opcode::Add:
  case Opcode::Mul:
  case Opcode::And:
  case Opcode::Or:
  case Opcode::Xor:
  case Opcode::FAdd:
  case Opcode::FMul:
    return true;
  default:
    return false;
  }
}

// the predicate that means the same thing with the operands swapped
Predicate swapped(Predicate predicate) {
  switch (predicate) {
  case Predicate::Ugt:
    return Predicate::Ult;
  case Predicate::Ult:
    return Predicate::Ugt;
  case Predicate::Uge:
    return Predicate::Ule;
  case Predicate::Ule:
    return Predicate::Uge;
  case Predicate::Sgt:
    return Predicate::Slt;
  case Predicate::Slt:
    return Predicate::Sgt;
  case Predicate::Sge:
    return Predicate::Sle;
  case Predicate::Sle:
    return Predicate::Sge;
  case Predicate::Ogt:
    return Predicate::Olt;
  case Predicate::Olt:
    return Predicate::Ogt;
  case Predicate::Oge:
    return Predicate::Ole;
  case Predicate::Ole:
    return Predicate::Oge;
  case Predicate::FUgt:
    return Predicate::FUlt;
  case Predicate::FUlt:
    return Predicate::FUgt;
  case Predicate::FUge:
    return Predicate::FUle;
  case Predicate::FUle:
    return Predicate::FUge;
  default:
    return predicate;
  }
}

// a + b and b + a (or a < b and b > a) get the same key
Key key_of(const Instruction &inst) {
  Key key{inst.opcode,    inst.type,    inst.allocated,
          inst.predicate, inst.indices, {}};
  key.operands.assign(inst.operands.begin(), inst.operands.end());
  bool compare = inst.opcode == Opcode::ICmp || inst.opcode == Opcode::FCmp;
  if ((is_commutative(inst.opcode) || compare) &&
      std::less<const Value *>{}(key.operands[1], key.operands[0])) {
    std::swap(key.operands[0], key.operands[1]);
    if (compare) {
      key.predicate = swapped(key.predicate);
    }
  }
  return key;
}

// a load is the same when the pointer and the type are
struct LoadKey {
  const Value *pointer = nullptr;
  const ir::Type *type = nullptr;

  bool operator==(const LoadKey &) const = default;
};

// hash for LoadKey
struct LoadKeyHash {
  std::size_t operator()(const LoadKey &key) const {
    return std::hash<const void *>{}(key.pointer) * 31 +
           std::hash<const void *>{}(key.type);
  }
};

// a remembered load value and the memory generation it was read in
struct Known {
  Value *value = nullptr;
  unsigned generation = 0;
};

// based on llvm's EarlyCSE. walks the dominator tree with a table of
// values computed so far, all of which run before the current block, and
// pops what a block added when leaving it. loads also need memory to be
// unchanged: a generation number goes up on every store and call, and on
// a block with more than one way in, and a load only matches its own
// generation. a store records what it wrote for the next load
class Eliminator {
public:
  explicit Eliminator(ir::Function &function)
      : function_(function), tree_(function) {}

  bool run();

private:
  Value *resolve(Value *value) const;

  ir::Function &function_;
  DominatorTree tree_;
  std::unordered_map<Key, std::vector<Value *>, KeyHash> pure_;
  std::unordered_map<LoadKey, std::vector<Known>, LoadKeyHash> loads_;
  std::unordered_map<Value *, Value *> replaced_;
};

Value *Eliminator::resolve(Value *value) const {
  for (auto it = replaced_.find(value); it != replaced_.end();
       it = replaced_.find(value)) {
    value = it->second;
  }
  return value;
}

// walks the dominator tree, reusing whatever is still available
bool Eliminator::run() {
  struct Scope {
    const BasicBlock *block;
    unsigned generation;
    std::vector<Key> pure;
    std::vector<LoadKey> loads;
    bool entered = false;
  };
  unsigned next_generation = 0;
  std::vector<Scope> stack{{tree_.entry(), next_generation, {}, {}}};

  while (!stack.empty()) {
    Scope &scope = stack.back();
    if (scope.entered) {
      for (const Key &key : scope.pure) {
        pure_[key].pop_back();
      }
      for (const LoadKey &key : scope.loads) {
        loads_[key].pop_back();
      }
      stack.pop_back();
      continue;
    }
    scope.entered = true;
    const BasicBlock *block = scope.block;
    const auto &preds = tree_.predecessors(block);
    if (block != tree_.entry() &&
        (preds.size() != 1 || preds.front() != tree_.idom(block))) {
      scope.generation = ++next_generation;
    }

    for (const auto &inst : block->instructions) {
      for (Value *&operand : inst->operands) {
        operand = resolve(operand);
      }
      if (is_pure(inst->opcode)) {
        Key key = key_of(*inst);
        auto &known = pure_[key];
        if (!known.empty()) {
          replaced_[inst.get()] = known.back();
          continue;
        }
        known.push_back(inst.get());
        scope.pure.push_back(std::move(key));
      } else if (inst->opcode == Opcode::Load) {
        LoadKey key{inst->operands[0], inst->type};
        auto &known = loads_[key];
        if (!known.empty() && known.back().generation == scope.generation) {
          replaced_[inst.get()] = known.back().value;
          continue;
        }
        known.push_back({inst.get(), scope.generation});
        scope.loads.push_back(key);
      } else if (inst->opcode == Opcode::Store) {
        scope.generation = ++next_generation;
        LoadKey key{inst->operands[1], inst->operands[0]->type};
        loads_[key].push_back({inst->operands[0], scope.generation});
        scope.loads.push_back(key);
      } else if (inst->opcode == Opcode::Call) {
        scope.generation = ++next_generation;
      }
    }

    // children start from the memory state at the end of this block
    unsigned generation = scope.generation;
    for (const BasicBlock *child : tree_.children(block)) {
      stack.push_back({child, generation, {}, {}});
    }
  }

  if (replaced_.empty()) {
    return false;
  }
  for (const auto &block : function_.blocks) {
    for (const auto &inst : block->instructions) {
      for (Value *&operand : inst->operands) {
        operand = resolve(operand);
      }
    }
    std::erase_if(block->instructions, [&](const auto &inst) {
      return replaced_.contains(inst.get());
    });
  }
  return true;
}

} // namespace

bool Cse::run_on(ir::Function &function) { return Eliminator(function).run(); }

} // namespace xiaoyu::optim
