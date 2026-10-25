// prints errors as file:line:col: error: message

#include "utils/diagnostic.hh"
#include "utils/colours.hh"

#include <format>
#include <iostream>

namespace xiaoyu {

std::string Diagnostic::format() const {
  return std::format("{}:{}:{}: error: {}", filename, location.line,
                     location.column, message);
}

void print_diagnostics(const std::vector<Diagnostic> &diagnostics) {
  for (const auto &diagnostic : diagnostics) {
    std::cerr << colours::kRed << diagnostic.format() << colours::kReset
              << "\n";
  }
}

} // namespace xiaoyu
