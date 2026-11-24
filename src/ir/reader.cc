// .ll text -> ir::Module, lexer and parser in one file. attributes and
// metadata are skipped
// AI was used in the generation of this file

#include "ir/reader.hh"

#include <bit>
#include <charconv>
#include <format>
#include <unordered_map>
#include <utility>
#include <vector>

namespace xiaoyu::ir {
namespace {

// token kinds of the .ll lexer
enum class Tok {
  Word,
  LocalName,
  GlobalName,
  LabelDef,
  AttrRef,
  Metadata,
  Integer,
  Float,
  String,
  CString,
  Equal,
  Comma,
  Star,
  Ellipsis,
  LParen,
  RParen,
  LBracket,
  RBracket,
  LBrace,
  RBrace,
  Less,
  Greater,
  End,
  Bad,
};

// one .ll token
struct Token {
  Tok kind = Tok::End;
  std::string text;
  std::uint32_t line = 1;
};

constexpr bool is_word_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '$' || c == '-';
}

constexpr bool is_digit(char c) { return c >= '0' && c <= '9'; }

constexpr int hex_value(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

// splits .ll text into tokens, skips comments and metadata lines
class Lexer {
public:
  explicit Lexer(std::string_view text) : text_(text) {}

  std::vector<Token> tokenize() {
    std::vector<Token> tokens;
    while (true) {
      tokens.push_back(next());
      if (tokens.back().kind == Tok::End || tokens.back().kind == Tok::Bad) {
        return tokens;
      }
    }
  }

private:
  char peek(std::size_t ahead = 0) const {
    return pos_ + ahead < text_.size() ? text_[pos_ + ahead] : '\0';
  }

  void skip_line() {
    while (pos_ < text_.size() && text_[pos_] != '\n') {
      ++pos_;
    }
  }

  void skip_space() {
    while (pos_ < text_.size()) {
      char c = text_[pos_];
      if (c == '\n') {
        ++line_;
        ++pos_;
        line_start_ = true;
      } else if (c == ' ' || c == '\t' || c == '\r') {
        ++pos_;
      } else if (c == ';') {
        skip_line();
      } else if (c == '!' && line_start_) {
        skip_line();
      } else {
        return;
      }
    }
  }

  Token make(Tok kind, std::string text = {}) const {
    return Token{kind, std::move(text), line_};
  }

  // the text of "..." with \XX escapes decoded
  bool quoted(std::string &out) {
    ++pos_;
    while (pos_ < text_.size() && text_[pos_] != '"') {
      char c = text_[pos_++];
      if (c == '\\') {
        if (peek() == '\\') {
          out += '\\';
          ++pos_;
          continue;
        }
        int high = hex_value(peek());
        int low = hex_value(peek(1));
        if (high < 0 || low < 0) {
          return false;
        }
        out += static_cast<char>(high * 16 + low);
        pos_ += 2;
        continue;
      }
      if (c == '\n') {
        return false;
      }
      out += c;
    }
    if (pos_ >= text_.size()) {
      return false;
    }
    ++pos_;
    return true;
  }

  std::string word() {
    std::size_t start = pos_;
    while (pos_ < text_.size() && is_word_char(text_[pos_])) {
      ++pos_;
    }
    return std::string(text_.substr(start, pos_ - start));
  }

  Token name(Tok kind) {
    ++pos_;
    std::string text;
    if (peek() == '"') {
      if (!quoted(text)) {
        return make(Tok::Bad, "unterminated name");
      }
      return make(kind, std::move(text));
    }
    text = word();
    if (text.empty()) {
      return make(Tok::Bad, "expected a name");
    }
    return make(kind, std::move(text));
  }

  // integers, decimal floats, 0x hex floats, and numeric labels like 5:
  Token number() {
    std::size_t start = pos_;
    if (peek() == '-' || peek() == '+') {
      ++pos_;
    }
    if (peek() == '0' && peek(1) == 'x') {
      pos_ += 2;
      while (hex_value(peek()) >= 0) {
        ++pos_;
      }
      return make(Tok::Float, std::string(text_.substr(start, pos_ - start)));
    }
    while (is_digit(peek())) {
      ++pos_;
    }
    bool is_float = false;
    if (peek() == '.' && is_digit(peek(1))) {
      is_float = true;
      ++pos_;
      while (is_digit(peek())) {
        ++pos_;
      }
    }
    if (peek() == 'e' || peek() == 'E') {
      is_float = true;
      ++pos_;
      if (peek() == '-' || peek() == '+') {
        ++pos_;
      }
      while (is_digit(peek())) {
        ++pos_;
      }
    }
    std::string text(text_.substr(start, pos_ - start));
    if (peek() == ':') {
      ++pos_;
      return make(Tok::LabelDef, std::move(text));
    }
    return make(is_float ? Tok::Float : Tok::Integer, std::move(text));
  }

  // the next token, whatever it is
  Token next() {
    skip_space();
    line_start_ = false;
    if (pos_ >= text_.size()) {
      return make(Tok::End);
    }
    char c = peek();
    switch (c) {
    case '=':
      ++pos_;
      return make(Tok::Equal);
    case ',':
      ++pos_;
      return make(Tok::Comma);
    case '*':
      ++pos_;
      return make(Tok::Star);
    case '(':
      ++pos_;
      return make(Tok::LParen);
    case ')':
      ++pos_;
      return make(Tok::RParen);
    case '[':
      ++pos_;
      return make(Tok::LBracket);
    case ']':
      ++pos_;
      return make(Tok::RBracket);
    case '{':
      ++pos_;
      return make(Tok::LBrace);
    case '}':
      ++pos_;
      return make(Tok::RBrace);
    case '<':
      ++pos_;
      return make(Tok::Less);
    case '>':
      ++pos_;
      return make(Tok::Greater);
    case '%':
      return name(Tok::LocalName);
    case '@':
      return name(Tok::GlobalName);
    case '!': {
      ++pos_;
      return make(Tok::Metadata, word());
    }
    case '#': {
      ++pos_;
      return make(Tok::AttrRef, word());
    }
    case '"': {
      std::string text;
      if (!quoted(text)) {
        return make(Tok::Bad, "unterminated string");
      }
      if (peek() == ':') {
        ++pos_;
        return make(Tok::LabelDef, std::move(text));
      }
      return make(Tok::String, std::move(text));
    }
    default:
      break;
    }
    if (c == '.' && peek(1) == '.' && peek(2) == '.') {
      pos_ += 3;
      return make(Tok::Ellipsis);
    }
    // newer llvm prints some float constants as their bit pattern, f0x...
    if (c == 'f' && peek(1) == '0' && peek(2) == 'x') {
      std::size_t start = pos_;
      pos_ += 3;
      while (hex_value(peek()) >= 0) {
        ++pos_;
      }
      return make(Tok::Float, std::string(text_.substr(start, pos_ - start)));
    }
    if (c == 'c' && peek(1) == '"') {
      ++pos_;
      std::string text;
      if (!quoted(text)) {
        return make(Tok::Bad, "unterminated string");
      }
      return make(Tok::CString, std::move(text));
    }
    if (is_digit(c) || ((c == '-' || c == '+') && is_digit(peek(1)))) {
      return number();
    }
    if (is_word_char(c)) {
      std::string text = word();
      if (peek() == ':') {
        ++pos_;
        return make(Tok::LabelDef, std::move(text));
      }
      return make(Tok::Word, std::move(text));
    }
    return make(Tok::Bad, std::format("unexpected character '{}'", c));
  }

  std::string_view text_;
  std::size_t pos_ = 0;
  std::uint32_t line_ = 1;
  bool line_start_ = true;
};

// opcode spelling to opcode
struct OpcodeName {
  std::string_view text;
  Opcode opcode;
};

constexpr OpcodeName kBinary[] = {
    {"add", Opcode::Add},   {"sub", Opcode::Sub},   {"mul", Opcode::Mul},
    {"sdiv", Opcode::SDiv}, {"udiv", Opcode::UDiv}, {"srem", Opcode::SRem},
    {"urem", Opcode::URem}, {"and", Opcode::And},   {"or", Opcode::Or},
    {"xor", Opcode::Xor},   {"shl", Opcode::Shl},   {"lshr", Opcode::LShr},
    {"ashr", Opcode::AShr}, {"fadd", Opcode::FAdd}, {"fsub", Opcode::FSub},
    {"fmul", Opcode::FMul}, {"fdiv", Opcode::FDiv}, {"frem", Opcode::FRem},
};

constexpr OpcodeName kCasts[] = {
    {"trunc", Opcode::Trunc},       {"zext", Opcode::ZExt},
    {"sext", Opcode::SExt},         {"fptrunc", Opcode::FPTrunc},
    {"fpext", Opcode::FPExt},       {"fptosi", Opcode::FPToSI},
    {"fptoui", Opcode::FPToUI},     {"sitofp", Opcode::SIToFP},
    {"uitofp", Opcode::UIToFP},     {"ptrtoint", Opcode::PtrToInt},
    {"inttoptr", Opcode::IntToPtr}, {"bitcast", Opcode::BitCast},
};

// predicate spelling to predicate
struct PredicateName {
  std::string_view text;
  Predicate predicate;
};

constexpr PredicateName kIntPredicates[] = {
    {"eq", Predicate::Eq},   {"ne", Predicate::Ne},   {"ugt", Predicate::Ugt},
    {"uge", Predicate::Uge}, {"ult", Predicate::Ult}, {"ule", Predicate::Ule},
    {"sgt", Predicate::Sgt}, {"sge", Predicate::Sge}, {"slt", Predicate::Slt},
    {"sle", Predicate::Sle},
};

constexpr PredicateName kFloatPredicates[] = {
    {"false", Predicate::False}, {"oeq", Predicate::Oeq},
    {"ogt", Predicate::Ogt},     {"oge", Predicate::Oge},
    {"olt", Predicate::Olt},     {"ole", Predicate::Ole},
    {"one", Predicate::One},     {"ord", Predicate::Ord},
    {"ueq", Predicate::Ueq},     {"ugt", Predicate::FUgt},
    {"uge", Predicate::FUge},    {"ult", Predicate::FUlt},
    {"ule", Predicate::FUle},    {"une", Predicate::Une},
    {"uno", Predicate::Uno},     {"true", Predicate::True},
};

// words between an opcode and its type that don't matter here
constexpr std::string_view kFlags[] = {
    "nsw",      "nuw",      "exact",  "disjoint", "nneg",
    "inbounds", "nusw",     "fast",   "nnan",     "ninf",
    "nsz",      "arcp",     "afn",    "reassoc",  "contract",
    "tail",     "musttail", "notail", "samesign", "volatile",
};

template <typename Entry, std::size_t N>
const Entry *find_name(const Entry (&table)[N], std::string_view text) {
  for (const Entry &entry : table) {
    if (entry.text == text) {
      return &entry;
    }
  }
  return nullptr;
}

bool is_flag(std::string_view text) {
  for (std::string_view flag : kFlags) {
    if (flag == text) {
      return true;
    }
  }
  return false;
}

// recursive descent over the .ll tokens into an ir::Module
class Reader {
public:
  Reader(std::vector<Token> tokens, std::string &error)
      : tokens_(std::move(tokens)), error_(error),
        module_(std::make_unique<Module>()) {}

  std::unique_ptr<Module> read();

private:
  const Token &peek(std::size_t ahead = 0) const {
    std::size_t index = std::min(current_ + ahead, tokens_.size() - 1);
    return tokens_[index];
  }
  const Token &advance() {
    const Token &token = tokens_[current_];
    if (current_ + 1 < tokens_.size()) {
      ++current_;
    }
    return token;
  }
  bool check(Tok kind) const { return peek().kind == kind; }
  bool check_word(std::string_view text) const {
    return check(Tok::Word) && peek().text == text;
  }
  bool match(Tok kind) {
    if (!check(kind)) {
      return false;
    }
    advance();
    return true;
  }
  bool match_word(std::string_view text) {
    if (!check_word(text)) {
      return false;
    }
    advance();
    return true;
  }
  bool expect(Tok kind, std::string_view what);
  bool expect_word(std::string_view text);
  bool fail(std::string message);
  bool failed() const { return !error_.empty(); }

  void declare_symbols();
  bool top_level();
  bool skip_balanced();
  void skip_attributes();
  bool skip_instruction_tail();

  bool is_type_start() const;
  const Type *parse_type();
  const Type *parse_struct_body();
  bool parse_unsigned(std::uint64_t &out);

  Value *parse_value(const Type *type);
  Value *parse_typed_value();
  Value *parse_constant(const Type *type);
  Value *local(const std::string &name, const Type *type);
  BasicBlock *block(const std::string &name);
  BasicBlock *parse_label();

  bool parse_type_def();
  bool parse_global();
  bool parse_function(bool is_define);
  bool parse_body();
  bool parse_instruction(BasicBlock *block);
  Instruction *parse_operation(const std::string &name);
  Instruction *parse_call(const std::string &name);
  Instruction *parse_gep(const std::string &name);
  Instruction *parse_phi(const std::string &name);
  Instruction *parse_switch();
  Instruction *parse_aggregate_op(Opcode opcode, const std::string &name);
  bool resolve_forwards();

  std::vector<Token> tokens_;
  std::size_t current_ = 0;
  std::string &error_;
  std::unique_ptr<Module> module_;

  std::unordered_map<std::string, Value *> symbols_;
  Function *function_ = nullptr;
  std::unordered_map<std::string, Value *> locals_;
  std::unordered_map<std::string, BasicBlock *> blocks_;
  std::vector<std::unique_ptr<BasicBlock>> pending_blocks_;
  std::unordered_map<const BasicBlock *, std::uint32_t> first_use_;
  std::vector<std::unique_ptr<Value>> forwards_;
  std::unordered_map<Value *, std::string> forward_names_;
  unsigned next_unnamed_ = 0;
};

bool Reader::fail(std::string message) {
  if (error_.empty()) {
    error_ = std::format("line {}: {}", peek().line, message);
  }
  return false;
}

bool Reader::expect(Tok kind, std::string_view what) {
  if (match(kind)) {
    return true;
  }
  return fail(std::format("expected {}", what));
}

bool Reader::expect_word(std::string_view text) {
  if (match_word(text)) {
    return true;
  }
  return fail(std::format("expected '{}'", text));
}

// llvm prints declares last, so every @name is created before parsing
void Reader::declare_symbols() {
  int depth = 0;
  for (std::size_t i = 0; i < tokens_.size(); ++i) {
    const Token &token = tokens_[i];
    if (token.kind == Tok::LBrace) {
      ++depth;
    } else if (token.kind == Tok::RBrace) {
      --depth;
    }
    if (depth != 0 || token.kind != Tok::Word) {
      if (depth == 0 && token.kind == Tok::GlobalName &&
          i + 1 < tokens_.size() && tokens_[i + 1].kind == Tok::Equal &&
          !symbols_.contains(token.text)) {
        auto global =
            std::make_unique<Global>(module_->types.ptr_type(), token.text);
        symbols_[token.text] = global.get();
        module_->globals.push_back(std::move(global));
      }
      continue;
    }
    if (token.text != "define" && token.text != "declare") {
      continue;
    }
    for (std::size_t j = i + 1; j < tokens_.size(); ++j) {
      if (tokens_[j].kind == Tok::GlobalName) {
        if (!symbols_.contains(tokens_[j].text)) {
          auto function = std::make_unique<Function>(module_->types.ptr_type(),
                                                     tokens_[j].text);
          function->parent = module_.get();
          symbols_[tokens_[j].text] = function.get();
          module_->functions.push_back(std::move(function));
        }
        break;
      }
      if (tokens_[j].kind == Tok::LBrace || tokens_[j].kind == Tok::End) {
        break;
      }
    }
  }
}

std::unique_ptr<Module> Reader::read() {
  if (tokens_.back().kind == Tok::Bad) {
    error_ =
        std::format("line {}: {}", tokens_.back().line, tokens_.back().text);
    return nullptr;
  }
  declare_symbols();
  while (!check(Tok::End)) {
    if (!top_level()) {
      return nullptr;
    }
  }
  for (const auto &function : module_->functions) {
    if (function->signature == nullptr) {
      error_ = std::format("@{} is used but never declared", function->name);
      return nullptr;
    }
  }
  for (const auto &global : module_->globals) {
    if (global->value_type == nullptr) {
      error_ = std::format("@{} is used but never defined", global->name);
      return nullptr;
    }
  }
  return std::move(module_);
}

// one top level item: header, type, global, function or attributes
bool Reader::top_level() {
  if (match_word("source_filename")) {
    if (!expect(Tok::Equal, "'='") || !check(Tok::String)) {
      return fail("expected a file name");
    }
    module_->source_filename = advance().text;
    return true;
  }
  if (match_word("target")) {
    bool is_triple = check_word("triple");
    if (!is_triple && !check_word("datalayout")) {
      return fail("expected 'triple' or 'datalayout'");
    }
    advance();
    if (!expect(Tok::Equal, "'='") || !check(Tok::String)) {
      return fail("expected a string");
    }
    (is_triple ? module_->triple : module_->datalayout) = advance().text;
    return true;
  }
  if (match_word("attributes")) {
    advance();
    return expect(Tok::Equal, "'='") && skip_balanced();
  }
  if (check_word("define") || check_word("declare")) {
    bool is_define = advance().text == "define";
    return parse_function(is_define);
  }
  if (check(Tok::LocalName)) {
    return parse_type_def();
  }
  if (check(Tok::GlobalName)) {
    return parse_global();
  }
  if (check(Tok::Metadata)) {
    advance();
    return true;
  }
  return fail(std::format("unexpected '{}' at top level", peek().text));
}

bool Reader::skip_balanced() {
  if (!check(Tok::LBrace) && !check(Tok::LParen)) {
    return fail("expected '{' or '('");
  }
  int depth = 0;
  do {
    Tok kind = advance().kind;
    if (kind == Tok::LBrace || kind == Tok::LParen) {
      ++depth;
    } else if (kind == Tok::RBrace || kind == Tok::RParen) {
      --depth;
    } else if (kind == Tok::End) {
      return fail("unbalanced brackets");
    }
  } while (depth > 0);
  return true;
}

// words that end an attribute list: the next top level item, or a
// constant that is the actual argument
constexpr std::string_view kNotAttributes[] = {
    "define", "declare", "attributes", "target", "source_filename", "true",
    "false",  "null",    "poison",     "undef",  "zeroinitializer",
};

bool is_attribute(std::string_view text) {
  for (std::string_view word : kNotAttributes) {
    if (word == text) {
      return false;
    }
  }
  return true;
}

// parameter attributes, `#0` groups, unnamed_addr and so on
void Reader::skip_attributes() {
  while (true) {
    if (check(Tok::AttrRef)) {
      advance();
    } else if (check(Tok::Word) && !is_type_start() &&
               is_attribute(peek().text)) {
      bool takes_number = peek().text == "align";
      advance();
      if (check(Tok::LParen)) {
        skip_balanced();
      } else if (takes_number && check(Tok::Integer)) {
        advance();
      }
    } else {
      return;
    }
  }
}

bool Reader::skip_instruction_tail() {
  while (check(Tok::Comma)) {
    if (peek(1).kind == Tok::Word && peek(1).text == "align") {
      advance();
      advance();
      if (!expect(Tok::Integer, "an alignment")) {
        return false;
      }
    } else if (peek(1).kind == Tok::Metadata) {
      advance();
      advance();
      if (check(Tok::Metadata)) {
        advance();
      }
    } else {
      return fail("unexpected ','");
    }
  }
  return true;
}

bool Reader::is_type_start() const {
  const Token &token = peek();
  if (token.kind == Tok::LBracket || token.kind == Tok::LBrace ||
      token.kind == Tok::LocalName) {
    return true;
  }
  if (token.kind != Tok::Word) {
    return false;
  }
  const std::string &text = token.text;
  if (text == "void" || text == "ptr" || text == "float" || text == "double" ||
      text == "label") {
    return true;
  }
  return text.size() > 1 && text[0] == 'i' &&
         text.find_first_not_of("0123456789", 1) == std::string::npos;
}

bool Reader::parse_unsigned(std::uint64_t &out) {
  if (!check(Tok::Integer)) {
    return fail("expected a number");
  }
  const std::string &text = advance().text;
  auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), out);
  if (ec != std::errc{} || end != text.data() + text.size()) {
    return fail(std::format("bad number '{}'", text));
  }
  return true;
}

