#include "optim/pipeline.hh"

#include <gtest/gtest.h>

#include <string>

using xiaoyu::optim::parse_pipeline;

TEST(Pipeline, DefaultPromotesLocalsThenRepeatsTheRest) {
  auto passes = xiaoyu::optim::default_pipeline();
  ASSERT_EQ(passes.passes().size(), 2u);
  EXPECT_EQ(passes.passes()[0]->name(), "mem2reg");
  EXPECT_EQ(passes.passes()[1]->name(), "repeat");
}

TEST(Pipeline, ParsesAListOfPassNames) {
  std::string error;
  auto passes = parse_pipeline("constfold,dce", error);
  ASSERT_TRUE(passes) << error;
  ASSERT_EQ(passes->passes().size(), 2u);
  EXPECT_EQ(passes->passes()[0]->name(), "constfold");
  EXPECT_EQ(passes->passes()[1]->name(), "dce");
}

TEST(Pipeline, RejectsUnknownPasses) {
  std::string error;
  EXPECT_FALSE(parse_pipeline("dce,magic", error));
  EXPECT_EQ(error, "unknown pass 'magic'");
}
