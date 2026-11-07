// the default pass list. kept out of optim.hh so the framework doesn't
// depend on any pass

#pragma once

#include "optim/optim.hh"

namespace xiaoyu::optim {

PassManager default_pipeline();

} // namespace xiaoyu::optim
