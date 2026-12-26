#include "SoftResetStrategy.h"

#include "Core/Constants.h"
#include "Input/InputCommand.h"
#include "Kappa/Logger.h"

#include <algorithm>

namespace SH3DS::Strategy
{
    SoftResetStrategy::SoftResetStrategy(Core::HuntConfig config) : config(std::move(config))
    {
        Reset();
    }

    StrategyDecision SoftResetStrategy::Tick(const Core::GameState &currentState,
        std::chrono::milliseconds timeInState,
        const std::optional<Core::ShinyResult> &shinyResult)
    {
        if (halted)
        {
            return { { .action = Core::HuntAction::Wait, .reason = "halted, waiting for the user" }, {} };
        }

        if (currentState != lastState)
        {
            const bool leftUncheckedPokemon = IsShinyCheckPending();
            lastState = currentState;
            actionIndex = 0;
            shinyCheckResolvedInState = false;
            candidateVerdict = Core::ShinyVerdict::Uncertain;
            candidateCount = 0;
            if (leftUncheckedPokemon)
            {
                return HaltUncertain("the game left the check screen before a verdict");
            }
        }

        if (IsShinyCheckPending())
        {
            const auto delay = std::chrono::milliseconds(config.shinyCheckDelayMs);
            if (timeInState < delay)
            {
                return { { .action = Core::HuntAction::Wait, .reason = "waiting for shiny check delay" }, {} };
            }

            const auto verdict = shinyResult ? shinyResult->verdict : Core::ShinyVerdict::Uncertain;
            candidateCount = verdict == candidateVerdict ? candidateCount + 1 : 1;
            candidateVerdict = verdict;

            // Only a repeated positive match of the normal colors permits a reset.
            const bool confirmed =
                verdict != Core::ShinyVerdict::Uncertain && candidateCount >= std::max(1, config.shinyCheckFrames);
            if (!confirmed)
            {
                if (timeInState >= delay + std::chrono::milliseconds(config.shinyCheckTimeoutMs))
                {
                    return HaltUncertain(shinyResult ? shinyResult->details : "no detector result");
                }
                return { { .action = Core::HuntAction::Wait, .reason = "confirming shiny verdict" }, {} };
            }

            shinyCheckResolvedInState = true;
            consecutiveStuckCount = 0;
            ++stats.encounters;
            if (verdict == Core::ShinyVerdict::Shiny)
            {
                ++stats.shiniesFound;
                halted = true;
                return { { .action = Core::HuntAction::AlertShiny, .reason = shinyResult->details }, {} };
            }
            LOG_INFO("Encounter #{}: not shiny ({})", stats.encounters, shinyResult->details);
        }

        // Look up actions for the current state
        auto it = config.actions.find(currentState);
        if (it == config.actions.end() || it->second.empty())
        {
            return { { .action = Core::HuntAction::Wait, .reason = "no actions for state: " + currentState }, {} };
        }

        const auto &stateActions = it->second;

        // Standalone wait action
        if (static_cast<size_t>(actionIndex) < stateActions.size())
        {
            const auto &action = stateActions[static_cast<size_t>(actionIndex)];

            if (action.waitMs > 0 && action.buttons.empty() && !action.touch)
            {
                if (timeInState < std::chrono::milliseconds(action.waitMs))
                {
                    return {
                        { .action = Core::HuntAction::Wait,
                            .reason = "waiting " + std::to_string(action.waitMs) + "ms" },
                        {},
                    };
                }
                ++actionIndex;
            }
        }

        // Execute button or touch actions
        if (static_cast<size_t>(actionIndex) < stateActions.size())
        {
            const auto &action = stateActions[static_cast<size_t>(actionIndex)];

            if (!action.buttons.empty() || action.touch)
            {
                const auto now = std::chrono::steady_clock::now();
                if (now >= nextActionTime)
                {
                    // Hold, then pause: the game must see the release, or it reads two presses as one long press.
                    nextActionTime = now + std::chrono::milliseconds(action.holdMs + action.waitAfterMs);

                    Input::InputCommand cmd = BuildInputCommand(action.buttons);
                    if (action.touch)
                    {
                        cmd.touch.touching = true;
                        cmd.touch.x = static_cast<uint16_t>(action.touchX * Core::kBottomScreenWidth);
                        cmd.touch.y = static_cast<uint16_t>(action.touchY * Core::kBottomScreenHeight);
                    }

                    // Advance to next action; when past end, cycle back to the first repeat action
                    ++actionIndex;
                    if (static_cast<size_t>(actionIndex) >= stateActions.size())
                    {
                        for (size_t i = 0; i < stateActions.size(); ++i)
                        {
                            if (stateActions[i].repeat)
                            {
                                actionIndex = static_cast<int>(i);
                                break;
                            }
                        }
                    }

                    return {
                        { .action = Core::HuntAction::SendInput,
                            .reason = "pressing buttons for state: " + currentState,
                            .delay = std::chrono::milliseconds(action.holdMs) },
                        cmd,
                    };
                }
            }
        }

        return { { .action = Core::HuntAction::Wait, .reason = "waiting for next action window" }, {} };
    }

