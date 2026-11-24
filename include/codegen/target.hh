// wraps the llvm target machine so we get the right triple and data layout.
// only tried x86_64 and riscv so far, might need to check the others

#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace llvm {
class Module;
} // namespace llvm

namespace xiaoyu {

// the llvm target machine, only used for the triple and data layout
class Target {
public:
  static std::optional<Target> create(std::string_view triple,
                                      std::string &error);

  Target(Target &&) noexcept;
  Target &operator=(Target &&) noexcept;
  ~Target();

  const std::string &triple() const;
  unsigned pointer_bits() const;

  void configure(llvm::Module &module) const;
  std::optional<std::string> emit_assembly(llvm::Module &module,
                                           std::string &error) const;

private:
  struct Impl;

  explicit Target(std::unique_ptr<Impl> impl);

  std::unique_ptr<Impl> impl_;
};

} // namespace xiaoyu