// a type, including arrays, structs and function types
const Type *Reader::parse_type() {
  TypeTable &types = module_->types;
  const Type *type = nullptr;
  if (check(Tok::LBracket)) {
    advance();
    std::uint64_t length = 0;
    if (!parse_unsigned(length) || !expect_word("x")) {
      return nullptr;
    }
    const Type *element = parse_type();
    if (element == nullptr || !expect(Tok::RBracket, "']'")) {
      return nullptr;
    }
    type = types.array_of(element, length);
  } else if (check(Tok::LBrace)) {
    type = parse_struct_body();
  } else if (check(Tok::LocalName)) {
    type = types.named_struct(advance().text);
  } else if (check(Tok::Less)) {
    fail("vector and packed types are not supported");
    return nullptr;
  } else if (check(Tok::Word)) {
    std::string text = advance().text;
    if (text == "void") {
      type = types.void_type();
    } else if (text == "ptr") {
      type = types.ptr_type();
    } else if (text == "float") {
      type = types.float_type();
    } else if (text == "double") {
      type = types.double_type();
    } else if (text == "label") {
      type = types.label_type();
    } else if (text.size() > 1 && text[0] == 'i') {
      unsigned bits = 0;
      auto [end, ec] =
          std::from_chars(text.data() + 1, text.data() + text.size(), bits);
      if (ec != std::errc{} || end != text.data() + text.size() || bits == 0 ||
          bits > 64) {
        fail(std::format("unsupported type '{}'", text));
        return nullptr;
      }
      type = types.int_type(bits);
    } else {
      fail(std::format("unknown type '{}'", text));
      return nullptr;
    }
  } else {
    fail("expected a type");
    return nullptr;
  }

  // a function type like `i32 (ptr, ...)`, only shows up in calls
  if (check(Tok::LParen)) {
    advance();
    std::vector<const Type *> params;
    bool variadic = false;
    while (!check(Tok::RParen)) {
      if (match(Tok::Ellipsis)) {
        variadic = true;
      } else {
        const Type *param = parse_type();
        if (param == nullptr) {
          return nullptr;
        }
        params.push_back(param);
      }
      if (!match(Tok::Comma)) {
        break;
      }
    }
    if (!expect(Tok::RParen, "')'")) {
      return nullptr;
    }
    type = types.fun_type(type, std::move(params), variadic);
  }
  if (check(Tok::Star)) {
    fail("typed pointers are not supported, use opaque ptr");
    return nullptr;
  }
  return type;
}

