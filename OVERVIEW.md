# Xiaoyu (小语): how the compiler works

A walk through every stage of the compiler: what it does, the algorithm
behind it, the code that implements it, and why it was built that way.
Code excerpts are taken from the repository; long functions are shortened
and marked with `...`.

One small program is followed through the whole document:

```xiaoyu
import io;

struct point {
  x: i32;
  y: i32;
}

fun sum_squares(n: i32) -> i32 {
  let mut total = 0;
  let mut i = 1;
  loop until i > n {
    total += i * i;
    i += 1;
  }
  return total;
}

fun main {
  let p = mut point { 3, 4 };
  let d = p.x * p.x + p.y * p.y;
  cwriteln "sum " sum_squares(5) " dist2 " d;
}
```

Running it under QEMU prints `sum 55 dist2 25`.

---

## Contents

1. Pipeline and project layout
2. Lexer
3. Parser and AST
4. Semantic analysis
5. AST to LLVM IR
6. Own IR, reader and printer
7. Optimisation passes
8. RISC-V code generation
9. Register allocation
10. Assembling, linking and QEMU
11. Comparing with LLVM
12. Testing
13. Where AI was used
14. Limitations
15. The language by example
16. Questions and answers

---

## 1. Pipeline and project layout

![pipeline](docs/overview/pipeline.svg)

| stage | input | output | files |
|---|---|---|---|
| lexer | source text | `std::vector<Token>` | `src/lexer/lexer.cc`, `literal.cc` |
| parser | tokens | `Program` (AST) | `src/parser/parser.cc`, `include/parser/ast.hh` |
| sema | AST | the same AST with types and resolved names | `src/sema/sema.cc`, `sema_expr.cc`, `types.cc` |
| IR gen | typed AST | LLVM IR text | `src/codegen/generator.cc`, `emit_expr.cc`, `emit_builtin.cc` |
| reader | `.ll` text | `ir::Module` | `src/ir/reader.cc` |
| passes | `ir::Module` | `ir::Module` | `src/optim/*.cc` |
| backend | `ir::Module` | RISC-V assembly | `src/riscv/emitter.cc`, `instructions.cc`, `regalloc.cc` |
| driver | command line | runs the above | `src/driver/driver.cc` |

The CMake build splits this into three libraries. Only `xiaoyu_codegen`
links LLVM; the lexer, parser and sema (`xiaoyu_core`) and the whole back
half (`xiaoyu_backend`) never include an LLVM header. That split is what
makes the backend "our own": LLVM is only used to produce IR text.

The driver decides how far to go:

```
xiaoyu --lex file.xy        tokens only
xiaoyu --parse file.xy      parse, print tokens
xiaoyu file.xy              LLVM IR  -> file.ll
xiaoyu --opt file.xy        IR after the passes -> file.opt.ll
xiaoyu -S file.xy           RISC-V assembly -> file.s
xiaoyu -S file.ll           backend only, starting from IR
```

---

## 2. Lexer

### 2.1 What it does

The lexer turns the characters of a `.xy` file into tokens. Each token has a
kind, the exact text (lexeme) and its line and column:

```cpp
// include/lexer/token.hh
struct Token {
  TokenKind kind = TokenKind::Eof;
  std::string lexeme;
  SourceLocation location;   // line, column
  bool space_before = false; // used to tell `f(x)` from `f (x)`
};
```

For the demo program, `xiaoyu --lex demo.xy` starts with:

```
Token        Token_Type      Loc
import       import          1:1
io           identifier      1:8
;            op semicolon    1:10
struct       struct          3:1
point        identifier      3:8
{            op lcurl        3:14
x            identifier      4:3
:            op colon        4:4
i32          i32             4:6
```

### 2.2 How it works

The lexer is a hand-written scanner over a `std::string_view` of the whole
file. Three helpers do all the reading:

```cpp
char peek(std::size_t ahead = 0) const; // look, don't move
char advance();                         // take one character, update line/col
bool match(char expected);              // take it only if it is `expected`
```

`next_token()` skips spaces and `//` comments, remembers where the token
starts, and calls `lex_token()`, which looks at one character and decides:

```cpp
// src/lexer/lexer.cc (abridged)
Token Lexer::lex_token() {
  char c = advance();
  switch (c) {
  case '(':
    return make_token(TokenKind::OpLParen);
  case '-':
    return make_token(match('>') ? TokenKind::OpArrow : TokenKind::OpSub);
  case '<':
    if (match('<')) {
      return make_token(TokenKind::OpLShift);
    }
    return make_token(match('=') ? TokenKind::OpLeq : TokenKind::OpLt);
  case '"':
    return lex_string();
  case '\'':
    return lex_char();
  default:
    if (is_ident_start(c)) {
      return lex_identifier();
    }
    if (c >= '0' && c <= '9') {
      return lex_number();
    }
    report_unrecognized(c);
    return {};
  }
}
```

This is **maximal munch**: the longest operator that matches wins, so `<=`
is one token, not `<` then `=`. Two-character operators are handled with one
`match()`.

**Keywords.** `lex_identifier()` reads `[A-Za-z_][A-Za-z0-9_]*`, then looks
the word up in a `constexpr` table of 35 keywords. A linear search over 35
entries is as fast as a hash map at this size, and the table is checked at
compile time.

```cpp
inline constexpr std::array<std::pair<std::string_view, TokenKind>, 35>
    kKeywords{{
        {"bool", TokenKind::KwBool}, {"break", TokenKind::KwBreak}, ...
```

**Numbers** are a small state machine in `lex_number()`:

```
lex_number:
  if text starts with 0x / 0o / 0b:  read digits in base 16 / 8 / 2
  else:
      read decimal digits ('  is allowed between digits: 1'000'000)
      if next is '.' followed by a digit or not by a name:  read fraction
      if next is e/E:                                        read exponent
  read an optional suffix: i8 i16 i32 i64 u8 ... f32 f64
  float if it had '.', an exponent or an f-suffix, else int
```

`1.foo` lexes as `1` `.` `foo` (field access), `1.` and `1.0` are floats,
and `.5` is not a number. The actual value is worked out later by
`decode_int_literal()` / `decode_float_literal()` in `literal.cc`, which also
reports overflow.

**Strings and characters** handle the escapes `\n \t \r \\ \" \' \0`. A
character literal must be exactly one ASCII character or one escape.

### 2.3 Errors

A bad character is recorded as a `Diagnostic` and the lexer carries on, so
one run reports every lexical error:

```
tests/lexer/invalid/06_multiple_errors.xy:2:11: error: unrecognized character '@'
tests/lexer/invalid/06_multiple_errors.xy:3:11: error: unrecognized character '$'
```

Non-ASCII bytes are decoded as UTF-8 so `小` is reported once as `U+5C0F`
instead of once per byte.

### 2.4 Why not flex

- Writing it by hand was a requirement of the assignment.
- Error recovery and precise messages are easy to control by hand; with flex
  the scanner is generated code driven by a table.
- No generator step in the build and no generated C mixed into a C++23
  code base.
- The language has few tokens, so the whole lexer is about 600 lines and
  can be tested token by token (`tests/lexer/lexer_test.cc`).
- Clang, GCC and most real compilers use hand-written lexers for the same
  reasons.

---

## 3. Parser and AST

### 3.1 Kind of parser

The parser is **top-down recursive descent**, written by hand. Every grammar
rule is one function, and a function only needs to look at the next token
to choose what to do (LL(1)). Two places look one token further: `+` `=` is
a compound assignment rather than a plus, and whether there was a space
before `(` decides between `f(x)` and `f (x)` (a juxtaposition call).

It works on the token vector with the same three helpers as the lexer:

```cpp
const Token &peek(std::size_t ahead = 0) const;
const Token &advance();
bool match(TokenKind kind);
const Token *expect(TokenKind kind, std::string_view what); // match or report
```

### 3.2 Grammar (excerpt)

```
program    := item*
item       := import | struct | enum | fun
fun        := "fun" NAME ( "(" params ")" )? ( "->" type )? block
block      := "{" ( let | statement )* "}"
statement  := if | loop | match | return | break | continue | free
            | block | expr ";"
loop       := "loop" ( "until" expr )? block
expr       := assign
assign     := ternary ( ( "=" | "+=" | ... ) assign )?
ternary    := or ( "?" expr ":" ternary )?
or         := and ( "||" and )*
and        := bit_or ( "&&" bit_or )*
...
add        := mul ( ( "+" | "-" ) mul )*
mul        := as ( ( "*" | "/" | "%" ) as )*
as         := unary ( "as" type )*
unary      := ( "-" | "!" | "~" | "&" | "*" ) unary | postfix
postfix    := primary ( call | "[" expr "]" | "." NAME )*
```


### 3.3 Precedence by call order

Each precedence level is one function that calls the next tighter level for
its operands:

```
parse_assign -> parse_ternary -> parse_or -> parse_and -> parse_bit_or
-> parse_bit_xor -> parse_bit_and -> parse_equality -> parse_rel
-> parse_shift -> parse_add -> parse_mul -> parse_as -> parse_unary
-> parse_postfix -> parse_primary
```

A left-associative level parses one operand, then loops while it sees its
own operator, wrapping what it has so far as the left child:

```cpp
// src/parser/parser.cc
Expr Parser::parse_add() {
  Expr expr = parse_mul();
  while ((check(TokenKind::OpAdd) || check(TokenKind::OpSub)) &&
         !compound_assign()) {
    if (reject_increment()) {          // x++ and x-- are errors
      return expr;
    }
    BinOp op = advance().kind == TokenKind::OpAdd ? BinOp::Add : BinOp::Sub;
    expr = make_binary(op, std::move(expr), parse_mul());
  }
  return expr;
}
```

Assignment is right-associative, so it recurses on the right instead of
looping:

```cpp
Expr Parser::parse_assign() {
  Expr expr = parse_ternary();
  if (match(TokenKind::OpAssign)) {
    return make_binary(BinOp::Assign, std::move(expr), parse_assign());
  }
  if (auto op = compound_assign()) {   // `+` followed by `=`, etc.
    advance();
    advance();
    return make_binary(*op, std::move(expr), parse_assign());
  }
  return expr;
}
```

For `1 + 2 * 3`, `parse_add` asks `parse_mul` for its left operand (`1`),
sees `+`, and asks `parse_mul` again, which consumes all of `2 * 3`. The
multiplication ends up deeper in the tree, so it is evaluated first.

### 3.4 The AST

The AST is a set of plain structs. Expressions, statements and items are
tagged unions (`std::variant`); children are owned with `std::unique_ptr`
and lists with `std::vector`. Every node keeps the location of its first
token for error messages.

```cpp
// include/parser/ast.hh (abridged)
struct Expr {
  struct Literal { Token token; std::uint64_t int_value; double float_value;
                   std::string string_value; };
  struct Name    { std::string name; std::variant<std::monostate,
                   const Variable *, const FunDecl *, const EnumDecl *,
                   Builtin> target; };
  struct Binary  { BinOp op; std::unique_ptr<Expr> left, right; };
  struct Call    { std::unique_ptr<Expr> callee; std::vector<Expr> args;
                   bool juxtaposition; std::optional<Builtin> builtin; };
  struct Field   { std::unique_ptr<Expr> base; std::string name;
                   unsigned index; bool through_ref; Kind kind; };
  ...
  SourceLocation location;
  std::variant<Literal, Name, Binary, Unary, Ternary, Call, Index, Field, As,
               StructLit, ArrayLit, New, Lambda> data;
  const Type *type = nullptr;   // filled in by sema
};
```

The tree is built **while parsing** (syntax-directed translation). Each
`parse_*` function returns the node for what it recognised; there is no
separate parse tree. The statement `total += i * i;` becomes:

![ast](docs/overview/ast.svg)

`type` and `target` are empty after parsing; sema fills them in.

### 3.5 Error recovery

After a syntax error the parser goes into **panic mode** and skips tokens to
a point where parsing can safely start again, so one mistake gives one
error and later mistakes are still found:

```cpp
// inside a block: skip to the end of the statement or block
void Parser::synchronize_stmt() {
  panic_ = false;
  std::size_t depth = 0;
  while (!is_at_end() && !at_item_start()) {
    if (depth == 0 && check(TokenKind::OpRCurl)) return;
    if (match(TokenKind::OpLCurl)) ++depth;
    else if (match(TokenKind::OpRCurl)) --depth;
    else if (match(TokenKind::OpSemicolon)) { if (depth == 0) return; }
    else advance();
  }
}
```

