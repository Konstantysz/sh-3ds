#include "Core/Config.h"
#include "Core/StatisticsStore.h"
#include "Core/Types.h"
#include "FSM/GameStateFSM.h"
#include "Input/MockInputAdapter.h"
#include "Pipeline/Orchestrator.h"
#include "Strategy/HuntStrategy.h"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <thread>

namespace
{

    constexpr uint32_t kButtonA = 0x001U;

    class StubFSM : public SH3DS::FSM::GameStateFSM
    {
    public:
        std::optional<SH3DS::Core::StateTransition> Update(const SH3DS::Core::ROISet &,
            const SH3DS::Core::ROISet &) override
        {
            ++updates;
            return std::nullopt;
        }

        void Reset() override
        {
            ResetTo(initialState);
        }

        void ResetTo(const SH3DS::Core::GameState &state) override
        {
            currentState = state;
            stuck = false;
        }

        bool IsStuck() const override
        {
            return stuck;
        }

        const SH3DS::Core::GameState &GetCurrentState() const override
        {
            return currentState;
        }

        const SH3DS::Core::GameState &GetInitialState() const override
        {
            return initialState;
        }

        std::chrono::milliseconds GetTimeInCurrentState() const override
        {
            return std::chrono::milliseconds(0);
        }

        const std::vector<SH3DS::Core::StateTransition> &GetTransitionHistory() const override
        {
            return history;
        }

        bool stuck = false;
        int updates = 0;
        std::string currentState = "load_game";
        std::string initialState = "load_game";
        std::vector<SH3DS::Core::StateTransition> history;
    };

    class StubStrategy : public SH3DS::Strategy::HuntStrategy
    {
    public:
        SH3DS::Strategy::StrategyDecision Tick(const SH3DS::Core::GameState &,
            std::chrono::milliseconds,
            const std::optional<SH3DS::Core::ShinyResult> &) override
        {
            stats.encounters += encountersPerTick;
            return MakeDecision(tickAction);
        }

        SH3DS::Strategy::StrategyDecision OnStuck() override
        {
            ++stats.watchdogRecoveries;
            return MakeDecision(stuckAction);
        }

        const SH3DS::Core::HuntStatistics &Stats() const override
        {
            return stats;
        }

        void Reset() override
        {
            stats = {};
        }

        std::string Describe() const override
        {
            return "StubStrategy";
        }

        static SH3DS::Strategy::StrategyDecision MakeDecision(SH3DS::Core::HuntAction action)
        {
            SH3DS::Strategy::StrategyDecision decision;
            decision.decision.action = action;
            decision.decision.reason = "test reason";
            decision.decision.delay = std::chrono::milliseconds(20);
            decision.command.buttonsPressed = kButtonA;
            return decision;
        }

        SH3DS::Core::HuntAction tickAction = SH3DS::Core::HuntAction::Wait;
        SH3DS::Core::HuntAction stuckAction = SH3DS::Core::HuntAction::SendInput;
        uint64_t encountersPerTick = 0;
        SH3DS::Core::HuntStatistics stats;
    };

    /// Remembers the average color of the last ROI.
    class SpyDetector : public SH3DS::Vision::ShinyDetector
    {
    public:
        SH3DS::Core::ShinyResult Detect(const cv::Mat &roi) const override
        {
            lastMean = cv::mean(roi);
            return {};
        }

        std::string ProfileId() const override
        {
            return "spy";
        }

        mutable std::optional<cv::Scalar> lastMean;
    };

