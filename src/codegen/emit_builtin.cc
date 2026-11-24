// cwrite/cwriteln/cread become printf/scanf with the format string built at
// compile time

#include "generator.hh"

#include <llvm/IR/Constants.h>

#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace xiaoyu {
namespace {

void append_literal_text(std::string &format, std::string_view text) {
  for (char c : text) {
    format += c;
    if (c == '%') {
      format += '%';
    }
  }
}

std::optional<std::string> inline_text(const Expr &expr) {
  const auto *literal = std::get_if<Expr::Literal>(&expr.data);
  if (literal == nullptr) {
    return std::nullopt;
  }
  std::string text;
  if (literal->token.kind == TokenKind::StringLiteral && expr.type->is_ref()) {
    text = literal->string_value;
  } else if (literal->token.kind == TokenKind::CharLiteral &&
             expr.type->is_byte()) {
    text = static_cast<char>(literal->int_value);
  } else {
    return std::nullopt;
  }
  if (text.find('\0') != std::string::npos) {
    return std::nullopt;
  }
  return text;
}

std::string_view scan_conversion(const Type *type) {
  if (type->is_float()) {
    return type->bits == 64 ? "%lf" : "%f";
  }
  if (type->is_byte()) {
    return "%c";
  }
  switch (type->bits) {
  case 8:
    return type->is_signed ? "%hhd" : "%hhu";
  case 16:
    return type->is_signed ? "%hd" : "%hu";
  case 32:
    return type->is_signed ? "%d" : "%u";
  default:
    return type->is_signed ? "%lld" : "%llu";
  }
}

} // namespace

// cwrite/cwriteln: one printf with a format string built from the argument
// types
llvm::Value *Generator::emit_write(const std::vector<Expr> &args,
                                   bool newline) {
  std::string format;
  std::vector<llvm::Value *> values{nullptr};

  for (const Expr &arg : args) {
    const Type *type = arg.type;
    if (std::optional<std::string> text = inline_text(arg)) {
      append_literal_text(format, *text);
      continue;
    }
    if (type->is_bool()) {
      format += "%s";
      values.push_back(builder_.CreateSelect(emit_value(arg), c_string("true"),
                                             c_string("false")));
    } else if (type->is_byte()) {
      format += "%c";
      values.push_back(
          builder_.CreateZExt(emit_value(arg), builder_.getInt32Ty()));
    } else if (type->is_int() || type->is_enum()) {
      bool is_signed = type->is_enum() || type->is_signed;
      bool is_wide = type->is_int() && type->bits > 32;
      format +=
          is_wide ? (is_signed ? "%lld" : "%llu") : (is_signed ? "%d" : "%u");
      llvm::Type *target =
          is_wide ? builder_.getInt64Ty() : builder_.getInt32Ty();
      values.push_back(
          builder_.CreateIntCast(emit_value(arg), target, is_signed));
    } else if (type->is_float()) {
      format += "%g";
      values.push_back(
          builder_.CreateFPExt(emit_value(arg), builder_.getDoubleTy()));
    } else if (type->is_array()) {
      format += "%s";
      values.push_back(emit_address(arg));
    } else {
      format += "%s";
      values.push_back(emit_value(arg));
    }
  }

  if (newline) {
    format += '\n';
  }
  values.front() = c_string(format);
  return builder_.CreateCall(runtime(Runtime::Printf), values);
}

llvm::Value *Generator::emit_read(const std::vector<Expr> &args) {
  std::string format;
  std::vector<llvm::Value *> values{nullptr};

  for (const Expr &arg : args) {
    const Type *type = arg.type;
    format += ' ';
    if (type->is_array()) {
      format += std::format("%{}s", type->length - 1);
    } else {
      format += scan_conversion(type);
    }
    values.push_back(emit_address(arg));
  }

  values.front() = c_string(format);
  return builder_.CreateCall(runtime(Runtime::Scanf), values);
}

} // namespace xiaoyu
