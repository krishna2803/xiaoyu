#include "lexer/lexer.hh"
#include "parser/parser.hh"
#include "sema/sema.hh"
#include "sema/types.hh"

#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <variant>
#include <vector>

using xiaoyu::Expr;
using xiaoyu::FunDecl;
using xiaoyu::IntKind;
using xiaoyu::Lexer;
using xiaoyu::Parser;
using xiaoyu::Program;
using xiaoyu::Sema;
using xiaoyu::Stmt;
using xiaoyu::TypeContext;

namespace {

// a program checked by sema, with its errors
struct Checked {
  TypeContext types{64};
  Program program;
  std::vector<xiaoyu::Diagnostic> errors;
};

void check_source(std::string_view source, Checked &checked) {
  auto lexed = Lexer(source, "test.xy").tokenize();
  ASSERT_TRUE(lexed.errors.empty());
  auto parsed = Parser(lexed.tokens, "test.xy").parse();
  ASSERT_TRUE(parsed.errors.empty()) << parsed.errors.front().format();
  checked.program = std::move(parsed.program);
  checked.errors = Sema(checked.types, "test.xy").check(checked.program);
}

void expect_ok(std::string_view source) {
  Checked checked;
  check_source(source, checked);
  EXPECT_TRUE(checked.errors.empty()) << checked.errors.front().format();
}

void expect_error(std::string_view source, std::string_view message) {
  Checked checked;
  check_source(source, checked);
  ASSERT_FALSE(checked.errors.empty()) << "expected: " << message;
  EXPECT_NE(checked.errors.front().message.find(message), std::string::npos)
      << checked.errors.front().format();
}

const Stmt::Let &first_let(const Checked &checked) {
  const auto &fun = std::get<FunDecl>(checked.program.items.back());
  return std::get<Stmt::Let>(fun.body.items.front().data);
}

} // namespace

TEST(Types, AreInterned) {
  TypeContext types(64);
  const auto *i32 = types.int_type(IntKind::I32);
  EXPECT_EQ(types.array_of(i32, 3), types.array_of(i32, 3));
  EXPECT_NE(types.array_of(i32, 3), types.array_of(i32, 4));
  EXPECT_EQ(types.ref_to(i32, true), types.ref_to(i32, true));
  EXPECT_NE(types.ref_to(i32, true), types.ref_to(i32, false));
  EXPECT_EQ(types.fun_type({i32}, i32), types.fun_type({i32}, i32));
}

TEST(Types, Spelling) {
  TypeContext types(64);
  const auto *byte = types.int_type(IntKind::Byte);
  EXPECT_EQ(xiaoyu::to_string(types.ref_to(byte, true)), "opt ref byte");
  EXPECT_EQ(xiaoyu::to_string(types.array_of(byte, 8)), "[byte; 8]");
  EXPECT_EQ(xiaoyu::to_string(types.fun_type({byte}, types.void_type())),
            "fun(byte)");
}

TEST(Types, PointerSizedIntegersFollowTheTarget) {
  EXPECT_EQ(TypeContext(64).int_type(IntKind::Usize)->bits, 64u);
  EXPECT_EQ(TypeContext(32).int_type(IntKind::Isize)->bits, 32u);
}

TEST(Sema, LiteralsAdoptTheExpectedType) {
  Checked checked;
  check_source("fun main { let x: u64 = 1 + 2 * 3; }", checked);
  ASSERT_TRUE(checked.errors.empty());
  EXPECT_EQ(first_let(checked).init->type,
            checked.types.int_type(IntKind::U64));
}

TEST(Sema, LiteralOnTheLeftAdoptsTheRightOperandType) {
  Checked checked;
  check_source("fun main { let y: i64 = 5; let x = 1 + y; }", checked);
  ASSERT_TRUE(checked.errors.empty());
  const auto &fun = std::get<FunDecl>(checked.program.items.back());
  const auto &let = std::get<Stmt::Let>(fun.body.items[1].data);
  EXPECT_EQ(let.var.type, checked.types.int_type(IntKind::I64));
}