    class OrchestratorTest : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            config.alert = { .consoleBeep = false, .saveScreenshot = false };
            config.shinyRoi = "sprite";
            config.recovery.resumeState = "resetting";
            config.recovery.settleMs = 50;
            statsPath = std::filesystem::temp_directory_path() / "sh3ds_test_orchestrator" / "stats.yaml";
            std::filesystem::remove_all(statsPath.parent_path());
        }

        void TearDown() override
        {
            std::filesystem::remove_all(statsPath.parent_path());
        }

        /// Camera frame: top screen is blue (y 0-240), bottom screen is red (y 240-480).
        static SH3DS::Core::Frame MakeFrame()
        {
            SH3DS::Core::Frame frame;
            frame.image = cv::Mat(480, 400, CV_8UC3, cv::Scalar(200, 0, 0));
            frame.image.rowRange(240, 480).setTo(cv::Scalar(0, 0, 200));
            return frame;
        }

        std::unique_ptr<SH3DS::Pipeline::Orchestrator> Make()
        {
            SH3DS::Core::ScreenCalibrationConfig top;
            top.corners = { cv::Point2f(0, 0), cv::Point2f(400, 0), cv::Point2f(400, 240), cv::Point2f(0, 240) };
            SH3DS::Core::ScreenCalibrationConfig bottom;
            bottom.corners = { cv::Point2f(0, 240), cv::Point2f(400, 240), cv::Point2f(400, 480), cv::Point2f(0, 480) };
            std::vector<SH3DS::Core::RoiDefinition> rois = {
                { .name = "sprite", .x = 0.2, .y = 0.2, .w = 0.5, .h = 0.5 },
            };

            auto fsmOwned = std::make_unique<StubFSM>();
            auto strategyOwned = std::make_unique<StubStrategy>();
            auto detectorOwned = std::make_unique<SpyDetector>();
            auto inputOwned = std::make_unique<SH3DS::Input::MockInputAdapter>();
            fsm = fsmOwned.get();
            strategy = strategyOwned.get();
            detector = detectorOwned.get();
            input = inputOwned.get();
            input->Connect("mock", 0);
            return std::make_unique<SH3DS::Pipeline::Orchestrator>(nullptr,
                std::make_unique<SH3DS::Capture::FramePreprocessor>(top, rois, bottom),
                std::move(fsmOwned),
                std::move(detectorOwned),
                std::move(strategyOwned),
                std::move(inputOwned),
                config);
        }

        SH3DS::Core::OrchestratorConfig config;
        std::filesystem::path statsPath;
        StubFSM *fsm = nullptr;
        StubStrategy *strategy = nullptr;
        SpyDetector *detector = nullptr;
        SH3DS::Input::MockInputAdapter *input = nullptr;
    };

} // namespace

TEST_F(OrchestratorTest, DetectorReadsTheConfiguredScreen)
{
    config.shinyScreen = SH3DS::Core::Screen::Bottom;
    auto orchestrator = Make();
    orchestrator->ProcessFrame(MakeFrame());

    // The bottom screen is pure red and must reach the detector without color correction.
    ASSERT_TRUE(detector->lastMean.has_value());
    EXPECT_NEAR((*detector->lastMean)[0], 0.0, 1.0);
    EXPECT_NEAR((*detector->lastMean)[2], 200.0, 1.0);

    config.shinyScreen = SH3DS::Core::Screen::Top;
    orchestrator = Make();
    orchestrator->ProcessFrame(MakeFrame());
    ASSERT_TRUE(detector->lastMean.has_value());
    EXPECT_GT((*detector->lastMean)[0], (*detector->lastMean)[2]);
}

TEST_F(OrchestratorTest, DetectorRunsOnlyInTheCheckState)
{
    config.shinyCheckState = "summary";
    auto orchestrator = Make();

    EXPECT_FALSE(orchestrator->ProcessFrame(MakeFrame()).shinyResult.has_value());
    fsm->currentState = "summary";
    EXPECT_TRUE(orchestrator->ProcessFrame(MakeFrame()).shinyResult.has_value());
    fsm->currentState = "resetting";
    EXPECT_FALSE(orchestrator->ProcessFrame(MakeFrame()).shinyResult.has_value());
}

TEST_F(OrchestratorTest, SendsNoInputBeforeStart)
{
    auto orchestrator = Make();
    strategy->tickAction = SH3DS::Core::HuntAction::SendInput;
    orchestrator->ProcessFrame(MakeFrame());

    EXPECT_TRUE(input->CommandLog().empty());
}

