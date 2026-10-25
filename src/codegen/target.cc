// target machine setup. llvm 21 moved these apis to llvm::Triple so there
// are version checks in here

#include "codegen/target.hh"

#include <llvm/Config/llvm-config.h>
#include <llvm/IR/DataLayout.h>
#include <llvm/IR/Module.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/Target/TargetOptions.h>
#include <llvm/TargetParser/Host.h>
#include <llvm/TargetParser/Triple.h>

#include <format>
#include <utility>

namespace xiaoyu {

struct Target::Impl {
  std::string triple;
  std::unique_ptr<llvm::TargetMachine> machine;
};

Target::Target(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Target::Target(Target &&) noexcept = default;
Target &Target::operator=(Target &&) noexcept = default;
Target::~Target() = default;

std::optional<Target> Target::create(std::string_view name,
                                     std::string &error) {
  llvm::InitializeAllTargetInfos();
  llvm::InitializeAllTargets();
  llvm::InitializeAllTargetMCs();

  std::string triple = name.empty() ? llvm::sys::getDefaultTargetTriple()
                                    : llvm::Triple::normalize(name);
  llvm::TargetOptions options;
#if LLVM_VERSION_MAJOR >= 21
  llvm::Triple parsed(triple);
  const llvm::Target *target =
      llvm::TargetRegistry::lookupTarget(parsed, error);
  if (target == nullptr) {
    return std::nullopt;
  }
  llvm::TargetMachine *machine =
      target->createTargetMachine(parsed, "", "", options, std::nullopt);
#else
  const llvm::Target *target =
      llvm::TargetRegistry::lookupTarget(triple, error);
  if (target == nullptr) {
    return std::nullopt;
  }
  llvm::TargetMachine *machine =
      target->createTargetMachine(triple, "", "", options, std::nullopt);
#endif
  if (machine == nullptr) {
    error = std::format("cannot create a target machine for '{}'", triple);
    return std::nullopt;
  }

  auto impl = std::make_unique<Impl>();
  impl->triple = std::move(triple);
  impl->machine.reset(machine);
  return Target(std::move(impl));
}

const std::string &Target::triple() const { return impl_->triple; }

unsigned Target::pointer_bits() const {
  return impl_->machine->createDataLayout().getPointerSizeInBits();
}

void Target::configure(llvm::Module &module) const {
#if LLVM_VERSION_MAJOR >= 21
  module.setTargetTriple(llvm::Triple(impl_->triple));
#else
  module.setTargetTriple(impl_->triple);
#endif
  module.setDataLayout(impl_->machine->createDataLayout());
}

} // namespace xiaoyu
