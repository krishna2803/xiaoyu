// one function per ir instruction. operands get loaded into t0/t1
// (ft0/ft1 for floats), the result goes back to its slot

#include "emitter.hh"

#include <algorithm>
#include <bit>
#include <unordered_map>

namespace xiaoyu::riscv {

using ir::Opcode;
using ir::Predicate;
using ir::ValueKind;

namespace {

bool is_float32(const ir::Type *type) {
  return type->kind == ir::TypeKind::Float;
}

std::string_view fp_suffix(const ir::Type *type) {
  return is_float32(type) ? "s" : "d";
}

unsigned int_bits(const ir::Type *type) {
  return type->is_int() ? type->bits : 64;
}

} // namespace

void Emitter::emit_block(const ir::BasicBlock &block,
                         const ir::BasicBlock *next) {
  label(labels_.at(&block), "%" + block.name);
  for (const auto &inst : block.instructions) {
    if (inst->opcode == Opcode::Phi) {
      std::int64_t shadow = shadows_.at(inst.get());
      if (inst->type->is_aggregate()) {
        add_offset("t1", "sp", shadow);
        add_offset("t0", "sp", slot(inst.get()));
        copy_bytes(ir::size_of(inst->type), ir::align_of(inst->type));
      } else {
        frame_access(load_op(inst->type), "t0", shadow);
        store_bits("t0", inst.get());
      }
      continue;
    }
    if (inst->is_terminator()) {
      emit_phi_moves(block);
    }
    emit_instruction(*inst, next);
  }
}

// phis read from a shadow slot each predecessor fills before jumping, so
// phis in one block never see each other's new values
void Emitter::emit_phi_moves(const ir::BasicBlock &block) {
  const ir::Instruction *terminator = block.terminator();
  std::vector<const ir::BasicBlock *> done;
  for (const ir::BasicBlock *target : terminator->targets) {
    if (std::find(done.begin(), done.end(), target) != done.end()) {
      continue;
    }
    done.push_back(target);
    for (const auto &inst : target->instructions) {
      if (inst->opcode != Opcode::Phi) {
        break;
      }
      for (std::size_t i = 0; i < inst->targets.size(); ++i) {
        if (inst->targets[i] == &block) {
          move_value(inst->operands[i], shadows_.at(inst.get()));
          break;
        }
      }
    }
  }
}

// hands each instruction to its emit_ function
void Emitter::emit_instruction(const ir::Instruction &inst,
                               const ir::BasicBlock *next) {
  switch (inst.opcode) {
  case Opcode::Alloca:
  case Opcode::Phi:
    return;
  case Opcode::Load:
    return emit_load(inst);
  case Opcode::Store:
    return emit_store(inst);
  case Opcode::GetElementPtr:
    return emit_gep(inst);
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
    return emit_int_binary(inst);
  case Opcode::FAdd:
  case Opcode::FSub:
  case Opcode::FMul:
  case Opcode::FDiv:
  case Opcode::FRem:
  case Opcode::FNeg:
    return emit_fp_binary(inst);
  case Opcode::ICmp:
    return emit_icmp(inst);
  case Opcode::FCmp:
    return emit_fcmp(inst);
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
    return emit_cast(inst);
  case Opcode::Select:
    return emit_select(inst);
  case Opcode::Call:
    return emit_call(inst);
  case Opcode::ExtractValue:
    return emit_extract(inst);
  case Opcode::InsertValue:
    return emit_insert(inst);
  case Opcode::Ret:
    return emit_ret(inst);
  case Opcode::Br:
    return emit_jump(inst.targets[0], next);
  case Opcode::CondBr:
    return emit_cond_br(inst, next);
  case Opcode::Switch:
    return emit_switch(inst, next);
  case Opcode::Unreachable:
    emit("unimp");
    return;
  }
}

void Emitter::emit_load(const ir::Instruction &inst) {
  const ir::Value *pointer = inst.operands[0];
  if (inst.type->is_aggregate()) {
    load_bits("t1", pointer);
    add_offset("t0", "sp", slot(&inst));
    copy_bytes(ir::size_of(inst.type), ir::align_of(inst.type));
    return;
  }
  std::string_view dst = def(&inst, "t0");
  if (is_alloca(pointer)) {
    frame_access(load_op(inst.type), dst, slot(pointer));
  } else {
    emit("{} {}, 0({})", load_op(inst.type), dst, use(pointer, "t1"));
  }
  commit(&inst, dst, true);
}

void Emitter::emit_store(const ir::Instruction &inst) {
  const ir::Value *value = inst.operands[0];
  const ir::Value *pointer = inst.operands[1];
  if (value->type->is_aggregate()) {
    if (value->kind == ValueKind::Undef) {
      return;
    }
    address_of("t1", value);
    load_bits("t0", pointer);
    copy_bytes(ir::size_of(value->type), ir::align_of(value->type));
    return;
  }
  std::string_view src = use(value, "t0");
  std::string_view op = store_op(ir::size_of(value->type));
  if (is_alloca(pointer)) {
    frame_access(op, src, slot(pointer));
    return;
  }
  emit("{} {}, 0({})", op, src, use(pointer, "t1"));
}

// address math, constant offsets folded into one addi
void Emitter::emit_gep(const ir::Instruction &inst) {
  std::string_view current = use(inst.operands[0], "t0");
  const ir::Type *type = inst.allocated;
  std::int64_t offset = 0;
  for (std::size_t i = 1; i < inst.operands.size(); ++i) {
    const ir::Value *index = inst.operands[i];
    std::uint64_t scale = 0;
    if (i == 1) {
      scale = ir::size_of(type);
    } else if (type->is_struct()) {
      auto field = static_cast<unsigned>(
          static_cast<const ir::Constant *>(index)->int_value);
      offset += static_cast<std::int64_t>(ir::field_offset(type, field));
      type = type->fields[field];
      continue;
    } else {
      type = type->element;
      scale = ir::size_of(type);
    }
    if (index->kind == ValueKind::Int) {
      auto value = static_cast<std::int64_t>(
          static_cast<const ir::Constant *>(index)->int_value);
      offset += value * static_cast<std::int64_t>(scale);
      continue;
    }
    if (scale == 0) {
      continue;
    }
    std::string_view step = use(index, "t1");
    if (std::has_single_bit(scale)) {
      if (scale > 1) {
        emit("slli t1, {}, {}", step, std::countr_zero(scale));
        step = "t1";
      }
    } else {
      emit("li t2, {}", scale);
      emit("mul t1, {}, t2", step);
      step = "t1";
    }
    emit("add t0, {}, {}", current, step);
    current = "t0";
  }
  std::string_view dst = def(&inst, "t0");
  add_offset(dst, current, offset);
  commit(&inst, dst, true);
}

namespace {

// the I-type version of an R-type op, when there is one
std::string_view immediate_form(std::string_view op) {
  if (op == "add" || op == "addw" || op == "and" || op == "or" || op == "xor" ||
      op == "sll" || op == "sllw" || op == "srl" || op == "srlw" ||
      op == "sra" || op == "sraw") {
    static const std::unordered_map<std::string_view, std::string_view> forms{
        {"add", "addi"},   {"addw", "addiw"}, {"and", "andi"},
        {"or", "ori"},     {"xor", "xori"},   {"sll", "slli"},
        {"sllw", "slliw"}, {"srl", "srli"},   {"srlw", "srliw"},
        {"sra", "srai"},   {"sraw", "sraiw"}};
    return forms.at(op);
  }
  return {};
}

} // namespace

// int ops, w forms for i32, immediates when the constant fits
void Emitter::emit_int_binary(const ir::Instruction &inst) {
  unsigned bits = int_bits(inst.type);
  bool word = bits == 32;
  bool narrow = bits < 32;
  const ir::Value *right = inst.operands[1];

  // zero extending works on copies so a home register is never changed
  bool unsigned_narrow =
      narrow && (inst.opcode == Opcode::UDiv || inst.opcode == Opcode::URem ||
                 inst.opcode == Opcode::LShr);
  std::string_view lhs;
  std::string_view rhs;
  if (unsigned_narrow) {
    load_bits("t0", inst.operands[0]);
    load_bits("t1", right);
    zero_extend("t0", bits);
    if (inst.opcode != Opcode::LShr) {
      zero_extend("t1", bits);
    }
    lhs = "t0";
    rhs = "t1";
  } else {
    lhs = use(inst.operands[0], "t0");
  }

  std::string_view op;
  switch (inst.opcode) {
  case Opcode::Add:
    op = word ? "addw" : "add";
    break;
  case Opcode::Sub:
    op = word ? "subw" : "sub";
    break;
  case Opcode::Mul:
    op = word ? "mulw" : "mul";
    break;
  case Opcode::SDiv:
    op = word ? "divw" : "div";
    break;
  case Opcode::SRem:
    op = word ? "remw" : "rem";
    break;
  case Opcode::UDiv:
    op = word ? "divuw" : "divu";
    break;
  case Opcode::URem:
    op = word ? "remuw" : "remu";
    break;
  case Opcode::And:
    op = "and";
    break;
  case Opcode::Or:
    op = "or";
    break;
  case Opcode::Xor:
    op = "xor";
    break;
  case Opcode::Shl:
    op = word ? "sllw" : "sll";
    break;
  case Opcode::LShr:
    op = word ? "srlw" : "srl";
    break;
  case Opcode::AShr:
    op = word ? "sraw" : "sra";
    break;
  default:
    fail("not an integer binary operator");
    return;
  }

  std::string_view dst = def(&inst, "t0");
  if (!unsigned_narrow && right->kind == ValueKind::Int) {
    auto value = static_cast<std::int64_t>(
        static_cast<const ir::Constant *>(right)->int_value);
    bool shift = op.starts_with('s') && op != "sub" && op != "subw";
    std::string_view form = immediate_form(op);
    if ((op == "sub" || op == "subw") && fits_imm12(-value)) {
      form = word ? "addiw" : "addi";
      value = -value;
    }
    bool fits =
        shift ? value >= 0 && value < (word ? 32 : 64) : fits_imm12(value);
    if (!form.empty() && fits) {
      emit("{} {}, {}, {}", form, dst, lhs, value);
      commit(&inst, dst, word);
      return;
    }
  }
  if (rhs.empty()) {
    rhs = use(right, "t1");
  }
  emit("{} {}, {}, {}", op, dst, lhs, rhs);
  // the w forms already sign extend from 32 bits
  commit(&inst, dst, word);
}

// float ops, frem goes to fmod
void Emitter::emit_fp_binary(const ir::Instruction &inst) {
  std::string_view suffix = fp_suffix(inst.type);
  if (inst.opcode == Opcode::FNeg) {
    load_fp("ft0", inst.operands[0]);
    emit("fneg.{} ft0, ft0", suffix);
    store_fp("ft0", &inst);
    return;
  }
  if (inst.opcode == Opcode::FRem) {
    // no remainder instruction on riscv, libm does it
    load_fp("fa0", inst.operands[0]);
    load_fp("fa1", inst.operands[1]);
    emit("call {}", is_float32(inst.type) ? "fmodf" : "fmod");
    store_fp("fa0", &inst);
    return;
  }
  load_fp("ft0", inst.operands[0]);
  load_fp("ft1", inst.operands[1]);
  std::string_view op;
  switch (inst.opcode) {
  case Opcode::FAdd:
    op = "fadd";
    break;
  case Opcode::FSub:
    op = "fsub";
    break;
  case Opcode::FMul:
    op = "fmul";
    break;
  default:
    op = "fdiv";
    break;
  }
  emit("{}.{} ft0, ft0, ft1", op, suffix);
  store_fp("ft0", &inst);
}

// sign extended operands compare right for unsigned predicates too, since
// sign extension keeps the unsigned order
void Emitter::emit_icmp(const ir::Instruction &inst) {
  std::string_view a = use(inst.operands[0], "t0");
  std::string_view b = use(inst.operands[1], "t1");
  std::string_view d = def(&inst, "t0");
  switch (inst.predicate) {
  case Predicate::Eq:
    emit("xor {}, {}, {}", d, a, b);
    emit("seqz {}, {}", d, d);
    break;
  case Predicate::Ne:
    emit("xor {}, {}, {}", d, a, b);
    emit("snez {}, {}", d, d);
    break;
  case Predicate::Slt:
    emit("slt {}, {}, {}", d, a, b);
    break;
  case Predicate::Sgt:
    emit("slt {}, {}, {}", d, b, a);
    break;
  case Predicate::Sle:
    emit("slt {}, {}, {}", d, b, a);
    emit("xori {}, {}, 1", d, d);
    break;
  case Predicate::Sge:
    emit("slt {}, {}, {}", d, a, b);
    emit("xori {}, {}, 1", d, d);
    break;
  case Predicate::Ult:
    emit("sltu {}, {}, {}", d, a, b);
    break;
  case Predicate::Ugt:
    emit("sltu {}, {}, {}", d, b, a);
    break;
  case Predicate::Ule:
    emit("sltu {}, {}, {}", d, b, a);
    emit("xori {}, {}, 1", d, d);
    break;
  case Predicate::Uge:
    emit("sltu {}, {}, {}", d, a, b);
    emit("xori {}, {}, 1", d, d);
    break;
  default:
    fail("float predicate on icmp");
    return;
  }
  commit(&inst, d, true);
}

// fcmp predicates from feq/flt/fle, unordered ones negated
void Emitter::emit_fcmp(const ir::Instruction &inst) {
  std::string_view s = fp_suffix(inst.operands[0]->type);
  load_fp("ft0", inst.operands[0]);
  load_fp("ft1", inst.operands[1]);

  // the unordered predicates are the negation of an ordered one
  Predicate predicate = inst.predicate;
  bool negate = true;
  switch (predicate) {
  case Predicate::Ueq:
    predicate = Predicate::One;
    break;
  case Predicate::FUgt:
    predicate = Predicate::Ole;
    break;
  case Predicate::FUge:
    predicate = Predicate::Olt;
    break;
  case Predicate::FUlt:
    predicate = Predicate::Oge;
    break;
  case Predicate::FUle:
    predicate = Predicate::Ogt;
    break;
  case Predicate::Une:
    predicate = Predicate::Oeq;
    break;
  case Predicate::Uno:
    predicate = Predicate::Ord;
    break;
  default:
    negate = false;
    break;
  }

  switch (predicate) {
  case Predicate::Oeq:
    emit("feq.{} t0, ft0, ft1", s);
    break;
  case Predicate::Olt:
    emit("flt.{} t0, ft0, ft1", s);
    break;
  case Predicate::Ole:
    emit("fle.{} t0, ft0, ft1", s);
    break;
  case Predicate::Ogt:
    emit("flt.{} t0, ft1, ft0", s);
    break;
  case Predicate::Oge:
    emit("fle.{} t0, ft1, ft0", s);
    break;
  case Predicate::One:
    emit("flt.{} t0, ft0, ft1", s);
    emit("flt.{} t1, ft1, ft0", s);
    emit("or t0, t0, t1");
    break;
  case Predicate::Ord:
    emit("feq.{} t0, ft0, ft0", s);
    emit("feq.{} t1, ft1, ft1", s);
    emit("and t0, t0, t1");
    break;
  case Predicate::True:
    emit("li t0, 1");
    break;
  case Predicate::False:
    emit("li t0, 0");
    break;
  default:
    fail("integer predicate on fcmp");
    return;
  }
  if (negate) {
    emit("xori t0, t0, 1");
  }
  store_bits("t0", &inst);
}

// int and float conversions
void Emitter::emit_cast(const ir::Instruction &inst) {
  const ir::Value *value = inst.operands[0];
  const ir::Type *from = value->type;
  const ir::Type *to = inst.type;
  switch (inst.opcode) {
  case Opcode::Trunc:
  case Opcode::PtrToInt:
  case Opcode::BitCast:
    load_bits("t0", value);
    store_bits("t0", &inst);
    return;
  case Opcode::ZExt:
  case Opcode::IntToPtr:
    load_bits("t0", value);
    zero_extend("t0", int_bits(from));
    store_bits("t0", &inst);
    return;
  case Opcode::SExt:
    load_bits("t0", value);
    if (from->bits == 1) {
      emit("neg t0, t0");
    }
    store_bits("t0", &inst);
    return;
  case Opcode::FPTrunc:
  case Opcode::FPExt:
    load_fp("ft0", value);
    emit("fcvt.{}.{} ft0, ft0", fp_suffix(to), fp_suffix(from));
    store_fp("ft0", &inst);
    return;
  case Opcode::FPToSI:
  case Opcode::FPToUI: {
    bool is_signed = inst.opcode == Opcode::FPToSI;
    std::string_view width = to->bits > 32 ? "l" : "w";
    load_fp("ft0", value);
    emit("fcvt.{}{}.{} t0, ft0, rtz", width, is_signed ? "" : "u",
         fp_suffix(from));
    store_bits("t0", &inst);
    return;
  }
  case Opcode::SIToFP:
  case Opcode::UIToFP: {
    bool is_signed = inst.opcode == Opcode::SIToFP;
    load_bits("t0", value);
    if (!is_signed) {
      zero_extend("t0", from->bits);
    }
    emit("fcvt.{}.l{} ft0, t0", fp_suffix(to), is_signed ? "" : "u");
    store_fp("ft0", &inst);
    return;
  }
  default:
    fail("not a cast");
    return;
  }
}

void Emitter::emit_select(const ir::Instruction &inst) {
  const ir::Value *cond = inst.operands[0];
  if (inst.type->is_aggregate()) {
    load_bits("t2", cond);
    address_of("t1", inst.operands[1]);
    emit("bnez t2, 1f");
    address_of("t1", inst.operands[2]);
    out_ += "1:\n";
    add_offset("t0", "sp", slot(&inst));
    copy_bytes(ir::size_of(inst.type), ir::align_of(inst.type));
    return;
  }
  std::string_view test = use(cond, "t1");
  load_bits("t0", inst.operands[1]);
  emit("bnez {}, 1f", test);
  load_bits("t0", inst.operands[2]);
  out_ += "1:\n";
  store_bits("t0", &inst);
}

// scalars use the lp64d convention so libc calls work. structs go as a
// pointer to the caller's copy and come back through a hidden pointer in
// a0, fine while only xiaoyu functions pass structs
void Emitter::emit_call(const ir::Instruction &inst) {
  const ir::Value *callee = inst.operands[0];
  bool sret = inst.type->is_aggregate();
  std::vector<const ir::Type *> types;
  for (std::size_t i = 1; i < inst.operands.size(); ++i) {
    types.push_back(inst.operands[i]->type);
  }
  CallLayout layout = layout_call(inst.allocated, types, sret);

  for (std::size_t i = 0; i < layout.args.size(); ++i) {
    if (layout.args[i].kind == ArgLocation::Kind::Stack) {
      address_of("t0", inst.operands[i + 1]);
      frame_access("sd", "t0", layout.args[i].index);
    }
  }
  for (std::size_t i = 0; i < layout.args.size(); ++i) {
    const ir::Value *arg = inst.operands[i + 1];
    const ArgLocation &location = layout.args[i];
    if (location.kind == ArgLocation::Kind::IntReg) {
      address_of(std::format("a{}", location.index), arg);
    } else if (location.kind == ArgLocation::Kind::FpReg) {
      load_fp(std::format("fa{}", location.index), arg);
    }
  }
  if (sret) {
    add_offset("a0", "sp", slot(&inst));
  }

  if (callee->kind == ValueKind::Function) {
    emit("call {}", callee_symbol(*static_cast<const ir::Function *>(callee)));
  } else {
    load_bits("t0", callee);
    emit("jalr t0");
  }

  if (inst.type->is_void() || sret) {
    return;
  }
  if (inst.type->is_fp()) {
    store_fp("fa0", &inst);
  } else {
    store_bits("a0", &inst);
  }
}

void Emitter::emit_extract(const ir::Instruction &inst) {
  const ir::Value *aggregate = inst.operands[0];
  const ir::Type *type = aggregate->type;
  std::int64_t offset = 0;
  for (unsigned index : inst.indices) {
    offset += static_cast<std::int64_t>(ir::field_offset(type, index));
    type = ir::element_at(type, index);
  }
  address_of("t1", aggregate);
  add_offset("t1", "t1", offset);
  if (inst.type->is_aggregate()) {
    add_offset("t0", "sp", slot(&inst));
    copy_bytes(ir::size_of(inst.type), ir::align_of(inst.type));
    return;
  }
  emit("{} t0, 0(t1)", load_op(inst.type));
  store_bits("t0", &inst);
}

void Emitter::emit_insert(const ir::Instruction &inst) {
  const ir::Value *aggregate = inst.operands[0];
  const ir::Value *element = inst.operands[1];
  if (aggregate->kind != ValueKind::Undef) {
    move_value(aggregate, slot(&inst));
  }
  const ir::Type *type = aggregate->type;
  std::int64_t offset = slot(&inst);
  for (unsigned index : inst.indices) {
    offset += static_cast<std::int64_t>(ir::field_offset(type, index));
    type = ir::element_at(type, index);
  }
  if (element->kind == ValueKind::Undef) {
    return;
  }
  move_value(element, offset);
}

void Emitter::emit_ret(const ir::Instruction &inst) {
  if (!inst.operands.empty()) {
    const ir::Value *value = inst.operands[0];
    if (value->type->is_aggregate()) {
      address_of("t1", value);
      frame_access("ld", "t0", sret_offset_);
      copy_bytes(ir::size_of(value->type), ir::align_of(value->type));
    } else if (value->type->is_fp()) {
      load_fp("fa0", value);
    } else {
      load_bits("a0", value);
    }
  }
  emit_epilogue();
}

void Emitter::emit_jump(const ir::BasicBlock *target,
                        const ir::BasicBlock *next) {
  if (target != next) {
    emit("j {}", labels_.at(target));
  }
}

void Emitter::emit_cond_br(const ir::Instruction &inst,
                           const ir::BasicBlock *next) {
  const ir::BasicBlock *if_true = inst.targets[0];
  const ir::BasicBlock *if_false = inst.targets[1];
  std::string_view cond = use(inst.operands[0], "t0");
  if (if_true == next) {
    emit("beqz {}, {}", cond, labels_.at(if_false));
    return;
  }
  emit("bnez {}, {}", cond, labels_.at(if_true));
  emit_jump(if_false, next);
}

void Emitter::emit_switch(const ir::Instruction &inst,
                          const ir::BasicBlock *next) {
  std::string_view value = use(inst.operands[0], "t0");
  for (std::size_t i = 1; i < inst.operands.size(); ++i) {
    emit("beq {}, {}, {}", value, use(inst.operands[i], "t1"),
         labels_.at(inst.targets[i]));
  }
  emit_jump(inst.targets[0], next);
}

} // namespace xiaoyu::riscv
