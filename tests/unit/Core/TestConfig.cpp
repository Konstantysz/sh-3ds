#include "Core/Config.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

class ConfigTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        auto tempDir = std::filesystem::temp_directory_path();

        static std::random_device rd;
        static std::mt19937 gen(rd());
        std::uniform_int_distribution<> dis(0, 999999);

        auto getTempPath = [&](const std::string &suffix) {
            std::stringstream ss;
            ss << "sh3ds_test_" << dis(gen) << suffix;
            return (tempDir / ss.str()).string();
        };

        hardwareYaml = getTempPath(".yaml");
        huntConfigYaml = getTempPath(".yaml");
    }

    void TearDown() override
    {
        std::remove(hardwareYaml.c_str());
        std::remove(huntConfigYaml.c_str());
    }

    void WriteFile(const std::string &path, const std::string &content)
    {
        std::ofstream out(path);
        out << content;
    }

    std::string hardwareYaml;
    std::string huntConfigYaml;
};

TEST_F(ConfigTest, LoadHardwareConfig_ParsesCameraSection)
{
    WriteFile(hardwareYaml, R"(
camera:
  type: "mjpeg"
  uri: "http://192.168.1.100:8080/video"
  reconnect_delay_ms: 3000
  max_reconnect_attempts: 5
  grab_timeout_ms: 4000
console:
  type: "luma3ds"
  ip: "192.168.1.150"
  port: 4950
  keepalive_interval_ms: 600
screen_calibration:
  target_width: 400
  target_height: 240
orchestrator:
  target_fps: 15.0
  camera_stall_timeout_s: 90
  dry_run: true
  log_level: "debug"
  log_file: "./logs/test.log"
  log_rotation_mb: 25
  log_max_files: 3
)");

    auto config = SH3DS::Core::LoadHardwareConfig(hardwareYaml);

    EXPECT_EQ(config.camera.type, "mjpeg");
    EXPECT_EQ(config.camera.uri, "http://192.168.1.100:8080/video");
    EXPECT_EQ(config.camera.reconnectDelayMs, 3000);
    EXPECT_EQ(config.camera.maxReconnectAttempts, 5);
    EXPECT_EQ(config.camera.grabTimeoutMs, 4000);

    EXPECT_EQ(config.console.type, "luma3ds");
    EXPECT_EQ(config.console.ip, "192.168.1.150");
    EXPECT_EQ(config.console.port, 4950);

    EXPECT_EQ(config.screenCalibration.targetWidth, 400);
    EXPECT_EQ(config.screenCalibration.targetHeight, 240);

    EXPECT_DOUBLE_EQ(config.orchestrator.targetFps, 15.0);
    EXPECT_EQ(config.orchestrator.cameraStallTimeoutS, 90);
    EXPECT_TRUE(config.orchestrator.dryRun);
    EXPECT_EQ(config.orchestrator.logLevel, "debug");
    EXPECT_EQ(config.orchestrator.logFile, "./logs/test.log");
}

TEST_F(ConfigTest, LoadHardwareConfig_UsesDefaults)
{
    WriteFile(hardwareYaml, R"(
camera:
  uri: "http://192.168.1.100:8080/video"
console:
  ip: "192.168.1.150"
)");

    auto config = SH3DS::Core::LoadHardwareConfig(hardwareYaml);

    EXPECT_EQ(config.camera.type, "mjpeg");
    EXPECT_EQ(config.camera.reconnectDelayMs, 2000);
    EXPECT_EQ(config.console.port, 4950);
    EXPECT_DOUBLE_EQ(config.orchestrator.targetFps, 12.0);
    EXPECT_FALSE(config.orchestrator.dryRun);
}

TEST_F(ConfigTest, LoadHardwareConfig_ThrowsOnMissingFile)
{
    EXPECT_THROW(SH3DS::Core::LoadHardwareConfig("/nonexistent/path.yaml"), std::runtime_error);
}

