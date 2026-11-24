// dead store elimination for locals whose address never escapes

#pragma once

#include "optim/optim.hh"

namespace xiaoyu::optim {

// dead store elimination pass, see dse.cc
class DeadStoreElimination : public FunctionPass {
public:
  std::string_view name() const override { return "dse"; }

protected:
  bool run_on(ir::Function &function) override;
};

} // namespace xiaoyu::optim
