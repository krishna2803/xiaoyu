// the overloaded{} helper for std::visit

#pragma once

namespace xiaoyu {

template <class... Fs> struct Overloaded : Fs... {
  using Fs::operator()...;
};

} // namespace xiaoyu
