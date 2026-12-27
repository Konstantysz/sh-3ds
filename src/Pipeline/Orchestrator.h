#pragma once

#include "Capture/FramePreprocessor.h"
#include "Capture/ScreenDetector.h"
#include "Core/Config.h"
#include "Core/Types.h"
#include "FSM/GameStateFSM.h"
#include "Input/InputAdapter.h"
#include "Strategy/HuntStrategy.h"
#include "Vision/ShinyDetector.h"

#include <opencv2/core.hpp>

#include <chrono>
#include <memory>
#include <optional>
#include <string>

namespace SH3DS::Pipeline
{
    /**
     * @brief What the pipeline knows after the last processed frame. For display only.
     */
    struct PipelineView
    {
        cv::Mat warpedTop;                            ///< Color-corrected top screen
        cv::Mat warpedBottom;                         ///< Bottom screen
        Core::GameState state;                        ///< Current FSM state
        std::chrono::milliseconds timeInState{ 0 };   ///< Time in the current FSM state
        std::optional<Core::ShinyResult> shinyResult; ///< Last detector result in the current state
    };

    /**
     * @brief The bot: frame -> screens -> FSM -> shiny detector -> strategy -> 3DS input.
     *
     * The owner supplies frames with ProcessFrame() and calls Poll() often. No method sleeps, so the
     * owner can be a render loop. Not thread-safe: use one thread.
     */
    class Orchestrator
    {
    public:
        /**
         * @brief Constructs the orchestrator with all pipeline components.
         * @param screenDetector Automatic screen corner detection (may be null).
         * @param preprocessor Perspective warp and ROI extraction.
         * @param fsm Game state tracking FSM.
         * @param detector Shiny detection engine (may be null).
         * @param strategy Hunt strategy (null = observe only).
         * @param input Input adapter for 3DS injection (may be null).
         * @param config Runtime configuration.
         * @throws std::runtime_error if the statistics file exists but is not valid.
         */
        Orchestrator(std::unique_ptr<Capture::ScreenDetector> screenDetector,
            std::unique_ptr<Capture::FramePreprocessor> preprocessor,
            std::unique_ptr<FSM::GameStateFSM> fsm,
            std::unique_ptr<Vision::ShinyDetector> detector,
            std::unique_ptr<Strategy::HuntStrategy> strategy,
            std::unique_ptr<Input::InputAdapter> input,
            Core::OrchestratorConfig config);

        /** @brief Stops the automation: releases all buttons and saves the statistics. */
        ~Orchestrator();

        Orchestrator(const Orchestrator &) = delete;
        Orchestrator &operator=(const Orchestrator &) = delete;

        /**
         * @brief Runs one frame through the pipeline. Sends input only while the automation runs.
         * @param frame Raw camera frame.
         * @return The updated view.
         */
        const PipelineView &ProcessFrame(const Core::Frame &frame);

        /** @brief Does the time-based work: releases held buttons, detects a stalled camera and lost screens. */
        void Poll();

        /** @brief True if StartAutomation() can work: a strategy exists, and the 3DS or dry-run is available. */
        bool CanAutomate() const;

        /**
         * @brief Starts the automation. The game should be on the title screen or on the CONTINUE screen.
         *
         * From any other screen the watchdog forces a soft reset, so a Pokemon that is not saved is lost.
         * @return False if CanAutomate() is false.
         */
        bool StartAutomation();

        /** @brief Stops the automation, releases all buttons and saves the statistics. */
        void StopAutomation();

        /** @brief True while the automation runs. */
        bool IsAutomationRunning() const;

        /** @brief Reason for the last automatic stop. Empty after a start or a manual stop. */
        const std::string &StopReason() const;

        /** @brief True while the alarm sound plays. */
        bool IsAlarmActive() const;

        /** @brief Stops the alarm sound. */
        void SilenceAlarm();

        /** @brief Forgets the screen corners and detects them again. Use it after the camera moved. */
        void RecalibrateScreens();

        /** @brief Returns the total hunt statistics, including earlier sessions. */
        Core::HuntStatistics Stats() const;

    private:
        /**
         * @brief Runs the detector on the configured ROI and stores the result in the view.
         * @param screens Warped screens and ROIs of the current frame.
         */
        void DetectShiny(const Capture::DualScreenResult &screens);

        /** @brief Checks the watchdog and handles stuck states. */
        void HandleWatchdog();

        /**
         * @brief Executes a strategy decision (send input, alert, abort).
         * @param strategyDecision The strategy decision to execute.
         */
        void ExecuteDecision(const Strategy::StrategyDecision &strategyDecision);

        /**
         * @brief Stops the automation, saves a screenshot and starts the alarm.
         * @param reason Text for StopReason() and the log.
         */
        void StopAndCallUser(const std::string &reason);

        /** @brief Saves the statistics, except in dry-run mode. */
        void SaveStatistics() const;

        /** @brief Saves the raw camera frame to screenshots/. */
        void SaveScreenshot() const;

        /** @brief The FSM state that follows a soft reset. */
        const Core::GameState &ResumeState() const;

        std::unique_ptr<Capture::ScreenDetector> screenDetector;  ///< Automatic screen corner detection
        std::unique_ptr<Capture::FramePreprocessor> preprocessor; ///< Perspective warp and ROI extraction
        std::unique_ptr<FSM::GameStateFSM> fsm;                   ///< Game state tracking FSM
        std::unique_ptr<Vision::ShinyDetector> detector;          ///< Shiny detection engine
        std::unique_ptr<Strategy::HuntStrategy> strategy;         ///< Hunt strategy
        std::unique_ptr<Input::InputAdapter> input;               ///< Input adapter for 3DS injection
        Core::OrchestratorConfig config;                          ///< Runtime configuration

        PipelineView view;         ///< Result of the last processed frame
        cv::Mat lastRawFrame;      ///< Used for the alert screenshot
        bool running = false;      ///< Whether the automation runs
        bool alarmActive = false;  ///< Whether the alarm sound plays
        std::string stopReason;    ///< Reason for the last automatic stop
        Core::HuntStatistics base; ///< Totals of all sessions before the current one

        std::chrono::steady_clock::time_point sessionStart;             ///< When the automation started
        std::chrono::steady_clock::time_point lastFrameAt;              ///< When the last frame arrived
        std::chrono::steady_clock::time_point lastScreensAt;            ///< When a frame last showed both screens
        std::chrono::steady_clock::time_point settleUntil;              ///< Frames are not evaluated before this time
        std::optional<std::chrono::steady_clock::time_point> releaseAt; ///< When to release the held buttons
    };
} // namespace SH3DS::Pipeline
