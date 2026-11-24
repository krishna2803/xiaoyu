// values live in an s/fs register from regalloc.cc or in a stack slot, and
// go through t0-t3 / ft0-ft1 for each instruction. t6 is for big offsets

#pragma once

#include "ir/ir.hh"
#include "riscv/regalloc.hh"
#include "riscv/riscv.hh"

#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace xiaoyu::riscv {

// where one argument travels: a0-a7, fa0-fa7 or the stack
struct ArgLocation {
  enum class Kind { IntReg, FpReg, Stack };

  Kind kind = Kind::IntReg;
  unsigned index = 0;
};

// where every argument of a call goes and how much stack it needs
struct CallLayout {
  std::vector<ArgLocation> args;
  std::uint64_t stack_size = 0;
};

// turns one ir::Module into rv64 assembly text
class Emitter {
public:
  Emitter(const ir::Module &module, Options options)
      : module_(module), options_(options) {}

  bool run();
  const std::string &output() const { return out_; }
  const std::string &error() const { return error_; }

private:
  template <typename... Args>
  void emit(std::format_string<Args...> format, Args &&...args) {
    out_ += '\t';
    out_ += std::format(format, std::forward<Args>(args)...);
    out_ += '\n';
  }
  void label(std::string_view name, std::string_view comment = {});
  void section(std::string_view name);
  bool fail(std::string message);

  void emit_data();
  void emit_global(const ir::Global &global);
  void emit_initializer(const ir::Value *value, const ir::Type *type);
  void emit_bytes(const std::string &bytes);
  std::string symbol(const ir::Value *value) const;
  std::string pool_label(const ir::Value *value);

  void emit_function(const ir::Function &function);
  void layout_frame(const ir::Function &function);
  void add_slot(const ir::Value *value, const ir::Type *type);
  std::int64_t new_slot(std::uint64_t size, std::uint64_t align);
  void emit_prologue(const ir::Function &function);
  void emit_epilogue();
  void emit_block(const ir::BasicBlock &block, const ir::BasicBlock *next);
  void emit_phi_moves(const ir::BasicBlock &block);
  void emit_instruction(const ir::Instruction &inst,
                        const ir::BasicBlock *next);

  void emit_load(const ir::Instruction &inst);
  void emit_store(const ir::Instruction &inst);
  void emit_gep(const ir::Instruction &inst);
  void emit_int_binary(const ir::Instruction &inst);
  void emit_fp_binary(const ir::Instruction &inst);
  void emit_icmp(const ir::Instruction &inst);
  void emit_fcmp(const ir::Instruction &inst);
  void emit_cast(const ir::Instruction &inst);
  void emit_select(const ir::Instruction &inst);
  void emit_call(const ir::Instruction &inst);
  void emit_extract(const ir::Instruction &inst);
  void emit_insert(const ir::Instruction &inst);
  void emit_ret(const ir::Instruction &inst);
  void emit_jump(const ir::BasicBlock *target, const ir::BasicBlock *next);
  void emit_cond_br(const ir::Instruction &inst, const ir::BasicBlock *next);
  void emit_switch(const ir::Instruction &inst, const ir::BasicBlock *next);

  CallLayout layout_call(const ir::Type *signature,
                         const std::vector<const ir::Type *> &args,
                         bool sret) const;
  std::string callee_symbol(const ir::Function &function);

  std::string_view use(const ir::Value *value, std::string_view scratch);
  std::string_view def(const ir::Value *value, std::string_view scratch);
  void commit(const ir::Value *value, std::string_view reg,
              bool normal = false);
  void load_bits(std::string_view reg, const ir::Value *value);
  void load_fp(std::string_view reg, const ir::Value *value);
  void store_bits(std::string_view reg, const ir::Value *value);
  void store_fp(std::string_view reg, const ir::Value *value);
  void store_bits_at(std::string_view reg, const ir::Type *type,
                     std::int64_t offset);
  void address_of(std::string_view reg, const ir::Value *value);
  void move_value(const ir::Value *value, std::int64_t offset);
  void copy_bytes(std::uint64_t size, std::uint64_t align);
  void frame_access(std::string_view op, std::string_view reg,
                    std::int64_t offset);
  void add_offset(std::string_view dst, std::string_view base,
                  std::int64_t offset);
  void zero_extend(std::string_view reg, unsigned bits);
  std::int64_t slot(const ir::Value *value) const;
  std::string_view reg_of(const ir::Value *value) const;
  bool is_alloca(const ir::Value *value) const;

  const ir::Module &module_;
  Options options_;
  std::string out_;
  std::string error_;
  std::string_view section_;

  std::unordered_map<const ir::Value *, std::string> pool_;
  std::vector<const ir::Value *> pool_order_;

  const ir::Function *function_ = nullptr;
  unsigned function_index_ = 0;
  std::unordered_map<const ir::Value *, std::int64_t> slots_;
  Allocation allocation_;
  std::vector<std::pair<std::string_view, std::int64_t>> saved_;
  std::unordered_map<const ir::Instruction *, std::int64_t> shadows_;
  std::unordered_map<const ir::BasicBlock *, std::string> labels_;
  std::int64_t frame_size_ = 0;
  std::int64_t frame_top_ = 0;
  std::int64_t ra_offset_ = 0;
  std::int64_t sret_offset_ = -1;
};

// sizes in bytes to load/store mnemonics, used by both files
std::string_view load_op(const ir::Type *type);
std::string_view store_op(std::uint64_t size);
bool fits_imm12(std::int64_t value);

} // namespace xiaoyu::riscv
