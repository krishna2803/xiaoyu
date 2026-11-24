// argument parsing and the lex -> parse -> sema -> ir -> optim -> asm
// pipeline

#include "driver/driver.hh"

#include "codegen/codegen.hh"
#include "codegen/target.hh"
#include "ir/printer.hh"
#include "ir/reader.hh"
#include "lexer/lexer.hh"
#include "optim/pipeline.hh"
#include "parser/parser.hh"
#include "riscv/riscv.hh"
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

constexpr std::string_view kRiscvTriple = "riscv64-unknown-linux-gnu";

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

bool is_ir_file(const std::string &path) {
  return std::filesystem::path(path).extension() == ".ll";
}

std::string output_path(const Options &options) {
  if (!options.output.empty()) {
    return options.output;
  }
  return std::filesystem::path(options.input)
      .filename()
      .replace_extension(options.stage == Stage::Asm   ? ".s"
                         : options.stage == Stage::Opt ? ".opt.ll"
                                                       : ".ll")
      .string();
}

bool write_output(const std::string &path, const std::string &text) {
  if (path == "-") {
    std::cout << text;
    return true;
  }
  std::ofstream out(path, std::ios::binary);
  if (!out || !(out << text)) {
    report("could not write '" + path + "'");
    return false;
  }
  return true;
}

// prog.xy -> prog.llvm.s, or out.s -> out.llvm.s when -o is given
std::string llvm_output_path(const Options &options) {
  bool to_file = !options.output.empty() && options.output != "-";
  std::filesystem::path path =
      to_file ? std::filesystem::path(options.output)
              : std::filesystem::path(options.input).filename();
  return path.replace_extension(".llvm.s").string();
}

// .ll text into ir::Module, then the passes
std::unique_ptr<ir::Module> optimize(const std::string &ir,
                                     const Options &options) {
  std::string error;
  std::unique_ptr<ir::Module> module = ir::read_module(ir, error);
  if (!module) {
    report(options.input + ": " + error);
    return nullptr;
  }
  if (!options.optimize) {
    return module;
  }
  if (options.passes.empty()) {
    optim::default_pipeline().run(*module);
  } else {
    optim::parse_pipeline(options.passes, error)->run(*module);
  }
  return module;
}

std::optional<std::string> lower_to_riscv(const std::string &ir,
                                          const Options &options) {
  std::unique_ptr<ir::Module> module = optimize(ir, options);
  if (!module) {
    return std::nullopt;
  }
  std::string error;
  std::optional<std::string> assembly = riscv::emit_assembly(
      *module, error, {.allocate_registers = options.allocate_registers});
  if (!assembly) {
    report(options.input + ": riscv backend: " + error);
  }
  return assembly;
}

int write_optimized(const std::string &ir, const Options &options) {
  std::unique_ptr<ir::Module> module = optimize(ir, options);
  if (!module) {
    return 1;
  }
  return write_output(output_path(options), ir::print_module(*module)) ? 0 : 1;
}

// -S output, plus llvm's version with --llvm-asm
int write_assembly(const std::string &ir, const Options &options,
                   const Target &target) {
  std::optional<std::string> assembly = lower_to_riscv(ir, options);
  if (!assembly || !write_output(output_path(options), *assembly)) {
    return 1;
  }
  if (!options.llvm_asm) {
    return 0;
  }
  std::string error;
  std::optional<std::string> reference = llvm_assembly(ir, target, error);
  if (!reference) {
    report("llvm could not compile the IR:\n" + error);
    return 1;
  }
  return write_output(llvm_output_path(options), *reference) ? 0 : 1;
}

} // namespace

void print_usage() {
  std::cerr << "Usage: xiaoyu [--lex | --parse | --opt | -S [--llvm-asm]] "
               "[--target <triple>] [-o <file>] <file.xy>\n"
               "       xiaoyu [--opt | -S [--llvm-asm]] [-o <file>] "
               "<file.ll>\n"
               "\n"
               "  --lex              print the token table and stop\n"
               "  --parse            parse, then print the token table\n"
               "  --opt              run the optim passes and write the "
               "IR to <file>.opt.ll\n"
               "  -O0                skip the optim passes (for --opt and "
               "-S)\n"
               "  --passes=a,b       run these passes instead of the default "
               "ones\n"
               "  --no-regalloc      keep every value on the stack (with -S)\n"
               "  -S                 write RISC-V (rv64) assembly instead of "
               "LLVM IR\n"
               "  --llvm-asm         with -S, also write LLVM's assembly to "
               "<file>.llvm.s\n"
               "  --target <triple>  generate IR for <triple> (default: host, "
               "riscv64 with -S)\n"
               "  -o <file>          write the output to <file> ('-' for "
               "stdout)\n"
               "\n"
               "Without any of these, xiaoyu writes LLVM IR to <file>.ll. "
               "With -S it\n"
               "writes <file>.s, and a .ll input skips the front end. -S "
               "runs the optim\n"
               "passes too.\n";
}

// reads the flags, checks they make sense together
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
    } else if (arg == "--no-regalloc") {
      options.allocate_registers = false;
    } else if (arg == "-O0") {
      options.optimize = false;
    } else if (arg.starts_with("--passes=")) {
      options.passes = arg.substr(9);
      std::string error;
      if (!optim::parse_pipeline(options.passes, error)) {
        report(error);
        return std::nullopt;
      }
    } else if (arg == "--opt") {
      options.stage = Stage::Opt;
    } else if (arg == "-S") {
      options.stage = Stage::Asm;
    } else if (arg == "--llvm-asm") {
      options.llvm_asm = true;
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
  if (options.llvm_asm && options.stage != Stage::Asm) {
    report("--llvm-asm needs -S");
    return std::nullopt;
  }
  if (options.stage == Stage::Asm) {
    if (options.target.empty()) {
      options.target = kRiscvTriple;
    } else if (!options.target.starts_with("riscv64")) {
      report("-S only supports riscv64 targets");
      return std::nullopt;
    }
  }
  if (is_ir_file(options.input) && options.stage != Stage::Asm &&
      options.stage != Stage::Opt) {
    report("a .ll input needs -S or --opt");
    return std::nullopt;
  }
  return options;
}

// runs the stages up to whatever the flags asked for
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
  if (is_ir_file(options.input) && options.stage == Stage::Opt) {
    return write_optimized(*source, options);
  }
  if (is_ir_file(options.input)) {
    std::string error;
    std::optional<Target> target = Target::create(options.target, error);
    if (!target) {
      report(error);
      return 1;
    }
    return write_assembly(*source, options, *target);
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
  if (options.stage == Stage::Asm) {
    return write_assembly(*ir, options, *target);
  }
  if (options.stage == Stage::Opt) {
    return write_optimized(*ir, options);
  }
  return write_output(output_path(options), *ir) ? 0 : 1;
}

} // namespace xiaoyu