TEST_F(ConfigTest, LoadUnifiedHuntConfig_ParsesScreenModeAndPerScreenDetectionBlocks)
{
    WriteFile(huntConfigYaml, R"(
hunt_id: "xy_dual"
hunt_name: "Dual Screen Test"
target_pokemon: "fennekin"
screen_mode: "dual"
debounce_frames: 2
rois:
  - { name: "starters_area", x: 0.1, y: 0.1, w: 0.2, h: 0.2 }
  - { name: "bottom_prompt", x: 0.1, y: 0.1, w: 0.2, h: 0.2 }
shiny_check_state: "starter_pick"
recovery:
  on_stuck: { no_reset_states: ["starter_pick"] }
fsm_states:
  starter_pick:
    top:
      roi: "starters_area"
      method: "color_histogram"
      hsv_lower: [100, 80, 180]
      hsv_upper: [118, 115, 225]
      threshold: 0.55
    bottom:
      roi: "bottom_prompt"
      method: "color_histogram"
      hsv_lower: [95, 40, 165]
      hsv_upper: [130, 150, 240]
      threshold: 0.60
)");

    auto config = SH3DS::Core::LoadUnifiedHuntConfig(huntConfigYaml);
    EXPECT_EQ(config.screenMode, SH3DS::Core::ScreenMode::Dual);
    EXPECT_EQ(config.fsmParams.screenMode, SH3DS::Core::ScreenMode::Dual);

    const auto &starter = config.fsmParams.stateParams.at("starter_pick");
    ASSERT_TRUE(starter.top.has_value());
    ASSERT_TRUE(starter.bottom.has_value());

    EXPECT_EQ(starter.top->roi, "starters_area");
    EXPECT_EQ(starter.top->method, "color_histogram");
    EXPECT_DOUBLE_EQ(starter.top->threshold, 0.55);

    EXPECT_EQ(starter.bottom->roi, "bottom_prompt");
    EXPECT_EQ(starter.bottom->method, "color_histogram");
    EXPECT_DOUBLE_EQ(starter.bottom->threshold, 0.60);
}

TEST_F(ConfigTest, LoadUnifiedHuntConfig_ThrowsWhenScreenModeIsMissing)
{
    WriteFile(huntConfigYaml, R"(
hunt_id: "xy_dual"
hunt_name: "Dual Screen Test"
target_pokemon: "fennekin"
fsm_states:
  starter_pick:
    top:
      roi: "starters_area"
      method: "color_histogram"
      hsv_lower: [100, 80, 180]
      hsv_upper: [118, 115, 225]
)");

    EXPECT_THROW(SH3DS::Core::LoadUnifiedHuntConfig(huntConfigYaml), std::runtime_error);
}

TEST_F(ConfigTest, LoadUnifiedHuntConfig_ThrowsOnLegacyStateLevelRoiSchema)
{
    WriteFile(huntConfigYaml, R"(
hunt_id: "xy_dual"
hunt_name: "Dual Screen Test"
target_pokemon: "fennekin"
screen_mode: "dual"
fsm_states:
  starter_pick:
    method: "color_histogram"
    roi: "starters_area"
    hsv_lower: [100, 80, 180]
    hsv_upper: [118, 115, 225]
)");

    EXPECT_THROW(SH3DS::Core::LoadUnifiedHuntConfig(huntConfigYaml), std::runtime_error);
}

TEST_F(ConfigTest, LoadUnifiedHuntConfig_ThrowsWhenSingleModeStateDefinesTopAndBottom)
{
    WriteFile(huntConfigYaml, R"(
hunt_id: "xy_single"
hunt_name: "Single Screen Test"
target_pokemon: "fennekin"
screen_mode: "single"
fsm_states:
  starter_pick:
    top:
      roi: "starters_area"
      method: "color_histogram"
      hsv_lower: [100, 80, 180]
      hsv_upper: [118, 115, 225]
    bottom:
      roi: "bottom_prompt"
      method: "color_histogram"
      hsv_lower: [95, 40, 165]
      hsv_upper: [130, 150, 240]
)");

    EXPECT_THROW(SH3DS::Core::LoadUnifiedHuntConfig(huntConfigYaml), std::runtime_error);
}

