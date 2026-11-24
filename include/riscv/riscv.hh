// riscv backend: ir::Module in, rv64 assembly out. no llvm in here

#pragma once

#include "ir/ir.hh"

#include <optional>
#include <string>

namespace xiaoyu::riscv {

// backend switches, only register allocation for now
struct Options {
  bool allocate_registers = true;
};

std::optional<std::string> emit_assembly(const ir::Module &module,
                                         std::string &error,
                                         Options options = {});

} // namespace xiaoyu::riscv
