// ir::Module back to .ll text, unnamed values get renumbered

#pragma once

#include "ir/ir.hh"

#include <string>

namespace xiaoyu::ir {

std::string print_module(const Module &module);

} // namespace xiaoyu::ir
