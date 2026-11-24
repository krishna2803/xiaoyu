// prints the ir close enough to llvm that lli and llc take it, floats go
// out as hex so nothing gets rounded
// AI was used to help with this file

#include "ir/printer.hh"

#include <bit>
#include <format>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace xiaoyu::ir {
namespace {

constexpr bool is_plain_name_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '$' || c == '-';
}

bool is_number(std::string_view name) {
  return !name.empty() &&
         name.find_first_not_of("0123456789") == std::string_view::npos;
}

// %name, or %"name" when it has characters llvm would choke on
std::string quoted(char sigil, std::string_view name) {
  bool plain = !name.empty() && !(name[0] >= '0' && name[0] <= '9');
  for (char c : name) {
    plain = plain && is_plain_name_char(c);
  }
  if (plain || is_number(name)) {
    return std::format("{}{}", sigil, name);
  }
  std::string text = std::format("{}\"", sigil);
  for (char c : name) {
    if (c == '"' || c == '\\' || static_cast<unsigned char>(c) < 0x20) {
      text += std::format("\\{:02X}", static_cast<unsigned char>(c));
    } else {
      text += c;
    }
  }
  return text + '"';
}

// spelling of the binary and cast opcodes
std::string_view opcode_name(Opcode opcode) {
  switch (opcode) {
  case Opcode::Add:
    return "add";
  case Opcode::Sub:
    return "sub";
  case Opcode::Mul:
    return "mul";
  case Opcode::SDiv:
    return "sdiv";
  case Opcode::UDiv:
    return "udiv";
  case Opcode::SRem:
    return "srem";
  case Opcode::URem:
    return "urem";
  case Opcode::And:
    return "and";
  case Opcode::Or:
    return "or";
  case Opcode::Xor:
    return "xor";
  case Opcode::Shl:
    return "shl";
  case Opcode::LShr:
    return "lshr";
  case Opcode::AShr:
    return "ashr";
  case Opcode::FAdd:
    return "fadd";
  case Opcode::FSub:
    return "fsub";
  case Opcode::FMul:
    return "fmul";
  case Opcode::FDiv:
    return "fdiv";
  case Opcode::FRem:
    return "frem";
  case Opcode::Trunc:
    return "trunc";
  case Opcode::ZExt:
    return "zext";
  case Opcode::SExt:
    return "sext";
  case Opcode::FPTrunc:
    return "fptrunc";
  case Opcode::FPExt:
    return "fpext";
  case Opcode::FPToSI:
    return "fptosi";
  case Opcode::FPToUI:
    return "fptoui";
  case Opcode::SIToFP:
    return "sitofp";
  case Opcode::UIToFP:
    return "uitofp";
  case Opcode::PtrToInt:
    return "ptrtoint";
  case Opcode::IntToPtr:
    return "inttoptr";
  case Opcode::BitCast:
    return "bitcast";
  default:
    return "";
  }
}

// spelling of a predicate
std::string_view predicate_name(Predicate predicate) {
  switch (predicate) {
  case Predicate::Eq:
    return "eq";
  case Predicate::Ne:
    return "ne";
  case Predicate::Ugt:
  case Predicate::FUgt:
    return "ugt";
  case Predicate::Uge:
  case Predicate::FUge:
    return "uge";
  case Predicate::Ult:
  case Predicate::FUlt:
    return "ult";
  case Predicate::Ule:
  case Predicate::FUle:
    return "ule";
  case Predicate::Sgt:
    return "sgt";
  case Predicate::Sge:
    return "sge";
  case Predicate::Slt:
    return "slt";
  case Predicate::Sle:
    return "sle";
  case Predicate::False:
    return "false";
  case Predicate::Oeq:
    return "oeq";
  case Predicate::Ogt:
    return "ogt";
  case Predicate::Oge:
    return "oge";
  case Predicate::Olt:
    return "olt";
  case Predicate::Ole:
    return "ole";
  case Predicate::One:
    return "one";
  case Predicate::Ord:
    return "ord";
  case Predicate::Ueq:
    return "ueq";
  case Predicate::Une:
    return "une";
  case Predicate::Uno:
    return "uno";
  case Predicate::True:
    return "true";
  }
  return "";
}