At the top level, `synchronize_item()` skips to the next `import`,
`struct`, `enum` or `fun`.

### 3.6 Why recursive descent and not Bison or ANTLR

Bison generates a bottom-up LALR(1) parser from a grammar file; ANTLR
generates a top-down ALL(*) parser. Both need a generator in the build and
make good error messages and recovery harder. A recursive descent parser
reads like the grammar, is easy to debug with a normal debugger, and gives
full control over messages. GCC and Clang both use hand-written recursive
descent parsers.

---

## 4. Semantic analysis

### 4.1 Order of work

Sema runs several sweeps over the program so that declarations can appear in
any order:

```
Sema::check(program):
  1. check_import            only `io` exists
  2. declare_type            every struct and enum gets a Type
  3. define_struct           resolve the field types
  4. check_struct_cycles     no struct may contain itself by value
  5. declare_function        resolve every signature (enables recursion)
  6. check_function          check every body
```

### 4.2 Types are interned

`TypeContext` creates each type once and returns the same pointer every
time, so type equality is a pointer comparison:

```cpp
const Type *TypeContext::array_of(const Type *element, std::uint64_t length) {
  auto [it, inserted] = arrays_.try_emplace({element, length}, nullptr);
  if (inserted) {
    Type type = type_of_kind(TypeKind::Array);
    type.element = element;
    type.length = length;
    it->second = make(std::move(type));
  }
  return it->second;
}
```

### 4.3 Scopes

A stack of scopes, each a map from name to `Variable`. A block pushes a
scope, `let` declares into the top one, and lookup walks from the top down,
so inner names shadow outer ones. Each function remembers the scope depth it
started at (`scope_base`). A lambda body looking up a name below its own
base would be capturing a local, which is reported as an error.

### 4.4 Literal typing in both directions

An unsuffixed literal has no type of its own; it takes the type its context
needs. `check_expr(expr, expected)` passes the expected type down, and for
binary operators the side that has a fixed type decides:

```cpp
// src/sema/sema_expr.cc
const Type *Sema::check_operands(Expr &left, Expr &right,
                                 const Type *expected) {
  if (is_flexible(left) && !is_flexible(right)) {
    right_type = check_expr(right, expected);
    left_type = check_expr(left, right_type);    // 1 + big: 1 becomes i64
  } else {
    left_type = check_expr(left, expected);
    right_type = check_expr(right, left_type);   // big + 1: same
  }
  if (left_type == right_type) return left_type;
  if (const Type *ref = unify_refs(left_type, right_type)) return ref;
  error(left.location, "mismatched types ...");
}
```

So `let x: u64 = 1 + 2;` makes both literals `u64`, while mixing two typed
values (`i64 + i32`) needs an explicit `as`. Literals are range-checked
against the type they end up with (`let x: u8 = 256;` is an error).

### 4.5 Every path returns

`check_stmt` returns `true` when a statement always returns. A block returns
if any statement in it does; an `if` returns only if every branch (including
`else`) does; a `match` only if every arm does; a `loop` without a `break`
never falls through, so it counts as returning.

```cpp
bool Sema::check_block(Block &block) {
  push_scope();
  bool returns = false;
  for (Stmt &stmt : block.items) {
    if (check_stmt(stmt)) returns = true;
  }
  pop_scope();
  return returns;
}
```

A non-void function whose body does not return is an error.

### 4.6 A struct that contains itself

Depth-first search over the fields with two colours. Reaching a struct that
is still being visited, by value, means a cycle (`struct a { b: b; }`
`struct b { a: a; }`). References break the cycle, so linked lists with
`opt ref node` are fine.

```
visit(struct S):
  state[S] = Visiting
  for each field f of S:
      t = f.type with arrays stripped
      if t is a struct:
          if state[t] == Visiting:  error "struct contains itself"
          if t not visited:         visit(t)
  state[S] = Done
```

### 4.7 Other checks

- assignment needs a mutable place (`let mut` variable, or reached through a
  reference); `&x` needs one too
- `match` on an enum without `_` must name every variant; arm values must
  fit the scrutinee and appear once
- `nil` is only allowed where an `opt ref` is expected, `ref T` converts to
  `opt ref T` implicitly
- `cwrite`/`cwriteln`/`cread` are builtins checked by `check_builtin`

### 4.8 What sema leaves for code generation

Every `Expr` gets its `type`, every `Expr::Name` points at the `Variable`
or `FunDecl` it refers to, field accesses get their field `index`, and calls
to builtins are marked. The IR generator never looks names up again.

---

## 5. AST to LLVM IR

### 5.1 IRBuilder

LLVM IR is built with `llvm::IRBuilder`, which appends instructions at an
insertion point inside a basic block:

```cpp
builder_.SetInsertPoint(block);
llvm::Value *sum = builder_.CreateAdd(lhs, rhs);
builder_.CreateStore(sum, slot);
builder_.CreateBr(next);
```

`Generator` (`src/codegen/generator.hh`) walks the typed AST with
`std::visit`. Statements go to `emit(const Stmt::X &)`, expressions to
`value(const Expr &, const Expr::X &)`.

### 5.2 Every variable lives in memory

The generator does not build SSA itself. Every local and parameter gets an
`alloca` (a stack slot) at the top of the entry block; reading a variable is
a `load`, assigning is a `store`. This is what clang does at `-O0`. It keeps
the generator simple (no tracking of which value a variable has on which
path), and `mem2reg` turns it into proper SSA later.

```cpp
// src/codegen/generator.cc
llvm::AllocaInst *Generator::create_slot(llvm::Type *type,
                                         const llvm::Twine &name) {
  llvm::BasicBlock &entry = function_->getEntryBlock();
  llvm::IRBuilder<> builder(context_);
  // allocas go together at the top of the entry block
  if (last_slot_ == nullptr) builder.SetInsertPoint(&entry, entry.begin());
  else builder.SetInsertPoint(&entry, std::next(last_slot_->getIterator()));
  last_slot_ = builder.CreateAlloca(type, nullptr, name);
  return last_slot_;
}
```

For `sum_squares` this gives (excerpt):

```llvm
define internal i32 @sum_squares(i32 %n) {
entry:
  %n.addr = alloca i32, align 4
  %total = alloca i32, align 4
  %i = alloca i32, align 4
  store i32 %n, ptr %n.addr, align 4
  store i32 0, ptr %total, align 4
  store i32 1, ptr %i, align 4
  br label %loop.cond

loop.cond:
  %0 = load i32, ptr %i, align 4
  %1 = load i32, ptr %n.addr, align 4
  %2 = icmp sgt i32 %0, %1
  br i1 %2, label %loop.end, label %loop.body

loop.body:
  %3 = load i32, ptr %total, align 4
  %4 = load i32, ptr %i, align 4
  %5 = load i32, ptr %i, align 4
  %6 = mul i32 %4, %5
  %7 = add i32 %3, %6
  store i32 %7, ptr %total, align 4
  ...
```

### 5.3 Control flow

Each statement becomes a small pattern of basic blocks:

```
if c { A } elif d { B } else { C }      loop until c { body }

  br c, then, else                         br cond
then:  A; br end                         cond: br c, end, body
else:  br d, then1, else1                body: ...; br cond
then1: B; br end                         end:
else1: C; br end
end:                                     break -> br end, continue -> br cond
```

```cpp
void Generator::emit(const Stmt::Loop &node) {
  llvm::BasicBlock *body = new_block("loop.body");
  llvm::BasicBlock *exit = new_block("loop.end");
  llvm::BasicBlock *next = body;
  if (node.until) {                         // checked before every pass
    next = new_block("loop.cond");
    builder_.CreateBr(next);
    start_block(next);
    builder_.CreateCondBr(emit_value(*node.until), exit, body);
  } else {
    builder_.CreateBr(body);
  }
  loops_.push_back(LoopTargets{next, exit}); // where break/continue go
  start_block(body);
  emit_block(*node.body);
  branch_to(next);
  loops_.pop_back();
  start_block(exit);
}
```

`match` becomes one `switch` instruction with a block per arm.

### 5.4 Values and places

An expression is either used for its **value** or as a **place** (something
you can assign to or take the address of). `emit_address()` returns a
pointer for places: a variable's alloca, a struct field through
`CreateStructGEP`, an array element through `CreateInBoundsGEP`, or the
pointer behind `*r`. `emit_value()` of a place is a load from that address.

### 5.5 Short-circuit `&&` and `||`

`a && b` must not evaluate `b` when `a` is false, so it becomes a branch and
a phi that merges the two outcomes:

```cpp
llvm::Value *Generator::emit_logical(const Expr::Binary &node) {
  bool is_and = node.op == BinOp::And;
  llvm::BasicBlock *rhs_block = new_block(is_and ? "and.rhs" : "or.rhs");
  llvm::BasicBlock *end = new_block(is_and ? "and.end" : "or.end");

  llvm::Value *lhs = emit_value(*node.left);
  llvm::BasicBlock *lhs_end = builder_.GetInsertBlock();
  if (is_and) builder_.CreateCondBr(lhs, rhs_block, end);
  else        builder_.CreateCondBr(lhs, end, rhs_block);

  start_block(rhs_block);
  llvm::Value *rhs = emit_value(*node.right);
  llvm::BasicBlock *rhs_end = builder_.GetInsertBlock();
  builder_.CreateBr(end);

  start_block(end);
  llvm::PHINode *result = builder_.CreatePHI(builder_.getInt1Ty(), 2);
  result->addIncoming(builder_.getInt1(!is_and), lhs_end); // short-circuit
  result->addIncoming(rhs, rhs_end);
  return result;
}
```

The ternary `c ? a : b` works the same way.

### 5.6 Other expressions

- arithmetic picks the instruction from the type: `add`/`fadd`,
  `sdiv`/`udiv`/`fdiv`, `ashr`/`lshr` (`emit_arithmetic`)
- comparisons pick the predicate: `icmp slt` for signed, `ult` for
  unsigned, `fcmp olt` for floats (`emit_comparison`)
- `as` becomes `sext`/`zext`/`trunc`/`sitofp`/`fptosi`/... (`emit_cast`)
- struct and array literals are built with `insertvalue`
- `new T` calls `malloc` (or `calloc` for zeroed memory), `free p` calls
  `free`
- a lambda becomes an internal function and its value is the function
  pointer; calls through a function value are indirect calls

### 5.7 `cwrite` and `cread`

A `cwrite` call becomes a single `printf`. The format string is built while
compiling, from the argument types; string literals are pasted straight
into the format with `%` escaped:

```cpp
// src/codegen/emit_builtin.cc (abridged)
for (const Expr &arg : args) {
  if (std::optional<std::string> text = inline_text(arg)) {
    append_literal_text(format, *text);        // "sum " goes in directly
    continue;
  }
  if (type->is_bool())       { format += "%s";  /* select "true"/"false" */ }
  else if (type->is_byte())  { format += "%c"; }
  else if (type->is_int())   { format += is_wide ? "%lld" : "%d"; }
  else if (type->is_float()) { format += "%g"; /* fpext to double */ }
  else                       { format += "%s"; }
  values.push_back(...);
}
if (newline) format += '\n';
builder_.CreateCall(runtime(Runtime::Printf), values);
```

For the demo, `cwriteln "sum " sum_squares(5) " dist2 " d;` becomes:

```llvm
@.str = private unnamed_addr constant [17 x i8] c"sum %d dist2 %d\0A\00"
...
%9 = call i32 (ptr, ...) @printf(ptr @.str, i32 %7, i32 %8)
```

`cread` works the same way with `scanf` and the addresses of its arguments.

### 5.8 Checking and printing

`generate_ir()` runs `llvm::verifyModule` on the result (a broken module is
reported as a compiler bug), then prints it as text. The target triple and
data layout come from an LLVM `TargetMachine` (`src/codegen/target.cc`);
with `-S` the target is `riscv64-unknown-linux-gnu`.

---

## 6. Own IR, reader and printer

### 6.1 Why a second IR

The backend has to work without LLVM, so it can't use LLVM's C++ classes.
The IR generator prints text, and `src/ir/reader.cc` parses that text into
our own classes. A side benefit: the backend accepts any hand-written `.ll`
file (`xiaoyu -S file.ll`), which is how `tests/backend` and `tests/abi`
work.

