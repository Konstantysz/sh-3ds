#include "SoftResetStrategy.h"

#include "Core/Constants.h"
#include "Input/InputCommand.h"
#include "Kappa/Logger.h"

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
        // State changed — reset action index
        if (currentState != lastState)
        {
            lastState = currentState;
            actionIndex = 0;
            waitingForShinyCheck = false;
            consecutiveStuckCount = 0;
            shinyCheckResolvedInState = false;
        }

        // Check shiny only in the configured state, once per state entry.
        if (!config.shinyCheckState.empty() && currentState == config.shinyCheckState && !shinyCheckResolvedInState)
        {
            // Wait for the delay before checking
            if (timeInState < std::chrono::milliseconds(config.shinyCheckDelayMs))
            {
                return { { .action = Core::HuntAction::Wait, .reason = "waiting for shiny check delay" }, {} };
            }

            if (shinyResult.has_value())
            {
                if (shinyResult->verdict == Core::ShinyVerdict::Shiny)
                {
                    ++stats.shiniesFound;
                    LOG_ERROR("SHINY FOUND! confidence={:.3f} method={}", shinyResult->confidence, shinyResult->method);
                    return {
                        { .action = Core::HuntAction::AlertShiny, .reason = "Shiny detected! " + shinyResult->details },
                        {},
                    };
                }

                if (shinyResult->verdict == Core::ShinyVerdict::NotShiny)
                {
                    ++stats.encounters;
                    auto now = std::chrono::steady_clock::now();
                    if (stats.encounters > 1)
                    {
                        auto elapsed = std::chrono::duration<double>(now - stats.huntStarted).count();
                        stats.avgCycleSeconds = elapsed / static_cast<double>(stats.encounters);
                    }
                    stats.lastEncounter = now;

                    LOG_INFO("Encounter #{}: not shiny (confidence={:.3f})", stats.encounters, shinyResult->confidence);

                    shinyCheckResolvedInState = true;
                }
                else
                {
                    LOG_WARN("Strategy: shiny check is uncertain; treating as not shiny for this encounter");
                    shinyCheckResolvedInState = true;
                }
            }
            else
            {
                // Detector is expected to run continuously in orchestrator. If no result is available
                // in this frame, wait until one appears; do not request repeated explicit checks.
                return { { .action = Core::HuntAction::Wait, .reason = "awaiting shiny result" }, {} };
            }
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

            if (action.waitMs > 0 && action.buttons.empty())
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
                auto now = std::chrono::steady_clock::now();
                auto timeSinceLastAction = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastActionTime);

                if (timeSinceLastAction >= std::chrono::milliseconds(action.waitAfterMs))
                {
                    lastActionTime = now;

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
        ++stats.watchdogRecoveries;
        ++consecutiveStuckCount;

        LOG_WARN("Strategy: stuck recovery #{} (consecutive: {})", stats.watchdogRecoveries, consecutiveStuckCount);

        if (consecutiveStuckCount > config.onStuck.maxRetries)
        {
            LOG_ERROR("Too many consecutive stuck recoveries. Aborting.");
            return { { .action = Core::HuntAction::Abort, .reason = "exceeded max stuck recoveries" }, {} };
        }

        // Force a soft reset
        Input::InputCommand cmd = BuildInputCommand({ "L", "R", "SELECT", "START" });
        return {
            { .action = Core::HuntAction::SendInput,
                .reason = "stuck recovery: forcing soft reset",
                .delay = std::chrono::milliseconds(500) },
            cmd,
        };
    }

    const Core::HuntStatistics &SoftResetStrategy::Stats() const
    {
        return stats;
    }

    void SoftResetStrategy::Reset()
    {
        stats = {};
        stats.huntStarted = std::chrono::steady_clock::now();
        lastState.clear();
        actionIndex = 0;
        lastActionTime = std::chrono::steady_clock::now();
        waitingForShinyCheck = false;
        consecutiveStuckCount = 0;
        shinyCheckResolvedInState = false;
    }

    std::string SoftResetStrategy::Describe() const
    {
        return "SoftResetStrategy(" + config.huntId + ", target=" + config.targetPokemon + ")";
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