TEST_F(OrchestratorTest, HoldsButtonsUntilTheHoldTimeEnds)
{
    auto orchestrator = Make();
    ASSERT_TRUE(orchestrator->StartAutomation());
    strategy->tickAction = SH3DS::Core::HuntAction::SendInput;
    orchestrator->ProcessFrame(MakeFrame());
    orchestrator->Poll();

    ASSERT_EQ(input->CommandLog().size(), 1u);
    EXPECT_EQ(input->CommandLog().back().buttonsPressed, kButtonA);

    std::this_thread::sleep_for(std::chrono::milliseconds(25));
    orchestrator->Poll();
    ASSERT_EQ(input->CommandLog().size(), 2u);
    EXPECT_EQ(input->CommandLog().back().buttonsPressed, 0u);
}

TEST_F(OrchestratorTest, StartContinuesFromResumeState)
{
    auto orchestrator = Make();
    ASSERT_TRUE(orchestrator->StartAutomation());
    EXPECT_EQ(fsm->currentState, "resetting");
}

TEST_F(OrchestratorTest, AlertStopsAutomationAndReleasesButtons)
{
    for (const auto action : { SH3DS::Core::HuntAction::AlertShiny,
             SH3DS::Core::HuntAction::AlertUncertain,
             SH3DS::Core::HuntAction::Abort })
    {
        auto orchestrator = Make();
        ASSERT_TRUE(orchestrator->StartAutomation());
        strategy->tickAction = action;
        orchestrator->ProcessFrame(MakeFrame());

        EXPECT_FALSE(orchestrator->IsAutomationRunning());
        EXPECT_NE(orchestrator->StopReason().find("test reason"), std::string::npos);

        // Later frames must not send a button.
        strategy->tickAction = SH3DS::Core::HuntAction::SendInput;
        fsm->stuck = true;
        orchestrator->ProcessFrame(MakeFrame());
        for (const auto &command : input->CommandLog())
        {
            EXPECT_EQ(command.buttonsPressed, 0u);
        }
    }
}

TEST_F(OrchestratorTest, WatchdogRecoversAndIgnoresFramesWhileTheGameResets)
{
    auto orchestrator = Make();
    ASSERT_TRUE(orchestrator->StartAutomation());
    fsm->currentState = "cutscene";
    fsm->stuck = true;
    orchestrator->ProcessFrame(MakeFrame());

    EXPECT_TRUE(orchestrator->IsAutomationRunning());
    ASSERT_FALSE(input->CommandLog().empty());
    EXPECT_EQ(input->CommandLog().back().buttonsPressed, kButtonA);
    EXPECT_EQ(fsm->currentState, "resetting");
    EXPECT_EQ(orchestrator->Stats().watchdogRecoveries, 1u);

    const int updates = fsm->updates;
    orchestrator->ProcessFrame(MakeFrame());
    EXPECT_EQ(fsm->updates, updates);

    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    orchestrator->ProcessFrame(MakeFrame());
    EXPECT_EQ(fsm->updates, updates + 1);
}

TEST_F(OrchestratorTest, StatisticsContinueAfterRestart)
{
    config.statisticsPath = statsPath.string();
    {
        auto orchestrator = Make();
        ASSERT_TRUE(orchestrator->StartAutomation());
        strategy->encountersPerTick = 1;
        orchestrator->ProcessFrame(MakeFrame());

        // Saved at once, so a crash cannot lose the encounter.
        EXPECT_EQ(SH3DS::Core::LoadHuntStatistics(config.statisticsPath).encounters, 1u);

        orchestrator->ProcessFrame(MakeFrame());
        orchestrator->StopAutomation();
        EXPECT_EQ(orchestrator->Stats().encounters, 2u);

        ASSERT_TRUE(orchestrator->StartAutomation());
        orchestrator->ProcessFrame(MakeFrame());
        EXPECT_EQ(orchestrator->Stats().encounters, 3u);
    } // the destructor stops the automation and saves

    auto orchestrator = Make();
    EXPECT_EQ(orchestrator->Stats().encounters, 3u);
    EXPECT_GT(orchestrator->Stats().huntSeconds, 0.0);
}

