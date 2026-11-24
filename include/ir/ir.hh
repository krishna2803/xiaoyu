// a small copy of llvm's ir so the riscv backend doesn't need llvm.
// only covers what the generator prints, no vectors or constant exprs

#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace xiaoyu::ir {

// the kinds of ir types, same set llvm has minus vectors
enum class TypeKind {
  Void,
  Int,
  Float,
  Double,
  Ptr,
  Label,
  Array,
  Struct,
  Fun
};

// one ir type, fields only matter for the kinds that use them
struct Type {
  TypeKind kind = TypeKind::Void;
  unsigned bits = 0;

  const Type *element = nullptr;
  std::uint64_t length = 0;

  std::string name;
  std::vector<const Type *> fields;
  bool opaque = false;

  const Type *result = nullptr;
  std::vector<const Type *> params;
  bool variadic = false;

  bool is_void() const { return kind == TypeKind::Void; }
  bool is_int() const { return kind == TypeKind::Int; }
  bool is_fp() const {
    return kind == TypeKind::Float || kind == TypeKind::Double;
  }
  bool is_ptr() const { return kind == TypeKind::Ptr; }
  bool is_array() const { return kind == TypeKind::Array; }
  bool is_struct() const { return kind == TypeKind::Struct; }
  bool is_fun() const { return kind == TypeKind::Fun; }
  bool is_aggregate() const { return is_array() || is_struct(); }
};

// owns every type and hands out the same pointer for the same type
class TypeTable {
public:
  TypeTable();

  TypeTable(const TypeTable &) = delete;
  TypeTable &operator=(const TypeTable &) = delete;

  const Type *void_type() const { return void_; }
  const Type *ptr_type() const { return ptr_; }
  const Type *label_type() const { return label_; }
  const Type *float_type() const { return float_; }
  const Type *double_type() const { return double_; }
  const Type *int_type(unsigned bits);
  const Type *array_of(const Type *element, std::uint64_t length);
  const Type *literal_struct(std::vector<const Type *> fields);
  const Type *fun_type(const Type *result, std::vector<const Type *> params,
                       bool variadic);

  // named structs can be used before their body shows up in the file
  Type *named_struct(const std::string &name);
  const std::map<std::string, Type *> &named_structs() const { return named_; }

private:
  Type *make(Type type);

  std::deque<Type> storage_;
  const Type *void_ = nullptr;
  const Type *ptr_ = nullptr;
  const Type *label_ = nullptr;
  const Type *float_ = nullptr;
  const Type *double_ = nullptr;
  std::map<unsigned, const Type *> ints_;
  std::map<std::pair<const Type *, std::uint64_t>, const Type *> arrays_;
  std::map<std::vector<const Type *>, const Type *> structs_;
  std::map<std::pair<const Type *, std::vector<const Type *>>, const Type *>
      funs_[2];
  std::map<std::string, Type *> named_;
};

// sizes for rv64 (lp64), same numbers as the riscv64 datalayout string
std::uint64_t size_of(const Type *type);
std::uint64_t align_of(const Type *type);
std::uint64_t field_offset(const Type *type, unsigned index);
const Type *element_at(const Type *type, unsigned index);

struct BasicBlock;
struct Function;
struct Module;

// what a Value really is, used instead of dynamic_cast
enum class ValueKind {
  Argument,
  Instruction,
  Global,
  Function,
  Int,
  Float,
  Null,
  Undef,
  Zero,
  Aggregate,
  Bytes,
};

// base of everything an instruction can use as an operand
struct Value {
  Value(ValueKind kind, const Type *type, std::string name = {})
      : kind(kind), type(type), name(std::move(name)) {}
  virtual ~Value() = default;

  Value(const Value &) = delete;
  Value &operator=(const Value &) = delete;

  ValueKind kind;
  const Type *type;
  std::string name;

  bool is_constant() const { return kind >= ValueKind::Int; }
};

// one struct for every constant kind, the kind says which fields matter
struct Constant : Value {
  using Value::Value;

  std::uint64_t int_value = 0;
  double float_value = 0.0;
  std::vector<Value *> elements;
  std::string bytes;
};

// a function parameter
struct Argument : Value {
  Argument(const Type *type, std::string name, unsigned index)
      : Value(ValueKind::Argument, type, std::move(name)), index(index) {}

  unsigned index;
};

// every instruction the reader, passes and backend know about
enum class Opcode {
  Alloca,
  Load,
  Store,
  GetElementPtr,

