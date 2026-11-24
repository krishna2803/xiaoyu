// riscv backend: data sections, frame layout, prologue/epilogue and
// moving values between slots and registers. sp relative, no fp

#include "riscv/riscv.hh"

#include "emitter.hh"

#include <algorithm>
#include <bit>
#include <optional>

namespace xiaoyu::riscv {

using ir::Opcode;
using ir::ValueKind;

namespace {

std::uint64_t align_to(std::uint64_t value, std::uint64_t align) {
  return (value + align - 1) / align * align;
}

bool is_standard_width(unsigned bits) {
  return bits == 1 || bits == 8 || bits == 16 || bits == 32 || bits == 64;
}

const char *size_directive(std::uint64_t size) {
  switch (size) {
  case 1:
    return ".byte";
  case 2:
    return ".half";
  case 4:
    return ".word";
  default:
    return ".dword";
  }
}

} // namespace

std::string_view load_op(const ir::Type *type) {
  if (type->is_int() && type->bits == 1) {
    return "lbu";
  }
  switch (ir::size_of(type)) {
  case 1:
    return "lb";
  case 2:
    return "lh";
  case 4:
    return "lw";
  default:
    return "ld";
  }
}

std::string_view store_op(std::uint64_t size) {
  switch (size) {
  case 1:
    return "sb";
  case 2:
    return "sh";
  case 4:
    return "sw";
  default:
    return "sd";
  }
}

bool fits_imm12(std::int64_t value) { return value >= -2048 && value < 2048; }

void Emitter::label(std::string_view name, std::string_view comment) {
  out_ += name;
  out_ += ':';
  if (!comment.empty()) {
    out_ += std::string(std::max<std::size_t>(1, 24 - name.size()), ' ');
    out_ += "# ";
    out_ += comment;
  }
  out_ += '\n';
}

void Emitter::section(std::string_view name) {
  if (name != section_) {
    emit("{}", name);
    section_ = name;
  }
}

bool Emitter::fail(std::string message) {
  if (error_.empty()) {
    error_ = std::move(message);
  }
  return false;
}

bool Emitter::run() {
  if (!module_.source_filename.empty()) {
    emit(".file \"{}\"", module_.source_filename);
  }
  emit(".option nopic");
  section(".text");
  for (const auto &function : module_.functions) {
    if (!function->declaration) {
      emit_function(*function);
      ++function_index_;
    }
  }
  emit_data();
  return error_.empty();
}

std::string Emitter::symbol(const ir::Value *value) const {
  if (value->kind == ValueKind::Global &&
      static_cast<const ir::Global *>(value)->is_private) {
    return ".L" + value->name;
  }
  return value->name;
}

std::string Emitter::callee_symbol(const ir::Function &function) {
  // the generator never emits these, but hand written .ll might
  for (std::string_view name : {"memcpy", "memmove", "memset"}) {
    if (function.name.starts_with(std::format("llvm.{}.", name))) {
      return std::string(name);
    }
  }
  if (function.name.starts_with("llvm.")) {
    fail(std::format("intrinsic @{} is not supported", function.name));
  }
  return function.name;
}

std::string Emitter::pool_label(const ir::Value *value) {
  auto [it, inserted] = pool_.try_emplace(value);
  if (inserted) {
    it->second = std::format(".Lconst.{}", pool_order_.size());
    pool_order_.push_back(value);
  }
  return it->second;
}

void Emitter::emit_data() {
  for (const auto &global : module_.globals) {
    emit_global(*global);
  }
  if (pool_order_.empty()) {
    return;
  }
  section(".section .rodata");
  for (const ir::Value *value : pool_order_) {
    emit(".p2align {}", std::countr_zero(ir::align_of(value->type)));
    label(pool_.at(value));
    emit_initializer(value, value->type);
  }
}

void Emitter::emit_global(const ir::Global &global) {
  const ir::Value *init = global.init;
  bool zero = init->kind == ValueKind::Zero || init->kind == ValueKind::Undef;
  if (global.constant) {
    section(".section .rodata");
  } else if (zero) {
    section(".bss");
  } else {
    section(".data");
  }
  std::string name = symbol(&global);
  if (!global.internal) {
    emit(".globl {}", name);
  }
  std::uint64_t align = std::max(global.align, ir::align_of(global.value_type));
  emit(".p2align {}", std::countr_zero(align));
  if (!global.is_private) {
    emit(".type {}, @object", name);
  }
  label(name);
  emit_initializer(init, global.value_type);
  if (!global.is_private) {
    emit(".size {}, {}", name, ir::size_of(global.value_type));
  }
}

void Emitter::emit_bytes(const std::string &bytes) {
  std::string_view text = bytes;
  bool terminated = !text.empty() && text.back() == '\0';
  if (terminated) {
    text.remove_suffix(1);
  }
  std::string escaped;
  for (char c : text) {
    auto u = static_cast<unsigned char>(c);
    if (c == '"' || c == '\\') {
      escaped += '\\';
      escaped += c;
    } else if (c == '\n') {
      escaped += "\\n";
    } else if (c == '\t') {
      escaped += "\\t";
    } else if (u >= 0x20 && u < 0x7F) {
      escaped += c;
    } else {
      escaped += std::format("\\{:03o}", u);
    }
  }
  emit("{} \"{}\"", terminated ? ".asciz" : ".ascii", escaped);
}

// data directives for a constant, with padding between struct fields
void Emitter::emit_initializer(const ir::Value *value, const ir::Type *type) {
  std::uint64_t size = ir::size_of(type);
  switch (value->kind) {
  case ValueKind::Int: {
    auto constant = static_cast<const ir::Constant *>(value);
    emit("{} {}", size_directive(size),
         static_cast<std::int64_t>(constant->int_value));
    return;
  }
  case ValueKind::Float: {
    auto constant = static_cast<const ir::Constant *>(value);
    if (type->kind == ir::TypeKind::Float) {
      emit(".word {:#x}", std::bit_cast<std::uint32_t>(
                              static_cast<float>(constant->float_value)));
    } else {
      emit(".dword {:#x}", std::bit_cast<std::uint64_t>(constant->float_value));
    }
    return;
  }
  case ValueKind::Null:
    emit(".dword 0");
    return;
  case ValueKind::Global:
  case ValueKind::Function:
    emit(".dword {}", symbol(value));
    return;
  case ValueKind::Zero:
  case ValueKind::Undef:
    emit(".zero {}", size);
    return;
  case ValueKind::Bytes:
    emit_bytes(static_cast<const ir::Constant *>(value)->bytes);
    return;
  case ValueKind::Aggregate: {
    auto constant = static_cast<const ir::Constant *>(value);
    std::uint64_t written = 0;
    for (unsigned i = 0; i < constant->elements.size(); ++i) {
      std::uint64_t offset = ir::field_offset(type, i);
      if (offset > written) {
        emit(".zero {}", offset - written);
      }
      const ir::Type *element = ir::element_at(type, i);
      emit_initializer(constant->elements[i], element);
      written = offset + ir::size_of(element);
    }
    if (size > written) {
      emit(".zero {}", size - written);
    }
    return;
  }
  case ValueKind::Argument:
  case ValueKind::Instruction:
    fail("a global initializer must be a constant");
    return;
  }
}

std::int64_t Emitter::new_slot(std::uint64_t size, std::uint64_t align) {
  auto offset = align_to(static_cast<std::uint64_t>(frame_top_), align);
  frame_top_ =
      static_cast<std::int64_t>(offset + std::max<std::uint64_t>(size, 1));
  return static_cast<std::int64_t>(offset);
}

void Emitter::add_slot(const ir::Value *value, const ir::Type *type) {
  if (type->is_int() && !is_standard_width(type->bits)) {
    fail(std::format("i{} is not supported by the riscv backend", type->bits));
  }
  slots_[value] = new_slot(ir::size_of(type), ir::align_of(type));
}

CallLayout Emitter::layout_call(const ir::Type *signature,
                                const std::vector<const ir::Type *> &args,
                                bool sret) const {
  CallLayout layout;
  unsigned next_int = sret ? 1 : 0;
  unsigned next_fp = 0;
  for (std::size_t i = 0; i < args.size(); ++i) {
    bool variadic = i >= signature->params.size();
    ArgLocation location;
    if (args[i]->is_fp() && !variadic && next_fp < 8) {
      location = {ArgLocation::Kind::FpReg, next_fp++};
    } else if (next_int < 8) {
      location = {ArgLocation::Kind::IntReg, next_int++};
    } else {
      location = {ArgLocation::Kind::Stack,
                  static_cast<unsigned>(layout.stack_size)};
      layout.stack_size += 8;
    }
    layout.args.push_back(location);
  }
  layout.stack_size = align_to(layout.stack_size, 16);
  return layout;
}

// decides where every value, phi shadow and saved register lives
void Emitter::layout_frame(const ir::Function &function) {
  slots_.clear();
  shadows_.clear();
  labels_.clear();
  saved_.clear();
  frame_top_ = 0;
  sret_offset_ = -1;
  allocation_ =
      options_.allocate_registers ? allocate_registers(function) : Allocation{};

  std::uint64_t outgoing = 0;
  for (const auto &block : function.blocks) {
    for (const auto &inst : block->instructions) {
      if (inst->opcode != Opcode::Call) {
        continue;
      }
      std::vector<const ir::Type *> args;
      for (std::size_t i = 1; i < inst->operands.size(); ++i) {
        args.push_back(inst->operands[i]->type);
      }
      outgoing = std::max(outgoing, layout_call(inst->allocated, args,
                                                inst->type->is_aggregate())
                                        .stack_size);
    }
  }
  frame_top_ = static_cast<std::int64_t>(outgoing);

  for (const auto &block : function.blocks) {
    for (const auto &inst : block->instructions) {
      if (inst->opcode == Opcode::Alloca) {
        add_slot(inst.get(), inst->allocated);
      }
    }
  }
  for (const auto &arg : function.args) {
    if (reg_of(arg.get()).empty()) {
      add_slot(arg.get(), arg->type);
    }
  }
  for (const auto &block : function.blocks) {
    for (const auto &inst : block->instructions) {
      if (inst->opcode == Opcode::Alloca || inst->type->is_void()) {
        continue;
      }
      if (reg_of(inst.get()).empty()) {
        add_slot(inst.get(), inst->type);
      }
      if (inst->opcode == Opcode::Phi) {
        shadows_[inst.get()] =
            new_slot(ir::size_of(inst->type), ir::align_of(inst->type));
      }
    }
  }
  if (function.signature->result->is_aggregate()) {
    sret_offset_ = new_slot(8, 8);
  }
  for (std::string_view reg : allocation_.used) {
    saved_.emplace_back(reg, new_slot(8, 8));
  }
  ra_offset_ = new_slot(8, 8);
  frame_size_ = static_cast<std::int64_t>(
      align_to(static_cast<std::uint64_t>(frame_top_), 16));

  for (std::size_t i = 0; i < function.blocks.size(); ++i) {
    labels_[function.blocks[i].get()] =
        std::format(".LBB{}_{}", function_index_, i);
  }
}

void Emitter::emit_function(const ir::Function &function) {
  function_ = &function;
  layout_frame(function);
  if (!error_.empty()) {
    return;
  }

  out_ += '\n';
  if (!function.internal) {
    emit(".globl {}", function.name);
  }
  emit(".p2align 2");
  emit(".type {}, @function", function.name);
  label(function.name);
  emit_prologue(function);
  for (std::size_t i = 0; i < function.blocks.size(); ++i) {
    const ir::BasicBlock *next =
        i + 1 < function.blocks.size() ? function.blocks[i + 1].get() : nullptr;
    emit_block(*function.blocks[i], next);
  }
  emit(".size {}, .-{}", function.name, function.name);
  function_ = nullptr;
}

// makes the frame, saves registers, moves arguments into place
void Emitter::emit_prologue(const ir::Function &function) {
  if (fits_imm12(-frame_size_)) {
    emit("addi sp, sp, {}", -frame_size_);
  } else {
    emit("li t0, {}", frame_size_);
    emit("sub sp, sp, t0");
  }
  frame_access("sd", "ra", ra_offset_);
  for (auto [reg, offset] : saved_) {
    frame_access(reg.starts_with('f') ? "fsd" : "sd", reg, offset);
  }

  bool sret = sret_offset_ >= 0;
  if (sret) {
    frame_access("sd", "a0", sret_offset_);
  }
  std::vector<const ir::Type *> types;
  for (const auto &arg : function.args) {
    types.push_back(arg->type);
  }
  CallLayout layout = layout_call(function.signature, types, sret);
  for (std::size_t i = 0; i < function.args.size(); ++i) {
    const ir::Argument *arg = function.args[i].get();
    const ArgLocation &location = layout.args[i];
    std::string reg;
    switch (location.kind) {
    case ArgLocation::Kind::IntReg:
      reg = std::format("a{}", location.index);
      break;
    case ArgLocation::Kind::FpReg:
      store_fp(std::format("fa{}", location.index), arg);
      continue;
    case ArgLocation::Kind::Stack:
      reg = "t1";
      frame_access("ld", reg, frame_size_ + location.index);
      break;
    }
    if (arg->type->is_aggregate()) {
      if (reg != "t1") {
        emit("mv t1, {}", reg);
      }
      add_offset("t0", "sp", slot(arg));
      copy_bytes(ir::size_of(arg->type), ir::align_of(arg->type));
    } else {
      store_bits(reg, arg);
    }
  }
}

void Emitter::emit_epilogue() {
  for (auto [reg, offset] : saved_) {
    frame_access(reg.starts_with('f') ? "fld" : "ld", reg, offset);
  }
  frame_access("ld", "ra", ra_offset_);
  if (fits_imm12(frame_size_)) {
    emit("addi sp, sp, {}", frame_size_);
  } else {
    emit("li t0, {}", frame_size_);
    emit("add sp, sp, t0");
  }
  emit("ret");
}

std::int64_t Emitter::slot(const ir::Value *value) const {
  return slots_.at(value);
}

std::string_view Emitter::reg_of(const ir::Value *value) const {
  auto it = allocation_.registers.find(value);
  return it == allocation_.registers.end() ? std::string_view{} : it->second;
}

bool Emitter::is_alloca(const ir::Value *value) const {
  return value->kind == ValueKind::Instruction &&
         static_cast<const ir::Instruction *>(value)->opcode == Opcode::Alloca;
}

void Emitter::frame_access(std::string_view op, std::string_view reg,
                           std::int64_t offset) {
  if (fits_imm12(offset)) {
    emit("{} {}, {}(sp)", op, reg, offset);
    return;
  }
  emit("li t6, {}", offset);
  emit("add t6, sp, t6");
  emit("{} {}, 0(t6)", op, reg);
}

void Emitter::add_offset(std::string_view dst, std::string_view base,
                         std::int64_t offset) {
  if (offset == 0) {
    if (dst != base) {
      emit("mv {}, {}", dst, base);
    }
  } else if (fits_imm12(offset)) {
    emit("addi {}, {}, {}", dst, base, offset);
  } else {
    emit("li t6, {}", offset);
    emit("add {}, {}, t6", dst, base);
  }
}

void Emitter::zero_extend(std::string_view reg, unsigned bits) {
  switch (bits) {
  case 1:
    emit("andi {}, {}, 1", reg, reg);
    break;
  case 8:
    emit("andi {}, {}, 255", reg, reg);
    break;
  case 16:
  case 32:
    emit("slli {}, {}, {}", reg, reg, 64 - bits);
    emit("srli {}, {}, {}", reg, reg, 64 - bits);
    break;
  default:
    break;
  }
}

// scalar values end up sign extended from their width in a 64 bit
// register, i1 is kept as 0 or 1. floats come along as raw bits
void Emitter::load_bits(std::string_view reg, const ir::Value *value) {
  switch (value->kind) {
  case ValueKind::Int:
    emit("li {}, {}", reg,
         static_cast<std::int64_t>(
             static_cast<const ir::Constant *>(value)->int_value));
    return;
  case ValueKind::Float: {
    double number = static_cast<const ir::Constant *>(value)->float_value;
    if (value->type->kind == ir::TypeKind::Float) {
      emit("li {}, {:#x}", reg,
           std::bit_cast<std::uint32_t>(static_cast<float>(number)));
    } else {
      emit("li {}, {:#x}", reg, std::bit_cast<std::uint64_t>(number));
    }
    return;
  }
  case ValueKind::Null:
  case ValueKind::Undef:
  case ValueKind::Zero:
    emit("li {}, 0", reg);
    return;
  case ValueKind::Global:
  case ValueKind::Function:
    emit("lla {}, {}", reg, symbol(value));
    return;
  case ValueKind::Instruction:
    if (is_alloca(value)) {
      add_offset(reg, "sp", slot(value));
      return;
    }
    [[fallthrough]];
  case ValueKind::Argument:
    if (std::string_view home = reg_of(value); !home.empty()) {
      if (value->type->is_fp()) {
        emit("{} {}, {}",
             value->type->kind == ir::TypeKind::Float ? "fmv.x.w" : "fmv.x.d",
             reg, home);
      } else {
        emit("mv {}, {}", reg, home);
      }
      return;
    }
    frame_access(load_op(value->type), reg, slot(value));
    return;
  case ValueKind::Aggregate:
  case ValueKind::Bytes:
    fail("aggregate constant used as a scalar");
    return;
  }
}

void Emitter::load_fp(std::string_view reg, const ir::Value *value) {
  bool is_float = value->type->kind == ir::TypeKind::Float;
  if (value->is_constant()) {
    load_bits("t6", value);
    emit("{} {}, t6", is_float ? "fmv.w.x" : "fmv.d.x", reg);
    return;
  }
  if (std::string_view home = reg_of(value); !home.empty()) {
    emit("{} {}, {}", is_float ? "fmv.s" : "fmv.d", reg, home);
    return;
  }
  frame_access(is_float ? "flw" : "fld", reg, slot(value));
}

void Emitter::store_bits_at(std::string_view reg, const ir::Type *type,
                            std::int64_t offset) {
  // home registers are kept as 0 or 1 already and must not be touched
  if (type->is_int() && type->bits == 1 && !reg.starts_with('s')) {
    emit("andi {}, {}, 1", reg, reg);
  }
  frame_access(store_op(ir::size_of(type)), reg, offset);
}

// the register to read an int or pointer value from: its own if it has
// one, so nothing gets copied, otherwise it is loaded into `scratch`
std::string_view Emitter::use(const ir::Value *value,
                              std::string_view scratch) {
  std::string_view home = reg_of(value);
  if (!home.empty() && !value->type->is_fp()) {
    return home;
  }
  if (value->kind == ValueKind::Int &&
      static_cast<const ir::Constant *>(value)->int_value == 0) {
    return "zero";
  }
  load_bits(scratch, value);
  return scratch;
}

// where to compute an int or pointer result, finished off by commit()
std::string_view Emitter::def(const ir::Value *value,
                              std::string_view scratch) {
  std::string_view home = reg_of(value);
  return !home.empty() && !value->type->is_fp() ? home : scratch;
}

// `normal` means the result is already extended from its width (a load, a
// compare), so a register result needs nothing more
void Emitter::commit(const ir::Value *value, std::string_view reg,
                     bool normal) {
  if (reg != reg_of(value)) {
    store_bits(reg, value);
    return;
  }
  const ir::Type *type = value->type;
  if (normal || !type->is_int() || type->bits == 64) {
    return;
  }
  if (type->bits == 32) {
    emit("sext.w {}, {}", reg, reg);
  } else if (type->bits == 1) {
    emit("andi {}, {}, 1", reg, reg);
  } else {
    emit("slli {}, {}, {}", reg, reg, 64 - type->bits);
    emit("srai {}, {}, {}", reg, reg, 64 - type->bits);
  }
}

// a value in a register has to look exactly like it would after a load
// from its slot: sign extended from its width, i1 as 0 or 1
void Emitter::store_bits(std::string_view reg, const ir::Value *value) {
  std::string_view home = reg_of(value);
  if (home.empty()) {
    store_bits_at(reg, value->type, slot(value));
    return;
  }
  const ir::Type *type = value->type;
  if (type->is_fp()) {
    emit("{} {}, {}", type->kind == ir::TypeKind::Float ? "fmv.w.x" : "fmv.d.x",
         home, reg);
  } else if (!type->is_int() || type->bits == 64) {
    emit("mv {}, {}", home, reg);
  } else if (type->bits == 32) {
    emit("sext.w {}, {}", home, reg);
  } else if (type->bits == 1) {
    emit("andi {}, {}, 1", home, reg);
  } else {
    emit("slli {}, {}, {}", home, reg, 64 - type->bits);
    emit("srai {}, {}, {}", home, home, 64 - type->bits);
  }
}

void Emitter::store_fp(std::string_view reg, const ir::Value *value) {
  bool is_float = value->type->kind == ir::TypeKind::Float;
  if (std::string_view home = reg_of(value); !home.empty()) {
    emit("{} {}, {}", is_float ? "fmv.s" : "fmv.d", home, reg);
    return;
  }
  frame_access(is_float ? "fsw" : "fsd", reg, slot(value));
}

// address of an aggregate's bytes, or just the value for anything else
void Emitter::address_of(std::string_view reg, const ir::Value *value) {
  if (!value->type->is_aggregate()) {
    load_bits(reg, value);
    return;
  }
  if (value->is_constant()) {
    emit("lla {}, {}", reg, pool_label(value));
    return;
  }
  add_offset(reg, "sp", slot(value));
}

// writes `value` into the frame at `offset`, whatever its type
void Emitter::move_value(const ir::Value *value, std::int64_t offset) {
  if (value->type->is_aggregate()) {
    address_of("t1", value);
    add_offset("t0", "sp", offset);
    copy_bytes(ir::size_of(value->type), ir::align_of(value->type));
    return;
  }
  load_bits("t0", value);
  store_bits_at("t0", value->type, offset);
}

// copies `size` bytes from t1 to t0, clobbers t0-t3
void Emitter::copy_bytes(std::uint64_t size, std::uint64_t align) {
  std::uint64_t unit = std::min<std::uint64_t>(align, 8);
  while (unit > 1 && size % unit != 0) {
    unit /= 2;
  }
  std::uint64_t count = size / unit;
  std::string_view load = unit == 1   ? "lb"
                          : unit == 2 ? "lh"
                          : unit == 4 ? "lw"
                                      : "ld";
  std::string_view store = store_op(unit);
  if (count <= 8) {
    for (std::uint64_t i = 0; i < count; ++i) {
      emit("{} t2, {}(t1)", load, i * unit);
      emit("{} t2, {}(t0)", store, i * unit);
    }
    return;
  }
  emit("li t3, {}", count);
  out_ += "1:\n";
  emit("{} t2, 0(t1)", load);
  emit("{} t2, 0(t0)", store);
  emit("addi t1, t1, {}", unit);
  emit("addi t0, t0, {}", unit);
  emit("addi t3, t3, -1");
  emit("bnez t3, 1b");
}

std::optional<std::string> emit_assembly(const ir::Module &module,
                                         std::string &error, Options options) {
  Emitter emitter(module, options);
  if (!emitter.run()) {
    error = emitter.error();
    return std::nullopt;
  }
  return emitter.output();
}

} // namespace xiaoyu::riscv