### 6.2 Data structures

```cpp
// include/ir/ir.hh (abridged)
struct Value {
  ValueKind kind;        // Argument, Instruction, Global, Function, Int, ...
  const Type *type;
  std::string name;
};

struct Instruction : Value {
  Opcode opcode;
  std::vector<Value *> operands;
  std::vector<BasicBlock *> targets;  // branch targets, phi incoming blocks
  std::vector<unsigned> indices;      // extractvalue / insertvalue
  const Type *allocated = nullptr;    // alloca type, gep source, call type
  Predicate predicate;                // icmp / fcmp
  BasicBlock *parent = nullptr;
};

struct BasicBlock { std::string name; std::vector<std::unique_ptr<Instruction>> instructions; };
struct Function : Value { const Type *signature; bool internal, declaration;
                          std::vector<std::unique_ptr<Argument>> args;
                          std::vector<std::unique_ptr<BasicBlock>> blocks; };
struct Module { TypeTable types; globals; functions; constants; };
```

Types are interned in a `TypeTable` and scalar constants are interned in
the `Module`, so two `i32 1` are the same object and passes can compare
values by pointer.

`size_of`, `align_of` and `field_offset` implement the RV64 layout rules
(natural alignment, structs padded to their largest field).

### 6.3 Reader

A lexer plus a recursive descent parser, the same shape as the xiaoyu
parser. Two problems need care:

- **Functions used before they are defined.** LLVM prints declarations
  (like `declare i32 @printf`) at the end. A first pass over the tokens
  creates an object for every `@name` that is defined or declared, so a
  call can point at it before its definition is parsed.
- **Values used before they are defined.** A phi in a loop header names a
  value from the loop body. The reader creates a placeholder for any
  unknown `%name`, and when the function is finished it swaps every
  placeholder for the real instruction (`resolve_forwards`).

### 6.4 Printer

`print_module()` writes the IR back as `.ll` text that `lli` and `llc`
accept. LLVM requires unnamed values to be numbered `%0, %1, ...` in order,
so the printer hands out numbers again on every print; otherwise a pass that
deletes `%3` would leave an invalid file. Floats are printed as hex so
nothing is lost to rounding.

---

## 7. Optimisation passes

### 7.1 Framework

```cpp
// include/optim/optim.hh
class Pass {
public:
  virtual std::string_view name() const = 0;
  virtual bool run(ir::Module &module) = 0;   // true if something changed
};

class FunctionPass : public Pass {           // most passes
public:
  bool run(ir::Module &module) final;        // calls run_on for definitions
protected:
  virtual bool run_on(ir::Function &function) = 0;
};

class PassManager { void add(...); bool run(ir::Module &); };
class Repeat : public Pass { /* runs a PassManager until nothing changes */ };
```

`optim.hh` knows nothing about any concrete pass; `src/optim/pipeline.cc`
is the only file that does:

![passes](docs/overview/passes.svg)

`--passes=a,b` runs only the named passes, `-O0` none. Running until
nothing changes matters because one pass creates work for another: folding
a branch leaves a dead block, removing it may leave a phi with one input,
folding that may make a value constant, and so on.

The running example below is `sum_squares` and `main` from the demo.

### 7.2 Dominators (analysis used by mem2reg and CSE)

**Definitions.** Block A **dominates** B if every path from the entry to B
goes through A. The **immediate dominator** idom(B) is the closest strict
dominator; the idoms form the **dominator tree**. The **dominance frontier**
DF(A) is the set of blocks where A's dominance ends: blocks that have a
predecessor A dominates, but that A itself does not strictly dominate.

For `sum_squares`:

![cfg](docs/overview/cfg.svg)

![domtree](docs/overview/domtree.svg)

`loop.cond` dominates everything after it. `loop.body` jumps back to
`loop.cond`, which it does not dominate, so `loop.cond` is in DF(loop.body).
That is where values from the entry and from the loop body meet, which is
why the loop header gets the phis.

**Algorithm: Cooper, Harvey and Kennedy, "A Simple, Fast Dominance
Algorithm" (2001).**

```
number the reachable blocks in postorder
idom[entry] = entry
repeat until nothing changes:
  for b in reverse postorder, b != entry:
      new_idom = first predecessor p of b with idom[p] set
      for every other predecessor p with idom[p] set:
          new_idom = intersect(p, new_idom)
      if idom[b] != new_idom:  idom[b] = new_idom, changed

intersect(a, b):              walk both up the tree until they meet
  while a != b:
      while postorder(a) < postorder(b): a = idom[a]
      while postorder(b) < postorder(a): b = idom[b]
  return a
```

```cpp
// src/optim/dominators.cc
const ir::BasicBlock *DominatorTree::intersect(const ir::BasicBlock *a,
                                               const ir::BasicBlock *b) const {
  while (a != b) {
    while (nodes_.at(a).postorder < nodes_.at(b).postorder) a = nodes_.at(a).idom;
    while (nodes_.at(b).postorder < nodes_.at(a).postorder) b = nodes_.at(b).idom;
  }
  return a;
}
```

Frontiers come from the same paper: for every block b with two or more
predecessors, walk up from each predecessor until reaching idom(b), adding
b to the frontier of every block passed on the way.

`dominates(a, b)` is O(1): the tree is numbered with pre/post order times,
and a dominates b exactly when a's interval contains b's.

**Why not Lengauer-Tarjan?** It has a better worst-case bound, but it is far
more code. On function sizes like ours the iterative algorithm converges in
two or three sweeps and is just as fast in practice.

### 7.3 mem2reg: promoting allocas to SSA

**Goal.** Turn every alloca that is only loaded and stored as a whole into
plain SSA values, with phis where different stores meet.

**Which allocas qualify (`promotable`).** Every use must be a `load` from it
or a `store` to it, of exactly its type. A `getelementptr` into it, or its
address being stored, passed to a call or used anywhere else, means some
code treats it as memory, so it stays.

**Algorithm: Cytron et al. (1991), pruned.**

```
for each promotable alloca v:
    defs  = blocks that store to v
    live  = blocks where v is read before it is written, plus every block
            above them up to a store                 (pruning)
    work  = defs
    while work not empty:
        b = pop(work)
        for each j in DF(b):
            if j in live and j has no phi for v yet:
                insert "v.phi = phi" at the top of j
                push j (a phi is itself a new definition)

rename(block, current[]):        current[v] starts as undef
    for each instruction in block:
        phi for v      -> current[v] = phi
        load from v    -> replace its uses with current[v], delete it
        store x to v   -> current[v] = x, delete it
    for each successor s (once per edge):
        give every phi for v in s the incoming value (current[v], block)
    for each child c in the dominator tree:
        rename(c, copy of current)
```

The renaming walk follows the dominator tree because a value defined in a
block is visible exactly in the blocks it dominates. Where it stops being
visible (the frontier) a phi was placed, and the phi becomes the new current
value there.

Real code for the renaming step:

```cpp
// src/optim/mem2reg.cc (abridged)
for (const auto &inst : block->instructions) {
  if (auto it = phis_.find(inst.get()); it != phis_.end()) {
    current[it->second] = inst.get();
  } else if (inst->opcode == Opcode::Load && index_.contains(inst->operands[0])) {
    replaced_[inst.get()] = current[index_.at(inst->operands[0])];
    erase_.insert(inst.get());
  } else if (inst->opcode == Opcode::Store && index_.contains(inst->operands[1])) {
    current[index_.at(inst->operands[1])] = inst->operands[0];
    erase_.insert(inst.get());
  }
}
for (BasicBlock *target : block->terminator()->targets) {   // per edge
  for (const auto &inst : target->instructions) {
    if (inst->opcode != Opcode::Phi) break;
    if (auto it = phis_.find(inst.get()); it != phis_.end()) {
      inst->operands.push_back(current[it->second]);
      inst->targets.push_back(block);
    }
  }
}
```

**Details that matter.**

- *Pruned SSA.* Without the liveness check every loop exit would get phis for
  variables nobody reads afterwards.
- *Unreachable blocks* are cleaned first: their loads read undef and their
  stores vanish. Phis get an undef entry for edges coming from them, since
  LLVM wants one entry per predecessor.
- *Repeat until stable.* `store ptr %r, ptr %rr` keeps `%r` in memory until
  `%rr` has been promoted and that store is gone, so the pass loops.

**Result on `sum_squares`:** all three allocas disappear, and the two
variables that change in the loop become phis in the header:

```llvm
define internal i32 @sum_squares(i32 %n) {
entry:
  br label %loop.cond

loop.cond:
  %i = phi i32 [ 1, %entry ], [ %3, %loop.body ]
  %total = phi i32 [ 0, %entry ], [ %2, %loop.body ]
  %0 = icmp sgt i32 %i, %n
  br i1 %0, label %loop.end, label %loop.body

loop.body:
  %1 = mul i32 %i, %i
  %2 = add i32 %total, %1
  %3 = add i32 %i, 1
  br label %loop.cond

loop.end:
  ret i32 %total
}
```

On the test programs our pass produces exactly as many instructions as
LLVM's `mem2reg` (1803 in both cases).

### 7.4 Constant folding (`constfold`)

**Idea.** If an instruction's result is already known at compile time,
replace every use with that result and delete the instruction. Repeat until
a full sweep finds nothing.

```
repeat:
    for each instruction i:
        r = fold(i)              known value, or nothing
        if r: replace uses of i with r, delete i
    for each block ending in a branch/switch on a constant:
        turn it into a plain jump, fix the phis of the other targets
until nothing changed
```

What `fold` knows:

| instruction | folds when | example |
|---|---|---|
| integer ops | both operands constant | `add i8 120, 10` -> `-126` (wraps) |
| identities | one side is special | `x + 0`, `x * 1`, `x - x` -> `0`, `x & 0` -> `0` |
| float ops | both constant, result not NaN | `fmul 2.5, 4.0` -> `10.0` |
| `icmp` / `fcmp` | constants, or `x == x` | `icmp ult -1, 1` -> `false` |
| casts | constant operand, in range | `sext i8 -3 to i64` -> `-3` |
| `select` | constant condition, or both sides equal | |
| `phi` | every edge brings the same value | |
| `getelementptr` | all indices zero | same address as its base |
| `extractvalue` / `insertvalue` | constant aggregates | builds `{ i32 7, ... }` |

```cpp
// src/optim/constfold.cc (abridged)
case Opcode::SDiv:
case Opcode::SRem: {
  if (sb == 0 || (sa == smin && sb == -1)) {
    return nullptr;                     // undefined, leave it to runtime
  }
  std::int64_t result = inst.opcode == Opcode::SDiv ? sa / sb : sa % sb;
  return int_constant(inst.type, static_cast<std::uint64_t>(result));
}
case Opcode::Shl:
  return ub < bits ? int_constant(inst.type, ua << ub) : nullptr;
```

**What it refuses, and why.** Division by zero, `INT_MIN / -1`, shifts by
the bit width or more, and float-to-int casts that overflow are undefined
or poison in LLVM but have defined results on RISC-V. Folding them could
change what the program prints, so they are left for runtime. NaN results
are never folded because x86 (where the compiler runs) and RISC-V produce
different NaN bit patterns. `f32` arithmetic is done in `float`, rounding
after every step like the hardware.

**Phi safety.** A phi whose edges all bring the same instruction `v` can be
replaced by `v` only if every incoming edge is reachable; then `v` has to be
computed on every path into the block, so it dominates the block.

**Branch folding** keeps LLVM's rule of one phi entry per edge: when
`switch` with two cases to the same block becomes a single jump, the phi in
that block keeps exactly one entry for it.

### 7.5 Common subexpression elimination (`cse`)

**Idea.** If the same value was already computed somewhere that is
guaranteed to run first, reuse it. "Guaranteed to run first" is exactly
dominance, so the pass walks the dominator tree, like LLVM's EarlyCSE.

```
walk(block, table, generation):
    if block has more than one predecessor (or its only predecessor is not
    its tree parent):  generation = new number     (unknown writes on the way)
    for each instruction i in block:
        pure (arith, compare, cast, gep, select, extract/insert):
            k = key(i)                             opcode, type, operands, ...
            if table[k] exists: replace i with it, delete i
            else table[k] = i
        load from p:
            if table[load p] exists with the same generation: reuse it
            else record (i, generation)
        store x to p:
            generation = new number                memory changed
            record table[load p] = (x, generation) store-to-load forwarding
        call:
            generation = new number                might write anything
    for each child c in the dominator tree:
        walk(c, table, generation at the end of block)
    remove what this block added to the table      (scoped table)
```

