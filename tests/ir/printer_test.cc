#include "ir/printer.hh"
#include "ir/reader.hh"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <string_view>

namespace {

std::string reprint(std::string_view text) {
  std::string error;
  std::unique_ptr<xiaoyu::ir::Module> module =
      xiaoyu::ir::read_module(text, error);
  EXPECT_TRUE(module) << error;
  return module ? xiaoyu::ir::print_module(*module) : "";
}

constexpr std::string_view kSample = R"(%struct.point = type { i32, float }

@.str = private unnamed_addr constant [4 x i8] c"%d\0A\00", align 1
@origin = internal global %struct.point { i32 1, float 5.000000e-01 }

define internal i32 @pick(i1 %flag, i32 %0) {
entry:
  %1 = select i1 %flag, i32 %0, i32 -7
  switch i32 %1, label %done [
    i32 3, label %three
  ]

three:
  br label %done

done:
  %r = phi i32 [ 30, %three ], [ %1, %entry ]
  ret i32 %r
}

define i32 @main() {
entry:
  %p = alloca %struct.point, align 4
  %x = getelementptr inbounds %struct.point, ptr %p, i32 0, i32 0
  %v = call i32 @pick(i1 true, i32 3)
  %w = call i32 (ptr, ...) @printf(ptr @.str, i32 %v)
  ret i32 0
}

declare i32 @printf(ptr, ...)
)";

} // namespace

TEST(IrPrinter, PrintsWhatItReadsBack) {
  std::string once = reprint(kSample);
  EXPECT_NE(once.find("%struct.point = type { i32, float }"),
            std::string::npos);
  EXPECT_NE(once.find("@origin = internal global %struct.point { i32 1, "
                      "float 0x3FE0000000000000 }"),
            std::string::npos);
  EXPECT_NE(once.find("call i32 (ptr, ...) @printf(ptr @.str, i32 %v)"),
            std::string::npos);
  EXPECT_NE(once.find("switch i32 %1, label %done [\n    i32 3, label "
                      "%three\n  ]"),
            std::string::npos);
  EXPECT_EQ(reprint(once), once);
}

TEST(IrPrinter, QuotesNamesLlvmWouldReject) {
  std::string text = reprint("define void @\"odd name\"() {\n"
                             "\"my block\":\n"
                             "  ret void\n"
                             "}\n");
  EXPECT_NE(text.find("define void @\"odd name\"()"), std::string::npos);
  EXPECT_NE(text.find("\"my block\":"), std::string::npos);
}
