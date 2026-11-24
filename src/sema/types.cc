// type interning and the names used in error messages

#include "sema/types.hh"

#include <format>
#include <string>
#include <utility>

namespace xiaoyu {
namespace {

// name, width and signedness of each int kind
struct IntInfo {
  IntKind kind;
  const char *name;
  unsigned bits;
  bool is_signed;
};

constexpr std::array<IntInfo, 11> kIntInfo{{
    {IntKind::I8, "i8", 8, true},
    {IntKind::I16, "i16", 16, true},
    {IntKind::I32, "i32", 32, true},
    {IntKind::I64, "i64", 64, true},
    {IntKind::Isize, "isize", 0, true},
    {IntKind::U8, "u8", 8, false},
    {IntKind::U16, "u16", 16, false},
    {IntKind::U32, "u32", 32, false},
    {IntKind::U64, "u64", 64, false},
    {IntKind::Usize, "usize", 0, false},
    {IntKind::Byte, "byte", 8, false},
}};

const IntInfo &int_info(IntKind kind) {
  return kIntInfo[static_cast<std::size_t>(kind)];
}

Type type_of_kind(TypeKind kind) {
  Type type;
  type.kind = kind;
  return type;
}

} // namespace

TypeContext::TypeContext(unsigned pointer_bits) : pointer_bits_(pointer_bits) {
  void_ = make(type_of_kind(TypeKind::Void));
  bool_ = make(type_of_kind(TypeKind::Bool));
  nil_ = make(type_of_kind(TypeKind::Nil));

  Type f32 = type_of_kind(TypeKind::Float);
  f32.bits = 32;
  f32_ = make(std::move(f32));
  Type f64 = type_of_kind(TypeKind::Float);
  f64.bits = 64;
  f64_ = make(std::move(f64));

  for (const IntInfo &info : kIntInfo) {
    Type type = type_of_kind(TypeKind::Int);
    type.int_kind = info.kind;
    type.bits = info.bits == 0 ? pointer_bits : info.bits;
    type.is_signed = info.is_signed;
    ints_[static_cast<std::size_t>(info.kind)] = make(std::move(type));
  }
}

Type *TypeContext::make(Type type) {
  storage_.push_back(std::move(type));
  return &storage_.back();
}

const Type *TypeContext::int_type(IntKind kind) const {
  return ints_[static_cast<std::size_t>(kind)];
}

const Type *TypeContext::float_type(unsigned bits) const {
  return bits == 64 ? f64_ : f32_;
}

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

const Type *TypeContext::ref_to(const Type *pointee, bool nullable) {
  auto [it, inserted] = refs_.try_emplace({pointee, nullable}, nullptr);
  if (inserted) {
    Type type = type_of_kind(TypeKind::Ref);
    type.element = pointee;
    type.nullable = nullable;
    it->second = make(std::move(type));
  }
  return it->second;
}

const Type *TypeContext::fun_type(std::vector<const Type *> params,
                                  const Type *result) {
  auto [it, inserted] = funs_.try_emplace({params, result}, nullptr);
  if (inserted) {
    Type type = type_of_kind(TypeKind::Fun);
    type.params = std::move(params);
    type.result = result;
    it->second = make(std::move(type));
  }
  return it->second;
}

Type *TypeContext::new_struct(std::string name) {
  Type type = type_of_kind(TypeKind::Struct);
  type.name = std::move(name);
  return make(std::move(type));
}

Type *TypeContext::new_enum(std::string name) {
  Type type = type_of_kind(TypeKind::Enum);
  type.name = std::move(name);
  return make(std::move(type));
}

std::uint64_t max_int_value(const Type *type) {
  unsigned bits = type->is_signed ? type->bits - 1 : type->bits;
  return bits >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1;
}

// a type the way error messages print it
std::string to_string(const Type *type) {
  if (type == nullptr) {
    return "<error>";
  }
  switch (type->kind) {
  case TypeKind::Void:
    return "void";
  case TypeKind::Bool:
    return "bool";
  case TypeKind::Int:
    return int_info(type->int_kind).name;
  case TypeKind::Float:
    return type->bits == 64 ? "f64" : "f32";
  case TypeKind::Nil:
    return "nil";
  case TypeKind::Array:
    if (type->length == 0) {
      return std::format("[{}]", to_string(type->element));
    }
    return std::format("[{}; {}]", to_string(type->element), type->length);
  case TypeKind::Ref:
    return std::format("{}ref {}", type->nullable ? "opt " : "",
                       to_string(type->element));
  case TypeKind::Fun: {
    std::string text = "fun(";
    for (std::size_t i = 0; i < type->params.size(); ++i) {
      if (i != 0) {
        text += ", ";
      }
      text += to_string(type->params[i]);
    }
    text += ')';
    if (!type->result->is_void()) {
      text += " -> " + to_string(type->result);
    }
    return text;
  }
  case TypeKind::Struct:
  case TypeKind::Enum:
    return type->name;
  }
  return "<unknown>";
}

} // namespace xiaoyu
