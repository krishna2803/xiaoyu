// expressions to LLVM IR. structs and arrays move around as whole llvm
// values, fine for now but big arrays would want memcpy
// AI was used in the generation of this file

#include "generator.hh"

#include "utils/overloaded.hh"

#include <llvm/IR/Constants.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Function.h>
#include <llvm/Support/Casting.h>
#include <llvm/Support/ErrorHandling.h>

#include <format>
#include <string>

namespace xiaoyu {
namespace {

bool is_signed_int(const Type *type) {
  return (type->is_int() && type->is_signed) || type->is_enum();
}

} // namespace

llvm::Value *Generator::emit_value(const Expr &expr) {
  return std::visit([&](const auto &node) { return value(expr, node); },
                    expr.data);
}

bool Generator::is_place(const Expr &expr) const {
  if (const auto *name = std::get_if<Expr::Name>(&expr.data)) {
    return std::holds_alternative<const Variable *>(name->target);
  }
  if (const auto *unary = std::get_if<Expr::Unary>(&expr.data)) {
    return unary->op == UnOp::Deref;
  }
  if (const auto *field = std::get_if<Expr::Field>(&expr.data)) {
    return field->kind == Expr::Field::Kind::StructMember &&
           (field->through_ref || is_place(*field->base));
  }
  if (const auto *index = std::get_if<Expr::Index>(&expr.data)) {
    return index->base->type->is_ref() || is_place(*index->base);
  }
  return false;
}

llvm::Value *Generator::emit_address(const Expr &expr) {
  if (is_place(expr)) {
    if (const auto *name = std::get_if<Expr::Name>(&expr.data)) {
      return slots_.at(std::get<const Variable *>(name->target));
    }
    if (const auto *unary = std::get_if<Expr::Unary>(&expr.data)) {
      return emit_value(*unary->operand);
    }
    if (const auto *field = std::get_if<Expr::Field>(&expr.data)) {
      return field_address(*field);
    }
    return index_address(std::get<Expr::Index>(expr.data));
  }
  llvm::Value *value = emit_value(expr);
  llvm::AllocaInst *slot = create_slot(value->getType(), "tmp");
  builder_.CreateStore(value, slot);
  return slot;
}

llvm::Value *Generator::field_address(const Expr::Field &node) {
  const Type *base = node.base->type;
  const Type *record = node.through_ref ? base->element : base;
  llvm::Value *pointer =
      node.through_ref ? emit_value(*node.base) : emit_address(*node.base);
  return builder_.CreateStructGEP(lower(record), pointer, node.index,
                                  node.name);
}

llvm::Value *Generator::index_address(const Expr::Index &node) {
  const Type *base = node.base->type;
  llvm::Value *pointer =
      base->is_ref() ? emit_value(*node.base) : emit_address(*node.base);
  llvm::Value *index = to_size(emit_value(*node.index), node.index->type);
  const Type *array = base->is_ref() ? base->element : base;
  if (!array->is_array()) {
    return builder_.CreateInBoundsGEP(lower(array), pointer, index);
  }
  llvm::Value *zero = llvm::ConstantInt::get(size_type(), 0);
  return builder_.CreateInBoundsGEP(lower(array), pointer, {zero, index});
}

llvm::Value *Generator::value(const Expr &expr, const Expr::Literal &node) {
  const Type *type = expr.type;
  switch (node.token.kind) {
  case TokenKind::IntLiteral:
    if (type->is_float()) {
      return llvm::ConstantFP::get(lower(type), node.float_value);
    }
    return llvm::ConstantInt::get(lower(type), node.int_value);
  case TokenKind::CharLiteral:
    return llvm::ConstantInt::get(lower(type), node.int_value);
  case TokenKind::FloatLiteral:
    return llvm::ConstantFP::get(lower(type), node.float_value);
  case TokenKind::StringLiteral:
    if (type->is_array()) {
      std::string bytes = node.string_value;
      bytes.resize(type->length, '\0');
      return llvm::ConstantDataArray::getString(context_, bytes, false);
    }
    return c_string(node.string_value);
  case TokenKind::KwTrue:
  case TokenKind::KwFalse:
    return builder_.getInt1(node.int_value != 0);
  case TokenKind::KwNil:
    return llvm::ConstantPointerNull::get(builder_.getPtrTy());
  default:
    llvm_unreachable("unexpected literal token");
  }
}

llvm::Value *Generator::value(const Expr &, const Expr::Name &node) {
  return std::visit(Overloaded{
                        [&](const Variable *var) -> llvm::Value * {
                          return builder_.CreateLoad(lower(var->type),
                                                     slots_.at(var));
                        },
                        [&](const FunDecl *fun) -> llvm::Value * {
                          return functions_.at(fun);
                        },
                        [](const auto &) -> llvm::Value * {
                          llvm_unreachable("name does not denote a value");
                        },
                    },
                    node.target);
}

llvm::Value *Generator::value(const Expr &expr, const Expr::Binary &node) {
  if (is_assignment(node.op)) {
    return emit_assignment(node);
  }
  if (node.op == BinOp::And || node.op == BinOp::Or) {
    return emit_logical(node);
  }
  llvm::Value *lhs = emit_value(*node.left);
  llvm::Value *rhs = emit_value(*node.right);
  if (is_comparison(node.op)) {
    const Type *operand =
        node.left->type->is_nil() ? node.right->type : node.left->type;
    return emit_comparison(node.op, lhs, rhs, operand);
  }
  return emit_arithmetic(node.op, lhs, rhs, expr.type);
}

// picks the llvm instruction for an arithmetic operator by type and signedness
llvm::Value *Generator::emit_arithmetic(BinOp op, llvm::Value *lhs,
                                        llvm::Value *rhs, const Type *type) {
  bool is_float = type->is_float();
  bool is_signed = is_signed_int(type);
  switch (op) {
  case BinOp::Add:
    return is_float ? builder_.CreateFAdd(lhs, rhs)
                    : builder_.CreateAdd(lhs, rhs);
  case BinOp::Sub:
    return is_float ? builder_.CreateFSub(lhs, rhs)
                    : builder_.CreateSub(lhs, rhs);
  case BinOp::Mul:
    return is_float ? builder_.CreateFMul(lhs, rhs)
                    : builder_.CreateMul(lhs, rhs);
  case BinOp::Div:
    if (is_float) {
      return builder_.CreateFDiv(lhs, rhs);
    }
    return is_signed ? builder_.CreateSDiv(lhs, rhs)
                     : builder_.CreateUDiv(lhs, rhs);
  case BinOp::Mod:
    if (is_float) {
      return builder_.CreateFRem(lhs, rhs);
    }
    return is_signed ? builder_.CreateSRem(lhs, rhs)
                     : builder_.CreateURem(lhs, rhs);
  case BinOp::BitAnd:
    return builder_.CreateAnd(lhs, rhs);
  case BinOp::BitOr:
    return builder_.CreateOr(lhs, rhs);
  case BinOp::BitXor:
    return builder_.CreateXor(lhs, rhs);
  case BinOp::Shl:
    return builder_.CreateShl(lhs, rhs);
  case BinOp::Shr:
    return is_signed ? builder_.CreateAShr(lhs, rhs)
                     : builder_.CreateLShr(lhs, rhs);
  default:
    llvm_unreachable("not an arithmetic operator");
  }
}

// picks the icmp or fcmp predicate for a comparison
llvm::Value *Generator::emit_comparison(BinOp op, llvm::Value *lhs,
                                        llvm::Value *rhs, const Type *type) {
  using Predicate = llvm::CmpInst::Predicate;
  if (type->is_float()) {
    switch (op) {
    case BinOp::Eq:
      return builder_.CreateFCmp(Predicate::FCMP_OEQ, lhs, rhs);
    case BinOp::Neq:
      return builder_.CreateFCmp(Predicate::FCMP_UNE, lhs, rhs);
    case BinOp::Lt:
      return builder_.CreateFCmp(Predicate::FCMP_OLT, lhs, rhs);
    case BinOp::Gt:
      return builder_.CreateFCmp(Predicate::FCMP_OGT, lhs, rhs);
    case BinOp::Leq:
      return builder_.CreateFCmp(Predicate::FCMP_OLE, lhs, rhs);
    case BinOp::Geq:
      return builder_.CreateFCmp(Predicate::FCMP_OGE, lhs, rhs);
    default:
      llvm_unreachable("not a comparison operator");
    }
  }
  bool is_signed = is_signed_int(type);
  switch (op) {
  case BinOp::Eq:
    return builder_.CreateICmpEQ(lhs, rhs);
  case BinOp::Neq:
    return builder_.CreateICmpNE(lhs, rhs);
  case BinOp::Lt:
    return is_signed ? builder_.CreateICmpSLT(lhs, rhs)
                     : builder_.CreateICmpULT(lhs, rhs);
  case BinOp::Gt:
    return is_signed ? builder_.CreateICmpSGT(lhs, rhs)
                     : builder_.CreateICmpUGT(lhs, rhs);
  case BinOp::Leq:
    return is_signed ? builder_.CreateICmpSLE(lhs, rhs)
                     : builder_.CreateICmpULE(lhs, rhs);
  case BinOp::Geq:
    return is_signed ? builder_.CreateICmpSGE(lhs, rhs)
                     : builder_.CreateICmpUGE(lhs, rhs);
  default:
    llvm_unreachable("not a comparison operator");
  }
}

llvm::Value *Generator::emit_logical(const Expr::Binary &node) {
  bool is_and = node.op == BinOp::And;
  llvm::BasicBlock *rhs_block = new_block(is_and ? "and.rhs" : "or.rhs");
  llvm::BasicBlock *end = new_block(is_and ? "and.end" : "or.end");

  llvm::Value *lhs = emit_value(*node.left);
  llvm::BasicBlock *lhs_end = builder_.GetInsertBlock();
  if (is_and) {
    builder_.CreateCondBr(lhs, rhs_block, end);
  } else {
    builder_.CreateCondBr(lhs, end, rhs_block);
  }

  start_block(rhs_block);
  llvm::Value *rhs = emit_value(*node.right);
  llvm::BasicBlock *rhs_end = builder_.GetInsertBlock();
  builder_.CreateBr(end);

  start_block(end);
  llvm::PHINode *result = builder_.CreatePHI(builder_.getInt1Ty(), 2);
  result->addIncoming(builder_.getInt1(!is_and), lhs_end);
  result->addIncoming(rhs, rhs_end);
  return result;
}

llvm::Value *Generator::emit_assignment(const Expr::Binary &node) {
  const Type *type = node.left->type;
  llvm::Value *address = emit_address(*node.left);
  llvm::Value *result = nullptr;
  if (node.op == BinOp::Assign) {
    result = emit_value(*node.right);
  } else {
    llvm::Value *current = builder_.CreateLoad(lower(type), address);
    result = emit_arithmetic(compound_base(node.op), current,
                             emit_value(*node.right), type);
  }
  builder_.CreateStore(result, address);
  return result;
}

llvm::Value *Generator::value(const Expr &expr, const Expr::Unary &node) {
  switch (node.op) {
  case UnOp::Neg: {
    llvm::Value *operand = emit_value(*node.operand);
    return expr.type->is_float() ? builder_.CreateFNeg(operand)
                                 : builder_.CreateNeg(operand);
  }
  case UnOp::Not:
  case UnOp::BitNot:
    return builder_.CreateNot(emit_value(*node.operand));
  case UnOp::AddressOf:
    return emit_address(*node.operand);
  case UnOp::Deref:
    return builder_.CreateLoad(lower(expr.type), emit_value(*node.operand));
  case UnOp::Backtick:
    break;
  }
  llvm_unreachable("operator has no lowering");
}

llvm::Value *Generator::value(const Expr &expr, const Expr::Ternary &node) {
  llvm::BasicBlock *then_block = new_block("cond.then");
  llvm::BasicBlock *else_block = new_block("cond.else");
  llvm::BasicBlock *end = new_block("cond.end");
  builder_.CreateCondBr(emit_value(*node.cond), then_block, else_block);

  start_block(then_block);
  llvm::Value *then_value = emit_value(*node.then_expr);
  llvm::BasicBlock *then_end = builder_.GetInsertBlock();
  builder_.CreateBr(end);

  start_block(else_block);
  llvm::Value *else_value = emit_value(*node.else_expr);
  llvm::BasicBlock *else_end = builder_.GetInsertBlock();
  builder_.CreateBr(end);

  start_block(end);
  llvm::PHINode *result = builder_.CreatePHI(lower(expr.type), 2);
  result->addIncoming(then_value, then_end);
  result->addIncoming(else_value, else_end);
  return result;
}

llvm::Value *Generator::value(const Expr &, const Expr::Call &node) {
  if (node.builtin) {
    switch (*node.builtin) {
    case Builtin::Write:
      return emit_write(node.args, false);
    case Builtin::WriteLine:
      return emit_write(node.args, true);
    case Builtin::Read:
      return emit_read(node.args);
    }
  }

  llvm::Value *callee = emit_value(*node.callee);
  std::vector<llvm::Value *> args;
  for (const Expr &arg : node.args) {
    args.push_back(emit_value(arg));
  }
  if (auto *function = llvm::dyn_cast<llvm::Function>(callee)) {
    return builder_.CreateCall(function, args);
  }
  return builder_.CreateCall(lower_signature(node.callee->type, false), callee,
                             args);
}

llvm::Value *Generator::value(const Expr &expr, const Expr::Index &node) {
  return builder_.CreateLoad(lower(expr.type), index_address(node));
}

llvm::Value *Generator::value(const Expr &expr, const Expr::Field &node) {
  if (node.kind == Expr::Field::Kind::EnumVariant) {
    return builder_.getInt32(node.index);
  }
  if (!node.through_ref && !is_place(*node.base)) {
    return builder_.CreateExtractValue(emit_value(*node.base), node.index);
  }
  return builder_.CreateLoad(lower(expr.type), field_address(node));
}

llvm::Value *Generator::value(const Expr &expr, const Expr::As &node) {
  return emit_cast(emit_value(*node.operand), node.operand->type, expr.type);
}

llvm::Value *Generator::emit_cast(llvm::Value *value, const Type *from,
                                  const Type *to) {
  if (from == to || to->is_ref()) {
    return value;
  }
  llvm::Type *target = lower(to);
  if (from->is_float()) {
    if (to->is_float()) {
      return builder_.CreateFPCast(value, target);
    }
    return is_signed_int(to) ? builder_.CreateFPToSI(value, target)
                             : builder_.CreateFPToUI(value, target);
  }
  bool is_signed = is_signed_int(from);
  if (to->is_float()) {
    return is_signed ? builder_.CreateSIToFP(value, target)
                     : builder_.CreateUIToFP(value, target);
  }
  return builder_.CreateIntCast(value, target, is_signed);
}

llvm::Value *Generator::emit_aggregate(llvm::Type *type,
                                       const std::vector<Expr> &items) {
  llvm::Value *aggregate = llvm::PoisonValue::get(type);
  for (unsigned i = 0; i < items.size(); ++i) {
    aggregate = builder_.CreateInsertValue(aggregate, emit_value(items[i]), i);
  }
  return aggregate;
}

llvm::Value *Generator::value(const Expr &expr, const Expr::StructLit &node) {
  return emit_aggregate(lower(expr.type), node.fields);
}

llvm::Value *Generator::value(const Expr &expr, const Expr::ArrayLit &node) {
  return emit_aggregate(lower(expr.type), node.elements);
}

llvm::Value *Generator::value(const Expr &, const Expr::New &node) {
  llvm::Value *size = size_of(node.allocated);
  if (node.count != nullptr) {
    llvm::Value *count = to_size(emit_value(*node.count), node.count->type);
    return builder_.CreateCall(runtime(Runtime::Calloc), {count, size});
  }
  if (!node.has_fields) {
    llvm::Value *one = llvm::ConstantInt::get(size_type(), 1);
    return builder_.CreateCall(runtime(Runtime::Calloc), {one, size});
  }
  llvm::Value *pointer = builder_.CreateCall(runtime(Runtime::Malloc), {size});
  builder_.CreateStore(emit_aggregate(lower(node.allocated), node.fields),
                       pointer);
  return pointer;
}

llvm::Value *Generator::value(const Expr &, const Expr::Lambda &node) {
  std::string name =
      std::format("{}.lambda.{}", function_->getName().str(), lambda_count_++);
  llvm::Function *function = llvm::Function::Create(
      lower_signature(node.fun->type, false), llvm::Function::InternalLinkage,
      name, module_.get());
  pending_lambdas_.emplace_back(node.fun.get(), function);
  return function;
}

} // namespace xiaoyu