// prints one module to .ll text
class Printer {
public:
  explicit Printer(const Module &module) : module_(module) {}

  std::string print();

private:
  std::string type(const Type *type) const;
  std::string value(const Value *value) const;
  std::string typed(const Value *value) const;
  std::string block(const BasicBlock *block) const;
  std::string constant(const Constant *constant) const;

  void number_function(const Function &function);
  void print_global(const Global &global);
  void print_function(const Function &function);
  void print_instruction(const Instruction &inst);

  const Module &module_;
  std::string out_;
  std::unordered_map<const Value *, std::string> locals_;
  std::unordered_map<const BasicBlock *, std::string> blocks_;
};

// a type as llvm writes it
std::string Printer::type(const Type *t) const {
  switch (t->kind) {
  case TypeKind::Void:
    return "void";
  case TypeKind::Int:
    return std::format("i{}", t->bits);
  case TypeKind::Float:
    return "float";
  case TypeKind::Double:
    return "double";
  case TypeKind::Ptr:
    return "ptr";
  case TypeKind::Label:
    return "label";
  case TypeKind::Array:
    return std::format("[{} x {}]", t->length, type(t->element));
  case TypeKind::Struct: {
    if (!t->name.empty()) {
      return quoted('%', t->name);
    }
    if (t->fields.empty()) {
      return "{}";
    }
    std::string text = "{ ";
    for (std::size_t i = 0; i < t->fields.size(); ++i) {
      text += (i == 0 ? "" : ", ") + type(t->fields[i]);
    }
    return text + " }";
  }
  case TypeKind::Fun: {
    std::string text = type(t->result) + " (";
    for (std::size_t i = 0; i < t->params.size(); ++i) {
      text += (i == 0 ? "" : ", ") + type(t->params[i]);
    }
    if (t->variadic) {
      text += t->params.empty() ? "..." : ", ...";
    }
    return text + ")";
  }
  }
  return "void";
}

// a constant as llvm writes it, floats as hex
std::string Printer::constant(const Constant *c) const {
  switch (c->kind) {
  case ValueKind::Int:
    if (c->type->bits == 1) {
      return c->int_value != 0 ? "true" : "false";
    }
    return std::to_string(sign_extend(c->int_value, c->type->bits));
  case ValueKind::Float: {
    // a float constant is written as the double with the same value
    double number =
        c->type->kind == TypeKind::Float
            ? static_cast<double>(static_cast<float>(c->float_value))
            : c->float_value;
    return std::format("0x{:016X}", std::bit_cast<std::uint64_t>(number));
  }
  case ValueKind::Null:
    return "null";
  case ValueKind::Undef:
    return "undef";
  case ValueKind::Zero:
    return "zeroinitializer";
  case ValueKind::Bytes: {
    std::string text = "c\"";
    for (char ch : c->bytes) {
      auto u = static_cast<unsigned char>(ch);
      if (u < 0x20 || u >= 0x7F || ch == '"' || ch == '\\') {
        text += std::format("\\{:02X}", u);
      } else {
        text += ch;
      }
    }
    return text + '"';
  }
  case ValueKind::Aggregate: {
    bool is_struct = c->type->is_struct();
    std::string text = is_struct ? "{ " : "[";
    for (std::size_t i = 0; i < c->elements.size(); ++i) {
      text += (i == 0 ? "" : ", ") + typed(c->elements[i]);
    }
    return text + (is_struct ? " }" : "]");
  }
  default:
    return "undef";
  }
}

std::string Printer::value(const Value *v) const {
  switch (v->kind) {
  case ValueKind::Global:
  case ValueKind::Function:
    return quoted('@', v->name);
  case ValueKind::Argument:
  case ValueKind::Instruction:
    return locals_.at(v);
  default:
    return constant(static_cast<const Constant *>(v));
  }
}

std::string Printer::typed(const Value *v) const {
  return type(v->type) + " " + value(v);
}

std::string Printer::block(const BasicBlock *b) const {
  return "%" + blocks_.at(b);
}

