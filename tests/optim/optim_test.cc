#include "ir/printer.hh"
#include "ir/reader.hh"
#include "optim/optim.hh"

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using xiaoyu::ir::Function;
using xiaoyu::ir::Module;
using xiaoyu::ir::Opcode;
using xiaoyu::optim::FunctionPass;
using xiaoyu::optim::Pass;
using xiaoyu::optim::PassManager;

namespace {

// drops every add, only good enough for these tests
class DropAdds : public FunctionPass {
public:
  std::string_view name() const override { return "drop-adds"; }

protected:
  bool run_on(Function &function) override {
    bool changed = false;
    for (const auto &block : function.blocks) {
      auto &list = block->instructions;
      auto dead = std::remove_if(list.begin(), list.end(), [](const auto &i) {
        return i->opcode == Opcode::Add;
      });
      changed = changed || dead != list.end();
      list.erase(dead, list.end());
    }
    ++calls;
    return changed;
  }

public:
  int calls = 0;
};

class Record : public Pass {
public:
  Record(std::vector<std::string> &log, std::string name)
      : log_(log), name_(std::move(name)) {}

  std::string_view name() const override { return name_; }
  bool run(Module &) override {
    log_.push_back(name_);
    return false;
  }

private:
  std::vector<std::string> &log_;
  std::string name_;
};

std::unique_ptr<Module> read(std::string_view text) {
  std::string error;
  std::unique_ptr<Module> module = xiaoyu::ir::read_module(text, error);
  EXPECT_TRUE(module) << error;
  return module;
}

constexpr std::string_view kProgram = "define i32 @f(i32 %0) {\n"
                                      "entry:\n"
                                      "  %1 = add i32 %0, 1\n"
                                      "  %2 = mul i32 %0, 2\n"
                                      "  ret i32 %2\n"
                                      "}\n"
                                      "declare void @g()\n";

} // namespace

TEST(Optim, PassesRunInOrder) {
  std::vector<std::string> log;
  PassManager passes;
  passes.add<Record>(log, "first");
  passes.add<Record>(log, "second");
  auto module = read(kProgram);
  ASSERT_TRUE(module);
  EXPECT_FALSE(passes.run(*module));
  EXPECT_EQ(log, (std::vector<std::string>{"first", "second"}));
}

TEST(Optim, FunctionPassSkipsDeclarations) {
  auto module = read(kProgram);
  ASSERT_TRUE(module);
  PassManager passes;
  DropAdds &pass = passes.add<DropAdds>();
  EXPECT_TRUE(passes.run(*module));
  EXPECT_EQ(pass.calls, 1);
  EXPECT_FALSE(passes.run(*module));
}

TEST(Optim, OutputIsStillValidIr) {
  auto module = read(kProgram);
  ASSERT_TRUE(module);
  PassManager passes;
  passes.add<DropAdds>();
  passes.run(*module);
  // %2 has to become %1 once the add is gone, or llvm rejects the file
  std::string text = xiaoyu::ir::print_module(*module);
  EXPECT_NE(text.find("%1 = mul i32 %0, 2\n  ret i32 %1"), std::string::npos)
      << text;
}

TEST(Optim, DefaultPipelineIsEmptyForNow) {
  EXPECT_TRUE(xiaoyu::optim::default_pipeline().passes().empty());
}
