// base classes for the optimisation passes, a pass changes the ir in
// place. doesn't know about any pass, pipeline.cc picks those

#pragma once

#include "ir/ir.hh"

#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace xiaoyu::optim {

// every pass derives from this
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

// runs a list of passes in order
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

// runs a group of passes until a round changes nothing, since one pass
// often leaves work for another. max_rounds is just a safety net
class Repeat : public Pass {
public:
  explicit Repeat(PassManager passes, unsigned max_rounds = 16)
      : passes_(std::move(passes)), max_rounds_(max_rounds) {}

  std::string_view name() const override { return "repeat"; }
  bool run(ir::Module &module) override;

private:
  PassManager passes_;
  unsigned max_rounds_;
};

} // namespace xiaoyu::optim
