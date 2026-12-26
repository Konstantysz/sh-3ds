#include "Core/StatisticsStore.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

class StatisticsStoreTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        std::filesystem::remove_all(directory);
    }

    void TearDown() override
    {
        std::filesystem::remove_all(directory);
    }

    std::filesystem::path directory = std::filesystem::temp_directory_path() / "sh3ds_test_statistics";
    std::string path = (directory / "hunt.yaml").string();
};

TEST_F(StatisticsStoreTest, MissingFileGivesZeroes)
{
    EXPECT_EQ(SH3DS::Core::LoadHuntStatistics(path).encounters, 0u);
}

TEST_F(StatisticsStoreTest, SaveOverwritesAndLoadReturnsTheSameValues)
{
    SH3DS::Core::HuntStatistics stats;
    ASSERT_TRUE(SH3DS::Core::SaveHuntStatistics(path, stats));

    stats.encounters = 1234;
    stats.shiniesFound = 1;
    stats.uncertainChecks = 5;
    stats.watchdogRecoveries = 7;
    stats.huntSeconds = 98765.0;
    ASSERT_TRUE(SH3DS::Core::SaveHuntStatistics(path, stats));

    const auto loaded = SH3DS::Core::LoadHuntStatistics(path);
    EXPECT_EQ(loaded.encounters, 1234u);
    EXPECT_EQ(loaded.shiniesFound, 1u);
    EXPECT_EQ(loaded.uncertainChecks, 5u);
    EXPECT_EQ(loaded.watchdogRecoveries, 7u);
    EXPECT_DOUBLE_EQ(loaded.huntSeconds, 98765.0);
}

TEST_F(StatisticsStoreTest, DamagedFileThrowsInsteadOfStartingFromZero)
{
    std::filesystem::create_directories(directory);
    std::ofstream(path) << "encounters: many\n";
    EXPECT_THROW(SH3DS::Core::LoadHuntStatistics(path), std::runtime_error);
}
