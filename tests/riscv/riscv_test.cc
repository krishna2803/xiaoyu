#include "ir/reader.hh"
#include "riscv/riscv.hh"

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <string_view>

namespace {

std::optional<std::string> compile(std::string_view text, std::string &error) {
  auto module = xiaoyu::ir::read_module(text, error);
  if (!module) {
    return std::nullopt;
  }
  return xiaoyu::riscv::emit_assembly(*module, error);
}

std::string compile(std::string_view text) {
  std::string error;
  std::optional<std::string> assembly = compile(text, error);
  EXPECT_TRUE(assembly) << error;
  return assembly.value_or("");
}

bool contains(const std::string &text, std::string_view line) {
  return text.find(line) != std::string::npos;
}

} // namespace

TEST(Riscv, OnlyExternalFunctionsAreGlobal) {
  std::string assembly = compile("define internal void @helper() {\n"
                                 "  ret void\n"
                                 "}\n"
                                 "define i32 @main() {\n"
                                 "  call void @helper()\n"
                                 "  ret i32 0\n"
                                 "}\n");
  EXPECT_TRUE(contains(assembly, ".globl main"));
  EXPECT_FALSE(contains(assembly, ".globl helper"));
  EXPECT_TRUE(contains(assembly, "call helper"));
}

TEST(Riscv, UsesWordInstructionsForI32) {
  std::string assembly = compile("define i32 @f(i32 %a, i32 %b, i64 %c) {\n"
                                 "  %s = add i32 %a, %b\n"
                                 "  %q = sdiv i32 %s, %b\n"
                                 "  %w = add i64 %c, %c\n"
                                 "  %x = trunc i64 %w to i32\n"
                                 "  %y = add i32 %q, %x\n"
                                 "  ret i32 %y\n"
                                 "}\n");
  EXPECT_TRUE(contains(assembly, "\taddw ")) << assembly;
  EXPECT_TRUE(contains(assembly, "\tdivw ")) << assembly;
  EXPECT_TRUE(contains(assembly, "\tadd ")) << assembly;
}

TEST(Riscv, VariadicDoublesGoInIntegerRegisters) {
  std::string assembly =
      compile("@.f = private constant [4 x i8] c\"%g\\0A\\00\"\n"
              "define i32 @main() {\n"
              "  %r = call i32 (ptr, ...) @printf(ptr @.f, double 1.5)\n"
              "  ret i32 0\n"
              "}\n"
              "declare i32 @printf(ptr, ...)\n");
  EXPECT_TRUE(contains(assembly, "li a1, 0x3ff8000000000000"));
  EXPECT_TRUE(contains(assembly, ".asciz \"%g\\n\""));
}

TEST(Riscv, BigFramesDoNotUseHugeImmediates) {
  std::string assembly = compile("define void @f() {\n"
                                 "  %big = alloca [4096 x i8], align 1\n"
                                 "  %x = alloca i32, align 4\n"
                                 "  store i32 1, ptr %x, align 4\n"
                                 "  ret void\n"
                                 "}\n");
  EXPECT_TRUE(contains(assembly, "li t6, 4096"));
  EXPECT_TRUE(contains(assembly, "sub sp, sp, t0"));
}

TEST(Riscv, RejectsOddIntegerWidths) {
  std::string error;
  EXPECT_FALSE(compile("define i24 @f(i24 %x) {\n"
                       "  ret i24 %x\n"
                       "}\n",
                       error));
  EXPECT_EQ(error, "i24 is not supported by the riscv backend");
}