**Keys.** Two instructions compute the same value when the opcode, type,
predicate, indices and operands are the same. Commutative operators sort
their operands first, and comparisons swap the predicate too, so `a + b`
matches `b + a` and `a < b` matches `b > a`:

```cpp
// src/optim/cse.cc
Key key_of(const Instruction &inst) {
  Key key{inst.opcode, inst.type, inst.allocated, inst.predicate,
          inst.indices, {}};
  key.operands.assign(inst.operands.begin(), inst.operands.end());
  bool compare = inst.opcode == Opcode::ICmp || inst.opcode == Opcode::FCmp;
  if ((is_commutative(inst.opcode) || compare) &&
      std::less<const Value *>{}(key.operands[1], key.operands[0])) {
    std::swap(key.operands[0], key.operands[1]);
    if (compare) key.predicate = swapped(key.predicate);   // slt <-> sgt
  }
  return key;
}
```

**Why generations instead of alias analysis.** Alias analysis answers "can
these two pointers point at the same memory", which is hard. The generation
number only asks "has anything written to memory since the first load", and
is always safe. The test `35_repeated.xy` has two references that point at
the same variable inside a function; the pass must not merge the two loads
around the write, and it doesn't.

**Result on `main`:** `p.x * p.x` loaded `p.x` twice through two identical
`getelementptr`s. After folding (zero-offset GEP is the base) and CSE, one
load remains:

```llvm
; before                                         ; after
%x  = getelementptr %struct.point, ptr %p, 0, 0   %0 = load i32, ptr %p
%0  = load i32, ptr %x                            %1 = mul i32 %0, %0
%x1 = getelementptr %struct.point, ptr %p, 0, 0
%1  = load i32, ptr %x1
%2  = mul i32 %0, %1
```

### 7.6 Dead store elimination (`dse`)

**Idea.** A store is dead if nothing reads the bytes it wrote before they
are written again or the function returns. This needs **liveness for
memory**, done backwards like register liveness.

```
only track allocas whose address never escapes
(address used only by loads, stores and getelementptrs into it)

place(pointer) = (alloca, byte offset)  if every gep index is constant
               = (alloca, unknown)      if some index is a variable

live_out(b) = union of live_in(s) for successors s
repeat until no live_in changes:
    for each block b (backwards):
        live = live_out(b)
        for each instruction from last to first:
            load  p:  live[alloca] += bytes read      (unknown: whole alloca)
            store p:  if no live byte overlaps the bytes written: DEAD
                      live[alloca] -= bytes written   (known offset only)
        live_in(b) = live
finally walk every block once more and delete the stores marked dead
```

Live bytes are kept per alloca as a sorted set of byte ranges
`[lo, hi)`, so a struct written field by field and then overwritten as a
whole is handled exactly.

```cpp
// src/optim/dse.cc (abridged): one step backwards over an instruction
if (!is_store) {
  if (where->known) bytes.add(where->offset, where->offset + size);
  else              bytes.add(0, size_of(locals_[where->local]->allocated));
  return false;
}
if (!where->known) return false;           // unknown element: never removed
bool dead = !bytes.overlaps(where->offset, where->offset + size);
bytes.remove(where->offset, where->offset + size);
return dead;
```

Calls do not touch the tracked locals, because their address never leaves
the function.

**Example** (`33_dead_stores.xy`): `a = 1; a = 2; a = 3;` keeps only the
last store; `p = point {0, 0}; p.x = 5; p.y = 6; p.x = 7;` drops the zeroing
and `p.x = 5`. A local whose address is passed to a function keeps all its
stores.

### 7.7 Dead code elimination (`dce`)

Three steps, repeated until nothing changes:

```
1. unreachable blocks: depth-first search from the entry; delete every block
   it does not reach and remove their entries from phis

2. write-only allocas: an alloca whose address is only ever the pointer of a
   store can never be read, so its stores are not roots

3. mark and sweep:
     roots = calls, stores (except into write-only allocas), terminators
     mark every root live; for each live instruction mark its operands live
     delete every instruction that is not marked
```

Mark and sweep is used instead of "delete instructions with no uses"
because a loop of phis that only feed each other has uses but is still
dead; marking from the roots never reaches it. Calls always stay, since a
call might print or write memory.

### 7.8 What the passes do to the demo

| | instructions |
|---|---|
| `sum_squares` before | 23 |
| after mem2reg | 10 |
| `main` before | 19 |
| after the whole pipeline | 11 (`d` promoted, `p.x` loaded once, zero GEPs folded) |

Across all test programs the default pipeline takes 3047 instructions down
to 1451.

---

## 8. RISC-V code generation

### 8.1 RISC-V in one page

RV64 has 32 integer registers `x0`-`x31` and 32 float registers
`f0`-`f31`, used by these names in the calling convention:

| name | use | saved by |
|---|---|---|
| `zero` | always 0 | |
| `ra` | return address | caller |
| `sp` | stack pointer | callee |
| `t0`-`t6` | temporaries | caller |
| `s0`-`s11` | saved registers | **callee** |
| `a0`-`a7` | arguments, `a0` return value | caller |
| `ft0`-`ft11` | float temporaries | caller |
| `fs0`-`fs11` | float saved registers | **callee** |
| `fa0`-`fa7` | float arguments, `fa0` return value | caller |

Instructions are fixed 32-bit, load/store only (arithmetic works on
registers), with 12-bit immediates. The extensions used are M
(multiply/divide), F and D (single and double floats). Words (`i32`) have
their own instructions ending in `w` (`addw`, `mulw`, `divw`) that compute on
the low 32 bits and sign-extend the result.

The code generator writes GNU assembler syntax:

```asm
        .text
        .globl main
        .type main, @function
main:
        addi sp, sp, -16
        ...
        .section .rodata
.L.str:
        .asciz "sum %d dist2 %d\n"
```

### 8.2 How values are kept

Every SSA value lives in **one place for its whole life**: a callee-saved
register chosen by the register allocator (section 9), or a slot in the
stack frame. An instruction loads its operands into scratch registers
(`t0`-`t3`, `ft0`-`ft1`) if they are in memory, computes, and writes the
result to its own register or slot. `t6` is reserved for building
addresses when a stack offset doesn't fit a 12-bit immediate.

This is a simple model that is always correct and easy to extend; without
register allocation (`--no-regalloc`) every value goes through memory.

### 8.3 The integer invariant

Registers are 64 bits, but values can be `i1`, `i8`, `i16`, `i32` or `i64`.
The backend keeps one rule: **a value of width N is always sign-extended
from N bits** (an `i1` is 0 or 1). That is exactly what `lb`/`lh`/`lw` give
when loading, and results are re-extended when written:

```cpp
// src/riscv/emitter.cc (abridged): writing a result into its register
if (type->bits == 32)      emit("sext.w {}, {}", home, reg);
else if (type->bits == 1)  emit("andi {}, {}, 1", home, reg);
else if (type->bits < 64) {
  emit("slli {}, {}, {}", home, reg, 64 - type->bits);   // i8, i16
  emit("srai {}, {}, {}", home, home, 64 - type->bits);
} else                     emit("mv {}, {}", home, reg);
```

Why this rule helps: signed comparisons work directly on the 64-bit
registers, and **so do unsigned ones**, because sign extension keeps the
unsigned order (if `a < b` as unsigned 32-bit numbers, their sign-extended
64-bit versions compare the same way as unsigned 64-bit numbers). Only
unsigned division and right shifts of narrow types need an explicit zero
extension first.

### 8.4 Stack frame

```
          higher addresses
   +---------------------------+  <- sp on entry (caller's frame above:
   | ra                        |      incoming stack arguments start here)
   | saved s / fs registers    |
   | sret pointer (if any)     |
   | phi shadow slots          |
   | value slots (spilled)     |
   | allocas (locals, structs) |
   | outgoing stack arguments  |  <- sp after the prologue
   +---------------------------+
          lower addresses
```

`layout_frame()` works out every offset before code is emitted; the frame
size is rounded up to 16 bytes as the ABI requires. Everything is addressed
from `sp`, so no frame pointer is needed.

```asm
sum_squares:                       # prologue
        addi sp, sp, -64
        sd ra, 48(sp)
        sd s1, 8(sp)               # callee-saved registers this function uses
        ...
        sext.w s1, a0              # argument n into its register
        ...
        ld s1, 8(sp)               # epilogue
        ld ra, 48(sp)
        addi sp, sp, 64
        ret
```

### 8.5 Instruction selection

Each IR instruction has one `emit_*` function in `src/riscv/instructions.cc`:

| IR | RISC-V |
|---|---|
| `add i32 %a, %b` | `addw rd, ra, rb` |
| `add i32 %a, 5` | `addiw rd, ra, 5` (immediate if it fits 12 bits) |
| `sub i64 %a, 7` | `addi rd, ra, -7` |
| `udiv i8 %a, %b` | zero-extend both (`andi ..., 255`), `divu` |
| `icmp slt %a, %b` | `slt rd, ra, rb` |
| `icmp sge %a, %b` | `slt rd, ra, rb` then `xori rd, rd, 1` |
| `icmp eq %a, %b` | `xor rd, ra, rb` then `seqz rd, rd` |
| `fcmp ogt double` | `flt.d rd, fb, fa` (operands swapped) |
| `fcmp une double` | `feq.d` then `xori 1` (unordered = not ordered) |
| `frem double` | `call fmod` (no remainder instruction) |
| `sitofp i32 to double` | `fcvt.d.l` |
| `fptosi double to i32` | `fcvt.w.d rd, fs, rtz` (round toward zero) |
| `getelementptr` | constant offsets folded into one `addi`, variable indices scaled with `slli` or `mul` |
| `load`/`store` | `lb lh lw ld` / `sb sh sw sd`, `flw fld` / `fsw fsd` |
| `br i1 %c, a, b` | `bnez c, a` + `j b` (the `j` is left out when `b` is next) |
| `switch` | one `beq` per case, then `j default` |

```cpp
// src/riscv/instructions.cc (abridged): immediates when the constant fits
if (right->kind == ValueKind::Int) {
  std::string_view form = immediate_form(op);       // add -> addi, ...
  if ((op == "sub" || op == "subw") && fits_imm12(-value)) {
    form = word ? "addiw" : "addi";                   // x - 7 = x + (-7)
    value = -value;
  }
  if (!form.empty() && fits) {
    emit("{} {}, {}, {}", form, dst, lhs, value);
    commit(&inst, dst, word);
    return;
  }
}
emit("{} {}, {}, {}", op, dst, lhs, use(right, "t1"));
```

Branches that end up more than 4 KiB away are rewritten by the assembler
(branch relaxation), so the backend can always emit a short branch.

### 8.6 Phis

A phi chooses its value by the edge control came from, and **all phis of a
block take their values at the same moment**. Copying them one after the
other in the predecessor is wrong when one phi reads another:

```
loop:  %a = phi [0, entry], [%b, loop]
       %b = phi [1, entry], [%a, loop]       swap a and b every iteration

naive copies at the end of the loop:  a = b;  b = a;   -> both end up as b
```

The backend gives every phi a **shadow slot**. Each predecessor writes the
incoming values into the shadows just before it jumps, and the phi's block
copies the shadows into the phis at its start. All reads of old values
happen before any phi changes, which is the "parallel copy" semantics,
without having to order the copies:

```cpp
// src/riscv/instructions.cc (abridged): in each predecessor, before the jump
for (const ir::BasicBlock *target : terminator->targets) {
  for (const auto &inst : target->instructions) {
    if (inst->opcode != Opcode::Phi) break;
    for (std::size_t i = 0; i < inst->targets.size(); ++i) {
      if (inst->targets[i] == &block) {
        move_value(inst->operands[i], shadows_.at(inst.get()));   // write shadow
        break;
      }
    }
  }
}
```

`tests/backend/01_phi_swap.ll` checks exactly the swap case.

### 8.7 Calls and the calling convention

Scalars follow the RISC-V **LP64D** ABI, so calls to `printf`, `scanf`,
`malloc` and `fmod` in glibc work:

