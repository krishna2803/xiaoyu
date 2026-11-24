// expression checking

#include "lexer/literal.hh"
#include "sema/sema.hh"
#include "utils/overloaded.hh"

#include <algorithm>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace xiaoyu {
namespace {

const Type *int_suffix_type(const TypeContext &types, std::string_view suffix) {
  constexpr std::pair<std::string_view, IntKind> kSuffixes[] = {
      {"i8", IntKind::I8},       {"i16", IntKind::I16},
      {"i32", IntKind::I32},     {"i64", IntKind::I64},
      {"isize", IntKind::Isize}, {"u8", IntKind::U8},
      {"u16", IntKind::U16},     {"u32", IntKind::U32},
      {"u64", IntKind::U64},     {"usize", IntKind::Usize},
  };
  for (auto [spelling, kind] : kSuffixes) {
    if (spelling == suffix) {
      return types.int_type(kind);
    }
  }
  return nullptr;
}

bool fits(std::uint64_t value, const Type *type, bool negated) {
  std::uint64_t max = max_int_value(type);
  if (negated && type->is_signed) {
    return value <= max + 1;
  }
  return value <= max;
}

bool operand_allowed(BinOp op, const Type *type) {
  switch (op) {
  case BinOp::Add:
  case BinOp::Sub:
  case BinOp::Mul:
  case BinOp::Div:
  case BinOp::Mod:
  case BinOp::Lt:
  case BinOp::Gt:
  case BinOp::Leq:
  case BinOp::Geq:
    return type->is_numeric();
  case BinOp::BitAnd:
  case BinOp::BitOr:
  case BinOp::BitXor:
    return type->is_int() || type->is_bool();
  case BinOp::Shl:
  case BinOp::Shr:
    return type->is_int();
  case BinOp::Eq:
  case BinOp::Neq:
    return type->is_numeric() || type->is_bool() || type->is_enum() ||
           type->is_ref() || type->is_nil() || type->is_fun();
  default:
    return false;
  }
}

bool is_printable(const Type *type) {
  if (type->is_numeric() || type->is_bool() || type->is_enum()) {
    return true;
  }
  return (type->is_ref() || type->is_array()) && type->element->is_byte();
}

bool is_readable(const Type *type) {
  if (type->is_numeric()) {
    return true;
  }
  return type->is_array() && type->element->is_byte() && type->length >= 2;
}

bool is_castable(const Type *from, const Type *to) {
  if (from == to) {
    return true;
  }
  if (to->is_int()) {
    return from->is_numeric() || from->is_bool() || from->is_enum();
  }
  if (to->is_float()) {
    return from->is_numeric();
  }
  if (to->is_enum()) {
    return from->is_int();
  }
  if (to->is_ref()) {
    return from->is_ref();
  }
  return false;
}

const Expr::Literal *int_literal(const Expr &expr) {
  const auto *literal = std::get_if<Expr::Literal>(&expr.data);
  if (literal == nullptr || (literal->token.kind != TokenKind::IntLiteral &&
                             literal->token.kind != TokenKind::CharLiteral)) {
    return nullptr;
  }
  return literal;
}

std::string plural(std::size_t count, std::string_view noun) {
  return std::format("{} {}{}", count, noun, count == 1 ? "" : "s");
}

} // namespace

const Type *Sema::check_expr(Expr &expr, const Type *expected) {
  expr.type = std::visit(
      [&](auto &node) { return check(expr, node, expected); }, expr.data);
  return expr.type;
}