  Add,
  Sub,
  Mul,
  SDiv,
  UDiv,
  SRem,
  URem,
  And,
  Or,
  Xor,
  Shl,
  LShr,
  AShr,
  FAdd,
  FSub,
  FMul,
  FDiv,
  FRem,
  FNeg,

  ICmp,
  FCmp,

  Trunc,
  ZExt,
  SExt,
  FPTrunc,
  FPExt,
  FPToSI,
  FPToUI,
  SIToFP,
  UIToFP,
  PtrToInt,
  IntToPtr,
  BitCast,

  Select,
  Phi,
  Call,
  ExtractValue,
  InsertValue,

  Ret,
  Br,
  CondBr,
  Switch,
  Unreachable,
};

// icmp and fcmp predicates, the F ones are the unordered float versions
enum class Predicate {
  Eq,
  Ne,
  Ugt,
  Uge,
  Ult,
  Ule,
  Sgt,
  Sge,
  Slt,
  Sle,
  False,
  Oeq,
  Ogt,
  Oge,
  Olt,
  Ole,
  One,
  Ord,
  Ueq,
  FUgt,
  FUge,
  FUlt,
  FUle,
  Une,
  Uno,
  True,
};

// operand layout per opcode:
//   alloca          allocated = element type, no operands
//   load            {pointer}
//   store           {value, pointer}
//   getelementptr   allocated = source type, {base, index...}
//   binary, cmp     {lhs, rhs}
//   fneg, casts     {value}
//   select          {cond, if_true, if_false}
//   phi             operands[i] comes from targets[i]
//   call            allocated = function type, {callee, args...}
//   extractvalue    {aggregate} + indices
//   insertvalue     {aggregate, element} + indices
//   ret             {} or {value}
//   br              targets {dest}
//   condbr          {cond}, targets {if_true, if_false}
//   switch          {value, case...}, targets {default, case dest...}
struct Instruction : Value {
  Instruction(Opcode opcode, const Type *type, std::string name = {})
      : Value(ValueKind::Instruction, type, std::move(name)), opcode(opcode) {}

  Opcode opcode;
  std::vector<Value *> operands;
  std::vector<BasicBlock *> targets;
  std::vector<unsigned> indices;
  const Type *allocated = nullptr;
  Predicate predicate = Predicate::Eq;
  BasicBlock *parent = nullptr;

  bool is_terminator() const { return opcode >= Opcode::Ret; }
};

// a list of instructions ending in a terminator
struct BasicBlock {
  std::string name;
  std::vector<std::unique_ptr<Instruction>> instructions;
  Function *parent = nullptr;

  const Instruction *terminator() const;
};

// a defined or declared function
struct Function : Value {
  Function(const Type *ptr, std::string name)
      : Value(ValueKind::Function, ptr, std::move(name)) {}

  const Type *signature = nullptr;
  bool internal = false;
  bool declaration = true;
  std::vector<std::unique_ptr<Argument>> args;
  std::vector<std::unique_ptr<BasicBlock>> blocks;
  Module *parent = nullptr;
};

// a global variable or constant
struct Global : Value {
  Global(const Type *ptr, std::string name)
      : Value(ValueKind::Global, ptr, std::move(name)) {}

  const Type *value_type = nullptr;
  Value *init = nullptr;
  bool constant = false;
  bool internal = false;
  bool is_private = false;
  std::uint64_t align = 0;
};

// a whole .ll file
struct Module {
  std::string source_filename;
  std::string triple;
  std::string datalayout;
  TypeTable types;
  std::vector<std::unique_ptr<Global>> globals;
  std::vector<std::unique_ptr<Function>> functions;
  std::vector<std::unique_ptr<Constant>> constants;

  // scalar constants are shared so passes can compare them by pointer,
  // aggregates and strings always get a new one
  Constant *constant(ValueKind kind, const Type *type);
  Constant *int_constant(const Type *type, std::uint64_t value);
  Constant *float_constant(const Type *type, double value);

private:
  Constant *make(ValueKind kind, const Type *type);

  std::map<std::tuple<ValueKind, const Type *, std::uint64_t>, Constant *>
      interned_;
};

// sign extends the low `bits` bits, which is how int constants are kept
std::int64_t sign_extend(std::uint64_t value, unsigned bits);

// points every operand in `function` that is `from` at `to` instead
void replace_uses(Function &function, const Value *from, Value *to);

} // namespace xiaoyu::ir
