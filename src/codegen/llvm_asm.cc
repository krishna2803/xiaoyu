// runs llvm's backend on ir text for --llvm-asm, -S never comes here

#include "codegen/codegen.hh"
#include "codegen/target.hh"

#include <llvm/AsmParser/Parser.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/raw_ostream.h>

namespace xiaoyu {

std::optional<std::string>
llvm_assembly(std::string_view ir, const Target &target, std::string &error) {
  llvm::LLVMContext context;
  llvm::SMDiagnostic diagnostic;
  std::unique_ptr<llvm::Module> module = llvm::parseAssemblyString(
      llvm::StringRef(ir.data(), ir.size()), diagnostic, context);
  if (!module) {
    llvm::raw_string_ostream stream(error);
    diagnostic.print("xiaoyu", stream, false);
    return std::nullopt;
  }
  target.configure(*module);
  return target.emit_assembly(*module, error);
}

} // namespace xiaoyu