// literals take the expected type when one is given
const Type *Sema::check(Expr &expr, Expr::Literal &node, const Type *expected) {
  const Type *byte = types_.int_type(IntKind::Byte);
  switch (node.token.kind) {
  case TokenKind::IntLiteral:
    return check_int_literal(expr, node, expected, false);
  case TokenKind::FloatLiteral: {
    FloatLiteralValue literal = decode_float_literal(node.token.lexeme);
    node.float_value = literal.value;
    if (!literal.suffix.empty()) {
      return types_.float_type(literal.suffix == "f64" ? 64 : 32);
    }
    if (expected != nullptr && expected->is_float()) {
      return expected;
    }
    return types_.float_type(32);
  }
  case TokenKind::StringLiteral: {
    node.string_value = decode_string_literal(node.token.lexeme);
    if (expected == nullptr || !expected->is_array() ||
        expected->element != byte) {
      return types_.ref_to(byte, false);
    }
    std::uint64_t needed = node.string_value.size() + 1;
    if (expected->length == 0) {
      return types_.array_of(byte, needed);
    }
    if (needed > expected->length) {
      error(expr.location,
            std::format("string literal needs {} but {} holds {}",
                        plural(needed, "byte"), to_string(expected),
                        expected->length));
      return nullptr;
    }
    return expected;
  }
  case TokenKind::CharLiteral:
    node.int_value = decode_char_literal(node.token.lexeme);
    return expected != nullptr && expected->is_int() ? expected : byte;
  case TokenKind::KwTrue:
  case TokenKind::KwFalse:
    node.int_value = node.token.kind == TokenKind::KwTrue;
    return types_.bool_type();
  case TokenKind::KwNil:
    if (expected != nullptr && expected->is_ref() && expected->nullable) {
      return expected;
    }
    return types_.nil_type();
  default:
    return nullptr;
  }
}

// an int literal has to fit the type it ends up with
const Type *Sema::check_int_literal(Expr &expr, Expr::Literal &node,
                                    const Type *expected, bool negated) {
  IntLiteralValue literal = decode_int_literal(node.token.lexeme);
  node.int_value = literal.value;
  if (literal.overflow) {
    error(expr.location, "integer literal is too large");
    return nullptr;
  }

  const Type *type = nullptr;
  if (!literal.suffix.empty()) {
    type = int_suffix_type(types_, literal.suffix);
    if (type == nullptr) {
      error(expr.location, std::format("integer suffix '{}' is not supported",
                                       literal.suffix));
      return nullptr;
    }
  } else if (expected != nullptr && expected->is_float()) {
    node.float_value = static_cast<double>(literal.value);
    return expected;
  } else if (expected != nullptr && expected->is_int()) {
    type = expected;
  } else {
    type = types_.int_type(IntKind::I32);
  }

  if (!fits(literal.value, type, negated)) {
    error(expr.location,
          std::format("literal {}{} is out of range for {}", negated ? "-" : "",
                      node.token.lexeme, to_string(type)));
    return nullptr;
  }
  return type;
}

const Type *Sema::check(Expr &expr, Expr::Name &node, const Type *) {
  node.target = lookup(node.name, expr.location);
  return std::visit(
      Overloaded{
          [](std::monostate) -> const Type * { return nullptr; },
          [](const Variable *var) { return var->type; },
          [](const FunDecl *fun) { return fun->type; },
          [&](const EnumDecl *) -> const Type * {
            error(expr.location,
                  std::format("'{}' is a type, not a value", node.name));
            return nullptr;
          },
          [&](Builtin) -> const Type * {
            error(
                expr.location,
                std::format("'{}' is a builtin and must be called", node.name));
            return nullptr;
          },
      },
      node.target);
}

const Type *Sema::check(Expr &expr, Expr::Binary &node, const Type *expected) {
  if (is_assignment(node.op)) {
    return check_assignment(expr, node);
  }
  if (node.op == BinOp::And || node.op == BinOp::Or) {
    check_condition(*node.left);
    check_condition(*node.right);
    return types_.bool_type();
  }

  bool comparison = is_comparison(node.op);
  const Type *type =
      check_operands(*node.left, *node.right, comparison ? nullptr : expected);
  if (type == nullptr) {
    return nullptr;
  }
  if (!operand_allowed(node.op, type)) {
    error(expr.location, std::format("operator '{}' cannot be applied to {}",
                                     spelling(node.op), to_string(type)));
    return nullptr;
  }
  return comparison ? types_.bool_type() : type;
}

const Type *Sema::check_assignment(Expr &expr, Expr::Binary &node) {
  const Type *target = check_expr(*node.left);
  require_writable(*node.left, "assign to");
  if (node.op != BinOp::Assign && target != nullptr &&
      !operand_allowed(compound_base(node.op), target)) {
    error(expr.location, std::format("operator '{}' cannot be applied to {}",
                                     spelling(node.op), to_string(target)));
  }
  check_expr(*node.right, target);
  if (target != nullptr) {
    require(*node.right, target);
  }
  return target;
}

