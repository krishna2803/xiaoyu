// type table and the rv64 layout rules. sizes are hardcoded for lp64,
// rv32 would need the datalayout string

#include "ir/ir.hh"

#include <algorithm>
#include <bit>

namespace xiaoyu::ir {

namespace {

Type basic(TypeKind kind, unsigned bits = 0) {
  Type type;
  type.kind = kind;
  type.bits = bits;
  return type;
}

} // namespace

TypeTable::TypeTable() {
  void_ = make(basic(TypeKind::Void));
  ptr_ = make(basic(TypeKind::Ptr));
  label_ = make(basic(TypeKind::Label));
  float_ = make(basic(TypeKind::Float, 32));
  double_ = make(basic(TypeKind::Double, 64));
}

Type *TypeTable::make(Type type) {
  return &storage_.emplace_back(std::move(type));
}

const Type *TypeTable::int_type(unsigned bits) {
  auto [it, inserted] = ints_.try_emplace(bits, nullptr);
  if (inserted) {
    it->second = make(basic(TypeKind::Int, bits));
  }
  return it->second;
}

const Type *TypeTable::array_of(const Type *element, std::uint64_t length) {
  auto [it, inserted] = arrays_.try_emplace({element, length}, nullptr);
  if (inserted) {
    Type type = basic(TypeKind::Array);
    type.element = element;
    type.length = length;
    it->second = make(std::move(type));
  }
  return it->second;
}

const Type *TypeTable::literal_struct(std::vector<const Type *> fields) {
  auto [it, inserted] = structs_.try_emplace(fields, nullptr);
  if (inserted) {
    Type type = basic(TypeKind::Struct);
    type.fields = std::move(fields);
    it->second = make(std::move(type));
  }
  return it->second;
}

const Type *TypeTable::fun_type(const Type *result,
                                std::vector<const Type *> params,
                                bool variadic) {
  auto &cache = funs_[variadic ? 1 : 0];
  auto [it, inserted] = cache.try_emplace({result, params}, nullptr);
  if (inserted) {
    Type type = basic(TypeKind::Fun);
    type.result = result;
    type.params = std::move(params);
    type.variadic = variadic;
    it->second = make(std::move(type));
  }
  return it->second;
}

Type *TypeTable::named_struct(const std::string &name) {
  auto [it, inserted] = named_.try_emplace(name, nullptr);
  if (inserted) {
    Type type = basic(TypeKind::Struct);
    type.name = name;
    type.opaque = true;
    it->second = make(std::move(type));
  }
  return it->second;
}

// alignment of a type on rv64
std::uint64_t align_of(const Type *type) {
  switch (type->kind) {
  case TypeKind::Int:
    if (type->bits <= 8) {
      return 1;
    }
    if (type->bits <= 16) {
      return 2;
    }
    if (type->bits <= 32) {
      return 4;
    }
    return type->bits <= 64 ? 8 : 16;
  case TypeKind::Float:
    return 4;
  case TypeKind::Double:
  case TypeKind::Ptr:
    return 8;
  case TypeKind::Array:
    return align_of(type->element);
  case TypeKind::Struct: {
    std::uint64_t align = 1;
    for (const Type *field : type->fields) {
      align = std::max(align, align_of(field));
    }
    return align;
  }
  case TypeKind::Void:
  case TypeKind::Label:
  case TypeKind::Fun:
    return 1;
  }
  return 1;
}

namespace {

std::uint64_t align_to(std::uint64_t value, std::uint64_t align) {
  return (value + align - 1) / align * align;
}

} // namespace

std::uint64_t size_of(const Type *type) {
  switch (type->kind) {
  case TypeKind::Int:
  case TypeKind::Float:
  case TypeKind::Double:
  case TypeKind::Ptr:
    return align_of(type);
  case TypeKind::Array:
    return type->length * size_of(type->element);
  case TypeKind::Struct: {
    std::uint64_t size = 0;
    for (const Type *field : type->fields) {
      size = align_to(size, align_of(field)) + size_of(field);
    }
    return align_to(size, align_of(type));
  }
  case TypeKind::Void:
  case TypeKind::Label:
  case TypeKind::Fun:
    return 0;
  }
  return 0;
}

std::uint64_t field_offset(const Type *type, unsigned index) {
  if (type->is_array()) {
    return index * size_of(type->element);
  }
  std::uint64_t offset = 0;
  for (unsigned i = 0; i < index; ++i) {
    offset =
        align_to(offset, align_of(type->fields[i])) + size_of(type->fields[i]);
  }
  return align_to(offset, align_of(type->fields[index]));
}

const Type *element_at(const Type *type, unsigned index) {
  return type->is_array() ? type->element : type->fields[index];
}

const Instruction *BasicBlock::terminator() const {
  if (instructions.empty() || !instructions.back()->is_terminator()) {
    return nullptr;
  }
  return instructions.back().get();
}

Constant *Module::make(ValueKind kind, const Type *type) {
  constants.push_back(std::make_unique<Constant>(kind, type));
  return constants.back().get();
}

Constant *Module::constant(ValueKind kind, const Type *type) {
  if (kind != ValueKind::Null && kind != ValueKind::Undef &&
      kind != ValueKind::Zero) {
    return make(kind, type);
  }
  Constant *&shared = interned_[{kind, type, 0}];
  if (shared == nullptr) {
    shared = make(kind, type);
  }
  return shared;
}

Constant *Module::int_constant(const Type *type, std::uint64_t value) {
  // i1 stays 0 or 1, every other width is kept sign extended
  std::uint64_t normal =
      type->bits == 1
          ? value & 1
          : static_cast<std::uint64_t>(sign_extend(value, type->bits));
  Constant *&shared = interned_[{ValueKind::Int, type, normal}];
  if (shared == nullptr) {
    shared = make(ValueKind::Int, type);
    shared->int_value = normal;
  }
  return shared;
}

Constant *Module::float_constant(const Type *type, double value) {
  // keyed on the bits, so 0.0 and -0.0 stay apart
  if (type->kind == TypeKind::Float) {
    value = static_cast<float>(value);
  }
  Constant *&shared =
      interned_[{ValueKind::Float, type, std::bit_cast<std::uint64_t>(value)}];
  if (shared == nullptr) {
    shared = make(ValueKind::Float, type);
    shared->float_value = value;
  }
  return shared;
}

std::int64_t sign_extend(std::uint64_t value, unsigned bits) {
  if (bits == 0 || bits >= 64) {
    return static_cast<std::int64_t>(value);
  }
  std::uint64_t sign = std::uint64_t{1} << (bits - 1);
  std::uint64_t mask = (std::uint64_t{1} << bits) - 1;
  value &= mask;
  return static_cast<std::int64_t>((value ^ sign) - sign);
}

void replace_uses(Function &function, const Value *from, Value *to) {
  for (const auto &block : function.blocks) {
    for (const auto &inst : block->instructions) {
      for (Value *&operand : inst->operands) {
        if (operand == from) {
          operand = to;
        }
      }
    }
  }
}

} // namespace xiaoyu::ir
