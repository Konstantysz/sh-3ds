#include "Orchestrator.h"

#include "Core/StatisticsStore.h"
#include "Kappa/Logger.h"
#include "Vision/ColorImprovement.h"

#include <opencv2/imgcodecs.hpp>

#include <ctime>
#include <filesystem>
#include <format>
#include <iostream>

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
// clang-format off
    #include <windows.h>
    #include <mmsystem.h>
// clang-format on
#endif

namespace SH3DS::Pipeline
{
    Orchestrator::Orchestrator(std::unique_ptr<Capture::ScreenDetector> screenDetector,
        std::unique_ptr<Capture::FramePreprocessor> preprocessor,
        std::unique_ptr<FSM::GameStateFSM> fsm,
        std::unique_ptr<Vision::ShinyDetector> detector,
        std::unique_ptr<Strategy::HuntStrategy> strategy,
        std::unique_ptr<Input::InputAdapter> input,
        Core::OrchestratorConfig config)
        : screenDetector(std::move(screenDetector)),
          preprocessor(std::move(preprocessor)),
          fsm(std::move(fsm)),
          detector(std::move(detector)),
          strategy(std::move(strategy)),
          input(std::move(input)),
          config(std::move(config))
    {
        if (!this->config.statisticsPath.empty())
        {
            base = Core::LoadHuntStatistics(this->config.statisticsPath);
        }
        view.state = this->fsm->GetCurrentState();
    }

    Orchestrator::~Orchestrator()
    {
        StopAutomation();
        SilenceAlarm();
    }

    const PipelineView &Orchestrator::ProcessFrame(const Core::Frame &frame)
    {
        const auto now = std::chrono::steady_clock::now();
        lastFrameAt = now;
        lastRawFrame = frame.image;

        if (screenDetector)
        {
            screenDetector->ApplyTo(*preprocessor, frame.image);
        }

        auto screens = preprocessor->ProcessDualScreen(frame.image);
        if (!screens)
        {
            return view;
        }
        lastScreensAt = now;

        // Correct the full top image before ROI extraction so that Gray World white balance sees the
        // complete scene. The bottom screen stays as it is: the shiny detector needs the original colors.
        screens->warpedTop = Vision::ImproveFrameColors(screens->warpedTop);
        preprocessor->ReextractRois(*screens);
        view.warpedTop = screens->warpedTop;
        view.warpedBottom = screens->warpedBottom;

        if (now < settleUntil)
        {
            return view;
        }

        fsm->Update(screens->topRois, screens->bottomRois);
        if (view.state != fsm->GetCurrentState())
        {
            view.state = fsm->GetCurrentState();
            view.shinyResult.reset();
        }
        view.timeInState = fsm->GetTimeInCurrentState();

        DetectShiny(*screens);

        if (running)
        {
            const auto before = strategy->Stats().encounters;
            const auto decision = strategy->Tick(view.state, view.timeInState, view.shinyResult);
            if (strategy->Stats().encounters != before)
            {
                SaveStatistics();
            }
            ExecuteDecision(decision);
        }
        if (running)
        {
            HandleWatchdog();
        }
        return view;
    }

    void Orchestrator::Poll()
    {
        const auto now = std::chrono::steady_clock::now();
        if (releaseAt && now >= *releaseAt)
        {
            input->ReleaseAll();
            releaseAt.reset();
        }

        if (running && now - lastFrameAt > std::chrono::seconds(config.cameraStallTimeoutS))
        {
            StopAndCallUser(std::format("no camera frame for {} s", config.cameraStallTimeoutS));
        }
        else if (running && now - lastScreensAt > std::chrono::seconds(config.cameraStallTimeoutS))
        {
            StopAndCallUser(std::format("no 3DS screens in the camera image for {} s", config.cameraStallTimeoutS));
        }
    }

    bool Orchestrator::CanAutomate() const
    {
        return strategy && (config.dryRun || (input && input->IsConnected()));
    }

    bool Orchestrator::StartAutomation()
    {
        if (running || !CanAutomate())
        {
            return running;
        }

        SilenceAlarm();
        stopReason.clear();
        strategy->Reset();
        fsm->ResetTo(ResumeState());
        view.state = fsm->GetCurrentState();
        view.shinyResult.reset();

        const auto now = std::chrono::steady_clock::now();
        sessionStart = now;
        lastFrameAt = now;
        lastScreensAt = now;
        settleUntil = {};
        running = true;
        LOG_INFO("Automation started: {} (dry_run={})", strategy->Describe(), config.dryRun);
        return true;
    }

    void Orchestrator::StopAutomation()
    {
        if (input && input->IsConnected())
        {
            input->ReleaseAll();
        }
        releaseAt.reset();

        if (!running)
        {
            return;
        }

        base = Stats();
        running = false;
        strategy->Reset(); // its statistics are now part of the totals
        SaveStatistics();
        LOG_INFO("Automation stopped: {} encounters, {} shinies, {} uncertain, {} recoveries in total",
            base.encounters,
            base.shiniesFound,
            base.uncertainChecks,
            base.watchdogRecoveries);
    }

    bool Orchestrator::IsAutomationRunning() const
    {
        return running;
    }

    const std::string &Orchestrator::StopReason() const
    {
        return stopReason;
    }

    bool Orchestrator::IsAlarmActive() const
    {
        return alarmActive;
    }