const Type *Sema::check_operands(Expr &left, Expr &right,
                                 const Type *expected) {
  const Type *left_type = nullptr;
  const Type *right_type = nullptr;
  if (is_flexible(left) && !is_flexible(right)) {
    right_type = check_expr(right, expected);
    left_type = check_expr(left, right_type);
  } else {
    left_type = check_expr(left, expected);
    right_type = check_expr(right, left_type);
  }
  if (left_type == nullptr || right_type == nullptr) {
    return nullptr;
  }
  if (left_type == right_type) {
    return left_type;
  }
  if (const Type *ref = unify_refs(left_type, right_type)) {
    return ref;
  }
  error(left.location,
        std::format("mismatched types {} and {}", to_string(left_type),
                    to_string(right_type)));
  return nullptr;
}

// -, !, ~, & and *
const Type *Sema::check(Expr &expr, Expr::Unary &node, const Type *expected) {
  Expr &operand = *node.operand;
  switch (node.op) {
  case UnOp::Neg: {
    const Type *type = nullptr;
    auto *literal = std::get_if<Expr::Literal>(&operand.data);
    if (literal != nullptr && literal->token.kind == TokenKind::IntLiteral) {
      type = check_int_literal(operand, *literal, expected, true);
      operand.type = type;
    } else {
      type = check_expr(operand, expected);
    }
    if (type == nullptr) {
      return nullptr;
    }
    if (!type->is_numeric() || (type->is_int() && !type->is_signed)) {
      error(expr.location,
            std::format("cannot negate a value of type {}", to_string(type)));
      return nullptr;
    }
    return type;
  }
  case UnOp::Not: {
    const Type *type = check_expr(operand, types_.bool_type());
    if (type != nullptr && !type->is_bool()) {
      error(expr.location, std::format("operator '!' expects bool, found {}",
                                       to_string(type)));
    }
    return types_.bool_type();
  }
  case UnOp::BitNot: {
    const Type *type = check_expr(operand, expected);
    if (type != nullptr && !type->is_int()) {
      error(expr.location,
            std::format("operator '~' expects an integer, found {}",
                        to_string(type)));
      return nullptr;
    }
    return type;
  }
  case UnOp::Backtick:
    check_expr(operand);
    error(expr.location, "operator '`' is reserved and has no meaning yet");
    return nullptr;
  case UnOp::AddressOf: {
    const Type *type = check_expr(operand);
    if (type == nullptr || !require_writable(operand, "take a reference to")) {
      return nullptr;
    }
    return types_.ref_to(type, false);
  }
  case UnOp::Deref: {
    const Type *type = check_expr(operand);
    if (type == nullptr) {
      return nullptr;
    }
    if (!type->is_ref()) {
      error(expr.location, std::format("cannot dereference a value of type {}",
                                       to_string(type)));
      return nullptr;
    }
    return type->element;
  }
  }
  return nullptr;
}

const Type *Sema::check(Expr &, Expr::Ternary &node, const Type *expected) {
  check_condition(*node.cond);
  return check_operands(*node.then_expr, *node.else_expr, expected);
}

// calls to functions, function values and builtins
const Type *Sema::check(Expr &expr, Expr::Call &node, const Type *) {
  if (auto builtin = builtin_callee(*node.callee)) {
    node.builtin = builtin;
    return check_builtin(expr, node, *builtin);
  }

  const Type *callee = check_expr(*node.callee);
  if (callee != nullptr && !callee->is_fun()) {
    error(node.callee->location,
          std::format("cannot call a value of type {}", to_string(callee)));
    callee = nullptr;
  }
  if (callee == nullptr) {
    for (Expr &arg : node.args) {
      check_expr(arg);
    }
    return nullptr;
  }

  const auto &params = callee->params;
  if (node.args.size() != params.size()) {
    const auto *name = std::get_if<Expr::Name>(&node.callee->data);
    std::string what = name != nullptr ? std::format("'{}'", name->name)
                                       : std::string("function");
    error(expr.location,
          std::format("{} expects {}, found {}", what,
                      plural(params.size(), "argument"), node.args.size()));
  }
  for (std::size_t i = 0; i < node.args.size(); ++i) {
    const Type *param = i < params.size() ? params[i] : nullptr;
    check_expr(node.args[i], param);
    if (param != nullptr) {
      require(node.args[i], param);
    }
  }
  return callee->result;
}

