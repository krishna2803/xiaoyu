// promotes allocas to ssa values

#pragma once

#include "optim/optim.hh"

namespace xiaoyu::optim {

// mem2reg pass, see mem2reg.cc
class Mem2Reg : public FunctionPass {
public:
  std::string_view name() const override { return "mem2reg"; }

protected:
  bool run_on(ir::Function &function) override;
};

} // namespace xiaoyu::optim
