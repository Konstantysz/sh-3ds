#include "HuntProfiles.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string_view>

namespace SH3DS::FSM
{
    namespace
    {
        const Core::StateDetectionParams &RequireState(const Core::HuntDetectionParams &params,
            const std::string &stateId)
        {
            auto it = params.stateParams.find(stateId);
            if (it == params.stateParams.end())
            {
                throw std::runtime_error("HuntProfiles: missing detection params for required state '" + stateId
                                         + "'. Check fsm_states in your hunt config YAML.");
            }
            return it->second;
        }
    } // namespace

    std::unique_ptr<CXXStateTreeFSM> HuntProfiles::CreateXYStarterSR(const Core::HuntDetectionParams &params)
    {
        CXXStateTreeFSM::Builder builder;
        builder.SetInitialState("load_game");
        builder.SetDebounceFrames(params.debounceFrames);
        builder.SetScreenMode(params.screenMode);

        builder.AddState({
            .id = "load_game",
            .transitionsTo = { "game_start" },
            .maxDurationS = 15,
            .detectionParameters = RequireState(params, "load_game"),
        });

        builder.AddState({
            .id = "game_start",
            .transitionsTo = { "cutscene_part_1" },
            .maxDurationS = 10,
            .detectionParameters = RequireState(params, "game_start"),
        });

        builder.AddState({
            .id = "cutscene_part_1",
            .transitionsTo = { "starter_pick" },
            .maxDurationS = 120,
            .detectionParameters = RequireState(params, "cutscene_part_1"),
        });

        builder.AddState({
            .id = "starter_pick",
            .transitionsTo = { "cutscene_part_2" },
            .maxDurationS = 15,
            .detectionParameters = RequireState(params, "starter_pick"),
        });

        builder.AddState({
            .id = "cutscene_part_2",
            .transitionsTo = { "game_menu" },
            .maxDurationS = 120,
            .detectionParameters = RequireState(params, "cutscene_part_2"),
        });

        builder.AddState({
            .id = "game_menu",
            .transitionsTo = { "party_menu" },
            .maxDurationS = 60,
            .detectionParameters = RequireState(params, "game_menu"),
        });

        builder.AddState({
            .id = "party_menu",
            .transitionsTo = { "pokemon_summary" },
            .maxDurationS = 10,
            .detectionParameters = RequireState(params, "party_menu"),
        });

        builder.AddState({
            .id = "pokemon_summary",
            .transitionsTo = { "resetting" },
            .maxDurationS = 20,
            .detectionParameters = RequireState(params, "pokemon_summary"),
        });

        builder.AddState({
            .id = "resetting",
            .transitionsTo = { "load_game" },
            .maxDurationS = 30,
            .detectionParameters = RequireState(params, "resetting"),
        });

        // The config is validated against its own state list, so an extra entry would pass as a real state.
        static constexpr std::array<std::string_view, 9> kStates = { "load_game",
            "game_start",
            "cutscene_part_1",
            "starter_pick",
            "cutscene_part_2",
            "game_menu",
            "party_menu",
            "pokemon_summary",
            "resetting" };
        for (const auto &[stateId, unused] : params.stateParams)
        {
            if (std::ranges::find(kStates, stateId) == kStates.end())
            {
                throw std::runtime_error("HuntProfiles: unknown state '" + stateId + "' in fsm_states");
            }
        }

        return builder.Build();
    }
} // namespace SH3DS::FSM
