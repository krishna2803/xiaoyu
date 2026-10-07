#include "lexer/lexer.hh"
#include "parser/parser.hh"

#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <variant>
#include <vector>

using xiaoyu::BinOp;
using xiaoyu::Expr;
using xiaoyu::FunDecl;
using xiaoyu::Import;
using xiaoyu::Lexer;
using xiaoyu::Parser;
using xiaoyu::ParseResult;
using xiaoyu::Stmt;
using xiaoyu::TokenKind;

namespace {

ParseResult parse_source(std::string_view source) {
  auto lex = Lexer(source, "test.xy").tokenize();
  EXPECT_TRUE(lex.errors.empty())
      << (lex.errors.empty() ? "" : lex.errors.front().format());
  return Parser(lex.tokens, "test.xy").parse();
}

ParseResult parse_ok(std::string_view source) {
  auto parsed = parse_source(source);
  EXPECT_TRUE(parsed.errors.empty())
      << (parsed.errors.empty() ? "" : parsed.errors.front().format());
  return parsed;
}

const FunDecl &only_fun(const ParseResult &parsed) {
  EXPECT_EQ(parsed.program.items.size(), 1);
  const auto *fun = std::get_if<FunDecl>(&parsed.program.items.front());
  EXPECT_NE(fun, nullptr);
  return *fun;
}

const Expr &let_init(const Stmt &stmt) {
  const auto *let = std::get_if<Stmt::Let>(&stmt.data);
  EXPECT_NE(let, nullptr);
  EXPECT_TRUE(let->init.has_value());
  return *let->init;
}

} // namespace

TEST(Parser, ImportPath) {
  auto parsed = parse_ok("import io.cwrite;\nfun main {}\n");
  ASSERT_EQ(parsed.program.items.size(), 2);
  const auto *import = std::get_if<Import>(&parsed.program.items.front());
  ASSERT_NE(import, nullptr);
  ASSERT_EQ(import->path.size(), 2);
  EXPECT_EQ(import->path[0], "io");
  EXPECT_EQ(import->path[1], "cwrite");
}

TEST(Parser, FunParamsAndReturn) {
  auto parsed = parse_ok("fun add(a: i32, b: i32) -> i32 { return a; }\n");
  const auto &fun = only_fun(parsed);
  EXPECT_TRUE(fun.has_parens);
  ASSERT_EQ(fun.params.size(), 2);
  EXPECT_EQ(fun.params[0].var.name, "a");
  EXPECT_EQ(fun.params[1].var.name, "b");
  ASSERT_TRUE(fun.return_type.has_value());
  EXPECT_EQ(fun.return_type->kind, xiaoyu::TypeExpr::Kind::Primitive);
  EXPECT_EQ(fun.return_type->primitive, TokenKind::KwI32);
}

TEST(Parser, FunWithoutParens) {
  auto parsed = parse_ok("fun main {}\n");
  const auto &fun = only_fun(parsed);
  EXPECT_FALSE(fun.has_parens);
  EXPECT_TRUE(fun.params.empty());
}

TEST(Parser, IfElifElse) {
  auto parsed = parse_ok(R"(
fun main {
  if x {
  } elif y {
  } else {
  }
}
)");
  const auto &fun = only_fun(parsed);
  ASSERT_EQ(fun.body.items.size(), 1);
  const auto *ifs = std::get_if<Stmt::If>(&fun.body.items[0].data);
  ASSERT_NE(ifs, nullptr);
  EXPECT_EQ(ifs->elifs.size(), 1);
  EXPECT_TRUE(ifs->else_block);
}

TEST(Parser, MulBindsTighterThanAdd) {
  auto parsed = parse_ok("fun main { let x = 1 + 2 * 3; }\n");
  const auto &fun = only_fun(parsed);
  ASSERT_EQ(fun.body.items.size(), 1);
  const auto &init = let_init(fun.body.items[0]);
  const auto *add = std::get_if<Expr::Binary>(&init.data);
  ASSERT_NE(add, nullptr);
  EXPECT_EQ(add->op, BinOp::Add);
  const auto *mul = std::get_if<Expr::Binary>(&add->right->data);
  ASSERT_NE(mul, nullptr);
  EXPECT_EQ(mul->op, BinOp::Mul);
}

TEST(Parser, JuxtapositionCall) {
  auto parsed = parse_ok("fun main { cwrite \"hi\"; }\n");
  const auto &fun = only_fun(parsed);
  ASSERT_EQ(fun.body.items.size(), 1);
  const auto *expr_stmt = std::get_if<Stmt::ExprStmt>(&fun.body.items[0].data);
  ASSERT_NE(expr_stmt, nullptr);
  const auto *call = std::get_if<Expr::Call>(&expr_stmt->expr.data);
  ASSERT_NE(call, nullptr);
  EXPECT_TRUE(call->juxtaposition);
  ASSERT_EQ(call->args.size(), 1);
}

TEST(Parser, ParenCall) {
  auto parsed = parse_ok("fun main { f(1, 2); }\n");
  const auto &fun = only_fun(parsed);
  const auto *expr_stmt = std::get_if<Stmt::ExprStmt>(&fun.body.items[0].data);
  ASSERT_NE(expr_stmt, nullptr);
  const auto *call = std::get_if<Expr::Call>(&expr_stmt->expr.data);
  ASSERT_NE(call, nullptr);
  EXPECT_FALSE(call->juxtaposition);
  ASSERT_EQ(call->args.size(), 2);
}

