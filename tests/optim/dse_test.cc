#include "ir/printer.hh"
#include "ir/reader.hh"
#include "optim/dse.hh"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <string_view>

using xiaoyu::ir::Module;
using xiaoyu::optim::DeadStoreElimination;

namespace {

std::string dse(std::string_view text) {
  std::string error;
  std::unique_ptr<Module> module = xiaoyu::ir::read_module(text, error);
  EXPECT_TRUE(module) << error;
  if (!module) {
    return "";
  }
  DeadStoreElimination pass;
  pass.run(*module);
  std::string printed = xiaoyu::ir::print_module(*module);
  EXPECT_FALSE(pass.run(*module)) << "second run changed something:\n"
                                  << printed;
  return printed;
}

bool has(const std::string &text, std::string_view piece) {
  return text.find(piece) != std::string::npos;
}

} // namespace

TEST(Dse, RemovesAStoreThatGetsOverwritten) {
  std::string text = dse("define i32 @f() {\n"
                         "entry:\n"
                         "  %x = alloca i32, align 4\n"
                         "  store i32 1, ptr %x, align 4\n"
                         "  store i32 2, ptr %x, align 4\n"
                         "  %v = load i32, ptr %x, align 4\n"
                         "  store i32 3, ptr %x, align 4\n"
                         "  ret i32 %v\n"
                         "}\n");
  EXPECT_FALSE(has(text, "store i32 1")) << text;
  EXPECT_TRUE(has(text, "store i32 2")) << text;
  // nobody reads x after this one, the function returns first
  EXPECT_FALSE(has(text, "store i32 3")) << text;
}

TEST(Dse, KeepsAStoreThatOnlyOneBranchOverwrites) {
  std::string text = dse("define i32 @f(i1 %c) {\n"
                         "entry:\n"
                         "  %x = alloca i32, align 4\n"
                         "  store i32 1, ptr %x, align 4\n"
                         "  br i1 %c, label %a, label %b\n"
                         "a:\n"
                         "  store i32 2, ptr %x, align 4\n"
                         "  br label %join\n"
                         "b:\n"
                         "  br label %join\n"
                         "join:\n"
                         "  %v = load i32, ptr %x, align 4\n"
                         "  ret i32 %v\n"
                         "}\n");
  EXPECT_TRUE(has(text, "store i32 1")) << text;
  EXPECT_TRUE(has(text, "store i32 2")) << text;
}

TEST(Dse, RemovesAStoreBothBranchesOverwrite) {
  std::string text = dse("define i32 @f(i1 %c) {\n"
                         "entry:\n"
                         "  %x = alloca i32, align 4\n"
                         "  store i32 1, ptr %x, align 4\n"
                         "  br i1 %c, label %a, label %b\n"
                         "a:\n"
                         "  store i32 2, ptr %x, align 4\n"
                         "  br label %join\n"
                         "b:\n"
                         "  store i32 3, ptr %x, align 4\n"
                         "  br label %join\n"
                         "join:\n"
                         "  %v = load i32, ptr %x, align 4\n"
                         "  ret i32 %v\n"
                         "}\n");
  EXPECT_FALSE(has(text, "store i32 1")) << text;
  EXPECT_TRUE(has(text, "store i32 2")) << text;
  EXPECT_TRUE(has(text, "store i32 3")) << text;
}

