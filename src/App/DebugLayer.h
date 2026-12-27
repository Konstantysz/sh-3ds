#pragma once

#include "Capture/FrameSeeker.h"
#include "Capture/FrameSource.h"
#include "Core/Constants.h"
#include "Core/Types.h"
#include "Kappa/Layer.h"
#include "Pipeline/Orchestrator.h"
#include "PlaybackController.h"

#include <opencv2/videoio.hpp>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

// clang-format off
#include <glad/glad.h>
#include <GLFW/glfw3.h>
// clang-format on

namespace SH3DS::App
{
    /**
     * @brief ImGui GUI layer: feeds frames to the Orchestrator and shows what it sees.
     *
     * Contains no bot logic. All hunt behaviour is in Pipeline::Orchestrator.
     */
    class DebugLayer : public Kappa::Layer
    {
    public:
        /**
         * @brief Constructs the debug layer.
         * @param window GLFW window handle for ImGui initialization.
         * @param source Open frame source.
         * @param seeker Seek interface of the same source — nullptr signals live (non-seekable) mode.
         * @param orchestrator The bot.
         * @param totalFrames Total number of frames in replay source (0 for live).
         * @param targetFps Target playback FPS.
         * @param recordPath Output path for recording live frames (e.g. "rec.avi"). Empty = no recording.
         */
        DebugLayer(GLFWwindow *window,
            std::shared_ptr<Capture::FrameSource> source,
            std::shared_ptr<Capture::FrameSeeker> seeker,
            std::unique_ptr<Pipeline::Orchestrator> orchestrator,
            size_t totalFrames,
            float targetFps,
            std::string recordPath = "");

        ~DebugLayer() override;

        void OnUpdate(float deltaTime) override;

        void OnRender() override;

    private:
        /**
         * @brief Records the frame if requested, passes it to the Orchestrator and updates the textures.
         * @param frame Frame to process.
         */
        void ProcessFrame(const Core::Frame &frame);

        /**
         * @brief Seeks to the playback controller's current index, grabs, and processes (replay only).
         */
        void GrabCurrentReplayFrame();

        /**
         * @brief Starts the background capture thread (live mode only).
         */
        void StartCaptureThread();

        /**
         * @brief Renders an image panel with ImGui::Image.
         * @param title Panel title.
         * @param textureId OpenGL texture ID.
         * @param width Image width.
         * @param height Image height.
         */
        void RenderImagePanel(const char *title, GLuint textureId, int width, int height);

        /**
         * @brief Renders the FSM state info panel.
         */
        void RenderStatePanel();

        /**
         * @brief Renders the Start/Stop button, the stop reason, the alarm button and the statistics.
         */
        void RenderAutomationControls();

        /**
         * @brief Renders the playback controls bar (scrubber in replay mode, LIVE badge in live mode).
         */
        void RenderPlaybackControls();

        std::shared_ptr<Capture::FrameSource> source;         ///< Frame source (streaming)
        std::shared_ptr<Capture::FrameSeeker> seeker;         ///< Seek interface of source; nullptr = live
        std::unique_ptr<Pipeline::Orchestrator> orchestrator; ///< The bot
        Pipeline::PipelineView view;                          ///< Result of the last processed frame

        // Playback (replay mode)
        PlaybackController playback; ///< Playback state controller

        // Live mode
        bool isLiveSource = false;                 ///< True when seeker == nullptr (live camera)
        std::thread captureThread;                 ///< Background capture thread (live only)
        std::atomic<bool> captureRunning{ false }; ///< Signals capture thread to stop
        std::mutex latestFrameMutex;               ///< Guards latestFrame
        std::optional<Core::Frame> latestFrame;    ///< Latest frame from capture thread; single-slot — older frames are
                                                   ///< dropped if render thread hasn't consumed them yet
        std::atomic<size_t> totalFramesGrabbed{ 0 };       ///< Monotonically increasing grab counter
        float liveGrabFps = 0.0f;                          ///< Estimated grab FPS (render thread)
        std::chrono::steady_clock::time_point lastFpsTime; ///< Timestamp for FPS estimation
        size_t lastFpsCount = 0;                           ///< totalFramesGrabbed at last FPS sample

        // OpenGL textures
        GLuint rawFrameTexture = 0;     ///< Texture for raw camera frame
        GLuint topScreenTexture = 0;    ///< Texture for warped top screen
        GLuint bottomScreenTexture = 0; ///< Texture for warped bottom screen

        // Display options
        bool applyColorImprovementToDisplay = false; ///< Whether to color-correct the displayed bottom screen
        size_t lastProcessedFrame = SIZE_MAX;        ///< Last processed frame index (replay only)

        // Recording (live mode only)
        std::string recordPath;      ///< Output file path; empty = no recording
        cv::VideoWriter videoWriter; ///< Writes raw frames to file
        bool isRecording = false;    ///< True once VideoWriter is open

        // Frame dimensions (for display)
        int rawWidth = 0;                             ///< Raw frame width
        int rawHeight = 0;                            ///< Raw frame height
        int topWidth = Core::kTopScreenWidth;         ///< Top screen width
        int topHeight = Core::kTopScreenHeight;       ///< Top screen height
        int bottomWidth = Core::kBottomScreenWidth;   ///< Bottom screen width
        int bottomHeight = Core::kBottomScreenHeight; ///< Bottom screen height
    };
} // namespace SH3DS::App
