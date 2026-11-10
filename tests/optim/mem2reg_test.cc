#include "ir/printer.hh"
#include "ir/reader.hh"
#include "optim/mem2reg.hh"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <string_view>

using xiaoyu::ir::Module;
using xiaoyu::optim::Mem2Reg;

namespace {

std::string promote(std::string_view text) {
  std::string error;
  std::unique_ptr<Module> module = xiaoyu::ir::read_module(text, error);
  EXPECT_TRUE(module) << error;
  if (!module) {
    return "";
  }
  Mem2Reg pass;
  pass.run(*module);
  std::string printed = xiaoyu::ir::print_module(*module);
  EXPECT_FALSE(pass.run(*module)) << "second run changed something:\n"
                                  << printed;
  // the printed ir has to read back in
  EXPECT_TRUE(xiaoyu::ir::read_module(printed, error)) << error << printed;
  return printed;
}

bool has(const std::string &text, std::string_view piece) {
  return text.find(piece) != std::string::npos;
}

} // namespace

TEST(Mem2Reg, ForwardsStoresInOneBlock) {
  std::string text = promote("define i32 @f(i32 %a) {\n"
                             "entry:\n"
                             "  %x = alloca i32, align 4\n"
                             "  store i32 %a, ptr %x, align 4\n"
                             "  %v = load i32, ptr %x, align 4\n"
                             "  %w = add i32 %v, 1\n"
                             "  store i32 %w, ptr %x, align 4\n"
                             "  %u = load i32, ptr %x, align 4\n"
                             "  ret i32 %u\n"
                             "}\n");
  EXPECT_FALSE(has(text, "alloca")) << text;
  EXPECT_FALSE(has(text, "load")) << text;
  EXPECT_TRUE(has(text, "%w = add i32 %a, 1\n  ret i32 %w")) << text;
}

TEST(Mem2Reg, MergesBranchesWithAPhi) {
  std::string text = promote("define i32 @f(i1 %c) {\n"
                             "entry:\n"
                             "  %x = alloca i32, align 4\n"
                             "  br i1 %c, label %a, label %b\n"
                             "a:\n"
                             "  store i32 1, ptr %x, align 4\n"
                             "  br label %join\n"
                             "b:\n"
                             "  store i32 2, ptr %x, align 4\n"
                             "  br label %join\n"
                             "join:\n"
                             "  %v = load i32, ptr %x, align 4\n"
                             "  ret i32 %v\n"
                             "}\n");
  EXPECT_TRUE(has(text, "join:\n  %x = phi i32 [ 1, %a ], [ 2, %b ]\n"
                        "  ret i32 %x"))
      << text;
}

TEST(Mem2Reg, PutsLoopVariablesInTheHeader) {
  std::string text = promote("define i32 @f() {\n"
                             "entry:\n"
                             "  %i = alloca i32, align 4\n"
                             "  store i32 0, ptr %i, align 4\n"
                             "  br label %loop\n"
                             "loop:\n"
                             "  %v = load i32, ptr %i, align 4\n"
                             "  %n = add i32 %v, 1\n"
                             "  store i32 %n, ptr %i, align 4\n"
                             "  %done = icmp eq i32 %n, 10\n"
                             "  br i1 %done, label %exit, label %loop\n"
                             "exit:\n"
                             "  ret i32 %n\n"
                             "}\n");
  EXPECT_TRUE(has(text, "loop:\n  %i = phi i32 [ 0, %entry ], [ %n, %loop ]\n"
                        "  %n = add i32 %i, 1"))
      << text;
  // i is dead once the loop is done, so exit gets no phi
  EXPECT_FALSE(has(text, "exit:\n  %")) << text;
}

TEST(Mem2Reg, ReadingBeforeWritingGivesUndef) {
  std::string text = promote("define i32 @f() {\n"
                             "entry:\n"
                             "  %x = alloca i32, align 4\n"
                             "  %v = load i32, ptr %x, align 4\n"
                             "  ret i32 %v\n"
                             "}\n");
  EXPECT_TRUE(has(text, "ret i32 undef")) << text;
}

