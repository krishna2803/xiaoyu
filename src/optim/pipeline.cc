// the only file that knows the actual passes, order matters

#include "optim/pipeline.hh"

#include "optim/constfold.hh"
#include "optim/cse.hh"
#include "optim/dce.hh"
#include "optim/dse.hh"
#include "optim/mem2reg.hh"

#include <format>

namespace xiaoyu::optim {

std::unique_ptr<Pass> make_pass(std::string_view name) {
  if (name == "constfold") {
    return std::make_unique<ConstantFolding>();
  }
  if (name == "cse") {
    return std::make_unique<Cse>();
  }
  if (name == "dce") {
    return std::make_unique<Dce>();
  }
  if (name == "dse") {
    return std::make_unique<DeadStoreElimination>();
  }
  if (name == "mem2reg") {
    return std::make_unique<Mem2Reg>();
  }
  return nullptr;
}

std::optional<PassManager> parse_pipeline(std::string_view list,
                                          std::string &error) {
  PassManager passes;
  while (!list.empty()) {
    std::size_t comma = list.find(',');
    std::string_view name = list.substr(0, comma);
    std::unique_ptr<Pass> pass = make_pass(name);
    if (pass == nullptr) {
      error = std::format("unknown pass '{}'", name);
      return std::nullopt;
    }
    passes.add(std::move(pass));
    list = comma == std::string_view::npos ? "" : list.substr(comma + 1);
  }
  return passes;
}

PassManager default_pipeline() {
  PassManager rounds;
  rounds.add<ConstantFolding>();
  rounds.add<Cse>();
  rounds.add<DeadStoreElimination>();
  rounds.add<Dce>();
  PassManager passes;
  passes.add<Mem2Reg>();
  passes.add<Repeat>(std::move(rounds));
  return passes;
}

} // namespace xiaoyu::optim
