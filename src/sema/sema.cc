// declarations, type resolution, statements and scopes

#include "sema/sema.hh"
#include "lexer/literal.hh"
#include "utils/overloaded.hh"

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace xiaoyu {
namespace {

constexpr std::array<std::string_view, 4> kRuntimeSymbols{
    "printf",
    "scanf",
    "malloc",
    "calloc",
};

bool is_reserved_function_name(std::string_view name) {
  return builtin_named(name).has_value() ||
         std::ranges::find(kRuntimeSymbols, name) != kRuntimeSymbols.end();
}

// the type for a primitive type keyword
const Type *primitive_type(const TypeContext &types, TokenKind kind) {
  switch (kind) {
  case TokenKind::KwI8:
    return types.int_type(IntKind::I8);
  case TokenKind::KwI16:
    return types.int_type(IntKind::I16);
  case TokenKind::KwI32:
    return types.int_type(IntKind::I32);
  case TokenKind::KwI64:
    return types.int_type(IntKind::I64);
  case TokenKind::KwIsize:
    return types.int_type(IntKind::Isize);
  case TokenKind::KwU8:
    return types.int_type(IntKind::U8);
  case TokenKind::KwU16:
    return types.int_type(IntKind::U16);
  case TokenKind::KwU32:
    return types.int_type(IntKind::U32);
  case TokenKind::KwU64:
    return types.int_type(IntKind::U64);
  case TokenKind::KwUsize:
    return types.int_type(IntKind::Usize);
  case TokenKind::KwByte:
    return types.int_type(IntKind::Byte);
  case TokenKind::KwF32:
    return types.float_type(32);
  case TokenKind::KwF64:
    return types.float_type(64);
  case TokenKind::KwBool:
    return types.bool_type();
  default:
    return nullptr;
  }
}

std::string quoted_list(const std::vector<std::string> &names) {
  std::string text;
  for (std::size_t i = 0; i < names.size(); ++i) {
    if (i != 0) {
      text += ", ";
    }
    text += std::format("'{}'", names[i]);
  }
  return text;
}

} // namespace

Sema::Sema(TypeContext &types, std::string_view filename)
    : types_(types), filename_(filename) {}

std::vector<Diagnostic> Sema::check(Program &program) {
  std::vector<StructEntry> structs;
  std::vector<FunDecl *> functions;

  for (Item &item : program.items) {
    std::visit(Overloaded{
                   [&](Import &import) { check_import(import); },
                   [&](StructDecl &decl) { declare_type(decl, structs); },
                   [&](EnumDecl &decl) { declare_type(decl); },
                   [&](FunDecl &fun) { functions.push_back(&fun); },
               },
               item);
  }
  for (const StructEntry &entry : structs) {
    define_struct(entry);
  }
  check_struct_cycles(structs);
  for (FunDecl *fun : functions) {
    declare_function(*fun);
  }
  for (FunDecl *fun : functions) {
    check_function(*fun);
  }
  return std::move(errors_);
}

void Sema::check_import(const Import &import) {
  if (import.path.empty()) {
    return;
  }
  if (import.path.front() != "io") {
    error(import.location,
          std::format("unknown module '{}'", import.path.front()));
    return;
  }
  if (import.path.size() > 2) {
    error(import.location, "module 'io' has no submodules");
    return;
  }
  if (import.path.size() == 2) {
    if (!builtin_named(import.path[1])) {
      error(import.location,
            std::format("module 'io' has no member '{}'", import.path[1]));
    }
    return;
  }
  io_imported_ = true;
}

bool Sema::declare_global(const std::string &name, Global global,
                          SourceLocation location) {
  if (name.empty()) {
    return false;
  }
  if (!globals_.try_emplace(name, global).second) {
    error(location, std::format("redefinition of '{}'", name));
    return false;
  }
  return true;
}

void Sema::declare_type(StructDecl &decl, std::vector<StructEntry> &structs) {
  if (!declare_global(decl.name, &decl, decl.location)) {
    return;
  }
  Type *type = types_.new_struct(decl.name);
  decl.type = type;
  structs.push_back(StructEntry{&decl, type});
}

void Sema::declare_type(EnumDecl &decl) {
  if (!declare_global(decl.name, &decl, decl.location)) {
    return;
  }
  Type *type = types_.new_enum(decl.name);
  for (const EnumVariant &variant : decl.variants) {
    if (std::ranges::find(type->variants, variant.name) !=
        type->variants.end()) {
      error(variant.location, std::format("duplicate variant '{}' in enum '{}'",
                                          variant.name, decl.name));
      continue;
    }
    type->variants.push_back(variant.name);
  }
  if (type->variants.empty()) {
    error(decl.location,
          std::format("enum '{}' needs at least one variant", decl.name));
  }
  decl.type = type;
}

void Sema::define_struct(const StructEntry &entry) {
  for (const FieldDecl &field : entry.decl->fields) {
    auto same_name = [&](const StructField &other) {
      return other.name == field.name;
    };
    if (std::ranges::any_of(entry.type->fields, same_name)) {
      error(field.location, std::format("duplicate field '{}' in struct '{}'",
                                        field.name, entry.decl->name));
      continue;
    }
    entry.type->fields.push_back(
        StructField{field.name, resolve_type(field.type)});
  }
}

// dfs over struct fields, a struct reached again by value is a cycle
void Sema::check_struct_cycles(const std::vector<StructEntry> &structs) {
  enum class State { Visiting, Done };
  std::unordered_map<const Type *, State> states;

  auto contains_by_value = [&](auto &self, const Type *type) -> bool {
    while (type != nullptr && type->is_array()) {
      type = type->element;
    }
    if (type == nullptr || !type->is_struct()) {
      return false;
    }
    if (auto it = states.find(type); it != states.end()) {
      return it->second == State::Visiting;
    }
    states[type] = State::Visiting;
    bool cyclic = std::ranges::any_of(type->fields, [&](const auto &field) {
      return self(self, field.type);
    });
    states[type] = State::Done;
    return cyclic;
  };

  for (const StructEntry &entry : structs) {
    if (!states.contains(entry.type) &&
        contains_by_value(contains_by_value, entry.type)) {
      error(entry.decl->location,
            std::format("struct '{}' contains itself; use 'ref {}' for "
                        "recursive fields",
                        entry.decl->name, entry.decl->name));
    }
  }
}

const Type *Sema::resolve_signature(FunDecl &fun) {
  std::vector<const Type *> params;
  bool valid = true;
  for (Param &param : fun.params) {
    param.var.type = resolve_type(param.type);
    valid = valid && param.var.type != nullptr;
    params.push_back(param.var.type);
  }
  const Type *result = types_.void_type();
  if (fun.return_type) {
    result = resolve_type(*fun.return_type);
  }
  if (!valid || result == nullptr) {
    return nullptr;
  }
  return types_.fun_type(std::move(params), result);
}

void Sema::declare_function(FunDecl &fun) {
  if (is_reserved_function_name(fun.name)) {
    error(fun.location, std::format("'{}' is a reserved name", fun.name));
  } else {
    declare_global(fun.name, &fun, fun.location);
  }
  fun.type = resolve_signature(fun);

  if (fun.name != "main" || fun.type == nullptr) {
    return;
  }
  if (!fun.params.empty()) {
    error(fun.location, "'main' cannot take parameters");
  }
  const Type *result = fun.type->result;
  if (!result->is_void() && result != types_.int_type(IntKind::I32)) {
    error(fun.location, "'main' must return i32 or nothing");
  }
}

void Sema::check_function(FunDecl &fun) {
  const Type *result = fun.type != nullptr ? fun.type->result : nullptr;
  Function &function = functions_.emplace_back();
  function.result = result;
  function.scope_base = scopes_.size();
  push_scope();
  for (Param &param : fun.params) {
    if (scopes_.back().contains(param.var.name)) {
      error(param.var.location,
            std::format("duplicate parameter '{}'", param.var.name));
      continue;
    }
    declare_variable(param.var);
  }
  bool returns = check_block(fun.body);
  pop_scope();
  functions_.pop_back();

  if (result != nullptr && !result->is_void() && !returns) {
    std::string what = fun.name.empty()
                           ? std::string("lambda")
                           : std::format("function '{}'", fun.name);
    error(fun.location,
          std::format("{} does not return a value on every path", what));
  }
}

// a written type into a real one, arrays need a known length
const Type *Sema::resolve_type(const TypeExpr &type, bool allow_unsized) {
  const Type *base = nullptr;
  switch (type.kind) {
  case TypeExpr::Kind::Primitive:
    base = primitive_type(types_, type.primitive);
    break;
  case TypeExpr::Kind::Named: {
    if (type.name.empty()) {
      return nullptr;
    }
    const Global *global = find_global(type.name);
    if (global == nullptr) {
      error(type.location, std::format("unknown type '{}'", type.name));
      return nullptr;
    }
    if (auto *decl = std::get_if<StructDecl *>(global)) {
      base = (*decl)->type;
    } else if (auto *decl = std::get_if<EnumDecl *>(global)) {
      base = (*decl)->type;
    } else {
      error(type.location,
            std::format("'{}' is a function, not a type", type.name));
      return nullptr;
    }
    break;
  }
  case TypeExpr::Kind::Array: {
    const Type *element =
        type.element != nullptr ? resolve_type(*type.element) : nullptr;
    if (element == nullptr) {
      return nullptr;
    }
    std::uint64_t length = 0;
    if (type.length) {
      IntLiteralValue literal = decode_int_literal(type.length->lexeme);
      if (literal.overflow || !literal.suffix.empty() || literal.value == 0) {
        error(type.length->location, "array length must be a positive integer");
        return nullptr;
      }
      length = literal.value;
    } else if (!allow_unsized || !type.prefixes.empty()) {
      error(type.location, "array type needs a length, as in '[T; N]'");
      return nullptr;
    }
    base = types_.array_of(element, length);
    break;
  }
  case TypeExpr::Kind::Fun: {
    std::vector<const Type *> params;
    for (const TypeExpr &param : type.params) {
      const Type *resolved = resolve_type(param);
      if (resolved == nullptr) {
        return nullptr;
      }
      params.push_back(resolved);
    }
    const Type *result = types_.void_type();
    if (type.result != nullptr) {
      result = resolve_type(*type.result);
      if (result == nullptr) {
        return nullptr;
      }
    }
    base = types_.fun_type(std::move(params), result);
    break;
  }
  }
  if (base == nullptr) {
    return nullptr;
  }

  for (auto it = type.prefixes.rbegin(); it != type.prefixes.rend(); ++it) {
    if (*it == TokenKind::KwRef) {
      base = types_.ref_to(base, false);
      continue;
    }
    if (!base->is_ref() || base->nullable) {
      error(type.location, "'opt' must be followed by 'ref'");
      return nullptr;
    }
    base = types_.ref_to(base->element, true);
  }
  return base;
}

bool Sema::check_block(Block &block) {
  push_scope();
  bool returns = false;
  for (Stmt &stmt : block.items) {
    if (check_stmt(stmt)) {
      returns = true;
    }
  }
  pop_scope();
  return returns;
}

bool Sema::check_stmt(Stmt &stmt) {
  return std::visit([&](auto &node) { return check_stmt(stmt, node); },
                    stmt.data);
}

// let: type from the annotation, the initializer or both
bool Sema::check_stmt(Stmt &, Stmt::Let &node) {
  const Type *annotated = nullptr;
  if (node.type) {
    annotated = resolve_type(*node.type, node.init.has_value());
  }

  const Type *type = annotated;
  if (node.init) {
    const Type *init = check_expr(*node.init, annotated);
    if (annotated != nullptr && annotated->is_array() &&
        annotated->length == 0) {
      type = nullptr;
      if (init != nullptr && init->is_array() &&
          init->element == annotated->element) {
        type = init;
      } else if (init != nullptr) {
        error(node.init->location,
              std::format("expected an array of {}, found {}",
                          to_string(annotated->element), to_string(init)));
      }
    } else if (annotated != nullptr) {
      require(*node.init, annotated);
    } else if (!node.type) {
      type = init;
      if (init != nullptr && init->is_void()) {
        error(node.init->location, "expression has no value");
        type = nullptr;
      } else if (init != nullptr && init->is_nil()) {
        error(node.init->location,
              "cannot infer the type of 'nil'; add a type annotation");
        type = nullptr;
      }
    }
  } else if (!node.type) {
    error(node.var.location,
          std::format("'{}' needs a type annotation or an initializer",
                      node.var.name));
  }

  node.var.type = type;
  declare_variable(node.var);
  return false;
}

bool Sema::check_stmt(Stmt &, Stmt::If &node) {
  check_condition(node.cond);
  bool returns = check_block(*node.then_block);
  for (Stmt::ElseIf &elif : node.elifs) {
    check_condition(elif.cond);
    returns = check_block(*elif.body) && returns;
  }
  if (node.else_block == nullptr) {
    return false;
  }
  return check_block(*node.else_block) && returns;
}

bool Sema::check_stmt(Stmt &, Stmt::Loop &node) {
  if (node.until) {
    check_condition(*node.until);
  }
  auto &loops = functions_.back().loops;
  loops.emplace_back();
  check_block(*node.body);
  bool has_break = loops.back().has_break;
  loops.pop_back();
  return !node.until && !has_break;
}

// an arm value has to fit the scrutinee and appear only once
bool Sema::check_match_arm(Stmt::MatchArm &arm, const Type *scrutinee) {
  const Token &pattern = arm.pattern;
  if (pattern.kind == TokenKind::Identifier && pattern.lexeme == "_") {
    arm.is_default = true;
    return true;
  }
  if (scrutinee == nullptr) {
    return false;
  }
  if (scrutinee->is_enum()) {
    auto it = std::ranges::find(scrutinee->variants, pattern.lexeme);
    if (pattern.kind != TokenKind::Identifier ||
        it == scrutinee->variants.end()) {
      error(pattern.location, std::format("'{}' is not a variant of enum '{}'",
                                          pattern.lexeme, scrutinee->name));
      return false;
    }
    arm.value = static_cast<std::uint64_t>(it - scrutinee->variants.begin());
    return true;
  }
  if (pattern.kind == TokenKind::CharLiteral) {
    arm.value = decode_char_literal(pattern.lexeme);
    return true;
  }
  if (pattern.kind != TokenKind::IntLiteral) {
    error(pattern.location, "expected an integer or character pattern, or '_'");
    return false;
  }
  IntLiteralValue literal = decode_int_literal(pattern.lexeme);
  if (literal.overflow || literal.value > max_int_value(scrutinee)) {
    error(pattern.location, std::format("pattern {} is out of range for {}",
                                        pattern.lexeme, to_string(scrutinee)));
    return false;
  }
  arm.value = literal.value;
  return true;
}

// match on ints or enums, enums without _ must list every variant
bool Sema::check_stmt(Stmt &stmt, Stmt::Match &node) {
  const Type *type = check_expr(node.scrutinee);
  if (type != nullptr && !type->is_enum() && !type->is_int()) {
    error(node.scrutinee.location,
          std::format("cannot match on a value of type {}", to_string(type)));
    type = nullptr;
  }

  std::unordered_set<std::uint64_t> seen;
  bool has_default = false;
  bool returns = !node.arms.empty();
  for (Stmt::MatchArm &arm : node.arms) {
    if (check_match_arm(arm, type)) {
      bool duplicate = arm.is_default ? std::exchange(has_default, true)
                                      : !seen.insert(arm.value).second;
      if (duplicate) {
        error(arm.pattern.location,
              std::format("duplicate match arm '{}'", arm.pattern.lexeme));
      }
    }
    returns = check_block(*arm.body) && returns;
  }

  bool exhaustive = has_default;
  if (type != nullptr && type->is_enum() && !has_default) {
    std::vector<std::string> missing;
    for (std::size_t i = 0; i < type->variants.size(); ++i) {
      if (!seen.contains(i)) {
        missing.push_back(type->variants[i]);
      }
    }
    if (missing.empty()) {
      exhaustive = true;
    } else {
      error(stmt.location,
            std::format("match on '{}' is not exhaustive; missing {}",
                        type->name, quoted_list(missing)));
    }
  }
  return exhaustive && returns;
}

bool Sema::check_stmt(Stmt &stmt, Stmt::Return &node) {
  const Type *result = functions_.back().result;
  bool returns_value = result != nullptr && !result->is_void();
  if (node.value) {
    const Type *type =
        check_expr(*node.value, returns_value ? result : nullptr);
    if (returns_value) {
      require(*node.value, result);
    } else if (result != nullptr && type != nullptr) {
      error(node.value->location, "this function does not return a value");
    }
  } else if (returns_value) {
    error(stmt.location,
          std::format("expected a return value of type {}", to_string(result)));
  }
  return true;
}

bool Sema::check_stmt(Stmt &stmt, Stmt::Break &) {
  auto &loops = functions_.back().loops;
  if (loops.empty()) {
    error(stmt.location, "'break' outside of a loop");
    return false;
  }
  loops.back().has_break = true;
  return false;
}

bool Sema::check_stmt(Stmt &stmt, Stmt::Continue &) {
  if (functions_.back().loops.empty()) {
    error(stmt.location, "'continue' outside of a loop");
  }
  return false;
}

bool Sema::check_stmt(Stmt &, Stmt::Nested &node) {
  return check_block(*node.block);
}

bool Sema::check_stmt(Stmt &, Stmt::Free &node) {
  const Type *type = check_expr(node.pointer);
  if (type != nullptr && !type->is_ref()) {
    error(node.pointer.location,
          std::format("'free' expects a reference, found {}", to_string(type)));
  }
  return false;
}

bool Sema::check_stmt(Stmt &, Stmt::ExprStmt &node) {
  check_expr(node.expr);
  const auto *name = std::get_if<Expr::Name>(&node.expr.data);
  if (name != nullptr &&
      std::holds_alternative<const FunDecl *>(name->target)) {
    error(node.expr.location, std::format("'{}' is not called; write '{}()'",
                                          name->name, name->name));
  }
  return false;
}

void Sema::check_condition(Expr &expr) {
  const Type *type = check_expr(expr, types_.bool_type());
  if (type != nullptr && !type->is_bool()) {
    error(expr.location,
          std::format("condition must be bool, found {}", to_string(type)));
  }
}

void Sema::push_scope() { scopes_.emplace_back(); }

void Sema::pop_scope() { scopes_.pop_back(); }

void Sema::declare_variable(Variable &var) {
  if (!var.name.empty()) {
    scopes_.back()[var.name] = &var;
  }
}

bool Sema::is_shadowed(const std::string &name) const {
  return std::ranges::any_of(
      scopes_, [&](const auto &scope) { return scope.contains(name); });
}

const Sema::Global *Sema::find_global(const std::string &name) const {
  auto it = globals_.find(name);
  return it == globals_.end() ? nullptr : &it->second;
}

Expr::Name::Target Sema::lookup(const std::string &name,
                                SourceLocation location) {
  for (std::size_t i = scopes_.size(); i-- > 0;) {
    auto it = scopes_[i].find(name);
    if (it == scopes_[i].end()) {
      continue;
    }
    if (i < functions_.back().scope_base) {
      error(location,
            std::format("lambda cannot capture local variable '{}'", name));
      return std::monostate{};
    }
    return it->second;
  }
  if (const Global *global = find_global(name)) {
    if (auto *fun = std::get_if<FunDecl *>(global)) {
      return static_cast<const FunDecl *>(*fun);
    }
    if (auto *decl = std::get_if<EnumDecl *>(global)) {
      return static_cast<const EnumDecl *>(*decl);
    }
    error(location, std::format("'{}' is a type, not a value", name));
    return std::monostate{};
  }
  if (auto builtin = builtin_named(name)) {
    return *builtin;
  }
  error(location, std::format("unknown name '{}'", name));
  return std::monostate{};
}

void Sema::error(SourceLocation location, std::string message) {
  errors_.push_back(Diagnostic{
      .filename = filename_,
      .location = location,
      .message = std::move(message),
  });
}

} // namespace xiaoyu
