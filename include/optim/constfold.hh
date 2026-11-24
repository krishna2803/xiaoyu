// constant folding, branches on constants included

#pragma once

#include "optim/optim.hh"

namespace xiaoyu::optim {

// constant folding pass, see constfold.cc
class ConstantFolding : public FunctionPass {
public:
  std::string_view name() const override { return "constfold"; }

protected:
  bool run_on(ir::Function &function) override;
};

} // namespace xiaoyu::optim