TEST_F(ConfigTest, LoadUnifiedHuntConfig_ThrowsWhenStateHasNoTopOrBottom)
{
    WriteFile(huntConfigYaml, R"(
hunt_id: "xy_dual"
hunt_name: "Dual Screen Test"
target_pokemon: "fennekin"
screen_mode: "dual"
fsm_states:
  starter_pick: {}
)");

    EXPECT_THROW(SH3DS::Core::LoadUnifiedHuntConfig(huntConfigYaml), std::runtime_error);
}

TEST_F(ConfigTest, LoadUnifiedHuntConfig_ThrowsOnUnknownRoiMethod)
{
    WriteFile(huntConfigYaml, R"(
hunt_id: "xy_dual"
hunt_name: "Dual Screen Test"
target_pokemon: "fennekin"
screen_mode: "dual"
fsm_states:
  starter_pick:
    top:
      roi: "starters_area"
      method: "something_new_unregistered"
      hsv_lower: [100, 80, 180]
      hsv_upper: [118, 115, 225]
)");

    EXPECT_THROW(SH3DS::Core::LoadUnifiedHuntConfig(huntConfigYaml), std::runtime_error);
}

TEST_F(ConfigTest, LoadUnifiedHuntConfig_ThrowsOnInvalidThreshold)
{
    WriteFile(huntConfigYaml, R"(
hunt_id: "xy_dual"
hunt_name: "Dual Screen Test"
target_pokemon: "fennekin"
screen_mode: "dual"
fsm_states:
  starter_pick:
    top:
      roi: "starters_area"
      method: "color_histogram"
      hsv_lower: [100, 80, 180]
      hsv_upper: [118, 115, 225]
      threshold: 1.50
)");

    EXPECT_THROW(SH3DS::Core::LoadUnifiedHuntConfig(huntConfigYaml), std::runtime_error);
}

TEST_F(ConfigTest, LoadHardwareConfig_ThrowsOnInvalidRotation)
{
    WriteFile(hardwareYaml, "camera:\n  rotation_degrees: 45\n");
    EXPECT_THROW(SH3DS::Core::LoadHardwareConfig(hardwareYaml), std::runtime_error);

    WriteFile(hardwareYaml, "camera:\n  rotation_degrees: 270\n");
    EXPECT_EQ(SH3DS::Core::LoadHardwareConfig(hardwareYaml).camera.rotationDegrees, 270);
}

/// A complete hunt config. Each test breaks one line of it.
class HuntConfigTest : public ConfigTest
{
protected:
    static constexpr const char *kValid = R"(
hunt_id: "test"
screen_mode: "dual"
rois:
  - { name: "sprite", x: 0.1, y: 0.1, w: 0.2, h: 0.2 }
fsm_states:
  summary:
    top: { roi: "sprite", method: "always_true" }
  resetting:
    top: { roi: "sprite", method: "always_true" }
shiny_detector:
  method: "dominant_color"
  screen: "bottom"
  roi: "sprite"
  normal_hsv_lower: [12, 60, 90]
  normal_hsv_upper: [35, 255, 255]
  shiny_hsv_lower: [0, 90, 120]
  shiny_hsv_upper: [11, 255, 255]
actions:
  summary:
    - { buttons: ["A"], hold_ms: 100, wait_after_ms: 200 }
shiny_check_state: "summary"
shiny_check_timeout_ms: 7000
recovery:
  on_stuck: { max_retries: 4, resume_state: "resetting", settle_ms: 1500, no_reset_states: ["summary"] }
)";

    SH3DS::Core::UnifiedHuntConfig LoadWith(const std::string &from = "", const std::string &to = "")
    {
        std::string yaml = kValid;
        if (!from.empty())
        {
            const auto position = yaml.find(from);
            EXPECT_NE(position, std::string::npos) << from;
            yaml.replace(position, from.size(), to);
        }
        WriteFile(huntConfigYaml, yaml);
        return SH3DS::Core::LoadUnifiedHuntConfig(huntConfigYaml);
    }
};