const Type *Reader::parse_struct_body() {
  advance();
  std::vector<const Type *> fields;
  while (!check(Tok::RBrace)) {
    const Type *field = parse_type();
    if (field == nullptr) {
      return nullptr;
    }
    fields.push_back(field);
    if (!match(Tok::Comma)) {
      break;
    }
  }
  if (!expect(Tok::RBrace, "'}'")) {
    return nullptr;
  }
  return module_->types.literal_struct(std::move(fields));
}

bool Reader::parse_type_def() {
  std::string name = advance().text;
  if (!expect(Tok::Equal, "'='") || !expect_word("type")) {
    return false;
  }
  Type *type = module_->types.named_struct(name);
  if (match_word("opaque")) {
    return true;
  }
  if (!check(Tok::LBrace)) {
    return fail("expected a struct body");
  }
  const Type *body = parse_struct_body();
  if (body == nullptr) {
    return false;
  }
  type->fields = body->fields;
  type->opaque = false;
  return true;
}

// @name = [linkage] global|constant type init[, align n]
bool Reader::parse_global() {
  auto *global = static_cast<Global *>(symbols_.at(advance().text));
  if (!expect(Tok::Equal, "'='")) {
    return false;
  }
  while (check(Tok::Word) && !check_word("global") && !check_word("constant")) {
    const std::string &word = advance().text;
    global->is_private = global->is_private || word == "private";
    global->internal =
        global->internal || word == "internal" || word == "private";
    if (word == "external" || word == "extern_weak") {
      return fail("external globals are not supported");
    }
  }
  global->constant = check_word("constant");
  if (!match_word("global") && !match_word("constant")) {
    return fail("expected 'global' or 'constant'");
  }
  global->value_type = parse_type();
  if (global->value_type == nullptr) {
    return false;
  }
  global->init = parse_constant(global->value_type);
  if (global->init == nullptr) {
    return false;
  }
  while (match(Tok::Comma)) {
    if (match_word("align")) {
      if (!parse_unsigned(global->align)) {
        return false;
      }
    } else if (check(Tok::Word)) {
      advance();
      if (check(Tok::String)) {
        advance();
      }
    } else {
      return fail("unexpected global attribute");
    }
  }
  return true;
}