```cpp
// src/riscv/emitter.cc
for (std::size_t i = 0; i < args.size(); ++i) {
  bool variadic = i >= signature->params.size();
  if (args[i]->is_fp() && !variadic && next_fp < 8)
    location = {ArgLocation::Kind::FpReg, next_fp++};       // fa0-fa7
  else if (next_int < 8)
    location = {ArgLocation::Kind::IntReg, next_int++};     // a0-a7
  else {
    location = {ArgLocation::Kind::Stack, stack_size};      // 8-byte slots
    stack_size += 8;
  }
}
```

So: integers and pointers in `a0`-`a7`; floats in `fa0`-`fa7`, and once
those are used up, in free `a` registers (as raw bits); then the stack.
Arguments of a variadic function like `printf` that come after the format
always use integer registers, even doubles.

**Structs** use our own convention: a struct argument is passed as a pointer
to the caller's copy, and a struct result is written through a hidden
pointer in `a0` (the callee copies it). This only has to agree between
xiaoyu functions, since no C function in the program takes or returns a
struct by value.

### 8.8 Globals and constants

String literals and other constants go into `.rodata`, mutable globals into
`.data`, zero-initialised ones into `.bss`. Struct constants get `.zero`
padding between fields. Constant aggregates that are used as operands (a
struct literal stored into a local) are placed in a constant pool and
copied from there.

### 8.9 The demo, with and without register allocation

The loop of `sum_squares` without register allocation (`--no-regalloc`,
`-O0`): every value goes through the stack.

```asm
.LBB0_2:                 # %loop.body
        lw t0, 4(sp)
        sw t0, 28(sp)
        lw t0, 8(sp)
        sw t0, 32(sp)
        lw t0, 8(sp)
        sw t0, 36(sp)
        lw t0, 32(sp)
        lw t1, 36(sp)
        mulw t0, t0, t1
        sw t0, 40(sp)
        ...
```

With the passes and register allocation (the default):

```asm
.LBB0_1:                 # %loop.cond
        lw t0, 0(sp)             # phi shadows -> phi registers
        sext.w s2, t0            #   i
        lw t0, 4(sp)
        sext.w s3, t0            #   total
        slt s4, s1, s2           # i > n
        bnez s4, .LBB0_3
.LBB0_2:                 # %loop.body
        mulw s4, s2, s2          # i * i
        addw s5, s3, s4          # total + i*i
        addiw s4, s2, 1          # i + 1
        mv t0, s4                # write the phi shadows
        sw t0, 0(sp)
        mv t0, s5
        sw t0, 4(sp)
        j .LBB0_1
```

The arithmetic now works on registers directly; only the phi values still
pass through their shadow slots.

---

## 9. Register allocation

### 9.1 Choices

- **Linear scan** (Poletto and Sarkar, 1999) instead of graph colouring:
  one pass over sorted intervals, much less code, and close in quality.
  JIT compilers use it for the same reason.
- **Only callee-saved registers** (`s1`-`s11`, `fs0`-`fs11`): a value in
  one survives calls, so nothing has to be saved around each call. The
  function saves the ones it uses once, in its prologue.
- **Spilled values keep their stack slot**: the rest of the backend already
  knows how to handle a value in memory.

### 9.2 Live intervals

**Liveness.** A value is live at a point if it may still be read later.
Per block, iterate to a fixed point:

```
live_out(b) = union over successors s of (live_in(s) minus phis of s)
              plus the phi operands that come from b
live_in(b)  = values used in b before being defined in b
              plus (live_out(b) minus values defined in b)
```

A phi operand counts as used at the end of the predecessor it comes from,
because that is where the backend copies it.

**Intervals.** The function is numbered in a straight line (block order):
each block gets a start number, one per instruction, and an end number.
A value's interval is `[lowest, highest]` of: its definition, every use,
the start of every block it is live into, and the end of every block it is
live out of.

```cpp
// src/riscv/regalloc.cc (abridged)
for (const auto &block : function.blocks) {
  for (const Value *value : live_in[block.get()])  touch(value, first[block.get()]);
  for (const Value *value : live_out[block.get()]) touch(value, last[block.get()]);
  for (const auto &inst : block->instructions) {
    if (can_allocate(inst.get())) touch(inst.get(), position[inst.get()]);
    for (std::size_t i = 0; i < inst->operands.size(); ++i)
      touch(inst->operands[i], inst->opcode == Opcode::Phi
                                   ? last[inst->targets[i]]   // end of pred
                                   : position[inst.get()]);
  }
}
```

For `sum_squares` (positions: entry 1-3, loop.cond 4-9, loop.body 10-15,
loop.end 16-18):

```
position   0    3   5 6 7 8 9    11 12 13   15  17
n          [===================================]          (0..15)  s1
%i              [=============================]           (5..13)  s2
%total             [=====================================] (6..17)  s3
%0 (icmp)             [=]                                 (7..8)   s4
%1 (mul)                         [===]                    (11..12) s4
%2 (add)                            [========]            (12..15) s5
%3 (add i+1)                           [=====]            (13..15) s4
```

### 9.3 Linear scan

```
sort intervals by start
active = {}                         intervals that hold a register
for each interval i:
    for each a in active with a.end < i.start:      expired
        free a's register, remove a from active
    if a register is free:
        give it to i, add i to active
    else:
        s = interval in active with the largest end
        if s.end > i.end:             steal s's register, s goes to its slot
        else:                         i stays in its stack slot
```

```cpp
// src/riscv/regalloc.cc (abridged)
for (const Interval &interval : live_intervals(function)) {
  Pool &pool = interval.value->type->is_fp() ? floats : ints;
  std::erase_if(pool.active, [&](const Interval &old) {
    if (old.end >= interval.start) return false;
    pool.free.push_back(result.registers.at(old.value));
    return true;
  });
  if (!pool.free.empty()) {
    std::string_view reg = pool.free.back();
    pool.free.pop_back();
    result.registers[interval.value] = reg;
    pool.active.push_back(interval);
    continue;
  }
  auto longest = std::max_element(pool.active.begin(), pool.active.end(),
      [](const auto &a, const auto &b) { return a.end < b.end; });
  if (longest != pool.active.end() && longest->end > interval.end) {
    std::string_view reg = result.registers.at(longest->value);
    result.registers.erase(longest->value);
    result.registers[interval.value] = reg;
    *longest = interval;
  }
}
```

Spilling the interval that ends last keeps registers for values that are
needed soon. In the example above `%0` ends at 8, so when `%1` starts at 11
it takes `s4` again, and `%3` reuses `s4` after `%1` ends.

### 9.4 Using the registers

Three helpers in the emitter make instructions work on registers directly:

```cpp
// operand register: the value's own register, or loaded into `scratch`
std::string_view Emitter::use(const ir::Value *value, std::string_view scratch);
// where to compute a result: its own register, or `scratch`
std::string_view Emitter::def(const ir::Value *value, std::string_view scratch);
// finish a result: re-extend it in its register, or write it to its slot
void Emitter::commit(const ir::Value *value, std::string_view reg, bool normal);
```

So `%2 = add i32 %total, %1` becomes the single instruction
`addw s5, s3, s4`. Code that has to change an operand (zero-extending for an
unsigned narrow division) always works on a copy, never on another value's
register.

### 9.5 Effect

Across the test programs: loads and stores go from 3419 to 2107 (about
38% fewer), and total instructions from 6126 to 5755. `--no-regalloc`
turns the allocator off, and every QEMU test runs both ways.

---

## 10. Assembling, linking and QEMU

![qemu](docs/overview/qemu.svg)

```sh
./build/xiaoyu -S -o demo.s demo.xy
clang --target=riscv64-linux-gnu -static demo.s -o demo -lm                   # Ubuntu/WSL
clang --target=riscv64-linux-gnu --sysroot=/usr/riscv64-linux-gnu \
      -static demo.s -o demo -lm                                              # Arch
qemu-riscv64 ./demo                   # qemu-riscv64-static on Arch
```

- **Assembler.** clang's integrated assembler turns the `.s` file into a
  RISC-V ELF object. NASM can't be used: it only knows x86.
- **Linker.** clang calls the riscv64 GNU linker with the C runtime start
  files (`crt1.o`, which calls `main`) and glibc.
- **`-static`.** glibc goes inside the binary. Without it the program would
  need the riscv64 dynamic loader and shared libraries at run time.
- **`-lm`.** links libm, needed for `fmod`, which `%` on floats calls.
- **`--sysroot` (Arch).** Arch keeps the riscv64 glibc under
  `/usr/riscv64-linux-gnu/usr`; without the flag clang picks up the host's
  x86-64 `crt1.o` and fails with "file in wrong format". Ubuntu's layout is
  found automatically. The tests and `run.sh` add it when needed.
- **QEMU user mode.** `qemu-riscv64` runs one Linux program, not a whole
  machine. Its TCG engine translates blocks of RISC-V instructions into
  x86-64 code as they are reached, and forwards system calls (`write`,
  `read`, `exit`, ...) to the host kernel. That is why a static RISC-V
  binary runs directly on an x86 laptop.

---

## 11. Comparing with LLVM

LLVM can run the same steps, which makes a useful reference:

```sh
# passes
./build/xiaoyu demo.xy                                # demo.ll
./build/xiaoyu --opt demo.xy                          # demo.opt.ll
opt -S -passes='mem2reg,instsimplify,early-cse,dse,adce' demo.ll -o demo.llvm.ll
diff -u demo.llvm.ll demo.opt.ll

# assembly
./build/xiaoyu -S --llvm-asm demo.xy                  # demo.s and demo.llvm.s
diff -u demo.llvm.s demo.s
```

Matching LLVM passes: `mem2reg` -> `mem2reg`, `constfold` -> `instsimplify`,
`cse` -> `early-cse`, `dse` -> `dse`, `dce` -> `adce`. `--llvm-asm` uses
LLVM's backend (configured for rv64gc and LP64D) on the same IR; the tests
run that assembly under QEMU too, and it must print the same output.

---

## 12. Testing

`./run.sh` installs missing tools, builds with AddressSanitizer and
UndefinedBehaviorSanitizer, and runs 709 CTest tests.

| tests | what is checked |
|---|---|
| `tests/lexer`, `tests/parser`, `tests/sema` | valid files pass, invalid files report the right error |
| `tests/codegen` (35 programs) | run as LLVM IR under `lli`, output compared with `.out` |
| same programs, `--opt` and `--passes=<one>` | IR after all passes, and after each pass alone, still runs (`lli` also verifies the IR) |
| same programs, `-S` | linked for riscv64, run under QEMU, with and without register allocation |
| same programs, `--llvm-asm` | LLVM's assembly prints the same thing |
| `examples` (21 programs) | the programs from section 15, run the same way as `tests/codegen` |
| `tests/backend` | hand-written `.ll` files: phi swaps, globals, structs, unordered compares |
| `tests/abi` | functions with up to 19 mixed arguments, half compiled by xiaoyu and half by LLVM, linked together in both directions |
| gtests | token streams, parser trees, sema errors, IR reader/printer, exact argument registers and stack offsets, register allocation, every pass |

The tests were checked by breaking things on purpose: changing the
calling convention, removing CSE's store invalidation and skipping the
restore of callee-saved registers each made the expected tests fail.

CI on GitHub runs a clang-format check, the full build and tests, and
`./run.sh` from scratch on Ubuntu 22.04 and 24.04.

---

## 13. Where AI was used

- Files marked in the code: `src/codegen/generator.cc`,
  `src/codegen/emit_expr.cc`, `src/ir/reader.cc`, `src/ir/printer.cc`.
- Lexer, parser, semantic analysis and the LLVM IR generator were developed
  with Cursor; the design decisions (no flex or bison, AST shape, test
  layout, language rules) were mine.
- The RISC-V backend, IR reader and printer, optimisation passes, register
  allocator, test suites, `run.sh`, CI and documentation were written with
  Claude Code, with me choosing the approach (backend input format, calling
  convention trade-offs, which passes and in what order, register allocation
  strategy).
- Everything was verified by building and running the test suite, and the
  passes and assembly were compared with LLVM's.

---

## 14. Limitations

- File IO (`io` module with `file`, `fmode`, `fread`, `fwrite`) is not
  implemented yet.
