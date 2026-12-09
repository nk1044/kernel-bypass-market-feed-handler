#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "sim_config.h"

namespace {

bool parse(const std::vector<std::string>& args, SimConfig& config, std::string& error) {
    return parseSimConfig(args, config, error);
}

}  // namespace

TEST(SimConfigTest, DefaultsNeedOnlyFile) {
    SimConfig config;
    std::string error;

    ASSERT_TRUE(parse({"--file", "data/12302019.NASDAQ_ITCH50"}, config, error)) << error;
    EXPECT_EQ(config.group, "239.1.1.1");
    EXPECT_EQ(config.port, 30001);
    EXPECT_EQ(config.retrans_port, 30002);
    EXPECT_EQ(config.pacer.mode, PaceMode::Max);
    EXPECT_EQ(config.session, "12302019");
    EXPECT_EQ(config.faults.drop, 0.0);
}

TEST(SimConfigTest, FileIsRequired) {
    SimConfig config;
    std::string error;

    EXPECT_FALSE(parse({"--mode", "max"}, config, error));
    EXPECT_NE(error.find("--file"), std::string::npos);
}

TEST(SimConfigTest, ParsesAllFaultOptions) {
    SimConfig config;
    std::string error;

    ASSERT_TRUE(parse({"--file", "f", "--drop", "0.01", "--burst-drop", "0.001,20",
                       "--reorder", "0.02,3", "--duplicate", "0.05", "--seed", "42"},
                      config, error)) << error;

    EXPECT_DOUBLE_EQ(config.faults.drop, 0.01);
    EXPECT_DOUBLE_EQ(config.faults.burst_drop, 0.001);
    EXPECT_EQ(config.faults.burst_length, 20u);
    EXPECT_DOUBLE_EQ(config.faults.reorder, 0.02);
    EXPECT_EQ(config.faults.reorder_distance, 3u);
    EXPECT_DOUBLE_EQ(config.faults.duplicate, 0.05);
    EXPECT_EQ(config.faults.seed, 42u);
}

TEST(SimConfigTest, ParsesWindowMode) {
    SimConfig config;
    std::string error;

    ASSERT_TRUE(parse({"--file", "f", "--mode", "window", "--window-start", "09:30:00",
                       "--window-end", "09:31:00.5", "--speed", "2"},
                      config, error)) << error;

    EXPECT_EQ(config.pacer.mode, PaceMode::Window);
    EXPECT_EQ(config.pacer.window_start, 34'200'000'000'000ULL);
    EXPECT_EQ(config.pacer.window_end, 34'260'500'000'000ULL);
    EXPECT_DOUBLE_EQ(config.pacer.speed, 2.0);
}

TEST(SimConfigTest, WindowModeNeedsBothBounds) {
    SimConfig config;
    std::string error;

    EXPECT_FALSE(parse({"--file", "f", "--mode", "window", "--window-start", "09:30:00"},
                       config, error));
}

TEST(SimConfigTest, RejectsUnknownOption) {
    SimConfig config;
    std::string error;

    EXPECT_FALSE(parse({"--file", "f", "--bogus", "1"}, config, error));
    EXPECT_NE(error.find("unknown option"), std::string::npos);
}

TEST(SimConfigTest, RejectsBadValues) {
    std::string error;
    const std::vector<std::vector<std::string>> bad = {
        {"--file", "f", "--port", "70000"},
        {"--file", "f", "--port", "abc"},
        {"--file", "f", "--drop", "1.5"},
        {"--file", "f", "--drop", "-0.1"},
        {"--file", "f", "--burst-drop", "0.1"},
        {"--file", "f", "--mode", "fast"},
        {"--file", "f", "--speed", "0"},
        {"--file", "f", "--session", "MORE_THAN_10"},
        {"--file", "f", "--limit-messages", "-5"},
        {"--file", "f", "--port"},
    };

    for (const auto& args : bad) {
        SimConfig config;
        EXPECT_FALSE(parse(args, config, error)) << "accepted: " << args[2];
    }
}

TEST(SimConfigTest, ParsesTimeOfDay) {
    uint64_t ns = 0;

    ASSERT_TRUE(parseTimeOfDay("00:00:01", ns));
    EXPECT_EQ(ns, 1'000'000'000u);

    ASSERT_TRUE(parseTimeOfDay("16:00:00.000000001", ns));
    EXPECT_EQ(ns, 57'600'000'000'001ULL);

    EXPECT_FALSE(parseTimeOfDay("9:30:00", ns));
    EXPECT_FALSE(parseTimeOfDay("25:00:00", ns));
    EXPECT_FALSE(parseTimeOfDay("09:30:00x", ns));
}

TEST(SimConfigTest, SessionFromFileName) {
    EXPECT_EQ(sessionFromFileName("data/12302019.NASDAQ_ITCH50"), "12302019");
    EXPECT_EQ(sessionFromFileName("01302019.NASDAQ_ITCH50"), "01302019");
    EXPECT_EQ(sessionFromFileName("/a/b/averyveryverylongname.bin"), "averyveryv");
}

TEST(SimConfigTest, ParsesWindowPause) {
    SimConfig config;
    std::string error;

    EXPECT_EQ(config.window_pause_ms, 3000);
    ASSERT_TRUE(parseSimConfig({"--file", "f", "--window-pause-ms", "500"}, config, error)) << error;
    EXPECT_EQ(config.window_pause_ms, 500);
    EXPECT_FALSE(parseSimConfig({"--file", "f", "--window-pause-ms", "-1"}, config, error));
}

TEST(SimConfigTest, ParsesSpinThreshold) {
    SimConfig config;
    std::string error;

    ASSERT_TRUE(parseSimConfig({"--file", "f", "--spin-threshold-us", "1000000"}, config, error)) << error;
    EXPECT_EQ(config.pacer.spin_threshold_ns, 1'000'000'000u);
}
