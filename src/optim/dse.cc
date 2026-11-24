// dead store elimination

#include "optim/dse.hh"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace xiaoyu::optim {
namespace {

using ir::BasicBlock;
using ir::Instruction;
using ir::Opcode;
using ir::Value;
using ir::ValueKind;

// a set of byte ranges [lo, hi), kept sorted with no overlaps
class Bytes {
public:
  void add(std::int64_t lo, std::int64_t hi) {
    std::vector<std::pair<std::int64_t, std::int64_t>> merged;
    for (auto [a, b] : ranges_) {
      if (b < lo || a > hi) {
        merged.emplace_back(a, b);
      } else {
        lo = std::min(lo, a);
        hi = std::max(hi, b);
      }
    }
    merged.emplace_back(lo, hi);
    std::sort(merged.begin(), merged.end());
    ranges_ = std::move(merged);
  }

  void remove(std::int64_t lo, std::int64_t hi) {
    std::vector<std::pair<std::int64_t, std::int64_t>> kept;
    for (auto [a, b] : ranges_) {
      if (b <= lo || a >= hi) {
        kept.emplace_back(a, b);
        continue;
      }
      if (a < lo) {
        kept.emplace_back(a, lo);
      }
      if (b > hi) {
        kept.emplace_back(hi, b);
      }
    }
    ranges_ = std::move(kept);
  }

  bool overlaps(std::int64_t lo, std::int64_t hi) const {
    return std::any_of(ranges_.begin(), ranges_.end(), [&](auto range) {
      return range.first < hi && lo < range.second;
    });
  }

  void merge(const Bytes &other) {
    for (auto [a, b] : other.ranges_) {
      add(a, b);
    }
  }

  bool operator==(const Bytes &) const = default;

private:
  std::vector<std::pair<std::int64_t, std::int64_t>> ranges_;
};

// where a pointer points: some byte of a tracked alloca, or somewhere in it
// when a getelementptr on the way had a variable index
struct Place {
  unsigned local = 0;
  bool known = true;
  std::int64_t offset = 0;
};

using Live = std::vector<Bytes>;

// liveness for memory. going backwards a load makes its bytes live and a
// store kills them, so a store to bytes that aren't live never gets read.
// liveness flows to predecessors until nothing changes, which covers
// loops. only locals whose address never escapes are tracked, per byte,
// so struct fields work too
class Eliminator {
public:
  explicit Eliminator(ir::Function &function) : function_(function) {}

  bool run();

private:
  void find_locals();
  std::optional<Place> place(const Value *pointer);
  bool step(const Instruction &inst, Live &live);

