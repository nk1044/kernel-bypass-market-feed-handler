#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "common/latency_recorder.h"

TEST(LatencyRecorderTest, EmptyRecorderGivesZeroSummary) {
    LatencyRecorder recorder(10);
    auto s = recorder.summarize();

    EXPECT_EQ(s.count, 0u);
    EXPECT_EQ(s.max, 0u);
}

TEST(LatencyRecorderTest, PercentilesOfOneToHundred) {
    LatencyRecorder recorder(100);

    // Record in reverse so summarize() has to sort.
    for (uint64_t v = 100; v >= 1; --v) {
        recorder.record(v);
    }

    auto s = recorder.summarize();

    EXPECT_EQ(s.count, 100u);
    EXPECT_EQ(s.min, 1u);
    EXPECT_EQ(s.p50, 50u);
    EXPECT_EQ(s.p90, 90u);
    EXPECT_EQ(s.p99, 99u);
    EXPECT_EQ(s.p999, 100u);
    EXPECT_EQ(s.max, 100u);
    EXPECT_DOUBLE_EQ(s.mean, 50.5);
}

TEST(LatencyRecorderTest, SingleSampleIsEveryPercentile) {
    LatencyRecorder recorder(5);
    recorder.record(42);

    auto s = recorder.summarize();

    EXPECT_EQ(s.min, 42u);
    EXPECT_EQ(s.p50, 42u);
    EXPECT_EQ(s.p9999, 42u);
    EXPECT_EQ(s.max, 42u);
}

TEST(LatencyRecorderTest, CountsOverflowInsteadOfGrowing) {
    LatencyRecorder recorder(3);

    for (int i = 0; i < 10; ++i) {
        recorder.record(1);
    }

    EXPECT_EQ(recorder.count(), 3u);
    EXPECT_EQ(recorder.overflow(), 7u);
}

TEST(LatencyRecorderTest, SampleEveryKeepsOneInN) {
    LatencyRecorder recorder(100, 10);

    for (uint64_t v = 1; v <= 100; ++v) {
        recorder.record(v);
    }

    EXPECT_EQ(recorder.count(), 10u);

    auto s = recorder.summarize();
    EXPECT_EQ(s.min, 10u);   // the 10th, 20th, ... samples are kept
    EXPECT_EQ(s.max, 100u);
}

TEST(LatencyRecorderTest, ClearForgetsWarmUpSamples) {
    LatencyRecorder recorder(10);
    recorder.record(1000);
    recorder.clear();
    recorder.record(5);

    auto s = recorder.summarize();
    EXPECT_EQ(s.count, 1u);
    EXPECT_EQ(s.max, 5u);
}

TEST(LatencyRecorderTest, PercentileHelperUsesNearestRank) {
    std::vector<uint64_t> sorted = {10, 20, 30, 40};

    EXPECT_EQ(percentile(sorted, 4, 25.0), 10u);
    EXPECT_EQ(percentile(sorted, 4, 50.0), 20u);
    EXPECT_EQ(percentile(sorted, 4, 51.0), 30u);
    EXPECT_EQ(percentile(sorted, 4, 100.0), 40u);
    EXPECT_EQ(percentile(sorted, 0, 50.0), 0u);
}

TEST(LatencyRecorderTest, WritesCsvInRecordedOrder) {
    LatencyRecorder recorder(10);
    recorder.record(3);
    recorder.record(1);
    recorder.record(2);

    auto path = std::filesystem::temp_directory_path() / "latency_recorder_test.csv";
    ASSERT_TRUE(recorder.writeCsv(path.string()));

    std::ifstream file(path);
    std::stringstream content;
    content << file.rdbuf();
    EXPECT_EQ(content.str(), "value\n3\n1\n2\n");

    std::filesystem::remove(path);
}

TEST(LatencyRecorderTest, PrintSummaryConvertsUnits) {
    LatencyRecorder recorder(10);
    recorder.record(10);

    auto s = recorder.summarize();
    std::ostringstream out;

    LatencyRecorder::printSummary(out, "test", s, [](uint64_t ticks) { return ticks * 2; });

    EXPECT_NE(out.str().find("p50=20"), std::string::npos);
}

TEST(LatencyRecorderTest, WritesCsvConvertedToNs) {
    LatencyRecorder recorder(10);
    recorder.record(5);

    auto path = std::filesystem::temp_directory_path() / "latency_recorder_ns.csv";
    ASSERT_TRUE(recorder.writeCsv(path.string(), [](uint64_t t) { return t * 10; }));

    std::ifstream file(path);
    std::stringstream content;
    content << file.rdbuf();
    EXPECT_EQ(content.str(), "ns\n50\n");

    std::filesystem::remove(path);
}
