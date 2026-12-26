#include "StatisticsStore.h"

#include "Kappa/Logger.h"

#include <yaml-cpp/yaml.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace SH3DS::Core
{
    HuntStatistics LoadHuntStatistics(const std::string &path)
    {
        HuntStatistics stats;
        if (!std::filesystem::exists(path))
        {
            return stats;
        }

        try
        {
            const YAML::Node root = YAML::LoadFile(path);
            stats.encounters = root["encounters"].as<uint64_t>();
            stats.shiniesFound = root["shinies_found"].as<uint64_t>();
            stats.uncertainChecks = root["uncertain_checks"].as<uint64_t>();
            stats.watchdogRecoveries = root["watchdog_recoveries"].as<uint64_t>();
            stats.huntSeconds = root["hunt_seconds"].as<double>();
        }
        catch (const YAML::Exception &e)
        {
            throw std::runtime_error("Statistics file '" + path + "' is not valid: " + e.what());
        }
        return stats;
    }

    bool SaveHuntStatistics(const std::string &path, const HuntStatistics &stats)
    {
        const std::filesystem::path target(path);
        const std::filesystem::path temp(path + ".tmp");

        std::error_code error;
        if (target.has_parent_path())
        {
            std::filesystem::create_directories(target.parent_path(), error);
        }

        {
            std::ofstream out(temp);
            out << "encounters: " << stats.encounters << '\n'
                << "shinies_found: " << stats.shiniesFound << '\n'
                << "uncertain_checks: " << stats.uncertainChecks << '\n'
                << "watchdog_recoveries: " << stats.watchdogRecoveries << '\n'
                << "hunt_seconds: " << stats.huntSeconds << '\n';
            out.close();
            if (!out)
            {
                LOG_ERROR("Failed to write hunt statistics to '{}'", temp.string());
                return false;
            }
        }

        std::filesystem::rename(temp, target, error);
        if (error)
        {
            LOG_ERROR("Failed to save hunt statistics to '{}': {}", path, error.message());
            return false;
        }
        return true;
    }
} // namespace SH3DS::Core