  ir::Function &function_;
  std::vector<const Instruction *> locals_;
  std::unordered_map<const Value *, std::optional<Place>> places_;
};

// which local and byte a pointer points at, if it is one we track
std::optional<Place> Eliminator::place(const Value *pointer) {
  if (auto it = places_.find(pointer); it != places_.end()) {
    return it->second;
  }
  std::optional<Place> result;
  if (pointer->kind == ValueKind::Instruction) {
    const auto *inst = static_cast<const Instruction *>(pointer);
    if (inst->opcode == Opcode::GetElementPtr) {
      result = place(inst->operands[0]);
      const ir::Type *type = inst->allocated;
      for (std::size_t i = 1; result && i < inst->operands.size(); ++i) {
        const Value *index = inst->operands[i];
        bool constant = index->kind == ValueKind::Int;
        auto value =
            constant ? ir::sign_extend(
                           static_cast<const ir::Constant *>(index)->int_value,
                           index->type->bits)
                     : 0;
        if (i > 1 && type->is_struct()) {
          result->offset += static_cast<std::int64_t>(
              ir::field_offset(type, static_cast<unsigned>(value)));
          type = type->fields[static_cast<std::size_t>(value)];
          continue;
        }
        if (i > 1) {
          type = type->element;
        }
        if (!constant) {
          result->known = false;
        }
        result->offset += value * static_cast<std::int64_t>(ir::size_of(type));
      }
    }
  }
  places_[pointer] = result;
  return result;
}

// allocas whose address only goes into loads, stores and geps
void Eliminator::find_locals() {
  std::unordered_set<const Instruction *> escaped;
  for (const auto &block : function_.blocks) {
    for (const auto &inst : block->instructions) {
      if (inst->opcode == Opcode::Alloca) {
        places_[inst.get()] =
            Place{static_cast<unsigned>(locals_.size()), true, 0};
        locals_.push_back(inst.get());
      }
    }
  }
  for (const auto &block : function_.blocks) {
    for (const auto &inst : block->instructions) {
      for (std::size_t i = 0; i < inst->operands.size(); ++i) {
        std::optional<Place> where = place(inst->operands[i]);
        if (!where) {
          continue;
        }
        bool fine = (inst->opcode == Opcode::Load && i == 0) ||
                    (inst->opcode == Opcode::Store && i == 1) ||
                    (inst->opcode == Opcode::GetElementPtr && i == 0);
        if (!fine) {
          escaped.insert(locals_[where->local]);
        }
      }
    }
  }
  for (const Instruction *local : escaped) {
    for (auto &[pointer, where] : places_) {
      if (where && locals_[where->local] == local) {
        where.reset();
      }
    }
  }
}

// moves `live` from after `inst` to before it. returns true if `inst` is a
// store nobody will read
bool Eliminator::step(const Instruction &inst, Live &live) {
  if (inst.opcode != Opcode::Load && inst.opcode != Opcode::Store) {
    return false;
  }
  bool is_store = inst.opcode == Opcode::Store;
  std::optional<Place> where = place(inst.operands[is_store ? 1 : 0]);
  if (!where) {
    return false;
  }
  Bytes &bytes = live[where->local];
  auto size = static_cast<std::int64_t>(
      ir::size_of(is_store ? inst.operands[0]->type : inst.type));
  if (!is_store) {
    if (where->known) {
      bytes.add(where->offset, where->offset + size);
    } else {
      bytes.add(0, static_cast<std::int64_t>(
                       ir::size_of(locals_[where->local]->allocated)));
    }
    return false;
  }
  if (!where->known) {
    return false;
  }
  bool dead = !bytes.overlaps(where->offset, where->offset + size);
  bytes.remove(where->offset, where->offset + size);
  return dead;
}

// liveness until it settles, then a last walk that drops dead stores
bool Eliminator::run() {
  find_locals();
  if (locals_.empty()) {
    return false;
  }

  std::unordered_map<const BasicBlock *, std::vector<const BasicBlock *>>
      successors;
  for (const auto &block : function_.blocks) {
    if (const Instruction *terminator = block->terminator()) {
      successors[block.get()].assign(terminator->targets.begin(),
                                     terminator->targets.end());
    }
  }

  std::unordered_map<const BasicBlock *, Live> live_in;
  for (const auto &block : function_.blocks) {
    live_in[block.get()] = Live(locals_.size());
  }
  auto live_out = [&](const BasicBlock *block) {
    Live live(locals_.size());
    for (const BasicBlock *next : successors[block]) {
      for (std::size_t i = 0; i < live.size(); ++i) {
        live[i].merge(live_in[next][i]);
      }
    }
    return live;
  };

  bool changed = true;
  while (changed) {
    changed = false;
    for (auto it = function_.blocks.rbegin(); it != function_.blocks.rend();
         ++it) {
      Live live = live_out(it->get());
      for (auto inst = (*it)->instructions.rbegin();
           inst != (*it)->instructions.rend(); ++inst) {
        step(**inst, live);
      }
      if (!(live == live_in[it->get()])) {
        live_in[it->get()] = std::move(live);
        changed = true;
      }
    }
  }

  bool removed = false;
  for (const auto &block : function_.blocks) {
    Live live = live_out(block.get());
    std::unordered_set<const Instruction *> dead;
    for (auto inst = block->instructions.rbegin();
         inst != block->instructions.rend(); ++inst) {
      if (step(**inst, live)) {
        dead.insert(inst->get());
      }
    }
    removed = std::erase_if(block->instructions,
                            [&](const auto &inst) {
                              return dead.contains(inst.get());
                            }) > 0 ||
              removed;
  }
  return removed;
}

} // namespace

bool DeadStoreElimination::run_on(ir::Function &function) {
  return Eliminator(function).run();
}

} // namespace xiaoyu::optim
