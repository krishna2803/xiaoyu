// common subexpression elimination, loads included

#pragma once

#include "optim/optim.hh"

namespace xiaoyu::optim {

// common subexpression elimination pass, see cse.cc
class Cse : public FunctionPass {
public:
  std::string_view name() const override { return "cse"; }

protected:
  bool run_on(ir::Function &function) override;
};

} // namespace xiaoyu::optim