// llvm wants unnamed values numbered in order (args first, blocks share
// the counter), so numbers get handed out again on every print
void Printer::number_function(const Function &function) {
  locals_.clear();
  blocks_.clear();
  unsigned next = 0;
  std::unordered_set<std::string> taken;
  // passes can leave duplicate names, add a number so it still parses
  auto name = [&](const std::string &original) {
    if (original.empty() || is_number(original)) {
      return std::to_string(next++);
    }
    std::string unique = original;
    for (unsigned suffix = 1; taken.contains(unique); ++suffix) {
      unique = original + std::to_string(suffix);
    }
    taken.insert(unique);
    return quoted('%', unique).substr(1);
  };
  for (const auto &arg : function.args) {
    locals_[arg.get()] = "%" + name(arg->name);
  }
  for (const auto &b : function.blocks) {
    blocks_[b.get()] = name(b->name);
    for (const auto &inst : b->instructions) {
      if (!inst->type->is_void()) {
        locals_[inst.get()] = "%" + name(inst->name);
      }
    }
  }
}

// header, struct types, globals, definitions, then declarations
std::string Printer::print() {
  if (!module_.source_filename.empty()) {
    out_ += std::format("source_filename = \"{}\"\n", module_.source_filename);
  }
  if (!module_.datalayout.empty()) {
    out_ += std::format("target datalayout = \"{}\"\n", module_.datalayout);
  }
  if (!module_.triple.empty()) {
    out_ += std::format("target triple = \"{}\"\n", module_.triple);
  }

  if (!module_.types.named_structs().empty()) {
    out_ += '\n';
  }
  for (const auto &[name, t] : module_.types.named_structs()) {
    if (t->opaque) {
      out_ += std::format("{} = type opaque\n", quoted('%', name));
      continue;
    }
    std::string body = "{ ";
    for (std::size_t i = 0; i < t->fields.size(); ++i) {
      body += (i == 0 ? "" : ", ") + type(t->fields[i]);
    }
    out_ += std::format("{} = type {}\n", quoted('%', name),
                        t->fields.empty() ? "{}" : body + " }");
  }

  if (!module_.globals.empty()) {
    out_ += '\n';
  }
  for (const auto &global : module_.globals) {
    print_global(*global);
  }
  for (const auto &function : module_.functions) {
    if (!function->declaration) {
      print_function(*function);
    }
  }
  bool first = true;
  for (const auto &function : module_.functions) {
    if (function->declaration) {
      out_ += first ? "\n" : "";
      first = false;
      print_function(*function);
    }
  }
  return out_;
}

void Printer::print_global(const Global &global) {
  std::string linkage;
  if (global.is_private) {
    linkage = "private unnamed_addr ";
  } else if (global.internal) {
    linkage = "internal ";
  }
  out_ += std::format("{} = {}{} {} {}", quoted('@', global.name), linkage,
                      global.constant ? "constant" : "global",
                      type(global.value_type), value(global.init));
  if (global.align != 0) {
    out_ += std::format(", align {}", global.align);
  }
  out_ += '\n';
}

// declare line, or define with its blocks
void Printer::print_function(const Function &function) {
  const Type *signature = function.signature;
  if (function.declaration) {
    std::string params;
    for (std::size_t i = 0; i < signature->params.size(); ++i) {
      params += (i == 0 ? "" : ", ") + type(signature->params[i]);
    }
    if (signature->variadic) {
      params += params.empty() ? "..." : ", ...";
    }
    out_ += std::format("declare {} {}({})\n", type(signature->result),
                        quoted('@', function.name), params);
    return;
  }

  number_function(function);
  std::string params;
  for (std::size_t i = 0; i < function.args.size(); ++i) {
    params += (i == 0 ? "" : ", ") + typed(function.args[i].get());
  }
  out_ += std::format(
      "\ndefine {}{} {}({}) {{\n", function.internal ? "internal " : "",
      type(signature->result), quoted('@', function.name), params);
  for (std::size_t i = 0; i < function.blocks.size(); ++i) {
    const BasicBlock *b = function.blocks[i].get();
    if (i != 0) {
      out_ += '\n';
    }
    out_ += blocks_.at(b) + ":\n";
    for (const auto &inst : b->instructions) {
      out_ += "  ";
      print_instruction(*inst);
      out_ += '\n';
    }
  }
  out_ += "}\n";
}

