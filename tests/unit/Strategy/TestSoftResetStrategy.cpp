#include "Input/InputCommand.h"
#include "Strategy/SoftResetStrategy.h"

#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <thread>

namespace
{

    constexpr uint32_t kSoftResetCombo = 0x030CU; // L | R | SELECT | START

    SH3DS::Core::InputAction MakeAction(const std::vector<std::string> &buttons, bool repeat = false)
    {
        SH3DS::Core::InputAction action;
        action.buttons = buttons;
        action.holdMs = 1;
        action.waitAfterMs = 0;
        action.repeat = repeat;
        return action;
    }

    /// Check state "summary" with the soft reset as its only action. Verdicts need 3 equal frames within 1000 ms.
    SH3DS::Core::HuntConfig MakeConfig()
    {
        SH3DS::Core::HuntConfig config;
        config.huntId = "test_hunt";
        config.shinyCheckState = "summary";
        config.shinyCheckFrames = 3;
        config.shinyCheckDelayMs = 100;
        config.shinyCheckTimeoutMs = 1000;
        config.onStuck.maxRetries = 3;
        config.actions["summary"] = { MakeAction({ "L", "R", "SELECT", "START" }) };
        return config;
    }

    std::optional<SH3DS::Core::ShinyResult> Verdict(SH3DS::Core::ShinyVerdict verdict)
    {
        SH3DS::Core::ShinyResult result;
        result.verdict = verdict;
        result.details = "test";
        return result;
    }

} // namespace

TEST(SoftResetStrategy, ConfirmedNotShinyResetsAndCountsOneEncounter)
{
    SH3DS::Strategy::SoftResetStrategy strategy(MakeConfig());

    EXPECT_EQ(strategy.Tick("summary", std::chrono::milliseconds(200), Verdict(SH3DS::Core::ShinyVerdict::NotShiny))
                  .decision.action,
        SH3DS::Core::HuntAction::Wait);
    EXPECT_EQ(strategy.Tick("summary", std::chrono::milliseconds(210), Verdict(SH3DS::Core::ShinyVerdict::NotShiny))
                  .decision.action,
        SH3DS::Core::HuntAction::Wait);
    const auto decision =
        strategy.Tick("summary", std::chrono::milliseconds(220), Verdict(SH3DS::Core::ShinyVerdict::NotShiny));

    EXPECT_EQ(decision.decision.action, SH3DS::Core::HuntAction::SendInput);
    EXPECT_EQ(decision.command.buttonsPressed, kSoftResetCombo);
    EXPECT_EQ(strategy.Stats().encounters, 1u);
    EXPECT_EQ(strategy.Stats().shiniesFound, 0u);
}

TEST(SoftResetStrategy, ConfirmedShinyAlertsAndNeverResets)
{
    SH3DS::Strategy::SoftResetStrategy strategy(MakeConfig());

    SH3DS::Core::HuntAction last = SH3DS::Core::HuntAction::Wait;
    for (int i = 0; i < 3; ++i)
    {
        last = strategy.Tick("summary", std::chrono::milliseconds(200 + i), Verdict(SH3DS::Core::ShinyVerdict::Shiny))
                   .decision.action;
    }
    EXPECT_EQ(last, SH3DS::Core::HuntAction::AlertShiny);
    EXPECT_EQ(strategy.Stats().encounters, 1u);
    EXPECT_EQ(strategy.Stats().shiniesFound, 1u);

    // Even wrong later verdicts, state changes and the watchdog must not send input after the alert.
    for (int i = 0; i < 20; ++i)
    {
        EXPECT_EQ(
            strategy.Tick("summary", std::chrono::milliseconds(5000), Verdict(SH3DS::Core::ShinyVerdict::NotShiny))
                .decision.action,
            SH3DS::Core::HuntAction::Wait);
        EXPECT_EQ(strategy.Tick("other", std::chrono::milliseconds(5000), std::nullopt).decision.action,
            SH3DS::Core::HuntAction::Wait);
        EXPECT_EQ(strategy.OnStuck().decision.action, SH3DS::Core::HuntAction::Wait);
    }
}

TEST(SoftResetStrategy, SingleOutlierFrameDoesNotDecide)
{
    SH3DS::Strategy::SoftResetStrategy strategy(MakeConfig());

    // The run of equal verdicts restarts at each change, so none of these ticks may decide.
    for (const auto verdict : { SH3DS::Core::ShinyVerdict::NotShiny,
             SH3DS::Core::ShinyVerdict::NotShiny,
             SH3DS::Core::ShinyVerdict::Shiny,
             SH3DS::Core::ShinyVerdict::NotShiny,
             SH3DS::Core::ShinyVerdict::NotShiny,
             SH3DS::Core::ShinyVerdict::Uncertain,
             SH3DS::Core::ShinyVerdict::NotShiny,
             SH3DS::Core::ShinyVerdict::NotShiny })
    {
        EXPECT_EQ(strategy.Tick("summary", std::chrono::milliseconds(200), Verdict(verdict)).decision.action,
            SH3DS::Core::HuntAction::Wait);
    }
    EXPECT_EQ(strategy.Tick("summary", std::chrono::milliseconds(200), Verdict(SH3DS::Core::ShinyVerdict::NotShiny))
                  .decision.action,
        SH3DS::Core::HuntAction::SendInput);
}

