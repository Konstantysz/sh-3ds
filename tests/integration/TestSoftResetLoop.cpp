#include "Capture/FramePreprocessor.h"
#include "Capture/ScreenDetector.h"
#include "Core/Config.h"
#include "FSM/GameStateFSM.h"
#include "Input/MockInputAdapter.h"
#include "Pipeline/Orchestrator.h"
#include "Strategy/SoftResetStrategy.h"
#include "Vision/DominantColorDetector.h"

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <format>
#include <functional>
#include <string>

/// Integration tests: the real hunt config, detector and strategy on recorded camera frames of the
/// summary screen. The question is always the same: does the bot reset this Pokemon or keep it?
namespace
{
    constexpr uint32_t kSoftResetCombo = 0x030CU; // L | R | SELECT | START

    /// Always on the summary screen. Each frame moves the clock by 500 ms, so the tests do not depend on CPU speed.
    class SummaryScreenFSM : public SH3DS::FSM::GameStateFSM
    {
    public:
        std::optional<SH3DS::Core::StateTransition> Update(const SH3DS::Core::ROISet &,
            const SH3DS::Core::ROISet &) override
        {
            timeInState += std::chrono::milliseconds(500);
            return std::nullopt;
        }

        void Reset() override
        {
        }

        void ResetTo(const SH3DS::Core::GameState &) override
        {
            timeInState = {};
        }

        bool IsStuck() const override
        {
            return false;
        }

        const SH3DS::Core::GameState &GetCurrentState() const override
        {
            return state;
        }

        const SH3DS::Core::GameState &GetInitialState() const override
        {
            return state;
        }

        std::chrono::milliseconds GetTimeInCurrentState() const override
        {
            return timeInState;
        }

        const std::vector<SH3DS::Core::StateTransition> &GetTransitionHistory() const override
        {
            return history;
        }

    private:
        std::string state = "pokemon_summary";
        std::chrono::milliseconds timeInState{ 0 };
        std::vector<SH3DS::Core::StateTransition> history;
    };

    struct Outcome
    {
        bool sentReset = false;
        bool stopped = false;
        std::string stopReason;
        SH3DS::Core::HuntStatistics stats;
    };

    struct Recording
    {
        std::string name;     ///< Folder in video_replays/
        int calibrationStart; ///< First of 20 frames that show both screens clearly
        int summaryStart;     ///< First frame of the summary screen
        int summaryEnd;       ///< Last frame of the summary screen
    };

    const Recording kLive = { "fennekin_live", 246, 918, 950 };
    const Recording kWashedOut = { "fennekin_normal", 100, 495, 509 };

    std::filesystem::path ImagesPath(const Recording &recording)
    {
        return std::filesystem::path(SH3DS_REPO_ROOT) / "video_replays" / recording.name / "images";
    }

    SH3DS::Core::Frame LoadFrame(const Recording &recording, int index)
    {
        SH3DS::Core::Frame frame;
        frame.image = cv::imread((ImagesPath(recording) / std::format("frame_{:04d}.png", index)).string());
        return frame;
    }

    /// Repaints the yellow fur of the sprite with the grey of
    /// video_replays/.../fennekin_screenshot_shiny_reference.png. The channel gains are the ratio between the fur
    /// colors of the shiny and the normal reference screenshot.
    void PaintShiny(cv::Mat &cameraFrame)
    {
        cv::Mat sprite = cameraFrame(cv::Rect(330, 1200, 160, 190)); // sprite position in the live recording
        cv::Mat hsv;
        cv::cvtColor(sprite, hsv, cv::COLOR_BGR2HSV);
        cv::Mat fur;
        cv::inRange(hsv, cv::Scalar(12, 35, 0), cv::Scalar(38, 255, 255), fur);
        cv::Mat grey;
        cv::multiply(sprite, cv::Scalar(1.349, 0.852, 0.744), grey);
        grey.copyTo(sprite, fur);
    }