TEST_F(OrchestratorTest, DryRunSendsNothingAndSavesNothing)
{
    config.dryRun = true;
    config.statisticsPath = statsPath.string();
    auto orchestrator = Make();
    ASSERT_TRUE(orchestrator->StartAutomation());
    strategy->tickAction = SH3DS::Core::HuntAction::SendInput;
    strategy->encountersPerTick = 1;
    orchestrator->ProcessFrame(MakeFrame());
    orchestrator->StopAutomation();

    EXPECT_EQ(orchestrator->Stats().encounters, 1u);
    EXPECT_FALSE(std::filesystem::exists(statsPath));
    for (const auto &command : input->CommandLog())
    {
        EXPECT_EQ(command.buttonsPressed, 0u);
    }
}

TEST_F(OrchestratorTest, StalledCameraStopsAutomation)
{
    config.cameraStallTimeoutS = 0;
    auto orchestrator = Make();
    ASSERT_TRUE(orchestrator->StartAutomation());
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    orchestrator->Poll();

    EXPECT_FALSE(orchestrator->IsAutomationRunning());
    EXPECT_NE(orchestrator->StopReason().find("no camera frame"), std::string::npos);
}

TEST_F(OrchestratorTest, WorksWithoutDetectorStrategyAndInput)
{
    SH3DS::Core::ScreenCalibrationConfig top;
    top.corners = { cv::Point2f(0, 0), cv::Point2f(400, 0), cv::Point2f(400, 240), cv::Point2f(0, 240) };
    SH3DS::Pipeline::Orchestrator orchestrator(nullptr,
        std::make_unique<SH3DS::Capture::FramePreprocessor>(top, std::vector<SH3DS::Core::RoiDefinition>{}),
        std::make_unique<StubFSM>(),
        nullptr,
        nullptr,
        nullptr,
        config);

    EXPECT_FALSE(orchestrator.CanAutomate());
    EXPECT_FALSE(orchestrator.StartAutomation());
    EXPECT_NO_THROW(orchestrator.ProcessFrame(MakeFrame()));
    EXPECT_NO_THROW(orchestrator.Poll());
}

TEST_F(OrchestratorTest, StopsWhenTheScreensAreNeverFound)
{
    config.cameraStallTimeoutS = 1;
    auto fsmOwned = std::make_unique<StubFSM>();
    // No corners: the preprocessor finds no screens.
    SH3DS::Pipeline::Orchestrator orchestrator(nullptr,
        std::make_unique<SH3DS::Capture::FramePreprocessor>(
            SH3DS::Core::ScreenCalibrationConfig{}, std::vector<SH3DS::Core::RoiDefinition>{}),
        std::move(fsmOwned),
        nullptr,
        std::make_unique<StubStrategy>(),
        nullptr,
        [this] {
            config.dryRun = true;
            return config;
        }());
    ASSERT_TRUE(orchestrator.StartAutomation());

    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    orchestrator.ProcessFrame(MakeFrame()); // the camera still delivers frames
    orchestrator.Poll();

    EXPECT_FALSE(orchestrator.IsAutomationRunning());
    EXPECT_NE(orchestrator.StopReason().find("no 3DS screens"), std::string::npos);
}

TEST_F(OrchestratorTest, DryRunDoesNotRecoverAStuckState)
{
    config.dryRun = true;
    auto orchestrator = Make();
    ASSERT_TRUE(orchestrator->StartAutomation());
    fsm->currentState = "cutscene";
    fsm->stuck = true;
    orchestrator->ProcessFrame(MakeFrame());

    EXPECT_TRUE(orchestrator->IsAutomationRunning());
    EXPECT_EQ(fsm->currentState, "cutscene");
    EXPECT_EQ(orchestrator->Stats().watchdogRecoveries, 0u);
}
