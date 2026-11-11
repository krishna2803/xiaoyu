#include "ir/printer.hh"
#include "ir/reader.hh"
#include "optim/constfold.hh"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <string_view>

using xiaoyu::ir::Module;
using xiaoyu::optim::ConstantFolding;

namespace {

std::string fold(std::string_view text) {
  std::string error;
  std::unique_ptr<Module> module = xiaoyu::ir::read_module(text, error);
  EXPECT_TRUE(module) << error;
  if (!module) {
    return "";
  }
  ConstantFolding pass;
  pass.run(*module);
  std::string printed = xiaoyu::ir::print_module(*module);
  EXPECT_FALSE(pass.run(*module)) << "second run changed something:\n"
                                  << printed;
  return printed;
}

// wraps one expression in a function that returns it
std::string fold_ret(std::string_view type, std::string_view body) {
  return fold(std::string("define ") + std::string(type) + " @f(i32 %x) {\n" +
              "entry:\n" + std::string(body) + "}\n");
}

bool has(const std::string &text, std::string_view piece) {
  return text.find(piece) != std::string::npos;
}

} // namespace

TEST(ConstantFolding, FoldsIntegerArithmeticWithWrapAround) {
  EXPECT_TRUE(has(fold_ret("i32", "  %a = mul i32 6, 7\n"
                                  "  %b = add i32 %a, 1\n"
                                  "  ret i32 %b\n"),
                  "ret i32 43"));
  EXPECT_TRUE(has(fold_ret("i8", "  %a = add i8 120, 10\n  ret i8 %a\n"),
                  "ret i8 -126"));
  EXPECT_TRUE(has(fold_ret("i32", "  %a = sdiv i32 -7, 2\n"
                                  "  %b = srem i32 -7, 2\n"
                                  "  %c = add i32 %a, %b\n"
                                  "  ret i32 %c\n"),
                  "ret i32 -4"));
  EXPECT_TRUE(has(fold_ret("i32", "  %a = udiv i32 -1, 2\n  ret i32 %a\n"),
                  "ret i32 2147483647"));
  EXPECT_TRUE(has(fold_ret("i16", "  %a = ashr i16 -32768, 15\n"
                                  "  ret i16 %a\n"),
                  "ret i16 -1"));
}

TEST(ConstantFolding, LeavesWhatWouldBeUndefinedAlone) {
  EXPECT_TRUE(has(fold_ret("i32", "  %a = sdiv i32 1, 0\n  ret i32 %a\n"),
                  "sdiv i32 1, 0"));
  EXPECT_TRUE(has(fold_ret("i32", "  %a = sdiv i32 -2147483648, -1\n"
                                  "  ret i32 %a\n"),
                  "sdiv i32 -2147483648, -1"));
  EXPECT_TRUE(has(fold_ret("i32", "  %a = shl i32 1, 32\n  ret i32 %a\n"),
                  "shl i32 1, 32"));
  EXPECT_TRUE(has(fold_ret("i32", "  %a = fptosi double 1.0e10 to i32\n"
                                  "  ret i32 %a\n"),
                  "fptosi"));
  EXPECT_TRUE(has(fold_ret("double", "  %a = fdiv double 0.0, 0.0\n"
                                     "  ret double %a\n"),
                  "fdiv double"));
}

TEST(ConstantFolding, AppliesSimpleIdentities) {
  std::string text = fold_ret("i32", "  %a = add i32 %x, 0\n"
                                     "  %b = mul i32 %a, 1\n"
                                     "  %c = sub i32 %b, %b\n"
                                     "  %d = or i32 %c, %x\n"
                                     "  %e = and i32 %d, -1\n"
                                     "  ret i32 %e\n");
  EXPECT_TRUE(has(text, "ret i32 %x")) << text;
  EXPECT_TRUE(has(fold_ret("i32", "  %a = mul i32 %x, 0\n  ret i32 %a\n"),
                  "ret i32 0"));
}

TEST(ConstantFolding, FoldsFloatsInTheirOwnPrecision) {
  // 0.1f + 0.2f in f32 is 0x3E99999A, not (float)(0.1 + 0.2)
  std::string text = fold_ret("float", "  %a = fadd float 0x3FB99999A0000000, "
                                       "0x3FC99999A0000000\n"
                                       "  ret float %a\n");
  EXPECT_TRUE(has(text, "ret float 0x3FD3333340000000")) << text;
  EXPECT_TRUE(has(fold_ret("double", "  %a = fmul double 2.5, 4.0\n"
                                     "  %b = fneg double %a\n"
                                     "  ret double %b\n"),
                  "ret double 0xC024000000000000"));
}