std::optional<Builtin> Sema::builtin_callee(Expr &callee) {
  if (auto *name = std::get_if<Expr::Name>(&callee.data)) {
    auto builtin = builtin_named(name->name);
    if (!builtin || is_shadowed(name->name)) {
      return std::nullopt;
    }
    name->target = *builtin;
    return builtin;
  }

  auto *field = std::get_if<Expr::Field>(&callee.data);
  if (field == nullptr || !io_imported_) {
    return std::nullopt;
  }
  const auto *base = std::get_if<Expr::Name>(&field->base->data);
  if (base == nullptr || base->name != "io" || is_shadowed(base->name) ||
      find_global(base->name) != nullptr) {
    return std::nullopt;
  }
  auto builtin = builtin_named(field->name);
  if (builtin) {
    field->kind = Expr::Field::Kind::ModuleMember;
    field->builtin = *builtin;
  }
  return builtin;
}

const Type *Sema::check_builtin(Expr &expr, Expr::Call &node, Builtin builtin) {
  if (builtin != Builtin::Read) {
    for (Expr &arg : node.args) {
      const Type *type = check_expr(arg);
      if (type != nullptr && !is_printable(type)) {
        error(arg.location,
              std::format("cannot write a value of type {}", to_string(type)));
      }
    }
    return types_.void_type();
  }

  if (node.args.empty()) {
    error(expr.location, "'cread' needs at least one variable to read into");
  }
  for (Expr &arg : node.args) {
    const Type *type = check_expr(arg);
    if (type == nullptr) {
      continue;
    }
    if (!is_readable(type)) {
      error(arg.location,
            std::format("cannot read a value of type {}", to_string(type)));
      continue;
    }
    require_writable(arg, "read into");
  }
  return types_.int_type(IntKind::I32);
}

const Type *Sema::check(Expr &expr, Expr::Index &node, const Type *) {
  const Type *base = check_expr(*node.base);
  const Type *index = check_expr(*node.index);
  if (index != nullptr && !index->is_int()) {
    error(node.index->location,
          std::format("array index must be an integer, found {}",
                      to_string(index)));
  }
  if (base == nullptr) {
    return nullptr;
  }

  const Type *array = base->is_ref() ? base->element : base;
  if (array->is_array()) {
    const Expr::Literal *literal = int_literal(*node.index);
    if (literal != nullptr && node.index->type != nullptr &&
        literal->int_value >= array->length) {
      error(node.index->location,
            std::format("index {} is out of bounds for {}", literal->int_value,
                        to_string(array)));
    }
    return array->element;
  }
  if (base->is_ref()) {
    return base->element;
  }
  error(expr.location,
        std::format("cannot index a value of type {}", to_string(base)));
  return nullptr;
}

// struct fields, through refs too, and enum variants
const Type *Sema::check(Expr &expr, Expr::Field &node, const Type *) {
  auto *base_name = std::get_if<Expr::Name>(&node.base->data);
  if (base_name != nullptr && !is_shadowed(base_name->name)) {
    const Global *global = find_global(base_name->name);
    if (global != nullptr && std::holds_alternative<EnumDecl *>(*global)) {
      const EnumDecl *decl = std::get<EnumDecl *>(*global);
      base_name->target = decl;
      if (decl->type == nullptr) {
        return nullptr;
      }
      const auto &variants = decl->type->variants;
      auto it = std::ranges::find(variants, node.name);
      if (it == variants.end()) {
        error(expr.location, std::format("enum '{}' has no variant '{}'",
                                         decl->name, node.name));
        return nullptr;
      }
      node.kind = Expr::Field::Kind::EnumVariant;
      node.index = static_cast<std::uint32_t>(it - variants.begin());
      return decl->type;
    }
    if (global == nullptr && base_name->name == "io") {
      if (!io_imported_) {
        error(node.base->location,
              "module 'io' is not imported; add 'import io;'");
      } else if (!builtin_named(node.name)) {
        error(expr.location,
              std::format("module 'io' has no member '{}'", node.name));
      } else {
        error(
            expr.location,
            std::format("'io.{}' is a builtin and must be called", node.name));
      }
      return nullptr;
    }
  }

  const Type *base = check_expr(*node.base);
  if (base == nullptr) {
    return nullptr;
  }
  const Type *record = base->is_ref() ? base->element : base;
  if (record->is_struct()) {
    const auto &fields = record->fields;
    auto it = std::ranges::find(fields, node.name, &StructField::name);
    if (it != fields.end()) {
      node.kind = Expr::Field::Kind::StructMember;
      node.index = static_cast<std::uint32_t>(it - fields.begin());
      node.through_ref = base->is_ref();
      return it->type;
    }
  }
  error(expr.location,
        std::format("type {} has no field '{}'", to_string(base), node.name));
  return nullptr;
}

