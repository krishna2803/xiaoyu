// ansi colours for errors (XIAOYU_COLOURS)

#pragma once

namespace xiaoyu {
namespace colours {

#ifdef XIAOYU_COLOURS
constexpr const char *kReset = "\033[0m";
constexpr const char *kRed = "\033[31m";
constexpr const char *kGreen = "\033[32m";
constexpr const char *kYellow = "\033[33m";
constexpr const char *kBlue = "\033[34m";
constexpr const char *kMagenta = "\033[35m";
constexpr const char *kCyan = "\033[36m";
#else
constexpr const char *kReset = "";
constexpr const char *kRed = "";
constexpr const char *kGreen = "";
constexpr const char *kYellow = "";
constexpr const char *kBlue = "";
constexpr const char *kMagenta = "";
constexpr const char *kCyan = "";
#endif

} // namespace colours
} // namespace xiaoyu
