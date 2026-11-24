#include "ir/reader.hh"
#include "optim/dominators.hh"

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>

using xiaoyu::ir::BasicBlock;
using xiaoyu::ir::Module;
using xiaoyu::optim::DominatorTree;

namespace {

// a parsed module plus a way to look blocks up by name
struct Fixture {
  std::unique_ptr<Module> module;
  const BasicBlock *block(std::string_view name) const {
    for (const auto &b : module->functions[0]->blocks) {
      if (b->name == name) {
        return b.get();
      }
    }
    ADD_FAILURE() << "no block " << name;
    return nullptr;
  }
};

Fixture read(std::string_view text) {
  std::string error;
  Fixture f{xiaoyu::ir::read_module(text, error)};
  EXPECT_TRUE(f.module) << error;
  return f;
}

bool contains(const std::vector<const BasicBlock *> &list,
              const BasicBlock *block) {
  return std::find(list.begin(), list.end(), block) != list.end();
}

// entry -> loop <-> body, loop -> exit, with a diamond inside the body
constexpr std::string_view kLoop = "define void @f(i1 %c) {\n"
                                   "entry:\n"
                                   "  br label %loop\n"
                                   "loop:\n"
                                   "  br i1 %c, label %body, label %exit\n"
                                   "body:\n"
                                   "  br i1 %c, label %left, label %right\n"
                                   "left:\n"
                                   "  br label %latch\n"
                                   "right:\n"
                                   "  br label %latch\n"
                                   "latch:\n"
                                   "  br label %loop\n"
                                   "exit:\n"
                                   "  ret void\n"
                                   "dead:\n"
                                   "  br label %exit\n"
                                   "}\n";

} // namespace

TEST(Dominators, FindsImmediateDominators) {
  Fixture f = read(kLoop);
  DominatorTree tree(*f.module->functions[0]);
  EXPECT_EQ(tree.idom(f.block("entry")), nullptr);
  EXPECT_EQ(tree.idom(f.block("loop")), f.block("entry"));
  EXPECT_EQ(tree.idom(f.block("latch")), f.block("body"));
  EXPECT_EQ(tree.idom(f.block("exit")), f.block("loop"));
  EXPECT_TRUE(tree.dominates(f.block("loop"), f.block("left")));
  EXPECT_TRUE(tree.dominates(f.block("body"), f.block("body")));
  EXPECT_FALSE(tree.dominates(f.block("left"), f.block("latch")));
}

TEST(Dominators, FrontiersAreWhereDominanceStops) {
  Fixture f = read(kLoop);
  DominatorTree tree(*f.module->functions[0]);
  EXPECT_TRUE(contains(tree.frontier(f.block("left")), f.block("latch")));
  EXPECT_TRUE(contains(tree.frontier(f.block("right")), f.block("latch")));
  // the back edge puts the loop header in the frontier of its own body
  EXPECT_TRUE(contains(tree.frontier(f.block("latch")), f.block("loop")));
  EXPECT_TRUE(contains(tree.frontier(f.block("loop")), f.block("loop")));
  EXPECT_TRUE(tree.frontier(f.block("entry")).empty());
}

TEST(Dominators, IgnoresBlocksNothingReaches) {
  Fixture f = read(kLoop);
  DominatorTree tree(*f.module->functions[0]);
  EXPECT_FALSE(tree.reachable(f.block("dead")));
  EXPECT_EQ(tree.predecessors(f.block("exit")).size(), 1u);
}
