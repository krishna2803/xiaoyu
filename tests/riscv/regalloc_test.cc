#include "ir/reader.hh"
#include "riscv/regalloc.hh"
#include "riscv/riscv.hh"

#include <gtest/gtest.h>

#include <format>
#include <memory>
#include <string>
#include <string_view>

using xiaoyu::ir::Module;

namespace {

std::unique_ptr<Module> read(const std::string &text) {
  std::string error;
  std::unique_ptr<Module> module = xiaoyu::ir::read_module(text, error);
  EXPECT_TRUE(module) << error;
  return module;
}

std::string compile(const std::string &text, bool allocate = true) {
  auto module = read(text);
  if (!module) {
    return "";
  }
  std::string error;
  auto assembly = xiaoyu::riscv::emit_assembly(
      *module, error, {.allocate_registers = allocate});
  EXPECT_TRUE(assembly) << error;
  return assembly.value_or("");
}

const xiaoyu::ir::Value *named(const Module &module, std::string_view name) {
  for (const auto &block : module.functions[0]->blocks) {
    for (const auto &inst : block->instructions) {
      if (inst->name == name) {
        return inst.get();
      }
    }
  }
  return nullptr;
}

bool has(const std::string &text, std::string_view piece) {
  return text.find(piece) != std::string::npos;
}

constexpr std::string_view kLoop =
    "define i32 @f(i32 %n) {\n"
    "entry:\n"
    "  %unused = add i32 %n, 1\n"
    "  br label %loop\n"
    "loop:\n"
    "  %i = phi i32 [ 0, %entry ], [ %next, %loop ]\n"
    "  %next = add i32 %i, 1\n"
    "  %done = icmp eq i32 %next, %n\n"
    "  br i1 %done, label %exit, label %loop\n"
    "exit:\n"
    "  ret i32 %next\n"
    "}\n";

} // namespace

TEST(Regalloc, IntervalsCoverLoops) {
  auto module = read(std::string(kLoop));
  ASSERT_TRUE(module);
  auto intervals = xiaoyu::riscv::live_intervals(*module->functions[0]);
  auto find = [&](const xiaoyu::ir::Value *value) {
    for (const auto &interval : intervals) {
      if (interval.value == value) {
        return interval;
      }
    }
    ADD_FAILURE() << "no interval";
    return xiaoyu::riscv::Interval{};
  };
  auto n = find(module->functions[0]->args[0].get());
  auto i = find(named(*module, "i"));
  auto next = find(named(*module, "next"));
  auto unused = find(named(*module, "unused"));
  // %n is read in the loop, so it lives from the start to the loop's end
  EXPECT_EQ(n.start, 0u);
  EXPECT_GE(n.end, find(named(*module, "done")).end);
  // %next feeds the phi on the back edge and is returned after the loop
  EXPECT_GT(next.end, i.end);
  EXPECT_EQ(unused.start, unused.end);
}

TEST(Regalloc, KeepsValuesInCalleeSavedRegisters) {
  auto module = read(std::string(kLoop));
  ASSERT_TRUE(module);
  auto allocation = xiaoyu::riscv::allocate_registers(*module->functions[0]);
  for (const auto &[value, reg] : allocation.registers) {
    EXPECT_TRUE(reg.starts_with('s')) << reg;
  }
  EXPECT_TRUE(allocation.registers.contains(named(*module, "i")));
  EXPECT_TRUE(allocation.registers.contains(named(*module, "next")));
  // %unused is dead at once, so its register goes back for %i
  EXPECT_EQ(allocation.registers.at(named(*module, "unused")),
            allocation.registers.at(named(*module, "i")));
}

TEST(Regalloc, SavesWhatItUsesAndNothingElse) {
  std::string assembly = compile("define i64 @f(i64 %a) {\n"
                                 "  %b = call i64 @g(i64 %a)\n"
                                 "  %c = add i64 %a, %b\n"
                                 "  ret i64 %c\n"
                                 "}\n"
                                 "declare i64 @g(i64)\n");
  // %a lives across the call, which only works because s registers are
  // saved by whoever uses them
  EXPECT_TRUE(has(assembly, "\tsd s1, ")) << assembly;
  EXPECT_TRUE(has(assembly, "\tld s1, ")) << assembly;
  EXPECT_TRUE(has(assembly, "\tmv s1, a0")) << assembly;
  EXPECT_FALSE(has(assembly, "s11")) << assembly;
}

TEST(Regalloc, SpillsWhenTwelveValuesAreLive) {
  std::string body;
  std::string sum = "%v0";
  for (int i = 0; i < 13; ++i) {
    body += std::format("  %v{} = mul i64 %a, {}\n", i, i + 2);
  }
  for (int i = 1; i < 13; ++i) {
    body += std::format("  %s{} = add i64 {}, %v{}\n", i, sum, i);
    sum = std::format("%s{}", i);
  }
  std::string text =
      "define i64 @f(i64 %a) {\n" + body + "  ret i64 " + sum + "\n}\n";
  auto module = read(text);
  ASSERT_TRUE(module);
  auto allocation = xiaoyu::riscv::allocate_registers(*module->functions[0]);
  EXPECT_EQ(allocation.used.size(), 11u);
  int spilled = 0;
  for (int i = 0; i < 13; ++i) {
    spilled +=
        allocation.registers.contains(named(*module, std::format("v{}", i)))
            ? 0
            : 1;
  }
  EXPECT_GT(spilled, 0);
  std::string assembly = compile(text);
  EXPECT_TRUE(has(assembly, "(sp)")) << assembly;
}

TEST(Regalloc, FloatsGoToFloatRegisters) {
  std::string assembly = compile("define double @f(double %x, double %y) {\n"
                                 "  %a = fmul double %x, %y\n"
                                 "  %b = fadd double %a, %x\n"
                                 "  ret double %b\n"
                                 "}\n");
  EXPECT_TRUE(has(assembly, "fmv.d fs")) << assembly;
  EXPECT_TRUE(has(assembly, "\tfsd fs0, ")) << assembly;
}

TEST(Regalloc, NarrowIntsStaySignExtended) {
  std::string assembly = compile("define i8 @f(i8 %x) {\n"
                                 "  %a = add i8 %x, 100\n"
                                 "  %b = mul i8 %a, %a\n"
                                 "  ret i8 %b\n"
                                 "}\n");
  EXPECT_TRUE(has(assembly, ", 56\n")) << assembly;
}

TEST(Regalloc, CanBeTurnedOff) {
  std::string assembly = compile(std::string(kLoop), false);
  EXPECT_FALSE(has(assembly, "s1")) << assembly;
}
