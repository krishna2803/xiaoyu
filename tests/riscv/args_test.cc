// where each argument ends up (a0-a7, fa0-fa7 or the stack), both sides

#include "ir/reader.hh"
#include "riscv/riscv.hh"

#include <gtest/gtest.h>

#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace {

std::string compile(const std::string &text) {
  std::string error;
  auto module = xiaoyu::ir::read_module(text, error);
  EXPECT_TRUE(module) << error;
  if (!module) {
    return "";
  }
  // without register allocation every argument visibly lands in a slot
  std::optional<std::string> assembly = xiaoyu::riscv::emit_assembly(
      *module, error, {.allocate_registers = false});
  EXPECT_TRUE(assembly) << error;
  return assembly.value_or("");
}

// the lines of one function, from its label to its .size
std::string body(const std::string &assembly, std::string_view name) {
  std::size_t start = assembly.find(std::format("\n{}:\n", name));
  std::size_t end = assembly.find(std::format(".size {},", name));
  if (start == std::string::npos || end == std::string::npos) {
    ADD_FAILURE() << "no function " << name << " in:\n" << assembly;
    return "";
  }
  return assembly.substr(start, end - start);
}

long frame_size(const std::string &function) {
  std::size_t at = function.find("addi sp, sp, -");
  EXPECT_NE(at, std::string::npos) << function;
  return at == std::string::npos ? 0 : std::stol(function.substr(at + 14));
}

// true when every piece shows up, in this order
testing::AssertionResult in_order(const std::string &text,
                                  std::initializer_list<std::string> pieces) {
  std::size_t at = 0;
  for (const std::string &piece : pieces) {
    std::size_t found = text.find(piece, at);
    if (found == std::string::npos) {
      return testing::AssertionFailure()
             << "missing '" << piece << "' (in order) in:\n"
             << text;
    }
    at = found + piece.size();
  }
  return testing::AssertionSuccess();
}

std::string params(std::string_view type, int count, int first = 0) {
  std::string text;
  for (int i = 0; i < count; ++i) {
    text += std::format("{}{} %p{}", i == 0 ? "" : ", ", type, first + i);
  }
  return text;
}

constexpr std::string_view kNine = "0x4022000000000000";
constexpr std::string_view kTen = "0x4024000000000000";

} // namespace

TEST(Args, TenIntsUseA0ToA7ThenTheStack) {
  std::string assembly = compile(
      std::format("define internal i32 @sum({}) {{\n"
                  "  %s = add i32 %p8, %p9\n"
                  "  ret i32 %s\n"
                  "}}\n"
                  "define i32 @main() {{\n"
                  "  %r = call i32 @sum(i32 1, i32 2, i32 3, i32 4, i32 5, "
                  "i32 6, i32 7, i32 8, i32 9, i32 10)\n"
                  "  ret i32 %r\n"
                  "}}\n",
                  params("i32", 10)));

  std::string callee = body(assembly, "sum");
  for (int i = 0; i < 8; ++i) {
    EXPECT_TRUE(in_order(callee, {std::format("sw a{}, ", i)}));
  }
  long frame = frame_size(callee);
  EXPECT_TRUE(in_order(callee, {std::format("ld t1, {}(sp)", frame),
                                std::format("ld t1, {}(sp)", frame + 8)}));

  std::string caller = body(assembly, "main");
  EXPECT_TRUE(
      in_order(caller, {"li t0, 9", "sd t0, 0(sp)", "li t0, 10", "sd t0, 8(sp)",
                        "li a0, 1", "li a7, 8", "call sum"}));
}

TEST(Args, ExtraDoublesGoToFreeIntegerRegisters) {
  std::string assembly = compile(
      std::format("define internal double @sum({}) {{\n"
                  "  %s = fadd double %p8, %p9\n"
                  "  ret double %s\n"
                  "}}\n"
                  "define i32 @main() {{\n"
                  "  %r = call double @sum(double 1.0, double 2.0, double 3.0, "
                  "double 4.0, double 5.0, double 6.0, double 7.0, double 8.0, "
                  "double 9.0, double 10.0)\n"
                  "  ret i32 0\n"
                  "}}\n",
                  params("double", 10)));

  std::string callee = body(assembly, "sum");
  for (int i = 0; i < 8; ++i) {
    EXPECT_TRUE(in_order(callee, {std::format("fsd fa{}, ", i)}));
  }
  EXPECT_TRUE(in_order(callee, {"sd a0, ", "sd a1, "}));
  EXPECT_FALSE(in_order(callee, {"ld t1, "}));
  EXPECT_TRUE(in_order(callee, {"fadd.d ft0, ft0, ft1", "fld fa0, "}));

  std::string caller = body(assembly, "main");
  EXPECT_TRUE(in_order(caller, {"fmv.d.x fa0, t6", "fmv.d.x fa7, t6",
                                std::format("li a0, {}", kNine),
                                std::format("li a1, {}", kTen), "call sum",
                                "fsd fa0, "}));
}

