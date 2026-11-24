// register allocation for the riscv backend. linear scan over live
// intervals, into callee-saved registers only so calls never clobber them

#pragma once

#include "ir/ir.hh"

#include <string_view>
#include <unordered_map>
#include <vector>

namespace xiaoyu::riscv {

// positions are a linear numbering of the function: every block gets one
// for its start, one per instruction and one for its end
struct Interval {
  const ir::Value *value = nullptr;
  unsigned start = 0;
  unsigned end = 0;
};

std::vector<Interval> live_intervals(const ir::Function &function);

// values that can live in a register: scalar arguments and instruction
// results, not allocas or structs
bool can_allocate(const ir::Value *value);

// register for each allocated value, and the registers to save
struct Allocation {
  std::unordered_map<const ir::Value *, std::string_view> registers;
  std::vector<std::string_view> used;
};

Allocation allocate_registers(const ir::Function &function);

} // namespace xiaoyu::riscv