// one instruction in llvm syntax
void Printer::print_instruction(const Instruction &inst) {
  if (!inst.type->is_void()) {
    out_ += locals_.at(&inst) + " = ";
  }
  const auto &ops = inst.operands;
  switch (inst.opcode) {
  case Opcode::Alloca:
    out_ += std::format("alloca {}, align {}", type(inst.allocated),
                        align_of(inst.allocated));
    return;
  case Opcode::Load:
    out_ += std::format("load {}, {}, align {}", type(inst.type), typed(ops[0]),
                        align_of(inst.type));
    return;
  case Opcode::Store:
    out_ += std::format("store {}, {}, align {}", typed(ops[0]), typed(ops[1]),
                        align_of(ops[0]->type));
    return;
  case Opcode::GetElementPtr:
    out_ += std::format("getelementptr {}", type(inst.allocated));
    for (const Value *op : ops) {
      out_ += ", " + typed(op);
    }
    return;
  case Opcode::FNeg:
    out_ += "fneg " + typed(ops[0]);
    return;
  case Opcode::ICmp:
  case Opcode::FCmp:
    out_ += std::format(
        "{} {} {}, {}", inst.opcode == Opcode::ICmp ? "icmp" : "fcmp",
        predicate_name(inst.predicate), typed(ops[0]), value(ops[1]));
    return;
  case Opcode::Select:
    out_ += std::format("select {}, {}, {}", typed(ops[0]), typed(ops[1]),
                        typed(ops[2]));
    return;
  case Opcode::Phi:
    out_ += "phi " + type(inst.type);
    for (std::size_t i = 0; i < ops.size(); ++i) {
      out_ += std::format("{} [ {}, {} ]", i == 0 ? "" : ",", value(ops[i]),
                          block(inst.targets[i]));
    }
    return;
  case Opcode::Call: {
    const Type *signature = inst.allocated;
    out_ += "call " +
            (signature->variadic ? type(signature) : type(signature->result)) +
            " " + value(ops[0]) + "(";
    for (std::size_t i = 1; i < ops.size(); ++i) {
      out_ += (i == 1 ? "" : ", ") + typed(ops[i]);
    }
    out_ += ")";
    return;
  }
  case Opcode::ExtractValue:
  case Opcode::InsertValue:
    out_ +=
        inst.opcode == Opcode::ExtractValue ? "extractvalue " : "insertvalue ";
    out_ += typed(ops[0]);
    if (inst.opcode == Opcode::InsertValue) {
      out_ += ", " + typed(ops[1]);
    }
    for (unsigned index : inst.indices) {
      out_ += std::format(", {}", index);
    }
    return;
  case Opcode::Ret:
    out_ += ops.empty() ? "ret void" : "ret " + typed(ops[0]);
    return;
  case Opcode::Br:
    out_ += "br label " + block(inst.targets[0]);
    return;
  case Opcode::CondBr:
    out_ += std::format("br {}, label {}, label {}", typed(ops[0]),
                        block(inst.targets[0]), block(inst.targets[1]));
    return;
  case Opcode::Switch:
    out_ += std::format("switch {}, label {} [", typed(ops[0]),
                        block(inst.targets[0]));
    for (std::size_t i = 1; i < ops.size(); ++i) {
      out_ += std::format("\n    {}, label {}", typed(ops[i]),
                          block(inst.targets[i]));
    }
    out_ += "\n  ]";
    return;
  case Opcode::Unreachable:
    out_ += "unreachable";
    return;
  default:
    break;
  }
  std::string_view name = opcode_name(inst.opcode);
  if (inst.opcode >= Opcode::Trunc && inst.opcode <= Opcode::BitCast) {
    out_ += std::format("{} {} to {}", name, typed(ops[0]), type(inst.type));
    return;
  }
  out_ += std::format("{} {}, {}", name, typed(ops[0]), value(ops[1]));
}

} // namespace

std::string print_module(const Module &module) {
  return Printer(module).print();
}

} // namespace xiaoyu::ir