// define or declare, with parameters and the body for a define
bool Reader::parse_function(bool is_define) {
  bool internal = false;
  while (check(Tok::Word) && !is_type_start()) {
    const std::string &word = advance().text;
    internal = internal || word == "internal" || word == "private";
    if (check(Tok::LParen)) {
      skip_balanced();
    }
  }
  const Type *result = parse_type();
  if (result == nullptr) {
    return false;
  }
  if (!check(Tok::GlobalName)) {
    return fail("expected a function name");
  }
  auto *function = static_cast<Function *>(symbols_.at(advance().text));
  if (function->signature != nullptr && !function->declaration) {
    return fail(std::format("@{} is defined twice", function->name));
  }
  if (!expect(Tok::LParen, "'('")) {
    return false;
  }

  std::vector<const Type *> params;
  std::vector<std::string> names;
  bool variadic = false;
  while (!check(Tok::RParen)) {
    if (match(Tok::Ellipsis)) {
      variadic = true;
    } else {
      const Type *param = parse_type();
      if (param == nullptr) {
        return false;
      }
      skip_attributes();
      params.push_back(param);
      names.push_back(check(Tok::LocalName) ? advance().text : std::string{});
    }
    if (!match(Tok::Comma)) {
      break;
    }
  }
  if (!expect(Tok::RParen, "')'")) {
    return false;
  }
  skip_attributes();

  function->signature =
      module_->types.fun_type(result, std::move(params), variadic);
  function->internal = internal;
  function->declaration = !is_define;
  if (!is_define) {
    return true;
  }

  function_ = function;
  locals_.clear();
  blocks_.clear();
  first_use_.clear();
  next_unnamed_ = 0;
  for (unsigned i = 0; i < names.size(); ++i) {
    std::string name = names[i];
    if (name.empty()) {
      name = std::to_string(next_unnamed_++);
    } else if (name == std::to_string(next_unnamed_)) {
      ++next_unnamed_;
    }
    auto arg =
        std::make_unique<Argument>(function->signature->params[i], name, i);
    locals_[name] = arg.get();
    function->args.push_back(std::move(arg));
  }
  if (!expect(Tok::LBrace, "'{'") || !parse_body()) {
    return false;
  }
  function_ = nullptr;
  return true;
}