    void Orchestrator::SilenceAlarm()
    {
        if (!alarmActive)
        {
            return;
        }
        alarmActive = false;
#ifdef _WIN32
        ::PlaySoundW(nullptr, nullptr, 0);
#endif
    }

    void Orchestrator::RecalibrateScreens()
    {
        if (screenDetector)
        {
            screenDetector->Reset();
        }
    }

    Core::HuntStatistics Orchestrator::Stats() const
    {
        auto total = base;
        if (running)
        {
            const auto &session = strategy->Stats();
            total.encounters += session.encounters;
            total.shiniesFound += session.shiniesFound;
            total.uncertainChecks += session.uncertainChecks;
            total.watchdogRecoveries += session.watchdogRecoveries;
            total.huntSeconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - sessionStart).count();
        }
        return total;
    }

    void Orchestrator::DetectShiny(const Capture::DualScreenResult &screens)
    {
        if (!detector || (!config.shinyCheckState.empty() && view.state != config.shinyCheckState))
        {
            return;
        }

        const auto &rois = config.shinyScreen == Core::Screen::Top ? screens.topRois : screens.bottomRois;
        const auto it = rois.find(config.shinyRoi);
        if (it == rois.end() || it->second.empty())
        {
            view.shinyResult.reset(); // never let an old verdict count for this frame
            return;
        }
        view.shinyResult = detector->Detect(it->second);
        LOG_DEBUG("Shiny detector: {}", view.shinyResult->details);
    }

    void Orchestrator::HandleWatchdog()
    {
        if (!fsm->IsStuck())
        {
            return;
        }

        // A dry run sends no reset, so the game does not move. Keep the FSM in step with it.
        if (config.dryRun)
        {
            LOG_DEBUG("Watchdog: FSM stuck in state '{}' (dry run, no recovery)", fsm->GetCurrentState());
            return;
        }

        LOG_WARN("Watchdog: FSM stuck in state '{}' for {} ms",
            fsm->GetCurrentState(),
            fsm->GetTimeInCurrentState().count());
        ExecuteDecision(strategy->OnStuck());
        if (!running)
        {
            return;
        }

        SaveStatistics();
        // The camera can have moved, so detect the screens again. The FSM must not see the black screen
        // of the reset itself, or it reads the reset as a normal scene change.
        RecalibrateScreens();
        fsm->ResetTo(ResumeState());
        settleUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(config.recovery.settleMs);
    }

    void Orchestrator::ExecuteDecision(const Strategy::StrategyDecision &strategyDecision)
    {
        const auto &decision = strategyDecision.decision;
        const auto &command = strategyDecision.command;

        switch (decision.action)
        {
        case Core::HuntAction::SendInput:
            LOG_INFO("Input: {} (buttons=0x{:04X}{})",
                decision.reason,
                command.buttonsPressed,
                command.touch.touching ? ", touch" : "");
            if (!config.dryRun)
            {
                input->Send(command);
                releaseAt = std::chrono::steady_clock::now() + decision.delay;
            }
            break;

        case Core::HuntAction::AlertShiny:
            StopAndCallUser("SHINY FOUND! " + decision.reason);
            break;

        case Core::HuntAction::AlertUncertain:
            StopAndCallUser("Check the Pokemon yourself: " + decision.reason);
            break;

        case Core::HuntAction::Abort:
            StopAndCallUser("Aborted: " + decision.reason);
            break;

        case Core::HuntAction::Wait:
            break;
        }
    }

    void Orchestrator::StopAndCallUser(const std::string &reason)
    {
        StopAutomation();
        stopReason = reason;
        LOG_CRITICAL("*** BOT STOPPED *** {}", reason);

        if (config.alert.saveScreenshot)
        {
            SaveScreenshot();
        }
        if (config.alert.consoleBeep)
        {
            alarmActive = true;
#ifdef _WIN32
            ::PlaySoundW(L"SystemExclamation", nullptr, SND_ALIAS | SND_ASYNC | SND_LOOP);
#else
            std::cerr << '\a' << std::flush;
#endif
        }
    }

    void Orchestrator::SaveStatistics() const
    {
        if (!config.statisticsPath.empty() && !config.dryRun)
        {
            Core::SaveHuntStatistics(config.statisticsPath, Stats());
        }
    }

    void Orchestrator::SaveScreenshot() const
    {
        if (lastRawFrame.empty())
        {
            return;
        }

        const std::time_t t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        std::tm tm{};
#ifdef _WIN32
        ::localtime_s(&tm, &t);
#else
        ::localtime_r(&t, &tm);
#endif
        const auto path = std::format("screenshots/stop_{:04d}{:02d}{:02d}_{:02d}{:02d}{:02d}.png",
            tm.tm_year + 1900,
            tm.tm_mon + 1,
            tm.tm_mday,
            tm.tm_hour,
            tm.tm_min,
            tm.tm_sec);

        try
        {
            std::filesystem::create_directories("screenshots");
            if (cv::imwrite(path, lastRawFrame))
            {
                LOG_INFO("Screenshot saved: {}", path);
                return;
            }
        }
        catch (const std::exception &e)
        {
            LOG_WARN("Screenshot error: {}", e.what());
        }
        LOG_WARN("Failed to save screenshot to '{}'", path);
    }

    const Core::GameState &Orchestrator::ResumeState() const
    {
        return config.recovery.resumeState.empty() ? fsm->GetInitialState() : config.recovery.resumeState;
    }
} // namespace SH3DS::Pipeline
