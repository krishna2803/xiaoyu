// reads .ll text into ir::Module, only knows what the generator prints

#pragma once

#include "ir/ir.hh"

#include <memory>
#include <string>
#include <string_view>

namespace xiaoyu::ir {

std::unique_ptr<Module> read_module(std::string_view text, std::string &error);

} // namespace xiaoyu::ir
