// dead code elimination

#pragma once

#include "optim/optim.hh"

namespace xiaoyu::optim {

class Dce : public FunctionPass {
public:
  std::string_view name() const override { return "dce"; }

protected:
  bool run_on(ir::Function &function) override;
};

} // namespace xiaoyu::optim
