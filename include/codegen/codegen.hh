// the one function the driver calls to get llvm ir out. kept llvm types out
// of this header on purpose so only codegen needs the llvm includes

#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace xiaoyu {

struct Program;
class Target;

std::optional<std::string> generate_ir(const Program &program,
                                       const Target &target,
                                       std::string_view source_name,
                                       std::string &error);

// llvm's own asm for some ir text, only used by --llvm-asm
std::optional<std::string>
llvm_assembly(std::string_view ir, const Target &target, std::string &error);

} // namespace xiaoyu