TEST(Args, DoublesGoOnTheStackOnceEverythingIsTaken) {
  std::string assembly = compile(std::format(
      "define internal double @mix({}, {}) {{\n"
      "  ret double %p17\n"
      "}}\n"
      "define i32 @main() {{\n"
      "  %r = call double @mix(i64 1, i64 2, i64 3, i64 4, i64 5, i64 6, "
      "i64 7, i64 8, double 1.0, double 2.0, double 3.0, double 4.0, "
      "double 5.0, double 6.0, double 7.0, double 8.0, double 9.0, "
      "double 10.0)\n"
      "  ret i32 0\n"
      "}}\n",
      params("i64", 8), params("double", 10, 8)));

  std::string callee = body(assembly, "mix");
  long frame = frame_size(callee);
  EXPECT_TRUE(in_order(callee, {"sd a7, ", "fsd fa7, ",
                                std::format("ld t1, {}(sp)", frame),
                                std::format("ld t1, {}(sp)", frame + 8)}));

  std::string caller = body(assembly, "main");
  EXPECT_TRUE(in_order(caller, {std::format("li t0, {}", kNine), "sd t0, 0(sp)",
                                std::format("li t0, {}", kTen), "sd t0, 8(sp)",
                                "li a7, 8", "fmv.d.x fa7, t6", "call mix"}));
}

TEST(Args, NinthFloatTravelsAsBitsInA0) {
  std::string assembly = compile(std::format(
      "define internal float @pick({}) {{\n"
      "  ret float %p8\n"
      "}}\n"
      "define i32 @main() {{\n"
      "  %r = call float @pick(float 1.0, float 1.0, float 1.0, float 1.0, "
      "float 1.0, float 1.0, float 1.0, float 1.0, float 2.5)\n"
      "  ret i32 0\n"
      "}}\n",
      params("float", 9)));

  EXPECT_TRUE(in_order(body(assembly, "pick"), {"fsw fa7, ", "sw a0, "}));
  EXPECT_TRUE(
      in_order(body(assembly, "main"), {"fmv.w.x fa7, t6", "li a0, 0x40200000",
                                        "call pick", "fsw fa0, "}));
}

TEST(Args, VariadicArgumentsSpillToTheStack) {
  std::string assembly =
      compile("@.f = private constant [3 x i8] c\"%d\\00\"\n"
              "define i32 @main() {\n"
              "  %r = call i32 (ptr, ...) @printf(ptr @.f, i32 1, i32 2, "
              "i32 3, i32 4, i32 5, i32 6, i32 7, i32 8, i32 9, i32 10, "
              "double 9.0)\n"
              "  ret i32 0\n"
              "}\n"
              "declare i32 @printf(ptr, ...)\n");
  std::string caller = body(assembly, "main");
  EXPECT_TRUE(in_order(caller, {"li t0, 8", "sd t0, 0(sp)", "li t0, 9",
                                "sd t0, 8(sp)", "li t0, 10", "sd t0, 16(sp)",
                                std::format("li t0, {}", kNine),
                                "sd t0, 24(sp)", "lla a0, .L.f", "li a1, 1",
                                "li a7, 7", "call printf"}));
  EXPECT_FALSE(in_order(caller, {"fmv.d.x"}));
}

TEST(Args, StructArgumentsAndResultsUsePointers) {
  std::string assembly = compile(std::format(
      "%pair = type {{ i64, i64 }}\n"
      "define internal %pair @swap(%pair %p, {}) {{\n"
      "  %a = extractvalue %pair %p, 0\n"
      "  %b = insertvalue %pair %p, i64 %a, 1\n"
      "  ret %pair %b\n"
      "}}\n"
      "define i32 @main() {{\n"
      "  %r = call %pair @swap(%pair {{ i64 1, i64 2 }}, i32 1, i32 2, "
      "i32 3, i32 4, i32 5, i32 6, i32 7)\n"
      "  ret i32 0\n"
      "}}\n",
      params("i32", 7)));

  std::string callee = body(assembly, "swap");
  long frame = frame_size(callee);
  // a0 is the hidden result pointer, a1 points at the struct, a2-a7 and
  // the stack get the seven ints
  EXPECT_TRUE(in_order(callee, {"sd a0, ", "mv t1, a1", "sw a2, ", "sw a7, ",
                                std::format("ld t1, {}(sp)", frame)}));
  EXPECT_TRUE(
      in_order(callee, {"ld t0, ", "ld t2, 0(t1)", "sd t2, 0(t0)", "ret"}));

  std::string caller = body(assembly, "main");
  EXPECT_TRUE(
      in_order(caller, {"li t0, 7", "sd t0, 0(sp)", "lla a1, .Lconst.0",
                        "li a2, 1", "li a7, 6", "addi a0, sp, ", "call swap"}));
}