BasicBlock *Reader::block(const std::string &name) {
  if (auto it = blocks_.find(name); it != blocks_.end()) {
    return it->second;
  }
  pending_blocks_.push_back(std::make_unique<BasicBlock>());
  BasicBlock *block = pending_blocks_.back().get();
  block->name = name;
  block->parent = function_;
  blocks_[name] = block;
  first_use_[block] = tokens_[current_ == 0 ? 0 : current_ - 1].line;
  return block;
}

BasicBlock *Reader::parse_label() {
  if (!expect_word("label") || !check(Tok::LocalName)) {
    fail("expected a label");
    return nullptr;
  }
  return block(advance().text);
}

// the blocks of a function, checks every one ends in a terminator
bool Reader::parse_body() {
  while (!check(Tok::RBrace)) {
    std::string name;
    if (check(Tok::LabelDef)) {
      name = advance().text;
    } else if (function_->blocks.empty()) {
      name = std::to_string(next_unnamed_);
    } else {
      return fail("expected a block label");
    }
    if (name == std::to_string(next_unnamed_)) {
      ++next_unnamed_;
    }
    BasicBlock *current = block(name);
    for (auto it = pending_blocks_.begin(); it != pending_blocks_.end(); ++it) {
      if (it->get() == current) {
        function_->blocks.push_back(std::move(*it));
        pending_blocks_.erase(it);
        break;
      }
    }
    if (current != function_->blocks.back().get()) {
      return fail(std::format("block '{}' is defined twice", name));
    }
    do {
      if (check(Tok::RBrace) || check(Tok::LabelDef)) {
        return fail(std::format("block '{}' has no terminator", name));
      }
      if (!parse_instruction(current)) {
        return false;
      }
    } while (!current->instructions.back()->is_terminator());
  }
  advance();
  if (!pending_blocks_.empty()) {
    const BasicBlock *missing = pending_blocks_.front().get();
    error_ = std::format("line {}: label '{}' is never defined",
                         first_use_.at(missing), missing->name);
    return false;
  }
  if (function_->blocks.empty()) {
    return fail("function has no blocks");
  }
  return resolve_forwards();
}

Value *Reader::local(const std::string &name, const Type *type) {
  if (auto it = locals_.find(name); it != locals_.end()) {
    return it->second;
  }
  forwards_.push_back(std::make_unique<Value>(ValueKind::Undef, type));
  Value *forward = forwards_.back().get();
  forward_names_[forward] = name;
  locals_[name] = forward;
  return forward;
}

// swaps placeholders for values used before their definition
bool Reader::resolve_forwards() {
  if (forwards_.empty()) {
    return true;
  }
  std::unordered_map<Value *, Value *> resolved;
  for (const auto &forward : forwards_) {
    const std::string &name = forward_names_.at(forward.get());
    Value *real = nullptr;
    for (const auto &block : function_->blocks) {
      for (const auto &instruction : block->instructions) {
        if (instruction->name == name) {
          real = instruction.get();
        }
      }
    }
    if (real == nullptr) {
      return fail(std::format("'%{}' is never defined", name));
    }
    resolved[forward.get()] = real;
  }
  for (const auto &block : function_->blocks) {
    for (const auto &instruction : block->instructions) {
      for (Value *&operand : instruction->operands) {
        if (auto it = resolved.find(operand); it != resolved.end()) {
          operand = it->second;
        }
      }
    }
  }
  forwards_.clear();
  forward_names_.clear();
  return true;
}

Value *Reader::parse_typed_value() {
  const Type *type = parse_type();
  if (type == nullptr) {
    return nullptr;
  }
  return parse_value(type);
}

Value *Reader::parse_value(const Type *type) {
  if (check(Tok::LocalName)) {
    if (function_ == nullptr) {
      fail("local value outside a function");
      return nullptr;
    }
    return local(advance().text, type);
  }
  return parse_constant(type);
}

