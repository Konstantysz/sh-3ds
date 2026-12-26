#include "Core/Config.h"
#include "Core/Types.h"
#include "Vision/DominantColorDetector.h"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <vector>

namespace
{
    /// Create a synthetic BGR image filled with a specific HSV color.
    cv::Mat CreateColoredImage(int h, int s, int v, int width = 100, int height = 100)
    {
        cv::Mat hsv(height, width, CV_8UC3, cv::Scalar(h, s, v));
        cv::Mat bgr;
        cv::cvtColor(hsv, bgr, cv::COLOR_HSV2BGR);
        return bgr;
    }

    SH3DS::Core::DetectionMethodConfig CreateFroakieConfig()
    {
        SH3DS::Core::DetectionMethodConfig config;
        config.method = "dominant_color";
        // Normal Froakie: dark blue
        config.normalHsvLower = cv::Scalar(100, 100, 60);
        config.normalHsvUpper = cv::Scalar(130, 255, 200);
        // Shiny Froakie: pastel/light blue
        config.shinyHsvLower = cv::Scalar(95, 25, 170);
        config.shinyHsvUpper = cv::Scalar(135, 110, 255);
        config.shinyRatioThreshold = 0.12;
        config.normalRatioThreshold = 0.12;
        return config;
    }
} // namespace

// ============================================================================
// DominantColorDetector tests
// ============================================================================

TEST(DominantColorDetector, DetectsNormalFroakie)
{
    auto config = CreateFroakieConfig();
    auto detector = SH3DS::Vision::DominantColorDetector::CreateDominantColorDetector(config, "test_froakie");

    // Normal Froakie color: dark blue (H=115, S=180, V=130)
    auto normalImage = CreateColoredImage(115, 180, 130);

    auto result = detector->Detect(normalImage);
    EXPECT_EQ(result.verdict, SH3DS::Core::ShinyVerdict::NotShiny);
    EXPECT_GT(result.confidence, 0.0);
    EXPECT_EQ(result.method, "dominant_color");
}

TEST(DominantColorDetector, DetectsShinyFroakie)
{
    auto config = CreateFroakieConfig();
    auto detector = SH3DS::Vision::DominantColorDetector::CreateDominantColorDetector(config, "test_froakie");

    // Shiny Froakie color: pastel blue (H=115, S=60, V=220)
    auto shinyImage = CreateColoredImage(115, 60, 220);

    auto result = detector->Detect(shinyImage);
    EXPECT_EQ(result.verdict, SH3DS::Core::ShinyVerdict::Shiny);
    EXPECT_GT(result.confidence, 0.0);
    EXPECT_EQ(result.method, "dominant_color");
}

TEST(DominantColorDetector, UncertainOnUnrelatedColor)
{
    auto config = CreateFroakieConfig();
    auto detector = SH3DS::Vision::DominantColorDetector::CreateDominantColorDetector(config, "test_froakie");

    // Red image — neither normal nor shiny Froakie
    auto redImage = CreateColoredImage(0, 255, 200);

    auto result = detector->Detect(redImage);
    EXPECT_EQ(result.verdict, SH3DS::Core::ShinyVerdict::Uncertain);
}

TEST(DominantColorDetector, EmptyImageReturnsUncertain)
{
    auto config = CreateFroakieConfig();
    auto detector = SH3DS::Vision::DominantColorDetector::CreateDominantColorDetector(config, "test_froakie");

    cv::Mat empty;
    auto result = detector->Detect(empty);
    EXPECT_EQ(result.verdict, SH3DS::Core::ShinyVerdict::Uncertain);
}

TEST(DominantColorDetector, ProfileIdMatches)
{
    auto config = CreateFroakieConfig();
    auto detector = SH3DS::Vision::DominantColorDetector::CreateDominantColorDetector(config, "xy_froakie");
    EXPECT_EQ(detector->ProfileId(), "xy_froakie");
}

TEST(DominantColorDetector, NormalAndShinyAreDistinguishable)
{
    auto config = CreateFroakieConfig();
    auto detector = SH3DS::Vision::DominantColorDetector::CreateDominantColorDetector(config, "test_froakie");

    auto normalImage = CreateColoredImage(115, 180, 130);
    auto shinyImage = CreateColoredImage(115, 60, 220);

    auto normalResult = detector->Detect(normalImage);
    auto shinyResult = detector->Detect(shinyImage);

    EXPECT_NE(normalResult.verdict, shinyResult.verdict);
    EXPECT_EQ(normalResult.verdict, SH3DS::Core::ShinyVerdict::NotShiny);
    EXPECT_EQ(shinyResult.verdict, SH3DS::Core::ShinyVerdict::Shiny);
}