TEST(Sema, UnsuffixedLiteralsDefaultToI32AndF32) {
  Checked checked;
  check_source("fun main { let x = 1; }", checked);
  EXPECT_EQ(first_let(checked).var.type, checked.types.int_type(IntKind::I32));
  Checked floats;
  check_source("fun main { let x = 1.5; }", floats);
  EXPECT_EQ(first_let(floats).var.type, floats.types.float_type(32));
}

TEST(Sema, CharLiteralsAreBytesUnlessTheContextAsks) {
  Checked checked;
  check_source("fun main { let c = 'A'; }", checked);
  EXPECT_EQ(first_let(checked).var.type, checked.types.int_type(IntKind::Byte));
  Checked widened;
  check_source("fun main { let gap: i32 = 'a' - 'A'; }", widened);
  ASSERT_TRUE(widened.errors.empty());
  EXPECT_EQ(first_let(widened).init->type,
            widened.types.int_type(IntKind::I32));
}

TEST(Sema, CharLiteralsCannotBecomeFloats) {
  expect_error("fun main { let f: f32 = 'a'; }", "expected f32, found byte");
}

TEST(Sema, NegatedLiteralUsesTheSignedMinimum) {
  expect_ok("fun main { let x: i8 = -128; }");
  expect_error("fun main { let x: i8 = 128; }", "out of range for i8");
}

TEST(Sema, NilComparesWithReferences) {
  expect_ok(
      "struct n { v: i32; } fun f(p: opt ref n) -> bool { return nil == p; }"
      "fun main {}");
}

TEST(Sema, ArrayLengthIsInferredFromTheInitializer) {
  Checked checked;
  check_source("fun main { let s: [byte] = \"abc\"; }", checked);
  ASSERT_TRUE(checked.errors.empty());
  const auto *type = first_let(checked).var.type;
  EXPECT_EQ(type,
            checked.types.array_of(checked.types.int_type(IntKind::Byte), 4));
}

TEST(Sema, ReferencesDecayFromArrays) {
  expect_ok("fun first(p: ref i32) -> i32 { return p[0]; }"
            "fun main { let mut xs = [1, 2]; let y = first(&xs); }");
}

TEST(Sema, WritesThroughReferencesIgnoreBindingMutability) {
  expect_ok("struct c { v: i32; } fun bump(p: ref c) { p.v += 1; }"
            "fun main {}");
}

TEST(Sema, LambdasCannotCaptureLocals) {
  expect_error("fun main { let a = 1; let f = fun () -> i32 { return a; }; }",
               "cannot capture local variable 'a'");
}

TEST(Sema, LambdasMayCallFunctions) {
  expect_ok("fun one() -> i32 { return 1; }"
            "fun main { let f = fun () -> i32 { return one(); }; }");
}

TEST(Sema, InfiniteLoopCountsAsReturning) {
  expect_ok("fun f() -> i32 { loop { return 1; } } fun main {}");
  expect_error("fun f() -> i32 { loop { break; } } fun main {}",
               "does not return a value");
}

TEST(Sema, ExhaustiveEnumMatchReturns) {
  expect_ok("enum e { a; b } fun f(x: e) -> i32 {"
            "  match x { a { return 1; } b { return 2; } } }"
            "fun main {}");
}

TEST(Sema, BuiltinsCanBeShadowed) {
  expect_error("fun main { let cwrite = 1; cwrite 2; }",
               "cannot call a value of type i32");
}

TEST(Sema, IoPrefixRequiresImport) {
  expect_error("fun main { io.cwriteln \"x\"; }",
               "module 'io' is not imported");
  expect_ok("import io; fun main { io.cwriteln \"x\"; }");
}

TEST(Sema, BareFunctionNameStatementIsReported) {
  expect_error("fun f() {} fun main { f; }", "'f' is not called");
}

TEST(Sema, ReportsEveryError) {
  Checked checked;
  check_source("fun main { let a: bool = 1; let b = c; }", checked);
  EXPECT_EQ(checked.errors.size(), 2u);
}