TEST(ConstantFolding, FoldsComparesAndCasts) {
  EXPECT_TRUE(has(fold_ret("i1", "  %a = icmp ult i32 -1, 1\n  ret i1 %a\n"),
                  "ret i1 false"));
  EXPECT_TRUE(has(fold_ret("i1", "  %a = icmp slt i32 -1, 1\n  ret i1 %a\n"),
                  "ret i1 true"));
  EXPECT_TRUE(has(fold_ret("i1", "  %a = icmp sge i32 %x, %x\n  ret i1 %a\n"),
                  "ret i1 true"));
  EXPECT_TRUE(has(fold_ret("i1", "  %a = fcmp uno double 1.0, 2.0\n"
                                 "  ret i1 %a\n"),
                  "ret i1 false"));
  EXPECT_TRUE(has(fold_ret("i64", "  %a = sext i8 -3 to i64\n  ret i64 %a\n"),
                  "ret i64 -3"));
  EXPECT_TRUE(has(fold_ret("i64", "  %a = zext i8 -3 to i64\n  ret i64 %a\n"),
                  "ret i64 253"));
  EXPECT_TRUE(has(fold_ret("i32", "  %a = fptosi double -7.9 to i32\n"
                                  "  ret i32 %a\n"),
                  "ret i32 -7"));
  EXPECT_TRUE(has(fold_ret("double", "  %a = uitofp i32 -1 to double\n"
                                     "  ret double %a\n"),
                  "ret double 0x41EFFFFFFFE00000"));
}

TEST(ConstantFolding, TurnsConstantBranchesIntoJumps) {
  std::string text = fold("define i32 @f() {\n"
                          "entry:\n"
                          "  %c = icmp eq i32 1, 2\n"
                          "  br i1 %c, label %yes, label %no\n"
                          "yes:\n"
                          "  br label %join\n"
                          "no:\n"
                          "  br label %join\n"
                          "join:\n"
                          "  %v = phi i32 [ 10, %yes ], [ 20, %no ]\n"
                          "  ret i32 %v\n"
                          "}\n");
  EXPECT_TRUE(has(text, "entry:\n  br label %no")) << text;
  // yes still jumps to join, so the phi keeps both entries until dce
  EXPECT_TRUE(has(text, "phi i32 [ 10, %yes ], [ 20, %no ]")) << text;
}

TEST(ConstantFolding, FoldsASwitchAndFixesThePhis) {
  std::string text = fold("define i32 @f() {\n"
                          "entry:\n"
                          "  switch i32 3, label %other [\n"
                          "    i32 3, label %three\n"
                          "    i32 4, label %three\n"
                          "  ]\n"
                          "three:\n"
                          "  %v = phi i32 [ 30, %entry ], [ 30, %entry ]\n"
                          "  ret i32 %v\n"
                          "other:\n"
                          "  ret i32 0\n"
                          "}\n");
  EXPECT_TRUE(has(text, "entry:\n  br label %three")) << text;
  EXPECT_TRUE(has(text, "ret i32 30")) << text;
}

TEST(ConstantFolding, FoldsPhisWithOneValue) {
  std::string text = fold("define i32 @f(i1 %c, i32 %x) {\n"
                          "entry:\n"
                          "  br i1 %c, label %a, label %b\n"
                          "a:\n"
                          "  br label %join\n"
                          "b:\n"
                          "  br label %join\n"
                          "join:\n"
                          "  %v = phi i32 [ %x, %a ], [ %x, %b ]\n"
                          "  %w = select i1 %c, i32 %v, i32 %v\n"
                          "  ret i32 %w\n"
                          "}\n");
  EXPECT_TRUE(has(text, "ret i32 %x")) << text;
}

TEST(ConstantFolding, BuildsAggregateConstants) {
  std::string text = fold("%pair = type { i32, [2 x i8] }\n"
                          "define i8 @f() {\n"
                          "entry:\n"
                          "  %a = insertvalue %pair undef, i32 7, 0\n"
                          "  %b = insertvalue %pair %a, i8 65, 1, 1\n"
                          "  %c = extractvalue %pair %b, 1, 1\n"
                          "  %d = extractvalue %pair zeroinitializer, 0\n"
                          "  %e = trunc i32 %d to i8\n"
                          "  %f = add i8 %c, %e\n"
                          "  ret i8 %f\n"
                          "}\n");
  EXPECT_TRUE(has(text, "ret i8 65")) << text;
}

TEST(ConstantFolding, ZeroOffsetAddressesAreTheBasePointer) {
  std::string text = fold("%point = type { i32, i32 }\n"
                          "define i32 @f(ptr %p) {\n"
                          "entry:\n"
                          "  %x = getelementptr %point, ptr %p, i32 0, i32 0\n"
                          "  %y = getelementptr %point, ptr %p, i32 0, i32 1\n"
                          "  %a = load i32, ptr %x, align 4\n"
                          "  %b = load i32, ptr %y, align 4\n"
                          "  %s = add i32 %a, %b\n"
                          "  ret i32 %s\n"
                          "}\n");
  EXPECT_TRUE(has(text, "%a = load i32, ptr %p")) << text;
  EXPECT_TRUE(has(text, "getelementptr %point, ptr %p, i32 0, i32 1")) << text;
}