TEST(Dse, KeepsStoresTheNextLoopIterationReads) {
  std::string text = dse("define i32 @f() {\n"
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
  EXPECT_TRUE(has(text, "store i32 0")) << text;
  EXPECT_TRUE(has(text, "store i32 %n")) << text;
}

TEST(Dse, TracksStructFieldsByteByByte) {
  std::string text = dse("%point = type { i32, i32 }\n"
                         "define i32 @f() {\n"
                         "entry:\n"
                         "  %p = alloca %point, align 4\n"
                         "  store %point zeroinitializer, ptr %p, align 4\n"
                         "  %x = getelementptr %point, ptr %p, i32 0, i32 0\n"
                         "  %y = getelementptr %point, ptr %p, i32 0, i32 1\n"
                         "  store i32 1, ptr %x, align 4\n"
                         "  store i32 2, ptr %y, align 4\n"
                         "  %a = load i32, ptr %x, align 4\n"
                         "  store i32 9, ptr %y, align 4\n"
                         "  %b = load i32, ptr %y, align 4\n"
                         "  %s = add i32 %a, %b\n"
                         "  ret i32 %s\n"
                         "}\n");
  // both fields are written before any read, so the zeroing is dead, and
  // the first write to y is overwritten before y is read
  EXPECT_FALSE(has(text, "zeroinitializer")) << text;
  EXPECT_FALSE(has(text, "store i32 2")) << text;
  EXPECT_TRUE(has(text, "store i32 1")) << text;
  EXPECT_TRUE(has(text, "store i32 9")) << text;
}

TEST(Dse, AVariableIndexReadKeepsEveryElement) {
  std::string text = dse("define i32 @f(i64 %i) {\n"
                         "entry:\n"
                         "  %a = alloca [4 x i32], align 4\n"
                         "  %e0 = getelementptr [4 x i32], ptr %a, i64 0, "
                         "i64 0\n"
                         "  %e3 = getelementptr [4 x i32], ptr %a, i64 0, "
                         "i64 3\n"
                         "  store i32 1, ptr %e0, align 4\n"
                         "  store i32 4, ptr %e3, align 4\n"
                         "  %ei = getelementptr [4 x i32], ptr %a, i64 0, "
                         "i64 %i\n"
                         "  %v = load i32, ptr %ei, align 4\n"
                         "  store i32 7, ptr %ei, align 4\n"
                         "  ret i32 %v\n"
                         "}\n");
  EXPECT_TRUE(has(text, "store i32 1")) << text;
  EXPECT_TRUE(has(text, "store i32 4")) << text;
  // a store to an unknown element is never removed
  EXPECT_TRUE(has(text, "store i32 7")) << text;
}

TEST(Dse, LeavesLocalsWhoseAddressEscapes) {
  std::string text = dse("define void @f() {\n"
                         "entry:\n"
                         "  %x = alloca i32, align 4\n"
                         "  store i32 1, ptr %x, align 4\n"
                         "  call void @g(ptr %x)\n"
                         "  store i32 2, ptr %x, align 4\n"
                         "  ret void\n"
                         "}\n"
                         "declare void @g(ptr)\n");
  EXPECT_TRUE(has(text, "store i32 1")) << text;
  EXPECT_TRUE(has(text, "store i32 2")) << text;
}

TEST(Dse, CallsCanNotSeeLocalsThatDoNotEscape) {
  std::string text = dse("define void @f() {\n"
                         "entry:\n"
                         "  %x = alloca i32, align 4\n"
                         "  store i32 1, ptr %x, align 4\n"
                         "  call void @g()\n"
                         "  store i32 2, ptr %x, align 4\n"
                         "  %v = load i32, ptr %x, align 4\n"
                         "  call void @h(i32 %v)\n"
                         "  ret void\n"
                         "}\n"
                         "declare void @g()\n"
                         "declare void @h(i32)\n");
  EXPECT_FALSE(has(text, "store i32 1")) << text;
  EXPECT_TRUE(has(text, "store i32 2")) << text;
}

TEST(Dse, LeavesMemoryThatIsNotALocalAlone) {
  std::string text = dse("define void @f(ptr %out) {\n"
                         "entry:\n"
                         "  store i32 1, ptr %out, align 4\n"
                         "  store i32 2, ptr %out, align 4\n"
                         "  ret void\n"
                         "}\n");
  EXPECT_TRUE(has(text, "store i32 1")) << text;
}
