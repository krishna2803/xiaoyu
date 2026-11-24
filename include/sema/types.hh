// semantic types

#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace xiaoyu {

// kinds of xiaoyu types
enum class TypeKind {
  Void,
  Bool,
  Int,
  Float,
  Nil,
  Array,
  Ref,
  Fun,
  Struct,
  Enum
};

enum class IntKind { I8, I16, I32, I64, Isize, U8, U16, U32, U64, Usize, Byte };

struct Type;

// one struct field with its resolved type
struct StructField {
  std::string name;
  const Type *type = nullptr;
};

// one xiaoyu type, fields only matter for the kinds that use them
struct Type {
  TypeKind kind = TypeKind::Void;

  IntKind int_kind = IntKind::I32;
  unsigned bits = 0;
  bool is_signed = false;

  const Type *element = nullptr;
  std::uint64_t length = 0;
  bool nullable = false;

  std::vector<const Type *> params;
  const Type *result = nullptr;

  std::string name;
  std::vector<StructField> fields;
  std::vector<std::string> variants;

  bool is_void() const { return kind == TypeKind::Void; }
  bool is_bool() const { return kind == TypeKind::Bool; }
  bool is_int() const { return kind == TypeKind::Int; }
  bool is_float() const { return kind == TypeKind::Float; }
  bool is_numeric() const { return is_int() || is_float(); }
  bool is_byte() const { return is_int() && int_kind == IntKind::Byte; }
  bool is_nil() const { return kind == TypeKind::Nil; }
  bool is_array() const { return kind == TypeKind::Array; }
  bool is_ref() const { return kind == TypeKind::Ref; }
  bool is_fun() const { return kind == TypeKind::Fun; }
  bool is_struct() const { return kind == TypeKind::Struct; }
  bool is_enum() const { return kind == TypeKind::Enum; }
};

// owns every type, the same type always comes back as the same pointer
class TypeContext {
public:
  explicit TypeContext(unsigned pointer_bits);

  TypeContext(const TypeContext &) = delete;
  TypeContext &operator=(const TypeContext &) = delete;

  unsigned pointer_bits() const { return pointer_bits_; }

  const Type *void_type() const { return void_; }
  const Type *bool_type() const { return bool_; }
  const Type *nil_type() const { return nil_; }
  const Type *int_type(IntKind kind) const;
  const Type *float_type(unsigned bits) const;
  const Type *size_type() const { return int_type(IntKind::Usize); }

  const Type *array_of(const Type *element, std::uint64_t length);
  const Type *ref_to(const Type *pointee, bool nullable);
  const Type *fun_type(std::vector<const Type *> params, const Type *result);
  Type *new_struct(std::string name);
  Type *new_enum(std::string name);

private:
  Type *make(Type type);

  unsigned pointer_bits_;
  std::deque<Type> storage_;
  const Type *void_ = nullptr;
  const Type *bool_ = nullptr;
  const Type *nil_ = nullptr;
  const Type *f32_ = nullptr;
  const Type *f64_ = nullptr;
  std::array<const Type *, 11> ints_{};
  std::map<std::pair<const Type *, std::uint64_t>, const Type *> arrays_;
  std::map<std::pair<const Type *, bool>, const Type *> refs_;
  std::map<std::pair<std::vector<const Type *>, const Type *>, const Type *>
      funs_;
};

std::string to_string(const Type *type);

std::uint64_t max_int_value(const Type *type);

} // namespace xiaoyu
