#include "ir/ir.hh"
#include "ir/reader.hh"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <string_view>

using xiaoyu::ir::Function;
using xiaoyu::ir::Module;
using xiaoyu::ir::Opcode;
using xiaoyu::ir::ValueKind;

namespace {

std::unique_ptr<Module> read(std::string_view text) {
  std::string error;
  std::unique_ptr<Module> module = xiaoyu::ir::read_module(text, error);
  EXPECT_TRUE(module) << error;
  return module;
}

std::string read_error(std::string_view text) {
  std::string error;
  EXPECT_FALSE(xiaoyu::ir::read_module(text, error));
  return error;
}

const Function *find(const Module &module, std::string_view name) {
  for (const auto &function : module.functions) {
    if (function->name == name) {
      return function.get();
    }
  }
  return nullptr;
}

} // namespace

TEST(IrReader, ReadsModuleHeader) {
  auto module = read("; ModuleID = 'x'\n"
                     "source_filename = \"a.xy\"\n"
                     "target datalayout = \"e-m:e-p:64:64\"\n"
                     "target triple = \"riscv64-unknown-linux-gnu\"\n");
  ASSERT_TRUE(module);
  EXPECT_EQ(module->source_filename, "a.xy");
  EXPECT_EQ(module->triple, "riscv64-unknown-linux-gnu");
}

TEST(IrReader, CallsAFunctionDeclaredLater) {
  auto module = read("define i32 @main() {\n"
                     "entry:\n"
                     "  %0 = call i32 @twice(i32 21)\n"
                     "  ret i32 %0\n"
                     "}\n"
                     "define internal i32 @twice(i32 %x) {\n"
                     "  %1 = add nsw i32 %x, %x\n"
                     "  ret i32 %1\n"
                     "}\n");
  ASSERT_TRUE(module);
  const Function *main = find(*module, "main");
  const Function *twice = find(*module, "twice");
  ASSERT_TRUE(main && twice);
  EXPECT_FALSE(main->internal);
  EXPECT_TRUE(twice->internal);
  EXPECT_EQ(twice->blocks.front()->name, "0");

  const auto &call = main->blocks[0]->instructions[0];
  EXPECT_EQ(call->opcode, Opcode::Call);
  EXPECT_EQ(call->operands[0], twice);
  EXPECT_EQ(call->operands[1]->kind, ValueKind::Int);
}

TEST(IrReader, ResolvesForwardReferencesInPhis) {
  auto module = read("define i32 @f() {\n"
                     "entry:\n"
                     "  br label %loop\n"
                     "loop:\n"
                     "  %i = phi i32 [ 0, %entry ], [ %next, %loop ]\n"
                     "  %next = add i32 %i, 1\n"
                     "  %done = icmp sge i32 %next, 3\n"
                     "  br i1 %done, label %exit, label %loop\n"
                     "exit:\n"
                     "  ret i32 %next\n"
                     "}\n");
  ASSERT_TRUE(module);
  const auto &loop = module->functions[0]->blocks[1];
  const auto &phi = loop->instructions[0];
  EXPECT_EQ(phi->operands[1], loop->instructions[1].get());
  EXPECT_EQ(phi->targets[1], loop.get());
}

TEST(IrReader, ReadsStructsAndConstants) {
  auto module = read(
      "%struct.rect = type { %struct.point, %struct.point }\n"
      "%struct.point = type { i32, i32 }\n"
      "@.str = private unnamed_addr constant [3 x i8] c\"%d\\00\", align 1\n"
      "define void @g(ptr %p) {\n"
      "entry:\n"
      "  store %struct.point { i32 3, i32 -4 }, ptr %p, align 4\n"
      "  store float f0x3EAAAAAB, ptr %p, align 4\n"
      "  store double 2.500000e+00, ptr %p, align 8\n"
      "  store double f0x400921FB53C8D4F1, ptr %p, align 8\n"
      "  ret void\n"
      "}\n");
  ASSERT_TRUE(module);
  const auto &global = module->globals[0];
  EXPECT_TRUE(global->is_private);
  EXPECT_EQ(static_cast<const xiaoyu::ir::Constant *>(global->init)->bytes,
            std::string("%d\0", 3));

  const auto &block = module->functions[0]->blocks[0];
  const auto *point = static_cast<const xiaoyu::ir::Constant *>(
      block->instructions[0]->operands[0]);
  ASSERT_EQ(point->elements.size(), 2u);
  EXPECT_EQ(static_cast<std::int64_t>(
                static_cast<const xiaoyu::ir::Constant *>(point->elements[1])
                    ->int_value),
            -4);
  const auto *third = static_cast<const xiaoyu::ir::Constant *>(
      block->instructions[1]->operands[0]);
  EXPECT_FLOAT_EQ(static_cast<float>(third->float_value), 1.0f / 3.0f);
  const auto *pi = static_cast<const xiaoyu::ir::Constant *>(
      block->instructions[3]->operands[0]);
  EXPECT_DOUBLE_EQ(pi->float_value, 3.14159265);
}

TEST(IrReader, LayoutMatchesRv64) {
  auto module = read("%struct.s = type { i8, double, i16 }\n");
  ASSERT_TRUE(module);
  auto &types = module->types;
  const auto *s = types.named_struct("struct.s");
  EXPECT_EQ(xiaoyu::ir::size_of(s), 24u);
  EXPECT_EQ(xiaoyu::ir::align_of(s), 8u);
  EXPECT_EQ(xiaoyu::ir::field_offset(s, 1), 8u);
  EXPECT_EQ(xiaoyu::ir::field_offset(s, 2), 16u);
  EXPECT_EQ(xiaoyu::ir::size_of(types.array_of(s, 3)), 72u);
  EXPECT_EQ(xiaoyu::ir::size_of(types.int_type(1)), 1u);
}

TEST(IrReader, ReportsErrorsWithALine) {
  EXPECT_EQ(read_error("define void @f() {\n"
                       "entry:\n"
                       "  %x = frobnicate i32 1\n"
                       "}\n"),
            "line 3: unsupported instruction 'frobnicate'");
  EXPECT_EQ(read_error("define void @f() {\n"
                       "entry:\n"
                       "  br label %nowhere\n"
                       "}\n"),
            "line 3: label 'nowhere' is never defined");
  EXPECT_EQ(read_error("define void @f() {\n"
                       "entry:\n"
                       "  %a = add i32 1, 2\n"
                       "}\n"),
            "line 4: block 'entry' has no terminator");
}
