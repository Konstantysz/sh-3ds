#include "SH3DSDebugApp.h"

#include "Capture/FileFrameSource.h"
#include "Capture/MjpegFrameSource.h"
#include "Capture/VideoFrameSource.h"
#include "Core/Config.h"
#include "DebugLayer.h"
#include "FSM/HuntProfiles.h"
#include "Input/Luma3DSInputAdapter.h"
#include "Kappa/Logger.h"
#include "Strategy/SoftResetStrategy.h"
#include "Vision/DominantColorDetector.h"

#include <spdlog/sinks/rotating_file_sink.h>

#include <algorithm>
#include <filesystem>
#include <stdexcept>

#include <GLFW/glfw3.h>

namespace SH3DS::App
{
    SH3DSDebugApp::SH3DSDebugApp(const std::string &hardwareConfigPath,
        const std::string &huntConfigPath,
        const std::string &replaySourcePath,
        const std::string &recordPath)
        : Application(GetSpec())
    {
        auto pipeline = BuildPipeline(hardwareConfigPath, huntConfigPath, replaySourcePath);

        GLFWwindow *windowHandle = GetWindow().GetHandle();

        const char *title = (pipeline.seeker == nullptr) ? "SH-3DS Debug — LIVE" : "SH-3DS Debug — Replay";
        glfwSetWindowTitle(windowHandle, title);

        PushLayer<DebugLayer>(windowHandle,
            std::move(pipeline.source),
            std::move(pipeline.seeker),
            std::move(pipeline.orchestrator),
            pipeline.totalFrames,
            pipeline.targetFps,
            recordPath);
    }

    SH3DSDebugApp::PipelineComponents SH3DSDebugApp::BuildPipeline(const std::string &hardwareConfigPath,
        const std::string &huntConfigPath,
        const std::string &replaySourcePath)
    {
        const auto hardwareConfig = Core::LoadHardwareConfig(hardwareConfigPath);
        ConfigureLogging(hardwareConfig.orchestrator);
        const auto huntConfig = Core::LoadUnifiedHuntConfig(huntConfigPath);
        const bool isLive = replaySourcePath.empty();

        LOG_INFO("Hunt: {} (target: {})", huntConfig.huntName, huntConfig.targetPokemon);

        PipelineComponents pipeline;
        pipeline.targetFps = static_cast<float>(hardwareConfig.orchestrator.targetFps);

        // Create frame source — three-way dispatch
        if (isLive)
        {
            if (hardwareConfig.camera.type != "mjpeg")
            {
                throw std::runtime_error("Unknown camera type: " + hardwareConfig.camera.type);
            }
            LOG_INFO("Mode: LIVE (MJPEG) uri={}", hardwareConfig.camera.uri);
            pipeline.source = Capture::MjpegFrameSource::CreateMjpegFrameSource(hardwareConfig.camera);
        }
        else if (std::filesystem::is_directory(replaySourcePath))
        {
            auto fileSource = std::make_shared<Capture::FileFrameSource>(
                std::filesystem::path(replaySourcePath), hardwareConfig.orchestrator.targetFps);
            pipeline.seeker = fileSource;
            pipeline.source = std::move(fileSource);
        }
        else
        {
            auto videoSource = std::make_shared<Capture::VideoFrameSource>(
                std::filesystem::path(replaySourcePath), hardwareConfig.orchestrator.targetFps);
            pipeline.seeker = videoSource;
            pipeline.source = std::move(videoSource);
        }

        if (!pipeline.source->Open())
        {
            throw std::runtime_error("Cannot open frame source: " + pipeline.source->Describe());
        }
        if (pipeline.seeker)
        {
            pipeline.totalFrames = pipeline.seeker->GetFrameCount();
            LOG_INFO("Mode: Replay {} ({} frames)", replaySourcePath, pipeline.totalFrames);
        }

        // Screen corners are set at runtime by ScreenDetector
        auto preprocessor = std::make_unique<Capture::FramePreprocessor>(
            hardwareConfig.screenCalibration, huntConfig.rois, hardwareConfig.bottomScreenCalibration);

        // TODO(hunt-profile-dispatch): only XY Starter SR exists. A second profile needs a dispatch here.
        auto fsm = FSM::HuntProfiles::CreateXYStarterSR(huntConfig.fsmParams);

        std::unique_ptr<Vision::ShinyDetector> detector;
        if (!huntConfig.shinyDetector.method.empty())
        {
            detector =
                Vision::DominantColorDetector::CreateDominantColorDetector(huntConfig.shinyDetector, huntConfig.huntId);
        }

        // Replay has no console, so it needs no strategy and no input
        std::unique_ptr<Strategy::HuntStrategy> strategy;
        std::unique_ptr<Input::InputAdapter> input;
        if (isLive)
        {
            strategy = std::make_unique<Strategy::SoftResetStrategy>(Core::ToHuntConfig(huntConfig));
            if (hardwareConfig.orchestrator.dryRun)
            {
                LOG_INFO("Dry-run mode: no input goes to the 3DS");
            }
            else
            {
                input = Input::Luma3DSInputAdapter::CreateLuma3DSInputAdapter(hardwareConfig.console);
                if (!input->Connect(hardwareConfig.console.ip, hardwareConfig.console.port))
                {
                    throw std::runtime_error("Cannot open a connection to the 3DS at " + hardwareConfig.console.ip);
                }
            }
        }

        auto config = hardwareConfig.orchestrator;
        config.shinyRoi = huntConfig.shinyDetector.roi;
        config.shinyScreen = huntConfig.shinyDetector.screen;
        config.shinyCheckState = huntConfig.shinyCheckState;
        config.alert = huntConfig.alert;
        config.recovery = huntConfig.onStuck;
        config.statisticsPath = "stats/" + huntConfig.huntId + ".yaml";

        pipeline.orchestrator =
            std::make_unique<Pipeline::Orchestrator>(Capture::ScreenDetector::CreateScreenDetector(),
                std::move(preprocessor),
                std::move(fsm),
                std::move(detector),
                std::move(strategy),
                std::move(input),
                std::move(config));

        return pipeline;
    }

    void SH3DSDebugApp::ConfigureLogging(const Core::OrchestratorConfig &config)
    {
        auto &logger = Kappa::Logger::Get();
        logger.SetLevel(spdlog::level::from_str(config.logLevel));

        if (!config.logFile.empty())
        {
            const auto maxBytes = static_cast<std::size_t>(std::max(1, config.logRotationMb)) * 1024 * 1024;
            const auto maxFiles = static_cast<std::size_t>(std::max(1, config.logMaxFiles));
            logger.GetSpdlog().sinks().push_back(
                std::make_shared<spdlog::sinks::rotating_file_sink_mt>(config.logFile, maxBytes, maxFiles));
            logger.GetSpdlog().flush_on(spdlog::level::info);
        }
    }

    Kappa::ApplicationSpecification SH3DSDebugApp::GetSpec()
    {
        Kappa::ApplicationSpecification spec;
        spec.name = "SH-3DS Debug";
        spec.windowSpecification.title = "SH-3DS Debug";
        spec.windowSpecification.width = 1600;
        spec.windowSpecification.height = 900;
        return spec;
    }

} // namespace SH3DS::App
