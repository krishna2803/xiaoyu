// argument parsing and the lex -> parse -> sema -> ir pipeline

#include "driver/driver.hh"

#include "codegen/codegen.hh"
#include "codegen/target.hh"
#include "lexer/lexer.hh"
#include "parser/parser.hh"
#include "sema/sema.hh"
#include "sema/types.hh"
#include "utils/colours.hh"
#include "utils/diagnostic.hh"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>

namespace xiaoyu {
namespace {

void report(std::string_view message) {
  std::cerr << colours::kRed << "xiaoyu: error: " << message << colours::kReset
            << "\n";
}

std::optional<std::string> read_file(const std::string &path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return std::nullopt;
  }
  return std::string{std::istreambuf_iterator<char>(in),
                     std::istreambuf_iterator<char>()};
}

std::string output_path(const Options &options) {
  if (!options.output.empty()) {
    return options.output;
  }
  return std::filesystem::path(options.input)
      .filename()
      .replace_extension(".ll")
      .string();
}

bool write_output(const std::string &path, const std::string &ir) {
  if (path == "-") {
    std::cout << ir;
    return true;
  }
  std::ofstream out(path, std::ios::binary);
  if (!out || !(out << ir)) {
    report("could not write '" + path + "'");
    return false;
  }
  return true;
}

} // namespace

void print_usage() {
  std::cerr << "Usage: xiaoyu [--lex | --parse] [--target <triple>] "
               "[-o <file>] <file.xy>\n"
               "\n"
               "  --lex              print the token table and stop\n"
               "  --parse            parse, then print the token table\n"
               "  --target <triple>  generate IR for <triple> (default: host)\n"
               "  -o <file>          write LLVM IR to <file> ('-' for "
               "stdout)\n"
               "\n"
               "Without --lex or --parse, xiaoyu writes LLVM IR to <file>.ll\n";
}

std::optional<Options> parse_options(int argc, char **argv) {
  Options options;
  for (int i = 1; i < argc; ++i) {
    std::string_view arg = argv[i];
    if (arg == "-h" || arg == "--help") {
      options.help = true;
      return options;
    }
    if (arg == "--lex") {
      options.stage = Stage::Lex;
    } else if (arg == "--parse") {
      options.stage = Stage::Parse;
    } else if (arg == "-o" || arg == "--target") {
      const char *next = i + 1 < argc ? argv[++i] : nullptr;
      if (next == nullptr) {
        report(std::string(arg) + " needs an argument");
        return std::nullopt;
      }
      (arg == "-o" ? options.output : options.target) = next;
    } else if (arg.starts_with('-') && arg != "-") {
      report("unknown option '" + std::string(arg) + "'");
      return std::nullopt;
    } else if (!options.input.empty()) {
      report("only one input file is supported");
      return std::nullopt;
    } else {
      options.input = arg;
    }
  }
  if (options.input.empty()) {
    print_usage();
    return std::nullopt;
  }
  return options;
}

int run(const Options &options) {
  if (options.help) {
    print_usage();
    return 0;
  }

  std::optional<std::string> source = read_file(options.input);
  if (!source) {
    report("could not open file '" + options.input + "'");
    return 1;
  }

  LexResult lexed = Lexer(*source, options.input).tokenize();
  if (!lexed.errors.empty()) {
    print_diagnostics(lexed.errors);
    return 1;
  }
  if (options.stage == Stage::Lex) {
    print_token_table(lexed.tokens);
    return 0;
  }

  ParseResult parsed = Parser(lexed.tokens, options.input).parse();
  if (!parsed.errors.empty()) {
    print_diagnostics(parsed.errors);
    return 1;
  }
  if (options.stage == Stage::Parse) {
    print_token_table(lexed.tokens);
    return 0;
  }

  std::string error;
  std::optional<Target> target = Target::create(options.target, error);
  if (!target) {
    report(error);
    return 1;
  }

  TypeContext types(target->pointer_bits());
  std::vector<Diagnostic> errors =
      Sema(types, options.input).check(parsed.program);
  if (!errors.empty()) {
    print_diagnostics(errors);
    return 1;
  }

  std::optional<std::string> ir =
      generate_ir(parsed.program, *target, options.input, error);
  if (!ir) {
    report("generated invalid LLVM IR (this is a compiler bug):\n" + error);
    return 1;
  }
  return write_output(output_path(options), *ir) ? 0 : 1;
}

} // namespace xiaoyu
