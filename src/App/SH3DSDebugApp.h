#pragma once

#include "Capture/FrameSeeker.h"
#include "Capture/FrameSource.h"
#include "Kappa/Application.h"
#include "Pipeline/Orchestrator.h"

#include <memory>
#include <string>

namespace SH3DS::App
{
    /**
     * @brief Application with ImGui GUI for the live bot and for offline replay.
     */
    class SH3DSDebugApp : public Kappa::Application
    {
    public:
        /**
         * @brief Constructs the application.
         * @param hardwareConfigPath Path to hardware config YAML.
         * @param huntConfigPath Path to unified hunt config YAML.
         * @param replaySourcePath Path to replay source (directory or video file). Empty = live camera.
         * @param recordPath Output path for recording live frames. Empty = no recording.
         */
        SH3DSDebugApp(const std::string &hardwareConfigPath,
            const std::string &huntConfigPath,
            const std::string &replaySourcePath,
            const std::string &recordPath = "");

    private:
        /**
         * @brief Components built before GUI initialization.
         */
        struct PipelineComponents
        {
            std::shared_ptr<Capture::FrameSource> source;         ///< Open frame source
            std::shared_ptr<Capture::FrameSeeker> seeker;         ///< Seek interface of source; nullptr = live
            std::unique_ptr<Pipeline::Orchestrator> orchestrator; ///< The bot
            size_t totalFrames = 0;                               ///< Total frames in source
            float targetFps = 12.0f;                              ///< Target playback FPS
        };

        /**
         * @brief Loads configs and creates all pipeline components.
         * @param hardwareConfigPath Path to hardware config YAML.
         * @param huntConfigPath Path to unified hunt config YAML.
         * @param replaySourcePath Path to replay source (directory or video file).
         *        When empty, dispatches on hardware.yaml camera.type for live sources.
         * @return Assembled components. seeker == nullptr signals live mode.
         * @throws std::runtime_error if a config is invalid or if the source or the 3DS address cannot be opened.
         */
        static PipelineComponents BuildPipeline(const std::string &hardwareConfigPath,
            const std::string &huntConfigPath,
            const std::string &replaySourcePath);

        /**
         * @brief Applies the log level and adds the rotating log file.
         * @param config Orchestrator section of the hardware config.
         */
        static void ConfigureLogging(const Core::OrchestratorConfig &config);

        /**
         * @brief Returns the application specification.
         * @return Application specification.
         */
        static Kappa::ApplicationSpecification GetSpec();
    };
} // namespace SH3DS::App
