#include "Capture/FileFrameSource.h"
#include "Capture/FramePreprocessor.h"
#include "Capture/ScreenDetector.h"
#include "Core/Config.h"
#include "FSM/HuntProfiles.h"
#include "Input/MockInputAdapter.h"
#include "Pipeline/Orchestrator.h"
#include "Strategy/SoftResetStrategy.h"
#include "Vision/DominantColorDetector.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>

namespace
{
    /// Soft-reset combo: L | R | SELECT | START = 0x030C
    constexpr uint32_t kSoftResetCombo = 0x030CU;
} // namespace

/// Integration test: runs the full Orchestrator against the Fennekin video replay
/// using MockInputAdapter and asserts that the soft-reset combo (0x030C) is sent
/// within one full soft-reset cycle.
TEST(SoftResetLoop, SendsResetComboWithinOneFullCycle)
{
    const std::filesystem::path kRepo = SH3DS_REPO_ROOT;
    const auto imagesPath = kRepo / "video_replays/fennekin_normal/images";
    const auto huntCfgPath = kRepo / "config/hunts/xy_starter_sr_fennekin.yaml";

    if (!std::filesystem::exists(huntCfgPath))
    {
        GTEST_SKIP() << "Hunt config not found at " << huntCfgPath << " — skipping soft-reset loop test.";
    }
    if (!std::filesystem::exists(imagesPath) || std::filesystem::is_empty(imagesPath))
    {
        GTEST_SKIP() << "Replay frames not found at " << imagesPath << " — skipping soft-reset loop test.";
    }

    auto unified = SH3DS::Core::LoadUnifiedHuntConfig(huntCfgPath.string());
    auto huntConfig = SH3DS::Core::ToHuntConfig(unified);

    auto frameSource = SH3DS::Capture::FileFrameSource::CreateFileFrameSource(imagesPath, 0.0);
    ASSERT_TRUE(frameSource) << "Failed to create FileFrameSource";
    // Note: do not call frameSource->Open() here — Orchestrator::Run() opens the source internally.

    auto screenDetector = SH3DS::Capture::ScreenDetector::CreateScreenDetector();

    SH3DS::Core::ScreenCalibrationConfig topCalib;
    auto preprocessor = std::make_unique<SH3DS::Capture::FramePreprocessor>(topCalib, unified.rois, std::nullopt);

    auto fsm = SH3DS::FSM::HuntProfiles::CreateXYStarterSR(unified.fsmParams);

    auto detector =
        SH3DS::Vision::DominantColorDetector::CreateDominantColorDetector(unified.shinyDetector, unified.huntId);

    auto strategy = std::make_unique<SH3DS::Strategy::SoftResetStrategy>(huntConfig);

    // Create MockInputAdapter, keep raw pointer for post-run inspection
    auto mockAdapterOwned = std::make_unique<SH3DS::Input::MockInputAdapter>();
    SH3DS::Input::MockInputAdapter *mockAdapter = mockAdapterOwned.get();
    mockAdapter->Connect("mock", 0);

    // stopPredicate: stop as soon as the soft-reset combo appears in the log
    SH3DS::Core::OrchestratorConfig orchConfig;
    orchConfig.targetFps = 0.0; // run as fast as possible
    orchConfig.dryRun = false;
    orchConfig.stopPredicate = [mockAdapter]() -> bool {
        const auto &log = mockAdapter->CommandLog();
        for (const auto &cmd : log)
        {
            if (cmd.buttonsPressed == kSoftResetCombo)
            {
                return false; // stop the loop
            }
        }
        return true; // continue
    };

    SH3DS::Pipeline::Orchestrator orch(std::move(frameSource),
        std::move(screenDetector),
        std::move(preprocessor),
        std::move(fsm),
        std::move(detector),
        std::move(strategy),
        std::move(mockAdapterOwned),
        orchConfig);

    orch.Run();

    // Assert that at least one command with the soft-reset combo was sent
    const auto &log = mockAdapter->CommandLog();
    bool foundReset = false;
    for (const auto &cmd : log)
    {
        if (cmd.buttonsPressed == kSoftResetCombo)
        {
            foundReset = true;
            break;
        }
    }

    EXPECT_TRUE(foundReset)
        << "Expected soft-reset combo (0x030C) in MockInputAdapter command log, but it was not found. "
        << "Total commands logged: " << log.size();
}