// a constant of the given type: numbers, strings, aggregates, null, undef
Value *Reader::parse_constant(const Type *type) {
  Module &module = *module_;
  const Token &token = peek();
  switch (token.kind) {
  case Tok::GlobalName: {
    auto it = symbols_.find(token.text);
    if (it == symbols_.end()) {
      fail(std::format("unknown global '@{}'", token.text));
      return nullptr;
    }
    advance();
    return it->second;
  }
  case Tok::Integer: {
    if (!type->is_int()) {
      fail("integer constant for a non-integer type");
      return nullptr;
    }
    std::string text = advance().text;
    std::int64_t value = 0;
    std::uint64_t unsigned_value = 0;
    const char *first = text.data();
    const char *last = text.data() + text.size();
    if (text[0] == '-') {
      auto [end, ec] = std::from_chars(first, last, value);
      if (ec != std::errc{} || end != last) {
        fail(std::format("bad integer '{}'", text));
        return nullptr;
      }
      unsigned_value = static_cast<std::uint64_t>(value);
    } else {
      auto [end, ec] = std::from_chars(first, last, unsigned_value);
      if (ec != std::errc{} || end != last) {
        fail(std::format("bad integer '{}'", text));
        return nullptr;
      }
    }
    return module.int_constant(type, unsigned_value);
  }
  case Tok::Float: {
    if (!type->is_fp()) {
      fail("float constant for a non-float type");
      return nullptr;
    }
    std::string text = advance().text;
    double value = 0.0;
    if (text.starts_with("f0x")) {
      // the raw bits of the type: 8 hex digits for float, 16 for double
      std::uint64_t bits = 0;
      auto [end, ec] =
          std::from_chars(text.data() + 3, text.data() + text.size(), bits, 16);
      if (ec != std::errc{} || end != text.data() + text.size()) {
        fail(std::format("bad float '{}'", text));
        return nullptr;
      }
      value = text.size() - 3 > 8
                  ? std::bit_cast<double>(bits)
                  : std::bit_cast<float>(static_cast<std::uint32_t>(bits));
    } else if (text.starts_with("0x")) {
      std::uint64_t bits = 0;
      auto [end, ec] =
          std::from_chars(text.data() + 2, text.data() + text.size(), bits, 16);
      if (ec != std::errc{} || end != text.data() + text.size()) {
        fail(std::format("bad float '{}'", text));
        return nullptr;
      }
      value = std::bit_cast<double>(bits);
    } else {
      auto [end, ec] =
          std::from_chars(text.data(), text.data() + text.size(), value);
      if (ec != std::errc{} || end != text.data() + text.size()) {
        fail(std::format("bad float '{}'", text));
        return nullptr;
      }
    }
    return module.float_constant(type, value);
  }
  case Tok::CString: {
    Constant *constant = module.constant(ValueKind::Bytes, type);
    constant->bytes = advance().text;
    if (!type->is_array() || constant->bytes.size() != type->length) {
      fail("string constant does not match its type");
      return nullptr;
    }
    return constant;
  }
  case Tok::LBrace:
  case Tok::LBracket: {
    bool is_struct = token.kind == Tok::LBrace;
    Tok close = is_struct ? Tok::RBrace : Tok::RBracket;
    if (is_struct != type->is_struct() || (!is_struct && !type->is_array())) {
      fail("aggregate constant does not match its type");
      return nullptr;
    }
    advance();
    Constant *constant = module.constant(ValueKind::Aggregate, type);
    while (!check(close)) {
      Value *element = parse_typed_value();
      if (element == nullptr) {
        return nullptr;
      }
      if (!element->is_constant() && element->kind != ValueKind::Global &&
          element->kind != ValueKind::Function) {
        fail("aggregate constants can only hold constants");
        return nullptr;
      }
      constant->elements.push_back(element);
      if (!match(Tok::Comma)) {
        break;
      }
    }
    if (!expect(close, is_struct ? "'}'" : "']'")) {
      return nullptr;
    }
    std::size_t expected = is_struct ? type->fields.size() : type->length;
    if (constant->elements.size() != expected) {
      fail("wrong number of elements in aggregate constant");
      return nullptr;
    }
    return constant;
  }
  case Tok::Word: {
    const std::string &text = token.text;
    ValueKind kind = ValueKind::Undef;
    if (text == "true" || text == "false") {
      advance();
      return module.int_constant(type, text == "true" ? 1 : 0);
    }
    if (text == "null") {
      kind = ValueKind::Null;
    } else if (text == "zeroinitializer") {
      kind = ValueKind::Zero;
    } else if (text == "poison" || text == "undef") {
      kind = ValueKind::Undef;
    } else {
      fail(std::format("unsupported constant '{}'", text));
      return nullptr;
    }
    advance();
    return module.constant(kind, type);
  }
  default:
    fail("expected a value");
    return nullptr;
  }
}

// [%name =] operation, then align and metadata tails
bool Reader::parse_instruction(BasicBlock *block) {
  std::string name;
  if (check(Tok::LocalName)) {
    name = advance().text;
    if (!expect(Tok::Equal, "'='")) {
      return false;
    }
    if (name == std::to_string(next_unnamed_)) {
      ++next_unnamed_;
    }
  }
  Instruction *raw = parse_operation(name);
  if (raw == nullptr) {
    return false;
  }
  std::unique_ptr<Instruction> instruction(raw);
  if (!skip_instruction_tail()) {
    return false;
  }
  if (!name.empty()) {
    if (instruction->type->is_void()) {
      return fail(std::format("'%{}' names a value of type void", name));
    }
    auto it = locals_.find(name);
    if (it != locals_.end() && !forward_names_.contains(it->second)) {
      return fail(std::format("'%{}' is defined twice", name));
    }
    locals_[name] = instruction.get();
  }
  instruction->parent = block;
  block->instructions.push_back(std::move(instruction));
  return true;
}