- Phi values still go through shadow slots in memory; a smarter out-of-SSA
  step would assign them registers too.
- Structs and arrays always live in memory (there is no SROA pass).
- One interval per value, no splitting: a value that is idle in the middle
  of its range still holds its register.
- Our struct calling convention differs from C's, so xiaoyu can't call C
  functions that take structs by value.

---

## 15. The language by example

Every example here is a complete program in the `examples/` folder. Each was
compiled and run under `lli` and as RISC-V under QEMU, and the output shown is
what it printed. They are also part of the test suite, so they keep working.

```sh
./build/xiaoyu examples/13_fibonacci.xy && lli 13_fibonacci.ll        # run as LLVM IR
./build/xiaoyu -S examples/13_fibonacci.xy                            # or as RISC-V
clang --target=riscv64-linux-gnu -static 13_fibonacci.s -o fib -lm   # add --sysroot=/usr/riscv64-linux-gnu on Arch
qemu-riscv64 ./fib
```

**File IO.** Reading and writing files (`file`, `fmode`, `fread`, `fwrite`
in the `io` module) is not implemented yet, so there is no file example. Only
console IO (`cwrite`, `cwriteln`, `cread`) works today.

### 15.1 Variables and literals

`let` is immutable, `let mut` can change. Without a type annotation an integer literal is `i32` and a float literal `f32`; suffixes (`7u8`, `0.5f32`) and annotations fix the type. A new `let` with the same name shadows the old one, and a block opens a scope.

```xiaoyu
// variables, types, literals, shadowing and scopes
import io;

fun main {
  let answer = 42;                 // immutable, i32 by default
  let mut count: u64 = 0;          // mutable, with a type
  count += 1;

  let big = 1'000'000;             // ' separates digits
  let hex = 0xFF;
  let bits = 0b1010;
  let small = 7u8;                 // a suffix fixes the type
  let pi: f64 = 3.14159;
  let ratio = 0.5f32;
  let letter = 'x';                // byte
  let ok = true;
  let word = "xiaoyu";             // ref byte

  let answer = answer + 1;         // shadowing makes a new variable
  {
    let answer = "inner scope";
    cwriteln answer;
  }
  cwriteln answer " " count " " big " " hex " " bits " " small;
  cwriteln pi " " ratio " " letter " " ok " " word;
}
```

Output:

```
inner scope
43 1 1000000 255 10 7
3.14159 0.5 x true xiaoyu
```

### 15.2 Operators

All the usual arithmetic, comparison, logical and bitwise operators, compound assignment and the ternary. Integer arithmetic wraps around. Inside `cwrite` arguments, anything more than a name, literal or call needs parentheses: `(!(a > 10))`, `(~a)`. There is no `++`/`--`; write `x += 1`.

```xiaoyu
// arithmetic, comparison, logic, bits, compound assignment, ternary
import io;

fun main {
  let a = 17;
  let b = 5;
  cwriteln (a + b) " " (a - b) " " (a * b) " " (a / b) " " (a % b);
  cwriteln (a == b) " " (a != b) " " (a < b) " " (a >= b);
  cwriteln (a > 10 && b > 10) " " (a > 10 || b > 10) " " (!(a > 10));
  cwriteln (a & b) " " (a | b) " " (a ^ b) " " (a << 2) " " (a >> 1) " " (~a);

  let mut x = 10;
  x += 5;
  x *= 2;
  x -= 3;
  x /= 3;
  x %= 4;
  cwriteln "x = " x;

  let bigger = a > b ? a : b;
  cwriteln "bigger " bigger;

  let small: u8 = 250;
  cwriteln "u8 wraps: " (small + 10);
  cwriteln "float % works too: " (7.5 % 2.0);
}
```

Output:

```
22 12 85 3 2
false true false true
false true false
1 21 20 68 8 -18
x = 1
bigger 17
u8 wraps: 4
float % works too: 1.5
```

### 15.3 if / elif / else and match

Conditions must be `bool`. `match` works on integers, characters and enums; `_` matches anything else. Every path of a function with a result type has to return.

```xiaoyu
// if / elif / else and match
import io;

fun grade(score: i32) -> byte {
  if score >= 90 {
    return 'A';
  } elif score >= 75 {
    return 'B';
  } elif score >= 50 {
    return 'C';
  } else {
    return 'F';
  }
}

fun day_name(day: i32) -> ref byte {
  match day {
    1 { return "monday"; }
    6 { return "saturday"; }
    7 { return "sunday"; }
    _ { return "a weekday"; }
  }
}

fun kind(c: byte) -> ref byte {
  match c {
    'a' { return "vowel"; }
    'e' { return "vowel"; }
    'i' { return "vowel"; }
    'o' { return "vowel"; }
    'u' { return "vowel"; }
    ' ' { return "space"; }
    _ { return "other"; }
  }
}

fun main {
  cwriteln grade(95) " " grade(80) " " grade(60) " " grade(10);
  cwriteln day_name(1) ", " day_name(3) ", " day_name(7);
  cwriteln kind('e') ", " kind('x') ", " kind(' ');
}
```

Output:

```
A B C F
monday, a weekday, sunday
vowel, other, space
```

### 15.4 Every kind of loop

Xiaoyu has one loop keyword. `loop until c { }` checks `c` before each pass (a while loop with the condition flipped); a plain `loop { }` runs until `break`, and `continue` jumps to the next pass. Counting loops, do-while style loops and early returns are built from these.

```xiaoyu
// every kind of loop: loop until, loop with break, continue, nested,
// counting down, run-at-least-once, and returning from inside a loop
import io;

fun first_multiple(of: i32, above: i32) -> i32 {
  let mut n = above + 1;
  loop {
    if n % of == 0 {
      return n;                    // leaves the loop and the function
    }
    n += 1;
  }
}

fun main {
  // a while loop: loop until <condition is true>
  let mut i = 0;
  loop until i == 5 {
    cwrite i " ";
    i += 1;
  }
  cwriteln();

  // counting down
  let mut n = 5;
  loop until n == 0 {
    cwrite n " ";
    n -= 1;
  }
  cwriteln "liftoff";

  // an endless loop with break and continue
  let mut k = 0;
  let mut odd_sum = 0;
  loop {
    k += 1;
    if k > 10 {
      break;
    }
    if k % 2 == 0 {
      continue;
    }
    odd_sum += k;
  }
  cwriteln "odd sum " odd_sum;

  // runs at least once, like do-while
  let mut tries = 0;
  loop {
    tries += 1;
    if tries >= 1 {
      break;
    }
  }
  cwriteln "tries " tries;

  // nested loops: a small multiplication table
  let mut row = 1;
  loop until row > 3 {
    let mut col = 1;
    loop until col > 3 {
      cwrite (row * col) "\t";
      col += 1;
    }
    cwriteln();
    row += 1;
  }

  cwriteln "first multiple of 7 above 20: " first_multiple(7, 20);
}
```

Output:

```
0 1 2 3 4 
5 4 3 2 1 liftoff
odd sum 25
tries 1
1	2	3	
2	4	6	
3	6	9	
first multiple of 7 above 20: 21
```

### 15.5 Functions and recursion

Parameters are immutable unless marked `mut`. `f(a, b)` and `f a b` are both calls. Functions can be declared in any order, so recursion and mutual recursion just work.

```xiaoyu
// functions, return types, mut parameters, juxtaposition calls, recursion
import io;

fun add(a: i32, b: i32) -> i32 {
  return a + b;
}

fun greet {                        // no parameters, no result
  cwriteln "hello from greet";
}

fun clamp(mut value: i32, low: i32, high: i32) -> i32 {
  if value < low {
    value = low;                   // mut lets a parameter change
  }
  if value > high {
    value = high;
  }
  return value;
}

fun factorial(n: u64) -> u64 {
  return n <= 1 ? 1 : n * factorial(n - 1);
}

fun is_even(n: i32) -> bool {      // mutual recursion, any order works
  return n == 0 ? true : is_odd(n - 1);
}

fun is_odd(n: i32) -> bool {
  return n == 0 ? false : is_even(n - 1);
}

fun main {
  greet();
  cwriteln add(2, 3) " " (add 2 3);          // both are calls
  cwriteln clamp(50, 0, 10) " " clamp(-4, 0, 10);
  cwriteln "20! = " factorial(20);
  cwriteln is_even(10) " " is_odd(7);
}
```

Output:

```
hello from greet
5 5
10 0
20! = 2432902008176640000
true true
```

### 15.6 Lambdas and functions as values

`fun (x: i32) -> i32 { ... }` is a lambda expression. Named functions and lambdas are values of type `fun(i32) -> i32`, so they can be stored in variables and arrays and passed to other functions. Lambdas cannot capture local variables.

```xiaoyu
// lambdas and functions as values
import io;

fun apply(f: fun(i32) -> i32, value: i32) -> i32 {
  return f(value);
}

fun twice(f: fun(i32) -> i32, value: i32) -> i32 {
  return f(f(value));
}

fun map(values: ref i32, count: i32, f: fun(i32) -> i32) {
  let mut i = 0;
  loop until i == count {
    values[i] = f(values[i]);
    i += 1;
  }
}

fun negate(x: i32) -> i32 {
  return -x;
}

fun main {
  let square = fun (x: i32) -> i32 { return x * x; };
  let add_ten = fun (x: i32) -> i32 { return x + 10; };
  let hello = fun () { cwriteln "a lambda with no parameters"; };
  hello();

  cwriteln apply(square, 7) " " apply(negate, 7) " " twice(add_ten, 1);
  cwriteln apply(fun (x: i32) -> i32 { return x * 3; }, 5);

  let ops: [fun(i32) -> i32; 3] = [square, add_ten, negate];
  let mut i = 0;
  loop until i == 3 {
    cwrite ops[i](4) " ";
    i += 1;
  }
  cwriteln();

  let mut data = [1, 2, 3, 4];
  map(&data, 4, square);
  cwriteln data[0] " " data[1] " " data[2] " " data[3];
}
```

Output:

```
a lambda with no parameters
49 -7 21
15
16 14 -4 
1 4 9 16
```

### 15.7 Arrays and strings

`[T; N]` arrays are values (assigning copies them) and start zeroed without an initializer. `&array` gives a `ref T` to the first element for passing to functions. A string literal is a read-only `ref byte`; a `[byte; N]` initialised from one is a mutable copy.

```xiaoyu
// arrays, 2d arrays, byte arrays and strings
import io;

fun sum(values: ref i32, count: i32) -> i32 {
  let mut total = 0;
  let mut i = 0;
  loop until i == count {
    total += values[i];
    i += 1;
  }
  return total;
}

fun length(text: ref byte) -> i32 {
  let mut n = 0;
  loop until text[n] == 0 {
    n += 1;
  }
  return n;
}

fun main {
  let mut primes = [2, 3, 5, 7, 11];
  primes[0] = 1;
  let copy = primes;               // arrays are values, this copies
  primes[1] = 100;
  cwriteln "sum " sum(&primes, 5) ", copy[1] is still " copy[1];

  let zeros: [i32; 4];             // no initializer: all zero
  cwriteln "zeros " zeros[0] zeros[3];

  let grid: [[i32; 3]; 2] = [[1, 2, 3], [4, 5, 6]];
  cwriteln "grid[1][2] = " grid[1][2];

  let mut word: [byte; 16] = "xiaoyu";  // a mutable copy of the string
  word[0] = 'X';
  cwriteln word " has " length(&word) " letters";

  let greeting = "hello";          // ref byte, read only
  cwriteln greeting " starts with " greeting[0];
}
```

Output:

```
sum 124, copy[1] is still 3
zeros 00
grid[1][2] = 6
Xiaoyu has 6 letters
hello starts with h
```

### 15.8 Structs and references

Structs are values, built with `mut name { fields }`. `&x` takes a reference to a mutable place, `*r` reads or writes through it, and `r.field` dereferences automatically. `opt ref T` may be `nil`; going back to `ref T` needs `as`.

