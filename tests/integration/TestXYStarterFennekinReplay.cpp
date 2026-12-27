#include "Capture/FileFrameSource.h"
#include "Capture/FramePreprocessor.h"
#include "Capture/ScreenDetector.h"
#include "Core/Config.h"
#include "FSM/HuntProfiles.h"
#include "Pipeline/Orchestrator.h"
#include "Vision/DominantColorDetector.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace
{
    struct FrameLog
    {
        std::string state;
        std::optional<SH3DS::Core::ShinyVerdict> verdict;
    };

    std::filesystem::path ImagesPath(const std::string &recording)
    {
        return std::filesystem::path(SH3DS_REPO_ROOT) / "video_replays" / recording / "images";
    }

    /// Runs the real Orchestrator (without automation) on a recording with the real hunt config.
    /// Returns one entry per frame (0-based).
    std::vector<FrameLog> RunPipeline(const std::string &recording)
    {
        const auto huntPath = std::filesystem::path(SH3DS_REPO_ROOT) / "config/hunts/xy_starter_sr_fennekin.yaml";
        const auto hunt = SH3DS::Core::LoadUnifiedHuntConfig(huntPath.string());

        auto frameSource = SH3DS::Capture::FileFrameSource::CreateFileFrameSource(ImagesPath(recording), 0.0);
        if (!frameSource || !frameSource->Open())
        {
            return {};
        }

        SH3DS::Core::OrchestratorConfig config;
        config.shinyRoi = hunt.shinyDetector.roi;
        config.shinyScreen = hunt.shinyDetector.screen;
        config.shinyCheckState = hunt.shinyCheckState;

        SH3DS::Pipeline::Orchestrator orchestrator(SH3DS::Capture::ScreenDetector::CreateScreenDetector(),
            std::make_unique<SH3DS::Capture::FramePreprocessor>(
                SH3DS::Core::ScreenCalibrationConfig{}, hunt.rois, std::nullopt),
            SH3DS::FSM::HuntProfiles::CreateXYStarterSR(hunt.fsmParams),
            SH3DS::Vision::DominantColorDetector::CreateDominantColorDetector(hunt.shinyDetector, hunt.huntId),
            nullptr,
            nullptr,
            config);

        std::vector<FrameLog> log;
        while (const auto frame = frameSource->Grab())
        {
            const auto &view = orchestrator.ProcessFrame(*frame);
            log.push_back({ view.state, view.shinyResult ? std::optional(view.shinyResult->verdict) : std::nullopt });
        }
        return log;
    }
} // namespace

/// Asserts the FSM state at safe midpoint frames of the phone recording. Frame indices are 0-based.
///
/// | Segment          | Frames    | Sample frame |
/// |------------------|-----------|--------------|
/// | load_game        | 0–30      | 15           |
/// | game_start       | 31–54     | 42           |
/// | cutscene_part_1  | 55–192    | 120          |
/// | starter_pick     | 193–247   | 220          |
/// | cutscene_part_2  | 248–455   | 350          |
/// | game_menu        | 456–471   | 464          |
/// | party_menu       | 472–490   | 481          |
/// | pokemon_summary  | 491–511   | 508          |
/// | resetting        | 512–599   | 555          |
/// | load_game (loop) | 600–604   | 602          |
TEST(XYStarterFennekinReplay, StateSequenceMatchesExpected)
{
    if (!std::filesystem::exists(ImagesPath("fennekin_normal")))
    {
        GTEST_SKIP() << "Recording fennekin_normal not found";
    }

    const auto log = RunPipeline("fennekin_normal");
    ASSERT_GE(log.size(), 603u);

    EXPECT_EQ(log[15].state, "load_game");
    EXPECT_EQ(log[42].state, "game_start");
    EXPECT_EQ(log[120].state, "cutscene_part_1");
    EXPECT_EQ(log[220].state, "starter_pick");
    EXPECT_EQ(log[350].state, "cutscene_part_2");
    EXPECT_EQ(log[464].state, "game_menu");
    EXPECT_EQ(log[481].state, "party_menu");
    EXPECT_EQ(log[508].state, "pokemon_summary");
    EXPECT_EQ(log[555].state, "resetting");
    EXPECT_EQ(log[602].state, "load_game");
}

/// The same check on a recording from the live camera stream (compression artifacts, exposure drift).
///
/// | Segment          | Frames    | Sample frame |
/// |------------------|-----------|--------------|
/// | load_game        | 0–57      | 20           |
/// | game_start       | 58–109    | 71           |
/// | cutscene_part_1  | 110–378   | 246          |
/// | starter_pick     | 379–469   | 399          |
/// | cutscene_part_2  | 470–832   | 807          |
/// | game_menu        | 833–866   | 837          |
/// | party_menu       | 867–909   | 882          |
/// | pokemon_summary  | 910–956   | 924          |
/// | resetting        | 957–1103  | 1000         |
/// | load_game (loop) | 1104–1189 | 1173         |
TEST(XYStarterFennekinLive, StateSequenceAndShinyVerdictMatchExpected)
{
    if (!std::filesystem::exists(ImagesPath("fennekin_live")))
    {
        GTEST_SKIP() << "Recording fennekin_live not found";
    }

    const auto log = RunPipeline("fennekin_live");
    ASSERT_GE(log.size(), 1174u);

    EXPECT_EQ(log[20].state, "load_game");
    EXPECT_EQ(log[71].state, "game_start");
    EXPECT_EQ(log[246].state, "cutscene_part_1");
    EXPECT_EQ(log[399].state, "starter_pick");
    EXPECT_EQ(log[807].state, "cutscene_part_2");
    EXPECT_EQ(log[837].state, "game_menu");
    EXPECT_EQ(log[882].state, "party_menu");
    EXPECT_EQ(log[924].state, "pokemon_summary");
    EXPECT_EQ(log[1000].state, "resetting");
    EXPECT_EQ(log[1173].state, "load_game");

    // After the exposure settles, each frame of the summary screen must show a normal Fennekin.
    for (std::size_t i = 920; i <= 950; ++i)
    {
        EXPECT_EQ(log[i].verdict, SH3DS::Core::ShinyVerdict::NotShiny) << "frame " << i;
    }
}
