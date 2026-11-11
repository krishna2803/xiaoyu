#include "ir/printer.hh"
#include "ir/reader.hh"
#include "optim/cse.hh"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <string_view>

using xiaoyu::ir::Module;
using xiaoyu::optim::Cse;

namespace {

std::string cse(std::string_view text) {
  std::string error;
  std::unique_ptr<Module> module = xiaoyu::ir::read_module(text, error);
  EXPECT_TRUE(module) << error;
  if (!module) {
    return "";
  }
  Cse pass;
  pass.run(*module);
  std::string printed = xiaoyu::ir::print_module(*module);
  EXPECT_FALSE(pass.run(*module)) << "second run changed something:\n"
                                  << printed;
  return printed;
}

bool has(const std::string &text, std::string_view piece) {
  return text.find(piece) != std::string::npos;
}

std::size_t count(const std::string &text, std::string_view piece) {
  std::size_t n = 0;
  for (std::size_t at = text.find(piece); at != std::string::npos;
       at = text.find(piece, at + 1)) {
    ++n;
  }
  return n;
}

} // namespace

TEST(Cse, MergesTheSameExpression) {
  std::string text = cse("define i32 @f(i32 %a, i32 %b) {\n"
                         "entry:\n"
                         "  %x = mul i32 %a, %b\n"
                         "  %y = mul i32 %b, %a\n"
                         "  %z = add i32 %x, %y\n"
                         "  ret i32 %z\n"
                         "}\n");
  EXPECT_EQ(count(text, "mul"), 1u) << text;
  EXPECT_TRUE(has(text, "%z = add i32 %x, %x")) << text;
}

TEST(Cse, MergesSwappedComparisons) {
  std::string text = cse("define i1 @f(i32 %a, i32 %b) {\n"
                         "entry:\n"
                         "  %x = icmp slt i32 %a, %b\n"
                         "  %y = icmp sgt i32 %b, %a\n"
                         "  %z = and i1 %x, %y\n"
                         "  ret i1 %z\n"
                         "}\n");
  EXPECT_EQ(count(text, "icmp"), 1u) << text;
}

TEST(Cse, KeepsThingsThatOnlyLookAlike) {
  std::string text = cse("define i32 @f(i32 %a, i32 %b) {\n"
                         "entry:\n"
                         "  %x = sub i32 %a, %b\n"
                         "  %y = sub i32 %b, %a\n"
                         "  %p = icmp slt i32 %a, %b\n"
                         "  %q = icmp ult i32 %a, %b\n"
                         "  %w = sext i32 %x to i64\n"
                         "  %v = zext i32 %x to i64\n"
                         "  %s = add i32 %x, %y\n"
                         "  ret i32 %s\n"
                         "}\n");
  EXPECT_EQ(count(text, "sub"), 2u) << text;
  EXPECT_EQ(count(text, "icmp"), 2u) << text;
  EXPECT_TRUE(has(text, "sext") && has(text, "zext")) << text;
}

TEST(Cse, ReusesValuesFromDominatingBlocksOnly) {
  std::string text = cse("define i32 @f(i1 %c, i32 %a) {\n"
                         "entry:\n"
                         "  %x = add i32 %a, 1\n"
                         "  br i1 %c, label %left, label %right\n"
                         "left:\n"
                         "  %y = add i32 %a, 1\n"
                         "  %l = mul i32 %y, 3\n"
                         "  br label %join\n"
                         "right:\n"
                         "  %r = mul i32 %x, 3\n"
                         "  br label %join\n"
                         "join:\n"
                         "  %m = phi i32 [ %l, %left ], [ %r, %right ]\n"
                         "  ret i32 %m\n"
                         "}\n");
  // %y is the same as %x from entry, which runs first
  EXPECT_EQ(count(text, "add"), 1u) << text;
  // left and right do not dominate each other, so both multiplies stay
  EXPECT_EQ(count(text, "mul i32 %x, 3"), 2u) << text;
}

