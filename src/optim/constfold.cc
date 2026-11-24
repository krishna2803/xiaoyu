// constant folding plus the easy algebra (x + 0, x * 1, x - x)

#include "optim/constfold.hh"

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_set>
#include <vector>

namespace xiaoyu::optim {
namespace {

using ir::BasicBlock;
using ir::Constant;
using ir::Instruction;
using ir::Opcode;
using ir::Predicate;
using ir::Value;
using ir::ValueKind;

const Constant *as_int(const Value *value) {
  return value->kind == ValueKind::Int ? static_cast<const Constant *>(value)
                                       : nullptr;
}

const Constant *as_float(const Value *value) {
  return value->kind == ValueKind::Float ? static_cast<const Constant *>(value)
                                         : nullptr;
}

bool is_float32(const ir::Type *type) {
  return type->kind == ir::TypeKind::Float;
}

std::uint64_t mask(unsigned bits) {
  return bits >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1;
}

// constants are stored sign extended, these give the two ways to read them
std::uint64_t unsigned_value(const Constant *c) {
  return c->int_value & mask(c->type->bits);
}

std::int64_t signed_value(const Constant *c) {
  return ir::sign_extend(c->int_value, c->type->bits);
}

bool is_constant_like(const Value *value) {
  return value->is_constant() || value->kind == ValueKind::Global ||
         value->kind == ValueKind::Function;
}

// trims phi entries in `target` coming from `from` down to `keep`. one
// entry per edge, so two switch cases to the same block means two
void trim_phi_entries(BasicBlock *target, const BasicBlock *from,
                      std::size_t keep) {
  for (const auto &inst : target->instructions) {
    if (inst->opcode != Opcode::Phi) {
      return;
    }
    std::size_t seen = 0;
    for (std::size_t i = 0; i < inst->targets.size();) {
      if (inst->targets[i] == from && ++seen > keep) {
        inst->targets.erase(inst->targets.begin() +
                            static_cast<std::ptrdiff_t>(i));
        inst->operands.erase(inst->operands.begin() +
                             static_cast<std::ptrdiff_t>(i));
      } else {
        ++i;
      }
    }
  }
}

// checks every instruction for a result that is already known (an add
// of two constants, x * 0, a phi with one value), points the uses at it
// and drops the instruction. branches on constants become jumps and dce
// cleans up the other side. repeats until a sweep finds nothing. anything
// that can't be reproduced exactly at runtime is left alone: division by
// zero, big shifts, NaN results (x86 and riscv disagree on NaN bits) and
// float to int overflow
class Folder {
public:
  explicit Folder(ir::Function &function)
      : function_(function), module_(*function.parent) {}

  bool run();

private:
  Value *fold(const Instruction &inst);
  Value *fold_int_binary(const Instruction &inst);
  Value *fold_int_identity(const Instruction &inst);
  Value *fold_float_binary(const Instruction &inst);
  Value *fold_icmp(const Instruction &inst);
  Value *fold_fcmp(const Instruction &inst);
  Value *fold_cast(const Instruction &inst);
  Value *fold_phi(const Instruction &inst);
  Value *fold_extract(const Instruction &inst);
  Value *fold_insert(const Instruction &inst);
  bool fold_branch(BasicBlock &block);

  Constant *int_constant(const ir::Type *type, std::uint64_t value);
  Constant *float_constant(const ir::Type *type, double value);
  Constant *zero(const ir::Type *type);
  Value *element(Value *aggregate, unsigned index);
  void compute_reachable();