// the instruction after the =, one branch per opcode
Instruction *Reader::parse_operation(const std::string &name) {
  if (!check(Tok::Word)) {
    fail("expected an instruction");
    return nullptr;
  }
  TypeTable &types = module_->types;
  std::string word = advance().text;
  while (is_flag(word) && check(Tok::Word)) {
    word = advance().text;
  }

  if (const OpcodeName *binary = find_name(kBinary, word)) {
    while (check(Tok::Word) && is_flag(peek().text)) {
      advance();
    }
    const Type *type = parse_type();
    if (type == nullptr) {
      return nullptr;
    }
    auto instruction =
        std::make_unique<Instruction>(binary->opcode, type, name);
    Value *lhs = parse_value(type);
    if (lhs == nullptr || !expect(Tok::Comma, "','")) {
      return nullptr;
    }
    Value *rhs = parse_value(type);
    if (rhs == nullptr) {
      return nullptr;
    }
    instruction->operands = {lhs, rhs};
    return instruction.release();
  }

  if (const OpcodeName *cast = find_name(kCasts, word)) {
    while (check(Tok::Word) && is_flag(peek().text)) {
      advance();
    }
    Value *value = parse_typed_value();
    if (value == nullptr || !expect_word("to")) {
      return nullptr;
    }
    const Type *target = parse_type();
    if (target == nullptr) {
      return nullptr;
    }
    auto instruction =
        std::make_unique<Instruction>(cast->opcode, target, name);
    instruction->operands = {value};
    return instruction.release();
  }

  if (word == "icmp" || word == "fcmp") {
    bool is_float = word == "fcmp";
    while (check(Tok::Word) && is_flag(peek().text)) {
      advance();
    }
    if (!check(Tok::Word)) {
      fail("expected a predicate");
      return nullptr;
    }
    std::string predicate = advance().text;
    const PredicateName *entry = is_float
                                     ? find_name(kFloatPredicates, predicate)
                                     : find_name(kIntPredicates, predicate);
    if (entry == nullptr) {
      fail(std::format("unknown predicate '{}'", predicate));
      return nullptr;
    }
    const Type *type = parse_type();
    if (type == nullptr) {
      return nullptr;
    }
    auto instruction = std::make_unique<Instruction>(
        is_float ? Opcode::FCmp : Opcode::ICmp, types.int_type(1), name);
    instruction->predicate = entry->predicate;
    Value *lhs = parse_value(type);
    if (lhs == nullptr || !expect(Tok::Comma, "','")) {
      return nullptr;
    }
    Value *rhs = parse_value(type);
    if (rhs == nullptr) {
      return nullptr;
    }
    instruction->operands = {lhs, rhs};
    return instruction.release();
  }

  if (word == "fneg") {
    while (check(Tok::Word) && is_flag(peek().text)) {
      advance();
    }
    Value *value = parse_typed_value();
    if (value == nullptr) {
      return nullptr;
    }
    auto instruction =
        std::make_unique<Instruction>(Opcode::FNeg, value->type, name);
    instruction->operands = {value};
    return instruction.release();
  }

  if (word == "alloca") {
    const Type *type = parse_type();
    if (type == nullptr) {
      return nullptr;
    }
    if (check(Tok::Comma) && peek(1).kind == Tok::Word &&
        peek(1).text != "align") {
      fail("alloca with a count is not supported");
      return nullptr;
    }
    auto instruction =
        std::make_unique<Instruction>(Opcode::Alloca, types.ptr_type(), name);
    instruction->allocated = type;
    return instruction.release();
  }

  if (word == "load") {
    const Type *type = parse_type();
    if (type == nullptr || !expect(Tok::Comma, "','")) {
      return nullptr;
    }
    Value *pointer = parse_typed_value();
    if (pointer == nullptr) {
      return nullptr;
    }
    auto instruction = std::make_unique<Instruction>(Opcode::Load, type, name);
    instruction->operands = {pointer};
    return instruction.release();
  }

  if (word == "store") {
    Value *value = parse_typed_value();
    if (value == nullptr || !expect(Tok::Comma, "','")) {
      return nullptr;
    }
    Value *pointer = parse_typed_value();
    if (pointer == nullptr) {
      return nullptr;
    }
    auto instruction =
        std::make_unique<Instruction>(Opcode::Store, types.void_type());
    instruction->operands = {value, pointer};
    return instruction.release();
  }

  if (word == "getelementptr") {
    return parse_gep(name);
  }
  if (word == "call") {
    return parse_call(name);
  }
  if (word == "phi") {
    return parse_phi(name);
  }
  if (word == "extractvalue") {
    return parse_aggregate_op(Opcode::ExtractValue, name);
  }
  if (word == "insertvalue") {
    return parse_aggregate_op(Opcode::InsertValue, name);
  }

  if (word == "select") {
    Value *cond = parse_typed_value();
    if (cond == nullptr || !expect(Tok::Comma, "','")) {
      return nullptr;
    }
    Value *if_true = parse_typed_value();
    if (if_true == nullptr || !expect(Tok::Comma, "','")) {
      return nullptr;
    }
    Value *if_false = parse_typed_value();
    if (if_false == nullptr) {
      return nullptr;
    }
    auto instruction =
        std::make_unique<Instruction>(Opcode::Select, if_true->type, name);
    instruction->operands = {cond, if_true, if_false};
    return instruction.release();
  }

  if (word == "ret") {
    auto instruction =
        std::make_unique<Instruction>(Opcode::Ret, types.void_type());
    if (match_word("void")) {
      return instruction.release();
    }
    Value *value = parse_typed_value();
    if (value == nullptr) {
      return nullptr;
    }
    instruction->operands = {value};
    return instruction.release();
  }

  if (word == "br") {
    if (check_word("label")) {
      BasicBlock *dest = parse_label();
      if (dest == nullptr) {
        return nullptr;
      }
      auto instruction =
          std::make_unique<Instruction>(Opcode::Br, types.void_type());
      instruction->targets = {dest};
      return instruction.release();
    }
    Value *cond = parse_typed_value();
    if (cond == nullptr || !expect(Tok::Comma, "','")) {
      return nullptr;
    }
    BasicBlock *if_true = parse_label();
    if (if_true == nullptr || !expect(Tok::Comma, "','")) {
      return nullptr;
    }
    BasicBlock *if_false = parse_label();
    if (if_false == nullptr) {
      return nullptr;
    }
    auto instruction =
        std::make_unique<Instruction>(Opcode::CondBr, types.void_type());
    instruction->operands = {cond};
    instruction->targets = {if_true, if_false};
    return instruction.release();
  }

  if (word == "switch") {
    return parse_switch();
  }
  if (word == "unreachable") {
    return new Instruction(Opcode::Unreachable, types.void_type());
  }
  fail(std::format("unsupported instruction '{}'", word));
  return nullptr;
}