    StrategyDecision SoftResetStrategy::OnStuck()
    {
        if (halted)
        {
            return { { .action = Core::HuntAction::Wait, .reason = "halted, waiting for the user" }, {} };
        }
        if (IsShinyCheckPending())
        {
            return HaltUncertain("stuck on the check screen without a verdict");
        }

        // The counter restarts only after a completed encounter. A state change is not progress:
        // each recovery changes the state.
        if (consecutiveStuckCount >= config.onStuck.maxRetries)
        {
            halted = true;
            return { { .action = Core::HuntAction::Abort,
                         .reason = std::to_string(consecutiveStuckCount) + " recoveries without an encounter" },
                {} };
        }
        ++consecutiveStuckCount;
        ++stats.watchdogRecoveries;
        LOG_WARN("Strategy: stuck recovery #{} (consecutive: {})", stats.watchdogRecoveries, consecutiveStuckCount);

        constexpr auto kResetHold = std::chrono::milliseconds(500);
        lastState.clear();
        actionIndex = 0;
        nextActionTime = std::chrono::steady_clock::now() + kResetHold;
        return {
            { .action = Core::HuntAction::SendInput,
                .reason = "stuck recovery: forcing soft reset",
                .delay = kResetHold },
            BuildInputCommand({ "L", "R", "SELECT", "START" }),
        };
    }

    const Core::HuntStatistics &SoftResetStrategy::Stats() const
    {
        return stats;
    }

    void SoftResetStrategy::Reset()
    {
        stats = {};
        lastState.clear();
        actionIndex = 0;
        nextActionTime = {};
        consecutiveStuckCount = 0;
        shinyCheckResolvedInState = false;
        candidateVerdict = Core::ShinyVerdict::Uncertain;
        candidateCount = 0;
        halted = false;
    }

    std::string SoftResetStrategy::Describe() const
    {
        return "SoftResetStrategy(" + config.huntId + ", target=" + config.targetPokemon + ")";
    }

    bool SoftResetStrategy::IsShinyCheckPending() const
    {
        return !config.shinyCheckState.empty() && lastState == config.shinyCheckState && !shinyCheckResolvedInState;
    }

    StrategyDecision SoftResetStrategy::HaltUncertain(const std::string &reason)
    {
        ++stats.encounters;
        ++stats.uncertainChecks;
        halted = true;
        return { { .action = Core::HuntAction::AlertUncertain, .reason = reason }, {} };
    }

    Input::InputCommand SoftResetStrategy::BuildInputCommand(const std::vector<std::string> &buttons) const
    {
        Input::InputCommand cmd;
        for (const auto &btn : buttons)
        {
            cmd.buttonsPressed |= ButtonNameToBit(btn);
        }
        return cmd;
    }

    uint32_t SoftResetStrategy::ButtonNameToBit(const std::string &name) const
    {
        if (name == "A")
            return static_cast<uint32_t>(Input::Button::A);
        if (name == "B")
            return static_cast<uint32_t>(Input::Button::B);
        if (name == "SELECT")
            return static_cast<uint32_t>(Input::Button::Select);
        if (name == "START")
            return static_cast<uint32_t>(Input::Button::Start);
        if (name == "D_RIGHT")
            return static_cast<uint32_t>(Input::Button::DRight);
        if (name == "D_LEFT")
            return static_cast<uint32_t>(Input::Button::DLeft);
        if (name == "D_UP")
            return static_cast<uint32_t>(Input::Button::DUp);
        if (name == "D_DOWN")
            return static_cast<uint32_t>(Input::Button::DDown);
        if (name == "R")
            return static_cast<uint32_t>(Input::Button::R);
        if (name == "L")
            return static_cast<uint32_t>(Input::Button::L);
        if (name == "X")
            return static_cast<uint32_t>(Input::Button::X);
        if (name == "Y")
            return static_cast<uint32_t>(Input::Button::Y);

        LOG_WARN("Unknown button name: {}", name);
        return 0;
    }
} // namespace SH3DS::Strategy