TEST(Parser, CompoundAssignIsAssignNotAdd) {
  auto parsed = parse_ok("fun main { x += 1; }\n");
  const auto &fun = only_fun(parsed);
  const auto *expr_stmt = std::get_if<Stmt::ExprStmt>(&fun.body.items[0].data);
  ASSERT_NE(expr_stmt, nullptr);
  const auto *assign = std::get_if<Expr::Binary>(&expr_stmt->expr.data);
  ASSERT_NE(assign, nullptr);
  EXPECT_EQ(assign->op, BinOp::AddAssign);
}

TEST(Parser, SpaceBeforeParenStartsAJuxtapositionArgument) {
  auto parsed = parse_ok("fun main { cwrite \"sum \" (1 + 2); }\n");
  const auto &fun = only_fun(parsed);
  const auto *expr_stmt = std::get_if<Stmt::ExprStmt>(&fun.body.items[0].data);
  ASSERT_NE(expr_stmt, nullptr);
  const auto *call = std::get_if<Expr::Call>(&expr_stmt->expr.data);
  ASSERT_NE(call, nullptr);
  EXPECT_TRUE(call->juxtaposition);
  ASSERT_EQ(call->args.size(), 2);
  EXPECT_NE(std::get_if<Expr::Binary>(&call->args[1].data), nullptr);
}

TEST(Parser, AsBindsTighterThanArithmeticButLooserThanUnary) {
  auto parsed = parse_ok("fun main { let x = -a as i64 + 1; }\n");
  const auto &init = let_init(only_fun(parsed).body.items[0]);
  const auto *add = std::get_if<Expr::Binary>(&init.data);
  ASSERT_NE(add, nullptr);
  const auto *cast = std::get_if<Expr::As>(&add->left->data);
  ASSERT_NE(cast, nullptr);
  EXPECT_NE(std::get_if<Expr::Unary>(&cast->operand->data), nullptr);
}

TEST(Parser, ReferencesAndDereferences) {
  auto parsed = parse_ok("fun main { *p = &x; }\n");
  const auto &fun = only_fun(parsed);
  const auto &assign = std::get<Expr::Binary>(
      std::get<Stmt::ExprStmt>(fun.body.items[0].data).expr.data);
  EXPECT_EQ(std::get<Expr::Unary>(assign.left->data).op, xiaoyu::UnOp::Deref);
  EXPECT_EQ(std::get<Expr::Unary>(assign.right->data).op,
            xiaoyu::UnOp::AddressOf);
}

TEST(Parser, LambdaAndFunctionType) {
  auto parsed = parse_ok(
      "fun main { let f: fun(i32) -> i32 = fun (x: i32) -> i32 { return x; }; }"
      "\n");
  const auto &let = std::get<Stmt::Let>(only_fun(parsed).body.items[0].data);
  ASSERT_TRUE(let.type.has_value());
  EXPECT_EQ(let.type->kind, xiaoyu::TypeExpr::Kind::Fun);
  const auto *lambda = std::get_if<Expr::Lambda>(&let.init->data);
  ASSERT_NE(lambda, nullptr);
  EXPECT_EQ(lambda->fun->params.size(), 1);
}

TEST(Parser, NewAndFree) {
  auto parsed = parse_ok("fun main { let p = new [i32; n]; free p; }\n");
  const auto &fun = only_fun(parsed);
  const auto &let = std::get<Stmt::Let>(fun.body.items[0].data);
  const auto *node = std::get_if<Expr::New>(&let.init->data);
  ASSERT_NE(node, nullptr);
  EXPECT_NE(node->count, nullptr);
  EXPECT_NE(std::get_if<Stmt::Free>(&fun.body.items[1].data), nullptr);
}

TEST(Parser, ReportsSyntaxError) {
  auto parsed = parse_source("fun main { let x = ; }\n");
  EXPECT_FALSE(parsed.errors.empty());
}

TEST(Parser, ReportsOneErrorPerMistake) {
  auto parsed = parse_source("fun main { let x = ; }\n");
  EXPECT_EQ(parsed.errors.size(), 1u);
}

TEST(Parser, IncrementAndDecrementAreRejected) {
  auto parsed =
      parse_source("fun main { x++; let y = --x; x--; let z = x - -1; }\n");
  ASSERT_EQ(parsed.errors.size(), 3u);
  EXPECT_NE(parsed.errors[0].message.find("'++'"), std::string::npos);
  EXPECT_NE(parsed.errors[1].message.find("'--'"), std::string::npos);
  EXPECT_NE(parsed.errors[2].message.find("'--'"), std::string::npos);
}

TEST(Parser, CharLiteralMatchPatterns) {
  auto parsed = parse_ok("fun main { match c { 'a' { } _ { } } }\n");
  const auto &match =
      std::get<Stmt::Match>(only_fun(parsed).body.items[0].data);
  ASSERT_EQ(match.arms.size(), 2u);
  EXPECT_EQ(match.arms[0].pattern.kind, TokenKind::CharLiteral);
}

TEST(Parser, RecoversAndKeepsCheckingLaterFunctions) {
  auto parsed = parse_source("fun a { let x = ; }\nfun b { let y = 1 }\n");
  ASSERT_EQ(parsed.errors.size(), 2u);
  EXPECT_EQ(parsed.errors[1].location.line, 2u);
  EXPECT_EQ(parsed.program.items.size(), 2u);
}
