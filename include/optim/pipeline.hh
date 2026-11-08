// the default pass list. kept out of optim.hh so the framework doesn't
// depend on any pass

#pragma once

#include "optim/optim.hh"

#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace xiaoyu::optim {

PassManager default_pipeline();

// nullptr if there's no such pass
std::unique_ptr<Pass> make_pass(std::string_view name);

// "a,b,c" from --passes
std::optional<PassManager> parse_pipeline(std::string_view list,
                                          std::string &error);

} // namespace xiaoyu::optim
