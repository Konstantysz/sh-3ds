#include "SH3DSDebugApp.h"

#include "Capture/FileFrameSource.h"
#include "Capture/MjpegFrameSource.h"
#include "Capture/VideoFrameSource.h"
#include "Core/Config.h"
#include "DebugLayer.h"
#include "FSM/HuntProfiles.h"
#include "Input/Luma3DSInputAdapter.h"
#include "Input/MockInputAdapter.h"
#include "Kappa/Logger.h"
#include "Strategy/SoftResetStrategy.h"
#include "Vision/DominantColorDetector.h"

#include <filesystem>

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
            pipeline.seeker,
            std::move(pipeline.screenDetector),
            std::move(pipeline.preprocessor),
            std::move(pipeline.fsm),
            std::move(pipeline.detector),
            pipeline.shinyRoi,
            pipeline.shinyCheckState,
            pipeline.totalFrames,
            pipeline.targetFps,
            recordPath,
            std::move(pipeline.inputAdapter),
            std::move(pipeline.strategy));
    }

    SH3DSDebugApp::PipelineComponents SH3DSDebugApp::BuildPipeline(const std::string &hardwareConfigPath,
        const std::string &huntConfigPath,
        const std::string &replaySourcePath)
    {
        auto hardwareConfig = Core::LoadHardwareConfig(hardwareConfigPath);
        auto unifiedConfig = Core::LoadUnifiedHuntConfig(huntConfigPath);

        LOG_INFO("SH-3DS Debug GUI");
        LOG_INFO("Hunt: {} (target: {})", unifiedConfig.huntName, unifiedConfig.targetPokemon);

        PipelineComponents pipeline;

        // Create frame source — three-way dispatch
        if (!replaySourcePath.empty())
        {
            std::filesystem::path sourcePath(replaySourcePath);
            LOG_INFO("Mode: Replay ({})", replaySourcePath);

            if (std::filesystem::is_directory(sourcePath))
            {
                auto fileSource =
                    std::make_unique<Capture::FileFrameSource>(sourcePath, hardwareConfig.orchestrator.targetFps);
                fileSource->Open();
                pipeline.totalFrames = fileSource->GetFrameCount();
                pipeline.seeker = std::shared_ptr<Capture::FrameSeeker>(fileSource.get());
                LOG_INFO("Source: directory ({} frames)", pipeline.totalFrames);
                pipeline.source = std::move(fileSource);
            }
            else
            {
                auto videoSource =
                    std::make_unique<Capture::VideoFrameSource>(sourcePath, hardwareConfig.orchestrator.targetFps);
                videoSource->Open();
                pipeline.totalFrames = videoSource->GetFrameCount();
                pipeline.seeker = std::shared_ptr<Capture::FrameSeeker>(videoSource.get());
                LOG_INFO("Source: video ({} frames)", pipeline.totalFrames);
                pipeline.source = std::move(videoSource);
            }
        }
        else if (hardwareConfig.camera.type == "mjpeg")
        {
            LOG_INFO("Mode: LIVE (MJPEG) uri={}", hardwareConfig.camera.uri);
            pipeline.source = Capture::MjpegFrameSource::CreateMjpegFrameSource(hardwareConfig.camera);
            pipeline.seeker = nullptr; // live streams are not seekable
            // TODO(usb-camera): type == "usb" → capture.open(std::stoi(uri))
        }
        else
        {
            LOG_ERROR("Unknown camera type: {} — set camera.type to \"mjpeg\" or provide --replay",
                hardwareConfig.camera.type);
            throw std::runtime_error("Unknown camera type: " + hardwareConfig.camera.type);
        }

        // Create screen detector for automatic corner detection
        pipeline.screenDetector = Capture::ScreenDetector::CreateScreenDetector();

        // Create preprocessor with optional bottom screen (corners set by ScreenDetector)
        pipeline.preprocessor = std::make_unique<Capture::FramePreprocessor>(
            hardwareConfig.screenCalibration, unifiedConfig.rois, hardwareConfig.bottomScreenCalibration);

        // Create FSM
        // TODO(hunt-profile-dispatch): Currently only XY Starter SR is supported. When multi-profile
        // support is needed, add a `hunt_profile` key to the unified hunt YAML and dispatch here via
        // a lookup table (e.g. "xy_starter_sr" -> HuntProfiles::CreateXYStarterSR).
        pipeline.fsm = FSM::HuntProfiles::CreateXYStarterSR(unifiedConfig.fsmParams);

        // Create detector
        if (!unifiedConfig.shinyDetector.method.empty())
        {
            pipeline.detector = Vision::DominantColorDetector::CreateDominantColorDetector(
                unifiedConfig.shinyDetector, unifiedConfig.huntId);
            pipeline.shinyRoi = unifiedConfig.shinyDetector.roi;
            pipeline.shinyCheckState = unifiedConfig.shinyCheckState;
        }

        pipeline.targetFps = static_cast<float>(hardwareConfig.orchestrator.targetFps);

        // Create hunt strategy (live mode only — replay has no automation)
        if (replaySourcePath.empty())
        {
            pipeline.strategy = std::make_unique<Strategy::SoftResetStrategy>(Core::ToHuntConfig(unifiedConfig));
        }

        // Create input adapter — dry-run keeps Mock, otherwise connect to real 3DS
        if (hardwareConfig.orchestrator.dryRun)
        {
            LOG_INFO("Dry-run mode: using MockInputAdapter (no real 3DS input)");
            pipeline.inputAdapter = Input::MockInputAdapter::CreateMockInputAdapter();
        }
        else
        {
            pipeline.inputAdapter = Input::Luma3DSInputAdapter::CreateLuma3DSInputAdapter(hardwareConfig.console);
            if (!pipeline.inputAdapter->Connect(hardwareConfig.console.ip, hardwareConfig.console.port))
            {
                LOG_ERROR("Failed to connect to 3DS at {}:{} — check IP and Luma3DS InputRedirection",
                    hardwareConfig.console.ip,
                    hardwareConfig.console.port);
                pipeline.inputAdapter.reset();
            }
            else
            {
                LOG_INFO("Connected to 3DS: {}", pipeline.inputAdapter->Describe());
            }
        }

        return pipeline;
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