TEST(SoftResetStrategy, UncertainStopsAfterTimeoutAndNeverResets)
{
    SH3DS::Strategy::SoftResetStrategy strategy(MakeConfig());

    EXPECT_EQ(strategy.Tick("summary", std::chrono::milliseconds(1099), Verdict(SH3DS::Core::ShinyVerdict::Uncertain))
                  .decision.action,
        SH3DS::Core::HuntAction::Wait);
    EXPECT_EQ(strategy.Tick("summary", std::chrono::milliseconds(1100), Verdict(SH3DS::Core::ShinyVerdict::Uncertain))
                  .decision.action,
        SH3DS::Core::HuntAction::AlertUncertain);
    EXPECT_EQ(strategy.Stats().encounters, 1u);
    EXPECT_EQ(strategy.Stats().uncertainChecks, 1u);
    EXPECT_EQ(strategy.Tick("summary", std::chrono::milliseconds(1200), Verdict(SH3DS::Core::ShinyVerdict::NotShiny))
                  .decision.action,
        SH3DS::Core::HuntAction::Wait);
}

TEST(SoftResetStrategy, MissingDetectorResultStopsAfterTimeout)
{
    SH3DS::Strategy::SoftResetStrategy strategy(MakeConfig());

    EXPECT_EQ(strategy.Tick("summary", std::chrono::milliseconds(500), std::nullopt).decision.action,
        SH3DS::Core::HuntAction::Wait);
    EXPECT_EQ(strategy.Tick("summary", std::chrono::milliseconds(2000), std::nullopt).decision.action,
        SH3DS::Core::HuntAction::AlertUncertain);
}

TEST(SoftResetStrategy, NoVerdictBeforeDelay)
{
    SH3DS::Strategy::SoftResetStrategy strategy(MakeConfig());

    for (int i = 0; i < 10; ++i)
    {
        EXPECT_EQ(strategy.Tick("summary", std::chrono::milliseconds(99), Verdict(SH3DS::Core::ShinyVerdict::Shiny))
                      .decision.action,
            SH3DS::Core::HuntAction::Wait);
    }
}

TEST(SoftResetStrategy, LeavingCheckStateWithoutVerdictStops)
{
    SH3DS::Strategy::SoftResetStrategy strategy(MakeConfig());

    strategy.Tick("summary", std::chrono::milliseconds(200), Verdict(SH3DS::Core::ShinyVerdict::Shiny));
    EXPECT_EQ(strategy.Tick("resetting", std::chrono::milliseconds(0), std::nullopt).decision.action,
        SH3DS::Core::HuntAction::AlertUncertain);
}

TEST(SoftResetStrategy, StuckInCheckStateWithoutVerdictStops)
{
    SH3DS::Strategy::SoftResetStrategy strategy(MakeConfig());

    strategy.Tick("summary", std::chrono::milliseconds(200), Verdict(SH3DS::Core::ShinyVerdict::Shiny));
    EXPECT_EQ(strategy.OnStuck().decision.action, SH3DS::Core::HuntAction::AlertUncertain);
}

TEST(SoftResetStrategy, StuckRecoveriesAbortWhenNoEncounterCompletes)
{
    SH3DS::Strategy::SoftResetStrategy strategy(MakeConfig());

    // Each recovery changes the FSM state. That must not restart the retry counter.
    for (int i = 0; i < 3; ++i)
    {
        strategy.Tick("title", std::chrono::milliseconds(0), std::nullopt);
        strategy.Tick("cutscene", std::chrono::milliseconds(0), std::nullopt);
        const auto decision = strategy.OnStuck();
        EXPECT_EQ(decision.decision.action, SH3DS::Core::HuntAction::SendInput);
        EXPECT_EQ(decision.command.buttonsPressed, kSoftResetCombo);
    }
    strategy.Tick("title", std::chrono::milliseconds(0), std::nullopt);
    EXPECT_EQ(strategy.OnStuck().decision.action, SH3DS::Core::HuntAction::Abort);
    EXPECT_EQ(strategy.Stats().watchdogRecoveries, 3u);
}