  ir::Function &function_;
  ir::Module &module_;
  std::unordered_set<const BasicBlock *> reachable_;
};

Constant *Folder::int_constant(const ir::Type *type, std::uint64_t value) {
  return module_.int_constant(type, value);
}

Constant *Folder::float_constant(const ir::Type *type, double value) {
  return module_.float_constant(type, value);
}

Constant *Folder::zero(const ir::Type *type) {
  if (type->is_int()) {
    return int_constant(type, 0);
  }
  if (type->is_fp()) {
    return float_constant(type, 0.0);
  }
  if (type->is_ptr()) {
    return module_.constant(ValueKind::Null, type);
  }
  return module_.constant(ValueKind::Zero, type);
}

void Folder::compute_reachable() {
  reachable_.clear();
  std::vector<const BasicBlock *> work{function_.blocks.front().get()};
  while (!work.empty()) {
    const BasicBlock *block = work.back();
    work.pop_back();
    if (!reachable_.insert(block).second) {
      continue;
    }
    if (const Instruction *terminator = block->terminator()) {
      work.insert(work.end(), terminator->targets.begin(),
                  terminator->targets.end());
    }
  }
}

// two int constants in, one int constant out, unless it would be undefined
Value *Folder::fold_int_binary(const Instruction &inst) {
  const Constant *a = as_int(inst.operands[0]);
  const Constant *b = as_int(inst.operands[1]);
  if (a == nullptr || b == nullptr) {
    return fold_int_identity(inst);
  }
  unsigned bits = inst.type->bits;
  std::uint64_t ua = unsigned_value(a);
  std::uint64_t ub = unsigned_value(b);
  std::int64_t sa = signed_value(a);
  std::int64_t sb = signed_value(b);
  std::int64_t smin = ir::sign_extend(std::uint64_t{1} << (bits - 1), bits);
  switch (inst.opcode) {
  case Opcode::Add:
    return int_constant(inst.type, ua + ub);
  case Opcode::Sub:
    return int_constant(inst.type, ua - ub);
  case Opcode::Mul:
    return int_constant(inst.type, ua * ub);
  case Opcode::And:
    return int_constant(inst.type, ua & ub);
  case Opcode::Or:
    return int_constant(inst.type, ua | ub);
  case Opcode::Xor:
    return int_constant(inst.type, ua ^ ub);
  case Opcode::Shl:
    return ub < bits ? int_constant(inst.type, ua << ub) : nullptr;
  case Opcode::LShr:
    return ub < bits ? int_constant(inst.type, ua >> ub) : nullptr;
  case Opcode::AShr:
    return ub < bits
               ? int_constant(inst.type, static_cast<std::uint64_t>(sa >> ub))
               : nullptr;
  case Opcode::UDiv:
    return ub != 0 ? int_constant(inst.type, ua / ub) : nullptr;
  case Opcode::URem:
    return ub != 0 ? int_constant(inst.type, ua % ub) : nullptr;
  case Opcode::SDiv:
  case Opcode::SRem: {
    if (sb == 0 || (sa == smin && sb == -1)) {
      return nullptr;
    }
    std::int64_t result = inst.opcode == Opcode::SDiv ? sa / sb : sa % sb;
    return int_constant(inst.type, static_cast<std::uint64_t>(result));
  }
  default:
    return nullptr;
  }
}

// x + 0, x * 1, x * 0, x - x and friends
Value *Folder::fold_int_identity(const Instruction &inst) {
  Value *lhs = inst.operands[0];
  Value *rhs = inst.operands[1];
  const Constant *a = as_int(lhs);
  const Constant *b = as_int(rhs);
  std::uint64_t all = mask(inst.type->bits);
  auto is = [&](const Constant *c, std::uint64_t value) {
    return c != nullptr && unsigned_value(c) == value;
  };
  switch (inst.opcode) {
  case Opcode::Add:
    if (is(b, 0)) {
      return lhs;
    }
    return is(a, 0) ? rhs : nullptr;
  case Opcode::Sub:
    if (is(b, 0)) {
      return lhs;
    }
    return lhs == rhs ? zero(inst.type) : nullptr;
  case Opcode::Mul:
    if (is(a, 0) || is(b, 0)) {
      return zero(inst.type);
    }
    if (is(b, 1)) {
      return lhs;
    }
    return is(a, 1) ? rhs : nullptr;
  case Opcode::And:
    if (is(a, 0) || is(b, 0)) {
      return zero(inst.type);
    }
    if (is(b, all) || lhs == rhs) {
      return lhs;
    }
    return is(a, all) ? rhs : nullptr;
  case Opcode::Or:
    if (is(a, all) || is(b, all)) {
      return int_constant(inst.type, all);
    }
    if (is(b, 0) || lhs == rhs) {
      return lhs;
    }
    return is(a, 0) ? rhs : nullptr;
  case Opcode::Xor:
    if (lhs == rhs) {
      return zero(inst.type);
    }
    if (is(b, 0)) {
      return lhs;
    }
    return is(a, 0) ? rhs : nullptr;
  case Opcode::Shl:
  case Opcode::LShr:
  case Opcode::AShr:
    if (is(b, 0)) {
      return lhs;
    }
    return is(a, 0) ? zero(inst.type) : nullptr;
  case Opcode::UDiv:
  case Opcode::SDiv:
    return is(b, 1) ? lhs : nullptr;
  case Opcode::URem:
  case Opcode::SRem:
    return is(b, 1) ? zero(inst.type) : nullptr;
  default:
    return nullptr;
  }
}

// float math on two constants, in the type's own precision
Value *Folder::fold_float_binary(const Instruction &inst) {
  const Constant *a = as_float(inst.operands[0]);
  const Constant *b =
      inst.opcode == Opcode::FNeg ? a : as_float(inst.operands[1]);
  if (a == nullptr || b == nullptr || std::isnan(a->float_value) ||
      std::isnan(b->float_value)) {
    return nullptr;
  }
  double result = 0.0;
  if (is_float32(inst.type)) {
    // f32 math rounds to f32 after every step, like the hardware
    auto x = static_cast<float>(a->float_value);
    auto y = static_cast<float>(b->float_value);
    switch (inst.opcode) {
    case Opcode::FAdd:
      result = x + y;
      break;
    case Opcode::FSub:
      result = x - y;
      break;
    case Opcode::FMul:
      result = x * y;
      break;
    case Opcode::FDiv:
      result = x / y;
      break;
    case Opcode::FRem:
      result = std::fmod(x, y);
      break;
    default:
      result = -x;
      break;
    }
  } else {
    double x = a->float_value;
    double y = b->float_value;
    switch (inst.opcode) {
    case Opcode::FAdd:
      result = x + y;
      break;
    case Opcode::FSub:
      result = x - y;
      break;
    case Opcode::FMul:
      result = x * y;
      break;
    case Opcode::FDiv:
      result = x / y;
      break;
    case Opcode::FRem:
      result = std::fmod(x, y);
      break;
    default:
      result = -x;
      break;
    }
  }
  return std::isnan(result) ? nullptr : float_constant(inst.type, result);
}

// icmp on constants, x == x, and globals compared with null
Value *Folder::fold_icmp(const Instruction &inst) {
  Value *lhs = inst.operands[0];
  Value *rhs = inst.operands[1];
  const ir::Type *i1 = inst.type;
  if (lhs == rhs && lhs->kind != ValueKind::Undef) {
    switch (inst.predicate) {
    case Predicate::Eq:
    case Predicate::Uge:
    case Predicate::Ule:
    case Predicate::Sge:
    case Predicate::Sle:
      return int_constant(i1, 1);
    default:
      return int_constant(i1, 0);
    }
  }
  // globals and functions are never null
  auto is_symbol = [](const Value *v) {
    return v->kind == ValueKind::Global || v->kind == ValueKind::Function;
  };
  bool null_vs_symbol = (lhs->kind == ValueKind::Null && is_symbol(rhs)) ||
                        (rhs->kind == ValueKind::Null && is_symbol(lhs));
  if (null_vs_symbol &&
      (inst.predicate == Predicate::Eq || inst.predicate == Predicate::Ne)) {
    return int_constant(i1, inst.predicate == Predicate::Ne ? 1 : 0);
  }
  if (lhs->kind == ValueKind::Null && rhs->kind == ValueKind::Null) {
    return int_constant(i1, inst.predicate == Predicate::Eq ? 1 : 0);
  }

  const Constant *a = as_int(lhs);
  const Constant *b = as_int(rhs);
  if (a == nullptr || b == nullptr) {
    return nullptr;
  }
  std::uint64_t ua = unsigned_value(a);
  std::uint64_t ub = unsigned_value(b);
  std::int64_t sa = signed_value(a);
  std::int64_t sb = signed_value(b);
  bool result = false;
  switch (inst.predicate) {
  case Predicate::Eq:
    result = ua == ub;
    break;
  case Predicate::Ne:
    result = ua != ub;
    break;
  case Predicate::Ugt:
    result = ua > ub;
    break;
  case Predicate::Uge:
    result = ua >= ub;
    break;
  case Predicate::Ult:
    result = ua < ub;
    break;
  case Predicate::Ule:
    result = ua <= ub;
    break;
  case Predicate::Sgt:
    result = sa > sb;
    break;
  case Predicate::Sge:
    result = sa >= sb;
    break;
  case Predicate::Slt:
    result = sa < sb;
    break;
  case Predicate::Sle:
    result = sa <= sb;
    break;
  default:
    return nullptr;
  }
  return int_constant(i1, result ? 1 : 0);
}

// fcmp on constants, NaN counts as unordered
Value *Folder::fold_fcmp(const Instruction &inst) {
  const Constant *a = as_float(inst.operands[0]);
  const Constant *b = as_float(inst.operands[1]);
  if (inst.predicate == Predicate::True || inst.predicate == Predicate::False) {
    return int_constant(inst.type, inst.predicate == Predicate::True ? 1 : 0);
  }
  if (a == nullptr || b == nullptr) {
    return nullptr;
  }
  double x = a->float_value;
  double y = b->float_value;
  bool unordered = std::isnan(x) || std::isnan(y);
  bool result = false;
  switch (inst.predicate) {
  case Predicate::Oeq:
    result = !unordered && x == y;
    break;
  case Predicate::Ogt:
    result = !unordered && x > y;
    break;
  case Predicate::Oge:
    result = !unordered && x >= y;
    break;
  case Predicate::Olt:
    result = !unordered && x < y;
    break;
  case Predicate::Ole:
    result = !unordered && x <= y;
    break;
  case Predicate::One:
    result = !unordered && x != y;
    break;
  case Predicate::Ord:
    result = !unordered;
    break;
  case Predicate::Ueq:
    result = unordered || x == y;
    break;
  case Predicate::FUgt:
    result = unordered || x > y;
    break;
  case Predicate::FUge:
    result = unordered || x >= y;
    break;
  case Predicate::FUlt:
    result = unordered || x < y;
    break;
  case Predicate::FUle:
    result = unordered || x <= y;
    break;
  case Predicate::Une:
    result = unordered || x != y;
    break;
  case Predicate::Uno:
    result = unordered;
    break;
  default:
    return nullptr;
  }
  return int_constant(inst.type, result ? 1 : 0);
}

// casts of int and float constants, skips anything out of range
Value *Folder::fold_cast(const Instruction &inst) {
  Value *value = inst.operands[0];
  const ir::Type *to = inst.type;
  if (inst.opcode == Opcode::BitCast && value->type == to) {
    return value;
  }
  if (inst.opcode == Opcode::PtrToInt && value->kind == ValueKind::Null) {
    return zero(to);
  }
  if (const Constant *c = as_int(value)) {
    switch (inst.opcode) {
    case Opcode::Trunc:
    case Opcode::ZExt:
      return int_constant(to, unsigned_value(c));
    case Opcode::SExt:
      return int_constant(to, static_cast<std::uint64_t>(signed_value(c)));
    case Opcode::SIToFP:
      return float_constant(to, is_float32(to)
                                    ? static_cast<float>(signed_value(c))
                                    : static_cast<double>(signed_value(c)));
    case Opcode::UIToFP:
      return float_constant(to, is_float32(to)
                                    ? static_cast<float>(unsigned_value(c))
                                    : static_cast<double>(unsigned_value(c)));
    case Opcode::IntToPtr:
      return unsigned_value(c) == 0 ? zero(to) : nullptr;
    case Opcode::BitCast:
      if (is_float32(to)) {
        return float_constant(
            to, std::bit_cast<float>(
                    static_cast<std::uint32_t>(unsigned_value(c))));
      }
      if (to->kind == ir::TypeKind::Double) {
        return float_constant(to, std::bit_cast<double>(unsigned_value(c)));
      }
      return nullptr;
    default:
      return nullptr;
    }
  }
  const Constant *c = as_float(value);
  if (c == nullptr || std::isnan(c->float_value)) {
    return nullptr;
  }
  double number = c->float_value;
  switch (inst.opcode) {
  case Opcode::FPExt:
  case Opcode::FPTrunc:
    return float_constant(to, number);
  case Opcode::FPToSI:
  case Opcode::FPToUI: {
    // poison in llvm but the hardware saturates, leave it for runtime
    double whole = std::trunc(number);
    unsigned bits = to->bits;
    bool is_signed = inst.opcode == Opcode::FPToSI;
    double low = is_signed ? -std::ldexp(1.0, static_cast<int>(bits) - 1) : 0.0;
    double high =
        std::ldexp(1.0, static_cast<int>(is_signed ? bits - 1 : bits));
    if (!(whole >= low && whole < high)) {
      return nullptr;
    }
    auto bits_of =
        is_signed ? static_cast<std::uint64_t>(static_cast<std::int64_t>(whole))
                  : static_cast<std::uint64_t>(whole);
    return int_constant(to, bits_of);
  }
  case Opcode::BitCast:
    if (is_float32(value->type) && to->is_int()) {
      return int_constant(
          to, std::bit_cast<std::uint32_t>(static_cast<float>(number)));
    }
    if (value->type->kind == ir::TypeKind::Double && to->is_int()) {
      return int_constant(to, std::bit_cast<std::uint64_t>(number));
    }
    return nullptr;
  default:
    return nullptr;
  }
}

// a phi whose edges all bring the same value is that value. only safe
// for an instruction when every edge is reachable
Value *Folder::fold_phi(const Instruction &inst) {
  Value *same = nullptr;
  for (std::size_t i = 0; i < inst.operands.size(); ++i) {
    Value *incoming = inst.operands[i];
    if (incoming == &inst) {
      continue;
    }
    if (same != nullptr && incoming != same) {
      return nullptr;
    }
    same = incoming;
  }
  if (same == nullptr) {
    return nullptr;
  }
  if (same->kind == ValueKind::Instruction) {
    if (!reachable_.contains(inst.parent)) {
      return nullptr;
    }
    for (const BasicBlock *from : inst.targets) {
      if (!reachable_.contains(from)) {
        return nullptr;
      }
    }
  }
  return same;
}

Value *Folder::element(Value *aggregate, unsigned index) {
  const ir::Type *type = ir::element_at(aggregate->type, index);
  switch (aggregate->kind) {
  case ValueKind::Aggregate:
    return static_cast<Constant *>(aggregate)->elements[index];
  case ValueKind::Zero:
    return zero(type);
  case ValueKind::Undef:
    return module_.constant(ValueKind::Undef, type);
  case ValueKind::Bytes:
    return int_constant(type,
                        static_cast<unsigned char>(
                            static_cast<Constant *>(aggregate)->bytes[index]));
  default:
    return nullptr;
  }
}

Value *Folder::fold_extract(const Instruction &inst) {
  Value *current = inst.operands[0];
  for (unsigned index : inst.indices) {
    current = element(current, index);
    if (current == nullptr) {
      return nullptr;
    }
  }
  return current;
}

Value *Folder::fold_insert(const Instruction &inst) {
  if (!is_constant_like(inst.operands[1])) {
    return nullptr;
  }
  // rebuilds the aggregate one level at a time down the index path
  auto rebuild = [&](auto &self, Value *base, std::size_t depth) -> Value * {
    if (depth == inst.indices.size()) {
      return inst.operands[1];
    }
    const ir::Type *type = base->type;
    std::size_t count = type->is_array() ? type->length : type->fields.size();
    Constant *result = module_.constant(ValueKind::Aggregate, type);
    for (unsigned i = 0; i < count; ++i) {
      Value *item = element(base, i);
      if (item == nullptr) {
        return nullptr;
      }
      if (i == inst.indices[depth]) {
        item = self(self, item, depth + 1);
        if (item == nullptr) {
          return nullptr;
        }
      }
      result->elements.push_back(item);
    }
    return result;
  };
  return rebuild(rebuild, inst.operands[0], 0);
}

// the known result of an instruction, or nullptr
Value *Folder::fold(const Instruction &inst) {
  switch (inst.opcode) {
  case Opcode::Add:
  case Opcode::Sub:
  case Opcode::Mul:
  case Opcode::SDiv:
  case Opcode::UDiv:
  case Opcode::SRem:
  case Opcode::URem:
  case Opcode::And:
  case Opcode::Or:
  case Opcode::Xor:
  case Opcode::Shl:
  case Opcode::LShr:
  case Opcode::AShr:
    return fold_int_binary(inst);
  case Opcode::FAdd:
  case Opcode::FSub:
  case Opcode::FMul:
  case Opcode::FDiv:
  case Opcode::FRem:
  case Opcode::FNeg:
    return fold_float_binary(inst);
  case Opcode::ICmp:
    return fold_icmp(inst);
  case Opcode::FCmp:
    return fold_fcmp(inst);
  case Opcode::Trunc:
  case Opcode::ZExt:
  case Opcode::SExt:
  case Opcode::FPTrunc:
  case Opcode::FPExt:
  case Opcode::FPToSI:
  case Opcode::FPToUI:
  case Opcode::SIToFP:
  case Opcode::UIToFP:
  case Opcode::PtrToInt:
  case Opcode::IntToPtr:
  case Opcode::BitCast:
    return fold_cast(inst);
  case Opcode::Select:
    if (const Constant *cond = as_int(inst.operands[0])) {
      return inst.operands[cond->int_value != 0 ? 1 : 2];
    }
    return inst.operands[1] == inst.operands[2] ? inst.operands[1] : nullptr;
  case Opcode::Phi:
    return fold_phi(inst);
  case Opcode::GetElementPtr:
    // all zero indices is just the base address
    for (std::size_t i = 1; i < inst.operands.size(); ++i) {
      const Constant *index = as_int(inst.operands[i]);
      if (index == nullptr || unsigned_value(index) != 0) {
        return nullptr;
      }
    }
    return inst.operands[0];
  case Opcode::ExtractValue:
    return fold_extract(inst);
  case Opcode::InsertValue:
    return fold_insert(inst);
  default:
    return nullptr;
  }
}

// branch or switch on a constant becomes a jump, phis get fixed
bool Folder::fold_branch(BasicBlock &block) {
  Instruction *terminator = block.instructions.back().get();
  BasicBlock *dest = nullptr;
  if (terminator->opcode == Opcode::CondBr) {
    if (const Constant *cond = as_int(terminator->operands[0])) {
      dest = terminator->targets[cond->int_value != 0 ? 0 : 1];
    } else if (terminator->targets[0] == terminator->targets[1]) {
      dest = terminator->targets[0];
    }
  } else if (terminator->opcode == Opcode::Switch) {
    const Constant *value = as_int(terminator->operands[0]);
    if (value != nullptr) {
      dest = terminator->targets[0];
      for (std::size_t i = 1; i < terminator->operands.size(); ++i) {
        if (unsigned_value(as_int(terminator->operands[i])) ==
            unsigned_value(value)) {
          dest = terminator->targets[i];
          break;
        }
      }
    }
  }
  if (dest == nullptr) {
    return false;
  }
  std::vector<BasicBlock *> old_targets = terminator->targets;
  auto jump =
      std::make_unique<Instruction>(Opcode::Br, module_.types.void_type());
  jump->targets = {dest};
  jump->parent = &block;
  block.instructions.back() = std::move(jump);
  for (BasicBlock *target : old_targets) {
    trim_phi_entries(target, &block, target == dest ? 1 : 0);
  }
  return true;
}

bool Folder::run() {
  bool changed = false;
  bool progress = true;
  while (progress) {
    progress = false;
    compute_reachable();
    for (const auto &block : function_.blocks) {
      std::unordered_set<const Instruction *> folded;
      for (const auto &inst : block->instructions) {
        Value *known = fold(*inst);
        if (known != nullptr && known != inst.get()) {
          ir::replace_uses(function_, inst.get(), known);
          folded.insert(inst.get());
        }
      }
      if (!folded.empty()) {
        std::erase_if(block->instructions, [&](const auto &inst) {
          return folded.contains(inst.get());
        });
        progress = true;
      }
    }
    for (const auto &block : function_.blocks) {
      progress = fold_branch(*block) || progress;
    }
    changed = changed || progress;
  }
  return changed;
}

} // namespace

bool ConstantFolding::run_on(ir::Function &function) {
  return Folder(function).run();
}

} // namespace xiaoyu::optim