const Type *Sema::check(Expr &expr, Expr::As &node, const Type *) {
  const Type *from = check_expr(*node.operand);
  const Type *to = resolve_type(node.type);
  if (from == nullptr || to == nullptr) {
    return to;
  }
  if (!is_castable(from, to)) {
    error(expr.location,
          std::format("cannot cast {} to {}", to_string(from), to_string(to)));
    return nullptr;
  }
  return to;
}

void Sema::check_struct_fields(Expr &expr, std::vector<Expr> &fields,
                               const Type *type) {
  if (fields.size() != type->fields.size()) {
    error(expr.location,
          std::format("struct '{}' has {}, found {}", type->name,
                      plural(type->fields.size(), "field"), fields.size()));
  }
  for (std::size_t i = 0; i < fields.size(); ++i) {
    const Type *field =
        i < type->fields.size() ? type->fields[i].type : nullptr;
    check_expr(fields[i], field);
    if (field != nullptr) {
      require(fields[i], field);
    }
  }
}

const Type *Sema::check(Expr &expr, Expr::StructLit &node, const Type *) {
  const Global *global = find_global(node.name);
  StructDecl *const *decl =
      global != nullptr ? std::get_if<StructDecl *>(global) : nullptr;
  if (decl == nullptr) {
    error(expr.location, std::format("unknown struct '{}'", node.name));
    for (Expr &field : node.fields) {
      check_expr(field);
    }
    return nullptr;
  }
  const Type *type = (*decl)->type;
  if (type == nullptr) {
    return nullptr;
  }
  check_struct_fields(expr, node.fields, type);
  return type;
}

// array literal, element type from the context or the first element
const Type *Sema::check(Expr &expr, Expr::ArrayLit &node,
                        const Type *expected) {
  if (node.elements.empty()) {
    error(expr.location, "array literal cannot be empty");
    return nullptr;
  }
  bool has_expected = expected != nullptr && expected->is_array();
  const Type *element = has_expected ? expected->element : nullptr;
  bool valid = true;
  for (Expr &item : node.elements) {
    const Type *type = check_expr(item, element);
    if (type == nullptr) {
      valid = false;
    } else if (element == nullptr) {
      element = type;
    } else if (!require(item, element)) {
      valid = false;
    }
  }
  if (!valid || element == nullptr) {
    return nullptr;
  }
  if (element->is_void() || element->is_nil()) {
    error(expr.location,
          std::format("cannot make an array of {}", to_string(element)));
    return nullptr;
  }
  std::uint64_t length = node.elements.size();
  if (has_expected && expected->length != 0 && expected->length != length) {
    error(expr.location,
          std::format("expected {}, found {}",
                      plural(expected->length, "element"), length));
    return nullptr;
  }
  return types_.array_of(element, length);
}

const Type *Sema::check(Expr &expr, Expr::New &node, const Type *) {
  const Type *type = resolve_type(node.type);
  if (node.count != nullptr) {
    const Type *count = check_expr(*node.count);
    if (count != nullptr && !count->is_int()) {
      error(node.count->location,
            std::format("array size must be an integer, found {}",
                        to_string(count)));
    }
  }
  if (type == nullptr) {
    for (Expr &field : node.fields) {
      check_expr(field);
    }
    return nullptr;
  }
  if (node.has_fields) {
    if (!type->is_struct()) {
      error(expr.location, std::format("cannot initialize {} with '{{ ... }}'",
                                       to_string(type)));
      return nullptr;
    }
    check_struct_fields(expr, node.fields, type);
  }
  node.allocated = type;
  return types_.ref_to(type, false);
}

