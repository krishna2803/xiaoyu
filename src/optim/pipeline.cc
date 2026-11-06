// the only file that knows the actual passes, order matters

#include "optim/pipeline.hh"

#include "optim/dce.hh"

namespace xiaoyu::optim {

PassManager default_pipeline() {
  PassManager passes;
  passes.add<Dce>();
  return passes;
}

} // namespace xiaoyu::optim