```xiaoyu
// structs, nested structs, references, opt ref and nil
import io;

struct point {
  x: i32;
  y: i32;
}

struct rect {
  origin: point;
  size: point;
}

fun area(r: rect) -> i32 {         // structs are passed by value
  return r.size.x * r.size.y;
}

fun move_by(p: ref point, dx: i32, dy: i32) {
  p.x += dx;                       // fields through a reference
  p.y += dy;
}

fun swap(a: ref i32, b: ref i32) {
  let t = *a;
  *a = *b;
  *b = t;
}

fun main {
  let mut p = mut point { 1, 2 };
  move_by(&p, 10, 20);
  cwriteln "p = (" p.x ", " p.y ")";

  let r = mut rect { mut point { 0, 0 }, mut point { 4, 5 } };
  cwriteln "area " area(r);

  let mut a = 1;
  let mut b = 2;
  swap(&a, &b);
  cwriteln "a=" a " b=" b;

  let maybe: opt ref i32 = nil;
  let real: opt ref i32 = &a;
  cwriteln (maybe == nil) " " (real == nil) " " (*(real as ref i32));
}
```

Output:

```
p = (11, 22)
area 20
a=2 b=1
true false 2
```

### 15.9 Dynamic memory

`new T { ... }` allocates one value, `new [T; n]` an array of `n` zeroed elements, and `new T` one zeroed value. `free` releases it. A linked list uses `opt ref node` for the next pointer.

```xiaoyu
// dynamic memory: new, free, heap arrays and a linked list
import io;

struct node {
  value: i32;
  next: opt ref node;
}

fun main {
  let n = 6;
  let squares = new [i64; n];      // n zeroed i64s, as ref i64
  let mut i = 0;
  loop until i == n {
    squares[i] = (i * i) as i64;
    i += 1;
  }
  cwriteln "squares[5] = " squares[5];
  free squares;

  // build 3 -> 2 -> 1 by pushing on the front
  let mut list: opt ref node = nil;
  let mut k = 1;
  loop until k > 3 {
    list = new node { k, list };
    k += 1;
  }

  let mut cursor = list;
  loop until cursor == nil {
    cwrite cursor.value " ";
    let next = cursor.next;
    free cursor;
    cursor = next;
  }
  cwriteln();

  let one = new i32;               // a single zeroed value
  *one = 99;
  cwriteln (*one);
  free one;
}
```

Output:

```
squares[5] = 25
3 2 1 
99
```

### 15.10 Enums

Variants are written `light.red` in expressions and bare in `match` arms. A `match` over an enum without `_` must list every variant. Enums convert to and from integers with `as`.

```xiaoyu
// enums and exhaustive match
import io;

enum light { red; yellow; green }

fun next(l: light) -> light {
  match l {
    red { return light.green; }
    green { return light.yellow; }
    yellow { return light.red; }
  }
}

fun name(l: light) -> ref byte {
  match l {
    red { return "red"; }
    yellow { return "yellow"; }
    green { return "green"; }
  }
}

fun main {
  let mut l = light.red;
  let mut step = 0;
  loop until step == 4 {
    cwrite name(l) " ";
    l = next(l);
    step += 1;
  }
  cwriteln();
  cwriteln "green is number " (light.green as i32) ", 1 as light is " name(1 as light);
}
```

Output:

```
red green yellow red 
green is number 2, 1 as light is yellow
```

### 15.11 Conversions

`as` converts between number types (floats to ints round toward zero, ints wrap or extend), between characters and numbers, and from `bool` to integers.

```xiaoyu
// conversions with as
import io;

fun main {
  let f: f64 = 3.99;
  let neg: f64 = -2.7;
  cwriteln (f as i32) " " (neg as i32);          // round toward zero
  cwriteln (300 as u8) " " (-1 as u32);          // truncate / reinterpret
  cwriteln ('A' as i32) " " (66 as byte);        // chars are numbers
  cwriteln (true as i32) " " (7 as f64 / 2.0);
  let big: i64 = 5'000'000'000;
  cwriteln (big as i32) " " (big as f32);
}
```

Output:

```
3 -2
44 4294967295
65 B
1 3.5
705032704 5e+09
```

### 15.12 Console input

`cread` reads whitespace-separated values into mutable variables, each by its type, and returns how many it read, so it can be checked or used as a loop condition. Run with `xiaoyu 12_console_input.xy && lli 12_console_input.ll < 12_console_input.in`.

```xiaoyu
// reading input with cread, it returns how many values it read
import io;

fun main {
  let mut name: [byte; 32];
  let mut age: i32;
  let mut height: f64;
  cwrite "name, age and height: ";
  if cread name age height == 3 {
    cwriteln "hello " name ", in ten years you will be " (age + 10);
    cwriteln "height in cm: " (height * 100.0);
  } else {
    cwriteln "could not read all three";
  }
}
```

Input:

```
krishna 21 1.75
```

Output:

```
name, age and height: hello krishna, in ten years you will be 31
height in cm: 175
```

### 15.13 Program: Fibonacci three ways

Plain recursion (exponential), a loop with two variables (linear), and recursion with a memo table on the heap (linear, still recursive).

```xiaoyu
// fibonacci three ways: plain recursion, a loop, and memoised recursion
import io;

fun fib_recursive(n: i32) -> i64 {
  if n < 2 {
    return n as i64;
  }
  return fib_recursive(n - 1) + fib_recursive(n - 2);
}

fun fib_loop(n: i32) -> i64 {
  let mut a: i64 = 0;
  let mut b: i64 = 1;
  let mut i = 0;
  loop until i == n {
    let next = a + b;
    a = b;
    b = next;
    i += 1;
  }
  return a;
}

fun fib_memo(n: i32, memo: ref i64) -> i64 {
  if n < 2 {
    return n as i64;
  }
  if memo[n] != 0 {
    return memo[n];
  }
  memo[n] = fib_memo(n - 1, memo) + fib_memo(n - 2, memo);
  return memo[n];
}

fun main {
  let mut i = 0;
  loop until i == 10 {
    cwrite fib_recursive(i) " ";
    i += 1;
  }
  cwriteln();

  cwriteln "fib(50) with a loop: " fib_loop(50);
  let memo = new [i64; 91];
  cwriteln "fib(90) memoised:    " fib_memo(90, memo);
  free memo;
}
```

Output:

```
0 1 1 2 3 5 8 13 21 34 
fib(50) with a loop: 12586269025
fib(90) memoised:    2880067194370816120
```

### 15.14 Program: recursion

Factorial, Euclid's gcd, fast exponentiation (squaring halves the exponent) and the towers of Hanoi, which counts its moves recursively.

```xiaoyu
// recursion: factorial, gcd, fast power, digit sum, towers of hanoi
import io;

fun factorial(n: u64) -> u64 {
  if n <= 1 {
    return 1;
  }
  return n * factorial(n - 1);
}

fun gcd(a: i32, b: i32) -> i32 {
  return b == 0 ? a : gcd(b, a % b);
}

fun power(base: i64, exp: i32) -> i64 {
  if exp == 0 {
    return 1;
  }
  let half = power(base, exp / 2);
  return exp % 2 == 0 ? half * half : half * half * base;
}

fun digit_sum(n: i32) -> i32 {
  return n < 10 ? n : n % 10 + digit_sum(n / 10);
}

fun hanoi(disks: i32, from: byte, to: byte, via: byte) -> i32 {
  if disks == 0 {
    return 0;
  }
  let before = hanoi(disks - 1, from, via, to);
  if disks == 3 {
    cwriteln "move the biggest disk from " from " to " to;
  }
  return before + 1 + hanoi(disks - 1, via, to, from);
}

fun main {
  cwriteln "10! = " factorial(10);
  cwriteln "gcd(84, 36) = " gcd(84, 36);
  cwriteln "3^20 = " power(3, 20);
  cwriteln "digit sum of 98765 = " digit_sum(98765);
  cwriteln "hanoi with 3 disks takes " hanoi(3, 'A', 'C', 'B') " moves";
}
```

Output:

```
10! = 3628800
gcd(84, 36) = 12
3^20 = 3486784401
digit sum of 98765 = 35
move the biggest disk from A to C
hanoi with 3 disks takes 7 moves
```

### 15.15 Program: binary search tree

Nodes live on the heap and point to their children with `opt ref node`. `insert` and `destroy` are recursive, `contains` walks down with a loop, `print_in_order` prints the values sorted.

```xiaoyu
// a binary search tree on the heap: insert, search, in-order walk,
// height, and freeing every node
import io;

struct node {
  value: i32;
  left: opt ref node;
  right: opt ref node;
}

fun insert(root: opt ref node, value: i32) -> ref node {
  if root == nil {
    return new node { value, nil, nil };
  }
  let n = root as ref node;
  if value < n.value {
    n.left = insert(n.left, value);
  } elif value > n.value {
    n.right = insert(n.right, value);
  }
  return n;
}

fun contains(root: opt ref node, value: i32) -> bool {
  let mut cursor = root;
  loop until cursor == nil {
    if value == cursor.value {
      return true;
    }
    cursor = value < cursor.value ? cursor.left : cursor.right;
  }
  return false;
}

fun print_in_order(root: opt ref node) {
  if root == nil {
    return;
  }
  print_in_order(root.left);
  cwrite root.value " ";
  print_in_order(root.right);
}

fun height(root: opt ref node) -> i32 {
  if root == nil {
    return 0;
  }
  let l = height(root.left);
  let r = height(root.right);
  return 1 + (l > r ? l : r);
}

fun destroy(root: opt ref node) -> i32 {
  if root == nil {
    return 0;
  }
  let freed = destroy(root.left) + destroy(root.right);
  free root;
  return freed + 1;
}

fun main {
  let values = [50, 30, 70, 20, 40, 60, 80, 35];
  let mut tree: opt ref node = nil;
  let mut i = 0;
  loop until i == 8 {
    tree = insert(tree, values[i]);
    i += 1;
  }

  cwrite "sorted: ";
  print_in_order(tree);
  cwriteln();
  cwriteln "has 35: " contains(tree, 35) ", has 36: " contains(tree, 36);
  cwriteln "height: " height(tree);
  cwriteln "freed " destroy(tree) " nodes";
}
```

Output:

```
sorted: 20 30 35 40 50 60 70 80 
has 35: true, has 36: false
height: 4
freed 8 nodes
```

### 15.16 Program: a calculator

Reads `number operator number` lines until the input ends (`cread` returning less than 3). The result is a struct with an enum status, so division by zero and unknown operators are reported instead of crashing. Input comes from `16_calculator.in`.

```xiaoyu
// a calculator: reads "number op number" lines until the input ends
import io;

enum status { ok; division_by_zero; unknown_operator }

struct result {
  value: f64;
  state: status;
}

fun calculate(a: f64, op: byte, b: f64) -> result {
  match op {
    '+' { return mut result { a + b, status.ok }; }
    '-' { return mut result { a - b, status.ok }; }
    '*' { return mut result { a * b, status.ok }; }
    '/' {
      if b == 0.0 {
        return mut result { 0.0, status.division_by_zero };
      }
      return mut result { a / b, status.ok };
    }
    '%' { return mut result { a % b, status.ok }; }
    _ { return mut result { 0.0, status.unknown_operator }; }
  }
}

fun main {
  let mut a: f64;
  let mut op: byte;
  let mut b: f64;
  let mut count = 0;
  loop until cread a op b != 3 {
    let r = calculate(a, op, b);
    count += 1;
    match r.state {
      ok { cwriteln a " " op " " b " = " r.value; }
      division_by_zero { cwriteln a " " op " " b " : division by zero"; }
      unknown_operator { cwriteln "unknown operator " op; }
    }
  }
  cwriteln count " calculations";
}
```

Input:

```
12 + 30
7.5 * 4
10 / 4
1 / 0
17 % 5
2 ^ 3
100 - 0.25
```

Output:

```
12 + 30 = 42
7.5 * 4 = 30
10 / 4 = 2.5
1 / 0 : division by zero
17 % 5 = 2
unknown operator ^
100 - 0.25 = 99.75
7 calculations
```

### 15.17 Program: square root by binary search

For floats, the answer lies in [0, max(1, x)]; each step halves that interval, and 60 steps are more than enough for full `f64` precision. For integers, the classic binary search for the largest `r` with `r * r <= n`.