// getelementptr, checks struct indices are constants in range
Instruction *Reader::parse_gep(const std::string &name) {
  while (check(Tok::Word) && is_flag(peek().text)) {
    advance();
  }
  if (check_word("inrange")) {
    fail("inrange is not supported");
    return nullptr;
  }
  const Type *source = parse_type();
  if (source == nullptr || !expect(Tok::Comma, "','")) {
    return nullptr;
  }
  Value *base = parse_typed_value();
  if (base == nullptr) {
    return nullptr;
  }
  auto instruction = std::make_unique<Instruction>(
      Opcode::GetElementPtr, module_->types.ptr_type(), name);
  instruction->allocated = source;
  instruction->operands = {base};
  const Type *current = source;
  bool first = true;
  while (check(Tok::Comma) && peek(1).kind != Tok::Metadata &&
         !(peek(1).kind == Tok::Word && peek(1).text == "align")) {
    advance();
    Value *index = parse_typed_value();
    if (index == nullptr) {
      return nullptr;
    }
    if (!index->type->is_int()) {
      fail("getelementptr index must be an integer");
      return nullptr;
    }
    if (!first) {
      if (current->is_struct()) {
        if (index->kind != ValueKind::Int) {
          fail("struct index must be a constant");
          return nullptr;
        }
        auto field = static_cast<const Constant *>(index)->int_value;
        if (field >= current->fields.size()) {
          fail("struct index out of range");
          return nullptr;
        }
        current = current->fields[field];
      } else if (current->is_array()) {
        current = current->element;
      } else {
        fail("getelementptr indexes into a non-aggregate");
        return nullptr;
      }
    }
    first = false;
    instruction->operands.push_back(index);
  }
  return instruction.release();
}

// call, with or without an explicit function type
Instruction *Reader::parse_call(const std::string &name) {
  while (check(Tok::Word) && !is_type_start()) {
    advance();
    if (check(Tok::LParen)) {
      skip_balanced();
    }
  }
  const Type *type = parse_type();
  if (type == nullptr) {
    return nullptr;
  }
  Value *callee = nullptr;
  if (check(Tok::GlobalName) || check(Tok::LocalName)) {
    callee = parse_value(module_->types.ptr_type());
  }
  if (callee == nullptr) {
    fail("expected a callee");
    return nullptr;
  }
  if (!expect(Tok::LParen, "'('")) {
    return nullptr;
  }
  std::vector<Value *> args;
  std::vector<const Type *> arg_types;
  while (!check(Tok::RParen)) {
    const Type *arg_type = parse_type();
    if (arg_type == nullptr) {
      return nullptr;
    }
    skip_attributes();
    Value *arg = parse_value(arg_type);
    if (arg == nullptr) {
      return nullptr;
    }
    args.push_back(arg);
    arg_types.push_back(arg_type);
    if (!match(Tok::Comma)) {
      break;
    }
  }
  if (!expect(Tok::RParen, "')'")) {
    return nullptr;
  }
  while (check(Tok::AttrRef)) {
    advance();
  }

  const Type *signature = type;
  if (!signature->is_fun()) {
    signature = module_->types.fun_type(type, std::move(arg_types), false);
  }
  auto instruction =
      std::make_unique<Instruction>(Opcode::Call, signature->result, name);
  instruction->allocated = signature;
  instruction->operands.push_back(callee);
  instruction->operands.insert(instruction->operands.end(), args.begin(),
                               args.end());
  return instruction.release();
}

Instruction *Reader::parse_phi(const std::string &name) {
  const Type *type = parse_type();
  if (type == nullptr) {
    return nullptr;
  }
  auto instruction = std::make_unique<Instruction>(Opcode::Phi, type, name);
  do {
    if (!expect(Tok::LBracket, "'['")) {
      return nullptr;
    }
    Value *value = parse_value(type);
    if (value == nullptr || !expect(Tok::Comma, "','")) {
      return nullptr;
    }
    if (!check(Tok::LocalName)) {
      fail("expected a block name");
      return nullptr;
    }
    BasicBlock *from = block(advance().text);
    if (!expect(Tok::RBracket, "']'")) {
      return nullptr;
    }
    instruction->operands.push_back(value);
    instruction->targets.push_back(from);
  } while (check(Tok::Comma) && peek(1).kind == Tok::LBracket &&
           match(Tok::Comma));
  return instruction.release();
}

Instruction *Reader::parse_switch() {
  Value *value = parse_typed_value();
  if (value == nullptr || !expect(Tok::Comma, "','")) {
    return nullptr;
  }
  BasicBlock *fallback = parse_label();
  if (fallback == nullptr || !expect(Tok::LBracket, "'['")) {
    return nullptr;
  }
  auto instruction =
      std::make_unique<Instruction>(Opcode::Switch, module_->types.void_type());
  instruction->operands = {value};
  instruction->targets = {fallback};
  while (!check(Tok::RBracket)) {
    Value *match_value = parse_typed_value();
    if (match_value == nullptr || match_value->kind != ValueKind::Int ||
        !expect(Tok::Comma, "','")) {
      fail("expected an integer case");
      return nullptr;
    }
    BasicBlock *dest = parse_label();
    if (dest == nullptr) {
      return nullptr;
    }
    instruction->operands.push_back(match_value);
    instruction->targets.push_back(dest);
  }
  advance();
  return instruction.release();
}

// extractvalue and insertvalue, works out the result type from the indices
Instruction *Reader::parse_aggregate_op(Opcode opcode,
                                        const std::string &name) {
  Value *aggregate = parse_typed_value();
  if (aggregate == nullptr || !expect(Tok::Comma, "','")) {
    return nullptr;
  }
  auto instruction =
      std::make_unique<Instruction>(opcode, aggregate->type, name);
  instruction->operands = {aggregate};
  if (opcode == Opcode::InsertValue) {
    Value *element = parse_typed_value();
    if (element == nullptr || !expect(Tok::Comma, "','")) {
      return nullptr;
    }
    instruction->operands.push_back(element);
  }
  const Type *current = aggregate->type;
  do {
    std::uint64_t index = 0;
    if (!parse_unsigned(index)) {
      return nullptr;
    }
    if (!current->is_aggregate() ||
        index >=
            (current->is_array() ? current->length : current->fields.size())) {
      fail("aggregate index out of range");
      return nullptr;
    }
    instruction->indices.push_back(static_cast<unsigned>(index));
    current = element_at(current, static_cast<unsigned>(index));
  } while (check(Tok::Comma) && peek(1).kind == Tok::Integer &&
           match(Tok::Comma));
  if (opcode == Opcode::ExtractValue) {
    instruction->type = current;
  }
  return instruction.release();
}

} // namespace

std::unique_ptr<Module> read_module(std::string_view text, std::string &error) {
  error.clear();
  return Reader(Lexer(text).tokenize(), error).read();
}

} // namespace xiaoyu::ir
