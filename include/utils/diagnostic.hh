// one error type shared by the lexer, parser and sema

#pragma once

#include "utils/location.hh"

#include <string>
#include <vector>

namespace xiaoyu {

struct Diagnostic {
  std::string filename;
  SourceLocation location;
  std::string message;

  std::string format() const;
};

void print_diagnostics(const std::vector<Diagnostic> &diagnostics);

} // namespace xiaoyu