TEST_F(HuntConfigTest, ParsesDetectorRecoveryAndShinyCheck)
{
    const auto config = LoadWith();
    EXPECT_EQ(config.shinyDetector.screen, SH3DS::Core::Screen::Bottom);
    EXPECT_EQ(config.shinyDetector.normalHsvUpper, cv::Scalar(35, 255, 255));

    const auto hunt = SH3DS::Core::ToHuntConfig(config);
    EXPECT_EQ(hunt.huntId, "test");
    EXPECT_EQ(hunt.shinyCheckState, "summary");
    EXPECT_EQ(hunt.shinyCheckTimeoutMs, 7000);
    EXPECT_EQ(hunt.onStuck.maxRetries, 4);
    EXPECT_EQ(hunt.onStuck.resumeState, "resetting");
    EXPECT_EQ(hunt.onStuck.settleMs, 1500);
    EXPECT_EQ(hunt.actions.at("summary").front().buttons.front(), "A");
}

TEST_F(HuntConfigTest, RejectsReferencesThatDoNotExist)
{
    EXPECT_THROW(LoadWith("shiny_check_state: \"summary\"", "shiny_check_state: \"sumary\""), std::runtime_error);
    EXPECT_THROW(LoadWith("resume_state: \"resetting\"", "resume_state: \"reseting\""), std::runtime_error);
    EXPECT_THROW(LoadWith("actions:\n  summary:", "actions:\n  sumary:"), std::runtime_error);
    EXPECT_THROW(
        LoadWith("screen: \"bottom\"\n  roi: \"sprite\"", "screen: \"bottom\"\n  roi: \"x\""), std::runtime_error);
}

TEST_F(HuntConfigTest, RejectsIncompleteDetectorAndInvalidTimes)
{
    EXPECT_THROW(LoadWith("  screen: \"bottom\"\n", ""), std::runtime_error);
    EXPECT_THROW(LoadWith("method: \"dominant_color\"", "method: \"magic\""), std::runtime_error);
    EXPECT_THROW(LoadWith("  normal_hsv_lower: [12, 60, 90]\n", ""), std::runtime_error);
    EXPECT_THROW(LoadWith("hold_ms: 100", "hold_ms: 0"), std::runtime_error);
}

TEST_F(HuntConfigTest, RejectsConfigThatDisablesTheShinyCheck)
{
    EXPECT_THROW(LoadWith("shiny_check_state: \"summary\"\n", ""), std::runtime_error);
    EXPECT_THROW(LoadWith("shiny_check_timeout_ms: 7000", "shiny_check_frames: 0"), std::runtime_error);
    EXPECT_THROW(LoadWith("shiny_check_timeout_ms: 7000", "shiny_check_frames: -1"), std::runtime_error);
    EXPECT_THROW(LoadWith(", no_reset_states: [\"summary\"]", ""), std::runtime_error);
    EXPECT_THROW(LoadWith("no_reset_states: [\"summary\"]", "no_reset_states: [\"sumary\"]"), std::runtime_error);
}

TEST_F(HuntConfigTest, RejectsUnknownButtonName)
{
    EXPECT_THROW(LoadWith("buttons: [\"A\"]", "buttons: [\"DPAD_RIGHT\"]"), std::runtime_error);
}

TEST_F(HuntConfigTest, RejectsUnknownRoiInStateDetection)
{
    EXPECT_THROW(
        LoadWith("summary:\n    top: { roi: \"sprite\"", "summary:\n    top: { roi: \"sprit\""), std::runtime_error);
}

TEST_F(ConfigTest, LoadHardwareConfig_ThrowsOnUnknownConsoleType)
{
    WriteFile(hardwareYaml, "console:\n  type: \"citra\"\n");
    EXPECT_THROW(SH3DS::Core::LoadHardwareConfig(hardwareYaml), std::runtime_error);
}

TEST_F(ConfigTest, LoadHardwareConfig_ThrowsOnUnknownKey)
{
    for (const auto *yaml : { "orchestrator:\n  dry_rnu: true\n",
             "orchestator:\n  dry_run: true\n",
             "camera:\n  url: \"x\"\n",
             "console:\n  adress: \"x\"\n",
             "screen_calibration:\n  width: 1\n",
             "bottom_screen_calibration:\n  width: 1\n" })
    {
        WriteFile(hardwareYaml, yaml);
        EXPECT_THROW(SH3DS::Core::LoadHardwareConfig(hardwareYaml), std::runtime_error) << yaml;
    }
}
