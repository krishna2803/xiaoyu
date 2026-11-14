// live intervals and linear scan. one interval per value, so a value that
// is dead in the middle of its range still holds the register

#include "riscv/regalloc.hh"

#include <algorithm>
#include <array>
#include <unordered_set>

namespace xiaoyu::riscv {
namespace {

using ir::BasicBlock;
using ir::Instruction;
using ir::Opcode;
using ir::Value;

constexpr std::array<std::string_view, 11> kIntRegisters{
    "s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8", "s9", "s10", "s11"};
constexpr std::array<std::string_view, 12> kFloatRegisters{
    "fs0", "fs1", "fs2", "fs3", "fs4",  "fs5",
    "fs6", "fs7", "fs8", "fs9", "fs10", "fs11"};

bool standard_width(unsigned bits) {
  return bits == 1 || bits == 8 || bits == 16 || bits == 32 || bits == 64;
}

} // namespace

bool can_allocate(const Value *value) {
  if (value->kind != ir::ValueKind::Argument &&
      value->kind != ir::ValueKind::Instruction) {
    return false;
  }
  if (value->kind == ir::ValueKind::Instruction &&
      static_cast<const Instruction *>(value)->opcode == Opcode::Alloca) {
    return false;
  }
  const ir::Type *type = value->type;
  return type->is_ptr() || type->is_fp() ||
         (type->is_int() && standard_width(type->bits));
}

// usual ssa liveness, except a phi operand counts as used at the end of the
// block it comes from, since that is where the backend copies it. a value
// live into a block is live from its start, live out of a block until its
// end, and the interval is just the lowest and highest of all those points
std::vector<Interval> live_intervals(const ir::Function &function) {
  std::unordered_map<const BasicBlock *, unsigned> first;
  std::unordered_map<const BasicBlock *, unsigned> last;
  std::unordered_map<const Instruction *, unsigned> position;
  unsigned clock = 1;
  for (const auto &block : function.blocks) {
    first[block.get()] = clock++;
    for (const auto &inst : block->instructions) {
      position[inst.get()] = clock++;
    }
    last[block.get()] = clock++;
  }

  using Set = std::unordered_set<const Value *>;
  std::unordered_map<const BasicBlock *, Set> uses;
  std::unordered_map<const BasicBlock *, Set> defs;
  std::unordered_map<const BasicBlock *, Set> phi_uses;
  for (const auto &block : function.blocks) {
    Set &defined = defs[block.get()];
    for (const auto &inst : block->instructions) {
      for (std::size_t i = 0; i < inst->operands.size(); ++i) {
        const Value *operand = inst->operands[i];
        if (!can_allocate(operand)) {
          continue;
        }
        if (inst->opcode == Opcode::Phi) {
          phi_uses[inst->targets[i]].insert(operand);
        } else if (!defined.contains(operand)) {
          uses[block.get()].insert(operand);
        }
      }
      defined.insert(inst.get());
    }
  }

  std::unordered_map<const BasicBlock *, Set> live_in;
  std::unordered_map<const BasicBlock *, Set> live_out;
  bool changed = true;
  while (changed) {
    changed = false;
    for (auto it = function.blocks.rbegin(); it != function.blocks.rend();
         ++it) {
      const BasicBlock *block = it->get();
      Set out = phi_uses[block];
      if (const Instruction *terminator = block->terminator()) {
        for (const BasicBlock *next : terminator->targets) {
          for (const Value *value : live_in[next]) {
            bool is_phi_there =
                value->kind == ir::ValueKind::Instruction &&
                static_cast<const Instruction *>(value)->parent == next &&
                static_cast<const Instruction *>(value)->opcode == Opcode::Phi;
            if (!is_phi_there) {
              out.insert(value);
            }
          }
        }
      }
      Set in = uses[block];
      for (const Value *value : out) {
        if (!defs[block].contains(value)) {
          in.insert(value);
        }
      }
      if (in != live_in[block] || out != live_out[block]) {
        live_in[block] = std::move(in);
        live_out[block] = std::move(out);
        changed = true;
      }
    }
  }

  std::unordered_map<const Value *, Interval> intervals;
  auto touch = [&](const Value *value, unsigned at) {
    auto [it, inserted] = intervals.try_emplace(value, Interval{value, at, at});
    if (!inserted) {
      it->second.start = std::min(it->second.start, at);
      it->second.end = std::max(it->second.end, at);
    }
  };
  for (const auto &arg : function.args) {
    if (can_allocate(arg.get())) {
      touch(arg.get(), 0);
    }
  }
  for (const auto &block : function.blocks) {
    for (const Value *value : live_in[block.get()]) {
      touch(value, first[block.get()]);
    }
    for (const Value *value : live_out[block.get()]) {
      touch(value, last[block.get()]);
    }
    for (const auto &inst : block->instructions) {
      if (can_allocate(inst.get())) {
        touch(inst.get(), position[inst.get()]);
      }
      for (std::size_t i = 0; i < inst->operands.size(); ++i) {
        const Value *operand = inst->operands[i];
        if (!can_allocate(operand)) {
          continue;
        }
        touch(operand, inst->opcode == Opcode::Phi ? last[inst->targets[i]]
                                                   : position[inst.get()]);
      }
    }
  }

  std::vector<Interval> result;
  for (const auto &[value, interval] : intervals) {
    result.push_back(interval);
  }
  std::sort(result.begin(), result.end(), [](const auto &a, const auto &b) {
    return a.start != b.start ? a.start < b.start : a.end < b.end;
  });
  return result;
}

// poletto and sarkar's linear scan. intervals come in order of start, and
// the ones holding a register sit in `active`. before taking a register the
// ones that ended are let go. with nothing free, whichever interval ends
// last gives up its register (maybe the new one) and stays in its stack
// slot instead, which keeps the registers on values that are needed soon
Allocation allocate_registers(const ir::Function &function) {
  Allocation result;
  struct Pool {
    std::vector<std::string_view> free;
    std::vector<Interval> active;
  };
  Pool ints{{kIntRegisters.rbegin(), kIntRegisters.rend()}, {}};
  Pool floats{{kFloatRegisters.rbegin(), kFloatRegisters.rend()}, {}};
  std::unordered_set<std::string_view> used;

  for (const Interval &interval : live_intervals(function)) {
    Pool &pool = interval.value->type->is_fp() ? floats : ints;
    std::erase_if(pool.active, [&](const Interval &old) {
      if (old.end >= interval.start) {
        return false;
      }
      pool.free.push_back(result.registers.at(old.value));
      return true;
    });
    if (!pool.free.empty()) {
      std::string_view reg = pool.free.back();
      pool.free.pop_back();
      result.registers[interval.value] = reg;
      used.insert(reg);
      pool.active.push_back(interval);
      continue;
    }
    auto longest = std::max_element(
        pool.active.begin(), pool.active.end(),
        [](const auto &a, const auto &b) { return a.end < b.end; });
    if (longest != pool.active.end() && longest->end > interval.end) {
      std::string_view reg = result.registers.at(longest->value);
      result.registers.erase(longest->value);
      result.registers[interval.value] = reg;
      *longest = interval;
    }
  }

  for (std::string_view reg : kIntRegisters) {
    if (used.contains(reg)) {
      result.used.push_back(reg);
    }
  }
  for (std::string_view reg : kFloatRegisters) {
    if (used.contains(reg)) {
      result.used.push_back(reg);
    }
  }
  return result;
}

} // namespace xiaoyu::riscv
