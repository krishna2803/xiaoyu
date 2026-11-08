// the pass manager, nothing fancy

#include "optim/optim.hh"

namespace xiaoyu::optim {

bool FunctionPass::run(ir::Module &module) {
  bool changed = false;
  for (const auto &function : module.functions) {
    if (!function->declaration) {
      changed = run_on(*function) || changed;
    }
  }
  return changed;
}

void PassManager::add(std::unique_ptr<Pass> pass) {
  passes_.push_back(std::move(pass));
}

bool PassManager::run(ir::Module &module) {
  bool changed = false;
  for (const auto &pass : passes_) {
    changed = pass->run(module) || changed;
  }
  return changed;
}

bool Repeat::run(ir::Module &module) {
  bool changed = false;
  for (unsigned round = 0; round < max_rounds_ && passes_.run(module);
       ++round) {
    changed = true;
  }
  return changed;
}

} // namespace xiaoyu::optim
