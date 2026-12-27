#pragma once

#include "Core/Config.h"
#include "Strategy/HuntStrategy.h"

#include <chrono>
#include <string>
#include <vector>

namespace SH3DS::Strategy
{
    /**
     * @brief Soft-reset hunt strategy. Drives the L+R+SELECT+START reset cycle.
     *
     * Safety rule: the strategy resets a checked Pokemon only after shinyCheckFrames consecutive
     * NotShiny verdicts. In every other case it stops and calls the user.
     */
    class SoftResetStrategy : public HuntStrategy
    {
    public:
        /**
         * @brief Constructs a soft-reset strategy from hunt configuration.
         * @param config Hunt configuration with input sequences per state.
         */
        explicit SoftResetStrategy(Core::HuntConfig config);

        /**
         * @brief Evaluate the current game state and decide what to do next.
         * @param currentState Current FSM state identifier.
         * @param timeInState How long the FSM has been in this state.
         * @param shinyResult Shiny detection result, if available.
         */
        StrategyDecision Tick(const Core::GameState &currentState,
            std::chrono::milliseconds timeInState,
            const std::optional<Core::ShinyResult> &shinyResult) override;

        /**
         * @brief Called when the FSM watchdog detects a stuck state.
         */
        StrategyDecision OnStuck() override;

        /**
         * @brief Returns accumulated hunt statistics.
         */
        const Core::HuntStatistics &Stats() const override;

        /**
         * @brief Resets the strategy to its initial state.
         */
        void Reset() override;

        /**
         * @brief Returns a human-readable description of the strategy.
         */
        std::string Describe() const override;

    private:
        /** @brief True while the check screen shows a Pokemon that has no confirmed verdict. */
        bool IsShinyCheckPending() const;

        /**
         * @brief Counts an uncertain encounter and stops all input until Reset().
         * @param reason Why the user must check the Pokemon.
         */
        StrategyDecision HaltUncertain(const std::string &reason);

        /**
         * @brief Builds an InputCommand from a list of button names.
         * @param buttons Button names to press together.
         */
        Input::InputCommand BuildInputCommand(const std::vector<std::string> &buttons) const;

        Core::HuntConfig config;                              ///< Hunt configuration
        Core::HuntStatistics stats;                           ///< Statistics since the last Reset()
        Core::GameState lastState;                            ///< Last observed game state
        int actionIndex = 0;                                  ///< Current action index within state
        std::chrono::steady_clock::time_point nextActionTime; ///< Earliest time for the next input
        int consecutiveStuckCount = 0;                        ///< Recoveries since the last completed encounter
        bool shinyCheckResolvedInState = false;               ///< Whether shiny check was already resolved in state
        Core::ShinyVerdict candidateVerdict = Core::ShinyVerdict::Uncertain; ///< Verdict of the last checked frame
        int candidateCount = 0;                                              ///< Consecutive frames with that verdict
        bool halted = false; ///< True after an alert or abort; no input until Reset()
    };
} // namespace SH3DS::Strategy