```xiaoyu
// square roots with binary search: for floats, and the integer root
import io;

fun sqrt(x: f64) -> f64 {
  let mut low: f64 = 0.0;
  let mut high = x < 1.0 ? 1.0 : x;
  let mut step = 0;
  loop until step == 60 {          // each step halves the interval
    let mid = (low + high) / 2.0;
    if mid * mid > x {
      high = mid;
    } else {
      low = mid;
    }
    step += 1;
  }
  return low;
}

// the biggest r with r * r <= n
fun isqrt(n: i64) -> i64 {
  let mut low: i64 = 0;
  let mut high = n;
  loop until low > high {
    let mid = low + (high - low) / 2;
    if mid * mid <= n {
      low = mid + 1;
    } else {
      high = mid - 1;
    }
  }
  return high;
}

fun main {
  cwriteln "sqrt(2)    = " sqrt(2.0);
  cwriteln "sqrt(144)  = " sqrt(144.0);
  cwriteln "sqrt(0.25) = " sqrt(0.25);
  cwriteln "isqrt(1'000'000'007) = " isqrt(1'000'000'007);
  cwriteln "isqrt(99) = " isqrt(99);
}
```

Output:

```
sqrt(2)    = 1.41421
sqrt(144)  = 12
sqrt(0.25) = 0.5
isqrt(1'000'000'007) = 31622
isqrt(99) = 9
```

### 15.18 Program: sieve of Eratosthenes

A heap byte array marks composite numbers. Starting from each prime `p`, every multiple from `p * p` on is crossed out; whatever is left is prime.

```xiaoyu
// sieve of eratosthenes on a heap byte array
import io;

fun main {
  let limit = 100;
  let composite = new [byte; limit + 1];   // zeroed: all start as prime
  let mut p = 2;
  loop until p * p > limit {
    if composite[p] == 0 {
      let mut multiple = p * p;
      loop until multiple > limit {
        composite[multiple] = 1;
        multiple += p;
      }
    }
    p += 1;
  }

  let mut found = 0;
  let mut n = 2;
  loop until n > limit {
    if composite[n] == 0 {
      cwrite n " ";
      found += 1;
    }
    n += 1;
  }
  cwriteln();
  cwriteln found " primes up to " limit;
  free composite;
}
```

Output:

```
2 3 5 7 11 13 17 19 23 29 31 37 41 43 47 53 59 61 67 71 73 79 83 89 97 
25 primes up to 100
```

### 15.19 Program: sorting with lambdas

One insertion sort takes the comparison as a function value, so the same code sorts ascending, descending and by absolute value.

```xiaoyu
// one insertion sort, three orders, picked by passing a function
import io;

fun sort(values: ref i32, count: i32, before: fun(i32, i32) -> bool) {
  let mut i = 1;
  loop until i >= count {
    let item = values[i];
    let mut j = i - 1;
    loop until j < 0 || !before(item, values[j]) {
      values[j + 1] = values[j];
      j -= 1;
    }
    values[j + 1] = item;
    i += 1;
  }
}

fun print(values: ref i32, count: i32) {
  let mut i = 0;
  loop until i == count {
    cwrite values[i] " ";
    i += 1;
  }
  cwriteln();
}

fun abs(x: i32) -> i32 {
  return x < 0 ? -x : x;
}

fun main {
  let mut data = [5, -12, 3, 0, -1, 8, 7, -6];
  sort(&data, 8, fun (a: i32, b: i32) -> bool { return a < b; });
  print(&data, 8);
  sort(&data, 8, fun (a: i32, b: i32) -> bool { return a > b; });
  print(&data, 8);
  sort(&data, 8, fun (a: i32, b: i32) -> bool { return abs(a) < abs(b); });
  print(&data, 8);
}
```

Output:

```
-12 -6 -1 0 3 5 7 8 
8 7 5 3 0 -1 -6 -12 
0 -1 3 5 -6 7 8 -12 
```

### 15.20 Program: shapes

Structs, enums, `match` and floating point together: an array of shapes, each with its own area formula.

```xiaoyu
// structs, enums, match, floats and arrays together
import io;

enum kind { circle; rectangle; triangle }

struct shape {
  what: kind;
  a: f64;
  b: f64;
}

fun area(s: shape) -> f64 {
  match s.what {
    circle { return 3.14159265 * s.a * s.a; }
    rectangle { return s.a * s.b; }
    triangle { return 0.5 * s.a * s.b; }
  }
}

fun name(k: kind) -> ref byte {
  match k {
    circle { return "circle"; }
    rectangle { return "rectangle"; }
    triangle { return "triangle"; }
  }
}

fun main {
  let shapes: [shape; 3] = [
    mut shape { kind.circle, 1.5, 0.0 },
    mut shape { kind.rectangle, 3.0, 4.0 },
    mut shape { kind.triangle, 6.0, 2.5 },
  ];
  let mut total: f64 = 0.0;
  let mut largest = 0;
  let mut i = 0;
  loop until i == 3 {
    let a = area(shapes[i]);
    cwriteln name(shapes[i].what) ": " a;
    total += a;
    if a > area(shapes[largest]) {
      largest = i;
    }
    i += 1;
  }
  cwriteln "total " total ", largest is the " name(shapes[largest].what);
}
```

Output:

```
circle: 7.06858
rectangle: 12
triangle: 7.5
total 26.5686, largest is the rectangle
```

### 15.21 Program: string tricks

Reversing a byte array in place, checking palindromes, counting vowels with `match`, and a Caesar cipher using character arithmetic.

```xiaoyu
// working with byte arrays: reverse, palindrome, vowels, caesar cipher
import io;

fun length(text: ref byte) -> i32 {
  let mut n = 0;
  loop until text[n] == 0 {
    n += 1;
  }
  return n;
}

fun reverse(text: ref byte) {
  let mut i = 0;
  let mut j = length(text) - 1;
  loop until i >= j {
    let t = text[i];
    text[i] = text[j];
    text[j] = t;
    i += 1;
    j -= 1;
  }
}

fun is_palindrome(text: ref byte) -> bool {
  let mut i = 0;
  let mut j = length(text) - 1;
  loop until i >= j {
    if text[i] != text[j] {
      return false;
    }
    i += 1;
    j -= 1;
  }
  return true;
}

fun count_vowels(text: ref byte) -> i32 {
  let mut count = 0;
  let mut i = 0;
  loop until text[i] == 0 {
    match text[i] {
      'a' { count += 1; }
      'e' { count += 1; }
      'i' { count += 1; }
      'o' { count += 1; }
      'u' { count += 1; }
      _ {}
    }
    i += 1;
  }
  return count;
}

fun caesar(text: ref byte, shift: i32) {
  let mut i = 0;
  loop until text[i] == 0 {
    let c = text[i];
    if c >= 'a' && c <= 'z' {
      let offset = ((c - 'a') as i32 + shift) % 26;
      text[i] = 'a' + offset as byte;
    }
    i += 1;
  }
}

fun main {
  let mut word: [byte; 32] = "compiler";
  reverse(&word);
  cwriteln "reversed: " word;
  cwriteln "racecar is a palindrome: " is_palindrome("racecar");
  cwriteln "xiaoyu is a palindrome: " is_palindrome("xiaoyu");
  cwriteln "vowels in education: " count_vowels("education");

  let mut secret: [byte; 32] = "hello world";
  caesar(&secret, 3);
  cwriteln "caesar +3: " secret;
  caesar(&secret, 23);
  cwriteln "and back:  " secret;
}
```

Output:

```
reversed: relipmoc
racecar is a palindrome: true
xiaoyu is a palindrome: false
vowels in education: 5
caesar +3: khoor zruog
and back:  hello world
```

---

## 16. Questions and answers

**Why not flex and bison?**
Hand-written gives full control over error messages and recovery (every
error reported with line and column), no generator in the build, and the
grammar is small. GCC and Clang do the same.

**What kind of parser is it? LL or LR?**
Top-down recursive descent, so LL. LL(1) almost everywhere, with one token
of extra lookahead for compound assignments and juxtaposition calls.

**How are precedence and associativity handled?**
One function per precedence level, each calling the next tighter level for
its operands. Left-associative levels loop; assignment and `?:` recurse on
the right, which makes them right-associative.

**How is the AST built?**
During parsing: each `parse_*` function returns the node for what it
recognised. Nodes are structs; expressions and statements are
`std::variant`s, children are `unique_ptr`s.

**How do you recover from syntax errors?**
Panic mode: skip tokens to the next statement or item boundary and carry
on, so one mistake gives one error.

**What does semantic analysis do?**
Name resolution with scopes, type checking with literals typed from their
context, mutability, literal ranges, every path returns, exhaustive enum
matches, struct cycles, lambda captures. It writes the types and resolved
names into the AST for code generation.

**How do you check that every path returns?**
Every statement reports whether it always returns. A block does if any
statement does, an `if` only if all branches do, a `match` only if all arms
do, and a `loop` without `break` counts as returning.

**How does the AST become LLVM IR?**
A `Generator` walks the typed AST with `std::visit` and calls `IRBuilder`.
Locals become allocas, reads become loads, assignments stores; control flow
becomes basic blocks and branches; `&&`/`||` become branches plus a phi.

**Why allocas, and what does mem2reg do?**
Allocas make IR generation simple: no need to track SSA values per path.
mem2reg converts them to SSA: it inserts phis at the iterated dominance
frontier of the blocks that store to a variable, then walks the dominator
tree replacing loads with the current value.

**What is SSA, and what is a phi?**
Static single assignment: every value is defined once. At a join point a
phi picks a value depending on which predecessor control came from.

**What is a dominator and a dominance frontier?**
A dominates B when every path from the entry to B goes through A. The
frontier of A is the set of blocks where A's dominance ends: blocks with a
predecessor that A dominates but which A doesn't strictly dominate. Values
from different paths meet there, so that is where phis go.

**Which dominator algorithm and why?**
Cooper, Harvey and Kennedy's iterative algorithm with the intersect walk.
Much simpler than Lengauer-Tarjan and just as fast for our function sizes.

**How does CSE know a load can be reused?**
A generation number goes up on every store, every call, and on entering a
block with more than one predecessor. A load is reused only if the earlier
load had the same pointer, type and generation.

**DSE and DCE, what is the difference?**
DCE removes computations whose result nobody uses. DSE removes stores whose
bytes are never read before being overwritten or the return; it needs
liveness of memory, done per byte for locals whose address never escapes.

**Why does constant folding refuse some cases?**
Division by zero, oversized shifts and float-to-int overflow are undefined
in LLVM but defined on the hardware, and NaN bit patterns differ between
x86 and RISC-V. Folding those could change what the program prints.

**How does your backend translate a phi?**
Each phi has a shadow slot. Predecessors write the incoming value into it
before jumping, and the phi's block copies shadows into the phis at the
start. That gives all phis their values at once, which avoids the lost-copy
and swap problems.

**How are arguments passed?**
LP64D: ints and pointers in `a0`-`a7`, floats in `fa0`-`fa7`, extra floats
in free `a` registers, then the stack in 8-byte slots. Variadic arguments
always use integer registers. Structs are passed by pointer and returned
through a hidden pointer in `a0`.

**How do you know your calling convention is right?**
`tests/abi` links xiaoyu-compiled code with LLVM-compiled code in both
directions; if any argument landed in the wrong place the results would be
wrong. Separate tests check the exact register or stack offset of every
argument.

**Why linear scan and not graph colouring?**
Simpler (one pass over sorted intervals, no interference graph), fast, and
close in quality. It's what JIT compilers use.

**Why only callee-saved registers?**
Values in them survive calls with no saving around each call. The cost is
saving the used ones once in the prologue.

**What happens when registers run out?**
The interval that ends last is spilled: it keeps its stack slot and every
use loads it into a scratch register.

**Why keep values sign-extended in registers?**
It is what loads produce, and it makes both signed and unsigned comparisons
work on the full 64-bit register, so only unsigned division and shifts of
narrow types need extra work.

**Why `-static` and `-lm`? Why not NASM?**
`-static` so QEMU doesn't need a riscv64 dynamic loader and shared glibc.
`-lm` for `fmod`. NASM only assembles x86.

**How does QEMU run a RISC-V program on x86?**
User-mode emulation: it translates RISC-V code to x86 a block at a time
(TCG) and passes system calls to the host Linux kernel.

**How did you test correctness?**
Every test program runs under `lli`, after each optimisation pass, as
RISC-V under QEMU with and without register allocation, and as LLVM's own
RISC-V code. The ABI tests mix our code with LLVM's. And I broke things on
purpose to make sure the tests catch it.

**What would you do next?**
File IO in the `io` module, registers for phi values, SROA for structs and
live range splitting in the register allocator.
