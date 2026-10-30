// riscv backend: ir::Module in, rv64 assembly out. no llvm in here

#pragma once

#include "ir/ir.hh"

#include <optional>
#include <string>

namespace xiaoyu::riscv {

std::optional<std::string> emit_assembly(const ir::Module &module,
                                         std::string &error);

} // namespace xiaoyu::riscv
