// base classes for the optimisation passes, a pass changes the ir in
// place. each pass gets its own file in src/optim, none yet

#pragma once

#include "ir/ir.hh"

#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace xiaoyu::optim {

class Pass {
public:
  virtual ~Pass() = default;

  virtual std::string_view name() const = 0;

  virtual bool run(ir::Module &module) = 0;
};

// for passes that work one function at a time, skips declarations
class FunctionPass : public Pass {
public:
  bool run(ir::Module &module) final;

protected:
  virtual bool run_on(ir::Function &function) = 0;
};

class PassManager {
public:
  void add(std::unique_ptr<Pass> pass);

  template <typename P, typename... Args> P &add(Args &&...args) {
    auto pass = std::make_unique<P>(std::forward<Args>(args)...);
    P &added = *pass;
    add(std::move(pass));
    return added;
  }

  bool run(ir::Module &module);

  const std::vector<std::unique_ptr<Pass>> &passes() const { return passes_; }

private:
  std::vector<std::unique_ptr<Pass>> passes_;
};

// what -S and --opt run, empty for now
PassManager default_pipeline();

} // namespace xiaoyu::optim
