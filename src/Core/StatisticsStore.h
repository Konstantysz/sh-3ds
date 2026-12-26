#pragma once

#include "Types.h"

#include <string>

namespace SH3DS::Core
{
    /**
     * @brief Loads hunt statistics from a YAML file.
     * @param path Path to the statistics file.
     * @return Saved statistics, or zeroed statistics if the file does not exist.
     * @throws std::runtime_error if the file exists but is not valid. The caller must not overwrite it.
     */
    HuntStatistics LoadHuntStatistics(const std::string &path);

    /**
     * @brief Saves hunt statistics to a YAML file. Creates the parent directory.
     *
     * Writes a temporary file first and then renames it, so a crash cannot damage saved statistics.
     *
     * @param path Path to the statistics file.
     * @param stats Statistics to save.
     * @return True on success.
     */
    bool SaveHuntStatistics(const std::string &path, const HuntStatistics &stats);
} // namespace SH3DS::Core