TEST(SoftResetStrategy, CompletedEncounterRestartsRetryCounter)
{
    SH3DS::Strategy::SoftResetStrategy strategy(MakeConfig());

    for (int round = 0; round < 3; ++round)
    {
        for (int i = 0; i < 3; ++i)
        {
            strategy.Tick("title", std::chrono::milliseconds(0), std::nullopt);
            ASSERT_EQ(strategy.OnStuck().decision.action, SH3DS::Core::HuntAction::SendInput) << "round " << round;
        }
        for (int i = 0; i < 3; ++i)
        {
            strategy.Tick("summary", std::chrono::milliseconds(200), Verdict(SH3DS::Core::ShinyVerdict::NotShiny));
        }
    }
    EXPECT_EQ(strategy.Stats().encounters, 3u);
}

TEST(SoftResetStrategy, PauseSeparatesRepeatedPresses)
{
    // The game must see a released button between two presses.
    auto config = MakeConfig();
    auto action = MakeAction({ "A" }, true);
    action.holdMs = 20;
    action.waitAfterMs = 20;
    config.actions["cutscene"] = { action };
    SH3DS::Strategy::SoftResetStrategy strategy(config);

    const auto first = strategy.Tick("cutscene", std::chrono::milliseconds(0), std::nullopt);
    ASSERT_EQ(first.decision.action, SH3DS::Core::HuntAction::SendInput);
    EXPECT_EQ(first.decision.delay, std::chrono::milliseconds(20));

    const auto pressedAt = std::chrono::steady_clock::now();
    while (strategy.Tick("cutscene", std::chrono::milliseconds(0), std::nullopt).decision.action
           != SH3DS::Core::HuntAction::SendInput)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_GE(std::chrono::steady_clock::now() - pressedAt, std::chrono::milliseconds(39));
}

TEST(SoftResetStrategy, SequenceContinuesAtFirstRepeatAction)
{
    auto config = MakeConfig();
    config.actions["menu"] = { MakeAction({ "X" }), MakeAction({ "A" }, true), MakeAction({ "B" }, true) };
    SH3DS::Strategy::SoftResetStrategy strategy(config);

    std::vector<uint32_t> pressed;
    while (pressed.size() < 5)
    {
        const auto decision = strategy.Tick("menu", std::chrono::milliseconds(0), std::nullopt);
        if (decision.decision.action == SH3DS::Core::HuntAction::SendInput)
        {
            pressed.push_back(decision.command.buttonsPressed);
        }
    }
    EXPECT_EQ(pressed, (std::vector<uint32_t>{ 0x400, 0x001, 0x002, 0x001, 0x002 }));
}

TEST(SoftResetStrategy, TouchActionUsesBottomScreenPixels)
{
    auto config = MakeConfig();
    SH3DS::Core::InputAction action;
    action.touch = true;
    action.touchX = 0.25f;
    action.touchY = 0.5f;
    config.actions["menu"] = { action };
    SH3DS::Strategy::SoftResetStrategy strategy(config);

    const auto decision = strategy.Tick("menu", std::chrono::milliseconds(0), std::nullopt);
    ASSERT_EQ(decision.decision.action, SH3DS::Core::HuntAction::SendInput);
    EXPECT_TRUE(decision.command.touch.touching);
    EXPECT_EQ(decision.command.touch.x, 80);
    EXPECT_EQ(decision.command.touch.y, 120);
}

TEST(SoftResetStrategy, ResetAllowsNewHuntAfterAlert)
{
    SH3DS::Strategy::SoftResetStrategy strategy(MakeConfig());
    strategy.Tick("summary", std::chrono::milliseconds(5000), Verdict(SH3DS::Core::ShinyVerdict::Uncertain));

    strategy.Reset();
    EXPECT_EQ(strategy.Stats().encounters, 0u);
    SH3DS::Core::HuntAction last = SH3DS::Core::HuntAction::Wait;
    for (int i = 0; i < 3; ++i)
    {
        last = strategy.Tick("summary", std::chrono::milliseconds(200), Verdict(SH3DS::Core::ShinyVerdict::NotShiny))
                   .decision.action;
    }
    EXPECT_EQ(last, SH3DS::Core::HuntAction::SendInput);
}

TEST(SoftResetStrategy, StuckAfterTheStarterPickStopsWithoutInput)
{
    auto config = MakeConfig();
    config.onStuck.noResetStates = { "starter_pick", "cutscene_part_2", "game_menu", "party_menu" };

    for (const auto &state : config.onStuck.noResetStates)
    {
        SH3DS::Strategy::SoftResetStrategy strategy(config);
        strategy.Tick(state, std::chrono::milliseconds(0), std::nullopt);
        const auto decision = strategy.OnStuck();
        EXPECT_EQ(decision.decision.action, SH3DS::Core::HuntAction::AlertUncertain) << state;
        EXPECT_EQ(decision.command.buttonsPressed, 0u) << state;
    }
}
