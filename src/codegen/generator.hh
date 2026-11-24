#pragma once

#include "parser/ast.hh"
#include "sema/types.hh"

#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace xiaoyu {

class Target;

// walks the checked ast and builds llvm ir with IRBuilder
class Generator {
public:
  Generator(llvm::LLVMContext &context, const Target &target,
            std::string_view source_name);

  std::unique_ptr<llvm::Module> generate(const Program &program);

private:
  enum class Runtime { Printf, Scanf, Malloc, Calloc, Free };

  // where break and continue jump
  struct LoopTargets {
    llvm::BasicBlock *next = nullptr;
    llvm::BasicBlock *exit = nullptr;
  };

  llvm::Type *lower(const Type *type);
  llvm::StructType *lower_struct(const Type *type);
  llvm::FunctionType *lower_signature(const Type *fun, bool is_main);
  llvm::IntegerType *size_type();
  llvm::Value *size_of(const Type *type);
  llvm::Value *to_size(llvm::Value *value, const Type *type);

  llvm::Function *declare_function(const FunDecl &fun);
  void emit_function(const FunDecl &fun, llvm::Function *function);
  llvm::AllocaInst *create_slot(llvm::Type *type, const llvm::Twine &name);

  void emit_block(const Block &block);
  void emit_stmt(const Stmt &stmt);
  void emit(const Stmt::Let &node);
  void emit(const Stmt::If &node);
  void emit(const Stmt::Loop &node);
  void emit(const Stmt::Match &node);
  void emit(const Stmt::Return &node);
  void emit(const Stmt::Break &node);
  void emit(const Stmt::Continue &node);
  void emit(const Stmt::Nested &node);
  void emit(const Stmt::Free &node);
  void emit(const Stmt::ExprStmt &node);

  llvm::BasicBlock *new_block(const llvm::Twine &name);
  void start_block(llvm::BasicBlock *block);
  void branch_to(llvm::BasicBlock *block);
  bool block_terminated() const;

  llvm::Value *emit_value(const Expr &expr);
  llvm::Value *emit_address(const Expr &expr);
  bool is_place(const Expr &expr) const;
  llvm::Value *field_address(const Expr::Field &node);
  llvm::Value *index_address(const Expr::Index &node);

  llvm::Value *value(const Expr &expr, const Expr::Literal &node);
  llvm::Value *value(const Expr &expr, const Expr::Name &node);
  llvm::Value *value(const Expr &expr, const Expr::Binary &node);
  llvm::Value *value(const Expr &expr, const Expr::Unary &node);
  llvm::Value *value(const Expr &expr, const Expr::Ternary &node);
  llvm::Value *value(const Expr &expr, const Expr::Call &node);
  llvm::Value *value(const Expr &expr, const Expr::Index &node);
  llvm::Value *value(const Expr &expr, const Expr::Field &node);
  llvm::Value *value(const Expr &expr, const Expr::As &node);
  llvm::Value *value(const Expr &expr, const Expr::StructLit &node);
  llvm::Value *value(const Expr &expr, const Expr::ArrayLit &node);
  llvm::Value *value(const Expr &expr, const Expr::New &node);
  llvm::Value *value(const Expr &expr, const Expr::Lambda &node);

  llvm::Value *emit_arithmetic(BinOp op, llvm::Value *lhs, llvm::Value *rhs,
                               const Type *type);
  llvm::Value *emit_comparison(BinOp op, llvm::Value *lhs, llvm::Value *rhs,
                               const Type *type);
  llvm::Value *emit_logical(const Expr::Binary &node);
  llvm::Value *emit_assignment(const Expr::Binary &node);
  llvm::Value *emit_cast(llvm::Value *value, const Type *from, const Type *to);
  llvm::Value *emit_aggregate(llvm::Type *type, const std::vector<Expr> &items);

  llvm::Value *emit_write(const std::vector<Expr> &args, bool newline);
  llvm::Value *emit_read(const std::vector<Expr> &args);
  llvm::FunctionCallee runtime(Runtime function);
  llvm::Constant *c_string(const std::string &text);

  llvm::LLVMContext &context_;
  std::unique_ptr<llvm::Module> module_;
  llvm::IRBuilder<> builder_;

  std::unordered_map<const Variable *, llvm::Value *> slots_;
  std::unordered_map<const FunDecl *, llvm::Function *> functions_;
  std::unordered_map<const Type *, llvm::StructType *> structs_;
  std::unordered_map<std::string, llvm::Constant *> strings_;
  std::vector<std::pair<const FunDecl *, llvm::Function *>> pending_lambdas_;

  llvm::Function *function_ = nullptr;
  llvm::AllocaInst *last_slot_ = nullptr;
  bool in_main_ = false;
  std::vector<LoopTargets> loops_;
  unsigned lambda_count_ = 0;
};

} // namespace xiaoyu