TEST(Mem2Reg, PromotesWholeStructs) {
  std::string text = promote("%pair = type { i32, i32 }\n"
                             "define %pair @f(%pair %p) {\n"
                             "entry:\n"
                             "  %x = alloca %pair, align 4\n"
                             "  store %pair %p, ptr %x, align 4\n"
                             "  %v = load %pair, ptr %x, align 4\n"
                             "  ret %pair %v\n"
                             "}\n");
  EXPECT_TRUE(has(text, "ret %pair %p")) << text;
}

TEST(Mem2Reg, LeavesLocalsThatAreUsedAsMemory) {
  std::string text = promote("%pair = type { i32, i32 }\n"
                             "define i32 @f() {\n"
                             "entry:\n"
                             "  %gep = alloca %pair, align 4\n"
                             "  %field = getelementptr %pair, ptr %gep, i32 0, "
                             "i32 1\n"
                             "  store i32 1, ptr %field, align 4\n"
                             "  %passed = alloca i32, align 4\n"
                             "  call void @g(ptr %passed)\n"
                             "  %narrow = alloca i64, align 8\n"
                             "  store i32 3, ptr %narrow, align 4\n"
                             "  %v = load i32, ptr %field, align 4\n"
                             "  ret i32 %v\n"
                             "}\n"
                             "declare void @g(ptr)\n");
  EXPECT_TRUE(has(text, "%gep = alloca")) << text;
  EXPECT_TRUE(has(text, "%passed = alloca")) << text;
  // a store that only writes part of it is not a whole value either
  EXPECT_TRUE(has(text, "%narrow = alloca")) << text;
}

TEST(Mem2Reg, PromotingOneLocalCanFreeAnother) {
  std::string text = promote("define i32 @f(i32 %a) {\n"
                             "entry:\n"
                             "  %r = alloca i32, align 4\n"
                             "  %rr = alloca ptr, align 8\n"
                             "  store i32 %a, ptr %r, align 4\n"
                             "  store ptr %r, ptr %rr, align 8\n"
                             "  %p = load ptr, ptr %rr, align 8\n"
                             "  %v = load i32, ptr %p, align 4\n"
                             "  ret i32 %v\n"
                             "}\n");
  EXPECT_FALSE(has(text, "%rr = alloca")) << text;
  // %r is now only loaded through %p, which is %r itself after the first
  // round, so it goes too
  EXPECT_FALSE(has(text, "alloca")) << text;
  EXPECT_TRUE(has(text, "ret i32 %a")) << text;
}

TEST(Mem2Reg, GivesOnePhiEntryPerEdge) {
  std::string text = promote("define i32 @f(i32 %n) {\n"
                             "entry:\n"
                             "  %x = alloca i32, align 4\n"
                             "  store i32 5, ptr %x, align 4\n"
                             "  switch i32 %n, label %other [\n"
                             "    i32 1, label %join\n"
                             "    i32 2, label %join\n"
                             "  ]\n"
                             "other:\n"
                             "  store i32 9, ptr %x, align 4\n"
                             "  br label %join\n"
                             "join:\n"
                             "  %v = load i32, ptr %x, align 4\n"
                             "  ret i32 %v\n"
                             "}\n");
  EXPECT_TRUE(has(text, "[ 5, %entry ], [ 5, %entry ], [ 9, %other ]") ||
              has(text, "[ 9, %other ], [ 5, %entry ], [ 5, %entry ]"))
      << text;
}

TEST(Mem2Reg, UnreachablePredecessorsGetUndef) {
  std::string text = promote("define i32 @f(i1 %c) {\n"
                             "entry:\n"
                             "  %x = alloca i32, align 4\n"
                             "  br i1 %c, label %a, label %b\n"
                             "a:\n"
                             "  store i32 1, ptr %x, align 4\n"
                             "  br label %join\n"
                             "b:\n"
                             "  store i32 2, ptr %x, align 4\n"
                             "  br label %join\n"
                             "dead:\n"
                             "  store i32 3, ptr %x, align 4\n"
                             "  br label %join\n"
                             "join:\n"
                             "  %v = load i32, ptr %x, align 4\n"
                             "  ret i32 %v\n"
                             "}\n");
  EXPECT_TRUE(has(text, "[ undef, %dead ]")) << text;
  EXPECT_FALSE(has(text, "store")) << text;
}
