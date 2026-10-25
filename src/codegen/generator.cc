// module setup, type lowering, functions and statements. every local is an
// alloca and no passes run after
// AI was used here to verify the correctness of the code and for the
// boilerplate generation

#include "generator.hh"

#include "codegen/codegen.hh"
#include "codegen/target.hh"

#include <llvm/IR/Constants.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/raw_ostream.h>

namespace xiaoyu {

Generator::Generator(llvm::LLVMContext &context, const Target &target,
                     std::string_view source_name)
    : context_(context),
      module_(std::make_unique<llvm::Module>(source_name, context)),
      builder_(context) {
  module_->setSourceFileName(source_name);
  target.configure(*module_);
}

std::unique_ptr<llvm::Module> Generator::generate(const Program &program) {
  std::vector<const FunDecl *> functions;
  for (const Item &item : program.items) {
    if (const auto *fun = std::get_if<FunDecl>(&item)) {
      functions.push_back(fun);
      functions_[fun] = declare_function(*fun);
    }
  }
  for (const FunDecl *fun : functions) {
    emit_function(*fun, functions_.at(fun));
    while (!pending_lambdas_.empty()) {
      auto [lambda, function] = pending_lambdas_.back();
      pending_lambdas_.pop_back();
      emit_function(*lambda, function);
    }
  }
  return std::move(module_);
}

llvm::Type *Generator::lower(const Type *type) {
  switch (type->kind) {
  case TypeKind::Void:
    return builder_.getVoidTy();
  case TypeKind::Bool:
    return builder_.getInt1Ty();
  case TypeKind::Int:
    return builder_.getIntNTy(type->bits);
  case TypeKind::Float:
    return type->bits == 64 ? builder_.getDoubleTy() : builder_.getFloatTy();
  case TypeKind::Nil:
  case TypeKind::Ref:
  case TypeKind::Fun:
    return builder_.getPtrTy();
  case TypeKind::Array:
    return llvm::ArrayType::get(lower(type->element), type->length);
  case TypeKind::Struct:
    return lower_struct(type);
  case TypeKind::Enum:
    return builder_.getInt32Ty();
  }
  llvm_unreachable("unknown type kind");
}

llvm::StructType *Generator::lower_struct(const Type *type) {
  if (auto it = structs_.find(type); it != structs_.end()) {
    return it->second;
  }
  auto *lowered = llvm::StructType::create(context_, "struct." + type->name);
  structs_[type] = lowered;
  std::vector<llvm::Type *> fields;
  for (const StructField &field : type->fields) {
    fields.push_back(lower(field.type));
  }
  lowered->setBody(fields);
  return lowered;
}

llvm::FunctionType *Generator::lower_signature(const Type *fun, bool is_main) {
  std::vector<llvm::Type *> params;
  for (const Type *param : fun->params) {
    params.push_back(lower(param));
  }
  llvm::Type *result = is_main && fun->result->is_void() ? builder_.getInt32Ty()
                                                         : lower(fun->result);
  return llvm::FunctionType::get(result, params, false);
}

llvm::IntegerType *Generator::size_type() {
  return builder_.getIntNTy(module_->getDataLayout().getPointerSizeInBits());
}

llvm::Value *Generator::size_of(const Type *type) {
  std::uint64_t size =
      module_->getDataLayout().getTypeAllocSize(lower(type)).getFixedValue();
  return llvm::ConstantInt::get(size_type(), size);
}

llvm::Value *Generator::to_size(llvm::Value *value, const Type *type) {
  return builder_.CreateIntCast(value, size_type(), type->is_signed);
}

llvm::Function *Generator::declare_function(const FunDecl &fun) {
  bool is_main = fun.name == "main";
  auto linkage = is_main ? llvm::Function::ExternalLinkage
                         : llvm::Function::InternalLinkage;
  return llvm::Function::Create(lower_signature(fun.type, is_main), linkage,
                                fun.name, module_.get());
}

void Generator::emit_function(const FunDecl &fun, llvm::Function *function) {
  function_ = function;
  last_slot_ = nullptr;
  in_main_ = fun.name == "main";
  loops_.clear();

  builder_.SetInsertPoint(
      llvm::BasicBlock::Create(context_, "entry", function));
  for (unsigned i = 0; i < fun.params.size(); ++i) {
    const Variable &var = fun.params[i].var;
    llvm::Argument *arg = function->getArg(i);
    arg->setName(var.name);
    llvm::AllocaInst *slot = create_slot(arg->getType(), var.name + ".addr");
    builder_.CreateStore(arg, slot);
    slots_[&var] = slot;
  }

  emit_block(fun.body);
  if (block_terminated()) {
    return;
  }
  if (!fun.type->result->is_void()) {
    builder_.CreateUnreachable();
  } else if (in_main_) {
    builder_.CreateRet(builder_.getInt32(0));
  } else {
    builder_.CreateRetVoid();
  }
}

llvm::AllocaInst *Generator::create_slot(llvm::Type *type,
                                         const llvm::Twine &name) {
  llvm::BasicBlock &entry = function_->getEntryBlock();
  llvm::IRBuilder<> builder(context_);
  if (last_slot_ == nullptr) {
    builder.SetInsertPoint(&entry, entry.begin());
  } else {
    builder.SetInsertPoint(&entry, std::next(last_slot_->getIterator()));
  }
  last_slot_ = builder.CreateAlloca(type, nullptr, name);
  return last_slot_;
}

llvm::BasicBlock *Generator::new_block(const llvm::Twine &name) {
  return llvm::BasicBlock::Create(context_, name);
}

void Generator::start_block(llvm::BasicBlock *block) {
  function_->insert(function_->end(), block);
  builder_.SetInsertPoint(block);
}

void Generator::branch_to(llvm::BasicBlock *block) {
  if (!block_terminated()) {
    builder_.CreateBr(block);
  }
}

bool Generator::block_terminated() const {
  const llvm::BasicBlock *block = builder_.GetInsertBlock();
  return !block->empty() && block->back().isTerminator();
}

void Generator::emit_block(const Block &block) {
  for (const Stmt &stmt : block.items) {
    if (block_terminated()) {
      return;
    }
    emit_stmt(stmt);
  }
}

void Generator::emit_stmt(const Stmt &stmt) {
  std::visit([&](const auto &node) { emit(node); }, stmt.data);
}

void Generator::emit(const Stmt::Let &node) {
  llvm::Type *type = lower(node.var.type);
  llvm::Value *value =
      node.init ? emit_value(*node.init) : llvm::Constant::getNullValue(type);
  llvm::AllocaInst *slot = create_slot(type, node.var.name);
  builder_.CreateStore(value, slot);
  slots_[&node.var] = slot;
}

void Generator::emit(const Stmt::If &node) {
  llvm::BasicBlock *end = new_block("if.end");
  bool has_else = node.else_block != nullptr;

  auto emit_arm = [&](const Expr &cond, const Block &body, bool last) {
    llvm::BasicBlock *then_block = new_block("if.then");
    llvm::BasicBlock *else_block =
        last && !has_else ? end : new_block("if.else");
    builder_.CreateCondBr(emit_value(cond), then_block, else_block);
    start_block(then_block);
    emit_block(body);
    branch_to(end);
    if (else_block != end) {
      start_block(else_block);
    }
  };

  emit_arm(node.cond, *node.then_block, node.elifs.empty());
  for (std::size_t i = 0; i < node.elifs.size(); ++i) {
    emit_arm(node.elifs[i].cond, *node.elifs[i].body,
             i + 1 == node.elifs.size());
  }
  if (has_else) {
    emit_block(*node.else_block);
    branch_to(end);
  }
  start_block(end);
}

void Generator::emit(const Stmt::Loop &node) {
  llvm::BasicBlock *body = new_block("loop.body");
  llvm::BasicBlock *exit = new_block("loop.end");
  llvm::BasicBlock *next = body;

  if (node.until) {
    next = new_block("loop.cond");
    builder_.CreateBr(next);
    start_block(next);
    builder_.CreateCondBr(emit_value(*node.until), exit, body);
  } else {
    builder_.CreateBr(body);
  }

  loops_.push_back(LoopTargets{next, exit});
  start_block(body);
  emit_block(*node.body);
  branch_to(next);
  loops_.pop_back();
  start_block(exit);
}

void Generator::emit(const Stmt::Match &node) {
  llvm::Value *scrutinee = emit_value(node.scrutinee);
  auto *type = llvm::cast<llvm::IntegerType>(scrutinee->getType());
  llvm::BasicBlock *end = new_block("match.end");

  std::vector<llvm::BasicBlock *> blocks;
  llvm::BasicBlock *fallback = end;
  for (const Stmt::MatchArm &arm : node.arms) {
    blocks.push_back(new_block(arm.is_default ? "match.default" : "match.arm"));
    if (arm.is_default) {
      fallback = blocks.back();
    }
  }

  llvm::SwitchInst *dispatch =
      builder_.CreateSwitch(scrutinee, fallback, node.arms.size());
  for (std::size_t i = 0; i < node.arms.size(); ++i) {
    const Stmt::MatchArm &arm = node.arms[i];
    if (!arm.is_default) {
      dispatch->addCase(llvm::ConstantInt::get(type, arm.value), blocks[i]);
    }
  }
  for (std::size_t i = 0; i < node.arms.size(); ++i) {
    start_block(blocks[i]);
    emit_block(*node.arms[i].body);
    branch_to(end);
  }
  start_block(end);
}

void Generator::emit(const Stmt::Return &node) {
  if (node.value) {
    builder_.CreateRet(emit_value(*node.value));
  } else if (in_main_) {
    builder_.CreateRet(builder_.getInt32(0));
  } else {
    builder_.CreateRetVoid();
  }
}

void Generator::emit(const Stmt::Break &) {
  builder_.CreateBr(loops_.back().exit);
}

void Generator::emit(const Stmt::Continue &) {
  builder_.CreateBr(loops_.back().next);
}

void Generator::emit(const Stmt::Nested &node) { emit_block(*node.block); }

void Generator::emit(const Stmt::Free &node) {
  builder_.CreateCall(runtime(Runtime::Free), {emit_value(node.pointer)});
}

void Generator::emit(const Stmt::ExprStmt &node) { emit_value(node.expr); }

llvm::FunctionCallee Generator::runtime(Runtime function) {
  llvm::Type *ptr = builder_.getPtrTy();
  llvm::Type *size = size_type();
  switch (function) {
  case Runtime::Printf:
    return module_->getOrInsertFunction(
        "printf", llvm::FunctionType::get(builder_.getInt32Ty(), {ptr}, true));
  case Runtime::Scanf:
    return module_->getOrInsertFunction(
        "scanf", llvm::FunctionType::get(builder_.getInt32Ty(), {ptr}, true));
  case Runtime::Malloc:
    return module_->getOrInsertFunction(
        "malloc", llvm::FunctionType::get(ptr, {size}, false));
  case Runtime::Calloc:
    return module_->getOrInsertFunction(
        "calloc", llvm::FunctionType::get(ptr, {size, size}, false));
  case Runtime::Free:
    return module_->getOrInsertFunction(
        "free", llvm::FunctionType::get(builder_.getVoidTy(), {ptr}, false));
  }
  llvm_unreachable("unknown runtime function");
}

llvm::Constant *Generator::c_string(const std::string &text) {
  auto [it, inserted] = strings_.try_emplace(text, nullptr);
  if (inserted) {
    it->second = builder_.CreateGlobalString(text, ".str");
  }
  return it->second;
}

std::optional<std::string> generate_ir(const Program &program,
                                       const Target &target,
                                       std::string_view source_name,
                                       std::string &error) {
  llvm::LLVMContext context;
  std::unique_ptr<llvm::Module> module =
      Generator(context, target, source_name).generate(program);

  {
    llvm::raw_string_ostream errors(error);
    if (llvm::verifyModule(*module, &errors)) {
      return std::nullopt;
    }
  }
  std::string ir;
  {
    llvm::raw_string_ostream stream(ir);
    module->print(stream, nullptr);
  }
  return ir;
}

} // namespace xiaoyu