TEST(Cse, ReusesALoadUntilMemoryChanges) {
  std::string text = cse("define i32 @f(ptr %p, ptr %q) {\n"
                         "entry:\n"
                         "  %a = load i32, ptr %p, align 4\n"
                         "  %b = load i32, ptr %p, align 4\n"
                         "  store i32 7, ptr %q, align 4\n"
                         "  %c = load i32, ptr %p, align 4\n"
                         "  %s = add i32 %a, %b\n"
                         "  %t = add i32 %s, %c\n"
                         "  ret i32 %t\n"
                         "}\n");
  // %b reuses %a, but the store to %q might have changed *%p
  EXPECT_EQ(count(text, "load i32, ptr %p"), 2u) << text;
  EXPECT_TRUE(has(text, "%s = add i32 %a, %a")) << text;
}

TEST(Cse, ForwardsAStoreToTheNextLoad) {
  std::string text = cse("define i32 @f(ptr %p, i32 %v) {\n"
                         "entry:\n"
                         "  store i32 %v, ptr %p, align 4\n"
                         "  %a = load i32, ptr %p, align 4\n"
                         "  ret i32 %a\n"
                         "}\n");
  EXPECT_FALSE(has(text, "load")) << text;
  EXPECT_TRUE(has(text, "ret i32 %v")) << text;
}

TEST(Cse, CallsMightWriteAnything) {
  std::string text = cse("define i32 @f(ptr %p) {\n"
                         "entry:\n"
                         "  %a = load i32, ptr %p, align 4\n"
                         "  call void @g()\n"
                         "  %b = load i32, ptr %p, align 4\n"
                         "  %s = add i32 %a, %b\n"
                         "  ret i32 %s\n"
                         "}\n"
                         "declare void @g()\n");
  EXPECT_EQ(count(text, "load"), 2u) << text;
}

TEST(Cse, LoopHeadersForgetEarlierLoads) {
  std::string text = cse("define i32 @f(ptr %p, i32 %n) {\n"
                         "entry:\n"
                         "  %a = load i32, ptr %p, align 4\n"
                         "  br label %loop\n"
                         "loop:\n"
                         "  %i = phi i32 [ 0, %entry ], [ %next, %loop ]\n"
                         "  %b = load i32, ptr %p, align 4\n"
                         "  %c = add i32 %b, 1\n"
                         "  store i32 %c, ptr %p, align 4\n"
                         "  %next = add i32 %i, 1\n"
                         "  %done = icmp eq i32 %next, %n\n"
                         "  br i1 %done, label %exit, label %loop\n"
                         "exit:\n"
                         "  %d = load i32, ptr %p, align 4\n"
                         "  %s = add i32 %a, %d\n"
                         "  ret i32 %s\n"
                         "}\n");
  // the back edge stores to *%p, so the load in the loop must stay. the one
  // in exit only follows the loop, so it can take the stored value
  EXPECT_TRUE(has(text, "%b = load i32, ptr %p")) << text;
  EXPECT_FALSE(has(text, "%d = load")) << text;
  EXPECT_TRUE(has(text, "%s = add i32 %a, %c")) << text;
}

TEST(Cse, MergesRepeatedAddressMath) {
  std::string text = cse("%point = type { i32, i32 }\n"
                         "define i32 @f(ptr %p) {\n"
                         "entry:\n"
                         "  %a = getelementptr %point, ptr %p, i32 0, i32 1\n"
                         "  %x = load i32, ptr %a, align 4\n"
                         "  %b = getelementptr %point, ptr %p, i32 0, i32 1\n"
                         "  %y = load i32, ptr %b, align 4\n"
                         "  %c = getelementptr %point, ptr %p, i32 0, i32 0\n"
                         "  %s = add i32 %x, %y\n"
                         "  store i32 %s, ptr %c, align 4\n"
                         "  ret i32 %s\n"
                         "}\n");
  EXPECT_EQ(count(text, "getelementptr %point, ptr %p, i32 0, i32 1"), 1u)
      << text;
  EXPECT_EQ(count(text, "load"), 1u) << text;
  EXPECT_TRUE(has(text, "%s = add i32 %x, %x")) << text;
}