    Outcome RunHunt(const Recording &recording, const std::function<void(cv::Mat &)> &edit = {})
    {
        const auto repo = std::filesystem::path(SH3DS_REPO_ROOT);
        const auto hunt =
            SH3DS::Core::LoadUnifiedHuntConfig((repo / "config/hunts/xy_starter_sr_fennekin.yaml").string());

        SH3DS::Core::OrchestratorConfig config;
        config.shinyRoi = hunt.shinyDetector.roi;
        config.shinyScreen = hunt.shinyDetector.screen;
        config.shinyCheckState = hunt.shinyCheckState;
        config.alert = { .consoleBeep = false, .saveScreenshot = false };

        auto inputOwned = std::make_unique<SH3DS::Input::MockInputAdapter>();
        auto *input = inputOwned.get();
        input->Connect("mock", 0);

        SH3DS::Pipeline::Orchestrator orchestrator(SH3DS::Capture::ScreenDetector::CreateScreenDetector(),
            std::make_unique<SH3DS::Capture::FramePreprocessor>(
                SH3DS::Core::ScreenCalibrationConfig{}, hunt.rois, std::nullopt),
            std::make_unique<SummaryScreenFSM>(),
            SH3DS::Vision::DominantColorDetector::CreateDominantColorDetector(hunt.shinyDetector, hunt.huntId),
            std::make_unique<SH3DS::Strategy::SoftResetStrategy>(SH3DS::Core::ToHuntConfig(hunt)),
            std::move(inputOwned),
            config);

        for (int i = 0; i < 20; ++i)
        {
            orchestrator.ProcessFrame(LoadFrame(recording, recording.calibrationStart + i));
        }

        orchestrator.StartAutomation();
        // 30 frames are 15 s of game time: longer than the shiny check delay and timeout together.
        const int summaryFrames = recording.summaryEnd - recording.summaryStart + 1;
        for (int i = 0; i < 30 && orchestrator.IsAutomationRunning(); ++i)
        {
            auto frame = LoadFrame(recording, recording.summaryStart + i % summaryFrames);
            if (edit)
            {
                edit(frame.image);
            }
            orchestrator.ProcessFrame(frame);
        }

        Outcome outcome;
        outcome.stopped = !orchestrator.IsAutomationRunning();
        outcome.stopReason = orchestrator.StopReason();
        outcome.stats = orchestrator.Stats();
        for (const auto &command : input->CommandLog())
        {
            outcome.sentReset = outcome.sentReset || command.buttonsPressed == kSoftResetCombo;
        }
        return outcome;
    }
} // namespace

#define SKIP_WITHOUT_RECORDING(recording)                                 \
    if (!std::filesystem::exists(ImagesPath(recording)))                  \
    {                                                                     \
        GTEST_SKIP() << "Recording not found: " << ImagesPath(recording); \
    }

TEST(SoftResetLoop, NormalFennekinIsReset)
{
    SKIP_WITHOUT_RECORDING(kLive);
    const auto outcome = RunHunt(kLive);

    EXPECT_TRUE(outcome.sentReset);
    EXPECT_FALSE(outcome.stopped) << outcome.stopReason;
    EXPECT_EQ(outcome.stats.encounters, 1u);
    EXPECT_EQ(outcome.stats.shiniesFound, 0u);
}

TEST(SoftResetLoop, ShinyFennekinIsKept)
{
    SKIP_WITHOUT_RECORDING(kLive);
    const auto outcome = RunHunt(kLive, PaintShiny);

    EXPECT_FALSE(outcome.sentReset);
    EXPECT_TRUE(outcome.stopped);
    EXPECT_NE(outcome.stopReason.find("SHINY"), std::string::npos) << outcome.stopReason;
    EXPECT_EQ(outcome.stats.encounters, 1u);
    EXPECT_EQ(outcome.stats.shiniesFound, 1u);
}

TEST(SoftResetLoop, WashedOutCameraStopsInsteadOfResetting)
{
    // This recording is overexposed: a normal Fennekin looks almost grey. The bot must not guess.
    SKIP_WITHOUT_RECORDING(kWashedOut);
    const auto outcome = RunHunt(kWashedOut);

    EXPECT_FALSE(outcome.sentReset);
    EXPECT_TRUE(outcome.stopped);
    EXPECT_EQ(outcome.stats.uncertainChecks, 1u);
    EXPECT_EQ(outcome.stats.shiniesFound, 0u);
}

TEST(SoftResetLoop, ReferenceScreenshotsAreClassified)
{
    const auto repo = std::filesystem::path(SH3DS_REPO_ROOT);
    const auto folder = repo / "video_replays/fennekin_normal";
    const auto normal = cv::imread((folder / "fennekin_screenshot_normal_reference.png").string());
    const auto shiny = cv::imread((folder / "fennekin_screenshot_shiny_reference.png").string());
    if (normal.empty() || shiny.empty())
    {
        GTEST_SKIP() << "Reference screenshots not found in " << folder;
    }

    const auto hunt = SH3DS::Core::LoadUnifiedHuntConfig((repo / "config/hunts/xy_starter_sr_fennekin.yaml").string());
    const auto detector =
        SH3DS::Vision::DominantColorDetector::CreateDominantColorDetector(hunt.shinyDetector, hunt.huntId);
    EXPECT_EQ(detector->Detect(normal).verdict, SH3DS::Core::ShinyVerdict::NotShiny)
        << detector->Detect(normal).details;
    EXPECT_EQ(detector->Detect(shiny).verdict, SH3DS::Core::ShinyVerdict::Shiny) << detector->Detect(shiny).details;
}