const Type *Sema::check(Expr &, Expr::Lambda &node, const Type *) {
  FunDecl &fun = *node.fun;
  fun.type = resolve_signature(fun);
  check_function(fun);
  return fun.type;
}

bool Sema::require(Expr &expr, const Type *target) {
  if (expr.type == nullptr || target == nullptr) {
    return false;
  }
  if (is_assignable(expr.type, target)) {
    return true;
  }
  error(expr.location, std::format("expected {}, found {}", to_string(target),
                                   to_string(expr.type)));
  return false;
}

bool Sema::is_assignable(const Type *from, const Type *to) const {
  if (from == to) {
    return true;
  }
  if (!to->is_ref()) {
    return false;
  }
  if (from->is_nil()) {
    return to->nullable;
  }
  if (!from->is_ref() || (from->nullable && !to->nullable)) {
    return false;
  }
  if (from->element == to->element) {
    return true;
  }
  return from->element->is_array() && from->element->element == to->element;
}

const Type *Sema::unify_refs(const Type *a, const Type *b) {
  if (a->is_nil() && b->is_ref()) {
    return types_.ref_to(b->element, true);
  }
  if (b->is_nil() && a->is_ref()) {
    return types_.ref_to(a->element, true);
  }
  if (a->is_ref() && b->is_ref() && a->element == b->element) {
    return types_.ref_to(a->element, a->nullable || b->nullable);
  }
  return nullptr;
}

bool Sema::is_flexible(const Expr &expr) const {
  return std::visit(
      Overloaded{
          [](const Expr::Literal &literal) {
            switch (literal.token.kind) {
            case TokenKind::IntLiteral:
              return decode_int_literal(literal.token.lexeme).suffix.empty();
            case TokenKind::FloatLiteral:
              return decode_float_literal(literal.token.lexeme).suffix.empty();
            case TokenKind::CharLiteral:
            case TokenKind::KwNil:
              return true;
            default:
              return false;
            }
          },
          [this](const Expr::Unary &unary) {
            return (unary.op == UnOp::Neg || unary.op == UnOp::BitNot) &&
                   is_flexible(*unary.operand);
          },
          [this](const Expr::Binary &binary) {
            return !is_assignment(binary.op) && !is_comparison(binary.op) &&
                   binary.op != BinOp::And && binary.op != BinOp::Or &&
                   is_flexible(*binary.left) && is_flexible(*binary.right);
          },
          [](const auto &) { return false; },
      },
      expr.data);
}

Sema::Place Sema::place_of(const Expr &expr, const Variable **root) const {
  if (const auto *name = std::get_if<Expr::Name>(&expr.data)) {
    const auto *var = std::get_if<const Variable *>(&name->target);
    if (var == nullptr) {
      return Place::None;
    }
    *root = *var;
    return (*var)->mut ? Place::Mutable : Place::Immutable;
  }
  if (const auto *unary = std::get_if<Expr::Unary>(&expr.data)) {
    return unary->op == UnOp::Deref ? Place::Mutable : Place::None;
  }
  if (const auto *field = std::get_if<Expr::Field>(&expr.data)) {
    if (field->kind != Expr::Field::Kind::StructMember) {
      return Place::None;
    }
    return field->through_ref ? Place::Mutable : place_of(*field->base, root);
  }
  if (const auto *index = std::get_if<Expr::Index>(&expr.data)) {
    const Type *base = index->base->type;
    if (base == nullptr) {
      return Place::None;
    }
    return base->is_ref() ? Place::Mutable : place_of(*index->base, root);
  }
  return Place::None;
}

bool Sema::require_writable(Expr &expr, std::string_view action) {
  if (expr.type == nullptr) {
    return false;
  }
  const Variable *root = nullptr;
  switch (place_of(expr, &root)) {
  case Place::Mutable:
    return true;
  case Place::Immutable:
    error(expr.location,
          std::format("cannot {} immutable variable '{}'; declare it with "
                      "'let mut'",
                      action, root->name));
    return false;
  case Place::None:
    error(expr.location, std::format("cannot {} this expression", action));
    return false;
  }
  return false;
}

} // namespace xiaoyu
