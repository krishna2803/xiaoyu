#include "ir/printer.hh"
#include "ir/reader.hh"
#include "optim/dce.hh"
#include "optim/pipeline.hh"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <string_view>

using xiaoyu::ir::Module;
using xiaoyu::optim::Dce;

namespace {

struct Result {
  bool changed = false;
  std::string text;
};

// runs dce once and returns the printed module
Result dce(std::string_view text) {
  std::string error;
  std::unique_ptr<Module> module = xiaoyu::ir::read_module(text, error);
  EXPECT_TRUE(module) << error;
  if (!module) {
    return {};
  }
  Dce pass;
  bool changed = pass.run(*module);
  std::string printed = xiaoyu::ir::print_module(*module);
  EXPECT_FALSE(pass.run(*module)) << "second run changed something:\n"
                                  << printed;
  return {changed, printed};
}

bool has(const std::string &text, std::string_view piece) {
  return text.find(piece) != std::string::npos;
}

} // namespace

TEST(Dce, RemovesValuesNobodyUses) {
  Result r = dce("define i32 @f(i32 %x) {\n"
                 "entry:\n"
                 "  %a = add i32 %x, 1\n"
                 "  %b = mul i32 %a, 2\n"
                 "  %c = sub i32 %x, 3\n"
                 "  ret i32 %c\n"
                 "}\n");
  EXPECT_TRUE(r.changed);
  EXPECT_FALSE(has(r.text, "%a ="));
  EXPECT_FALSE(has(r.text, "%b ="));
  EXPECT_TRUE(has(r.text, "%c = sub i32 %x, 3"));
}

TEST(Dce, KeepsCallsAndTheirArguments) {
  Result r = dce("define void @f(i32 %x) {\n"
                 "entry:\n"
                 "  %a = add i32 %x, 1\n"
                 "  %r = call i32 @g(i32 %a)\n"
                 "  ret void\n"
                 "}\n"
                 "declare i32 @g(i32)\n");
  EXPECT_FALSE(r.changed);
  EXPECT_TRUE(has(r.text, "%a = add i32 %x, 1"));
  EXPECT_TRUE(has(r.text, "call i32 @g(i32 %a)"));
}

TEST(Dce, KeepsStoresSomeoneReads) {
  Result r = dce("define i32 @f(ptr %out) {\n"
                 "entry:\n"
                 "  %slot = alloca i32, align 4\n"
                 "  store i32 7, ptr %slot, align 4\n"
                 "  store i32 9, ptr %out, align 4\n"
                 "  %v = load i32, ptr %slot, align 4\n"
                 "  ret i32 %v\n"
                 "}\n");
  EXPECT_FALSE(r.changed);
  EXPECT_TRUE(has(r.text, "store i32 7, ptr %slot"));
  EXPECT_TRUE(has(r.text, "store i32 9, ptr %out"));
}

TEST(Dce, RemovesWriteOnlyLocals) {
  Result r = dce("define i32 @f(i32 %x) {\n"
                 "entry:\n"
                 "  %dead = alloca i32, align 4\n"
                 "  %v = mul i32 %x, 100\n"
                 "  store i32 %v, ptr %dead, align 4\n"
                 "  store i32 3, ptr %dead, align 4\n"
                 "  ret i32 %x\n"
                 "}\n");
  EXPECT_TRUE(r.changed);
  EXPECT_FALSE(has(r.text, "alloca"));
  EXPECT_FALSE(has(r.text, "store"));
  EXPECT_FALSE(has(r.text, "mul"));
}

TEST(Dce, ReadsThatGoAwayMakeALocalWriteOnly) {
  Result r = dce("define void @f() {\n"
                 "entry:\n"
                 "  %slot = alloca i32, align 4\n"
                 "  store i32 1, ptr %slot, align 4\n"
                 "  %unused = load i32, ptr %slot, align 4\n"
                 "  ret void\n"
                 "}\n");
  EXPECT_TRUE(r.changed);
  EXPECT_FALSE(has(r.text, "alloca"));
  EXPECT_FALSE(has(r.text, "store"));
}

TEST(Dce, KeepsLocalsWhoseAddressEscapes) {
  Result r = dce("define void @f(ptr %out) {\n"
                 "entry:\n"
                 "  %slot = alloca i32, align 4\n"
                 "  store i32 1, ptr %slot, align 4\n"
                 "  store ptr %slot, ptr %out, align 8\n"
                 "  ret void\n"
                 "}\n");
  EXPECT_FALSE(r.changed);
  EXPECT_TRUE(has(r.text, "store i32 1, ptr %slot"));
}

TEST(Dce, RemovesPhisThatOnlyFeedEachOther) {
  Result r = dce("define i32 @f(i32 %n) {\n"
                 "entry:\n"
                 "  br label %loop\n"
                 "loop:\n"
                 "  %i = phi i32 [ 0, %entry ], [ %next, %loop ]\n"
                 "  %junk = phi i32 [ 5, %entry ], [ %junk2, %loop ]\n"
                 "  %junk2 = add i32 %junk, 1\n"
                 "  %next = add i32 %i, 1\n"
                 "  %done = icmp eq i32 %next, %n\n"
                 "  br i1 %done, label %exit, label %loop\n"
                 "exit:\n"
                 "  ret i32 %i\n"
                 "}\n");
  EXPECT_TRUE(r.changed);
  EXPECT_FALSE(has(r.text, "junk"));
  EXPECT_TRUE(has(r.text, "%i = phi i32"));
}

TEST(Dce, RemovesUnreachableBlocksAndTheirPhiEntries) {
  Result r = dce("define i32 @f(i1 %c) {\n"
                 "entry:\n"
                 "  br label %join\n"
                 "orphan:\n"
                 "  %x = add i32 1, 2\n"
                 "  br label %join\n"
                 "join:\n"
                 "  %v = phi i32 [ 4, %entry ], [ %x, %orphan ]\n"
                 "  ret i32 %v\n"
                 "after:\n"
                 "  unreachable\n"
                 "}\n");
  EXPECT_TRUE(r.changed);
  EXPECT_FALSE(has(r.text, "orphan"));
  EXPECT_FALSE(has(r.text, "after"));
  EXPECT_TRUE(has(r.text, "%v = phi i32 [ 4, %entry ]\n"));
}

TEST(Dce, LeavesDeclarationsAndCleanCodeAlone) {
  Result r = dce("define i32 @f(i32 %x) {\n"
                 "entry:\n"
                 "  %y = add i32 %x, 1\n"
                 "  ret i32 %y\n"
                 "}\n"
                 "declare void @g()\n");
  EXPECT_FALSE(r.changed);
  EXPECT_TRUE(has(r.text, "declare void @g()"));
}

TEST(Dce, IsInTheDefaultPipeline) {
  xiaoyu::optim::PassManager passes = xiaoyu::optim::default_pipeline();
  ASSERT_EQ(passes.passes().size(), 1u);
  EXPECT_EQ(passes.passes()[0]->name(), "dce");
}
