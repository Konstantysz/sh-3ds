#include "DebugLayer.h"

#include "Kappa/Logger.h"
#include "TextureUploader.h"
#include "Vision/ColorImprovement.h"

#include <imgui.h>
#include <imgui_impl_glfw.h>

#include <imgui_impl_opengl3.h>

namespace SH3DS::App
{
    DebugLayer::DebugLayer(GLFWwindow *window,
        std::shared_ptr<Capture::FrameSource> source,
        std::shared_ptr<Capture::FrameSeeker> seeker,
        std::unique_ptr<Pipeline::Orchestrator> orchestrator,
        size_t totalFrames,
        float targetFps,
        std::string recordPath)
        : source(std::move(source)),
          seeker(seeker),
          orchestrator(std::move(orchestrator)),
          playback(totalFrames, targetFps),
          isLiveSource(seeker == nullptr),
          recordPath(std::move(recordPath))
    {
        // Initialize ImGui
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO &io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.IniFilename = "imgui_sh3ds.ini";

        ImGui::StyleColorsDark();

        ImGui_ImplGlfw_InitForOpenGL(window, true);
        ImGui_ImplOpenGL3_Init("#version 430");

        // Create textures
        rawFrameTexture = TextureUploader::CreateTexture();
        topScreenTexture = TextureUploader::CreateTexture();
        bottomScreenTexture = TextureUploader::CreateTexture();

        if (isLiveSource)
        {
            lastFpsTime = std::chrono::steady_clock::now();
            StartCaptureThread();
            LOG_INFO("DebugLayer initialized (LIVE mode, {:.1f} FPS target)", static_cast<double>(targetFps));
        }
        else
        {
            GrabCurrentReplayFrame();
            LOG_INFO("DebugLayer initialized ({} frames, {:.1f} FPS)", totalFrames, static_cast<double>(targetFps));
        }
    }

    DebugLayer::~DebugLayer()
    {
        // Release the 3DS buttons before anything that can block or fail
        orchestrator.reset();

        // The capture thread can end on its own after a lost camera, so always join it
        captureRunning = false;
        if (captureThread.joinable())
        {
            captureThread.join();
        }

        if (isRecording)
        {
            videoWriter.release();
            LOG_INFO("Recording saved to {}", recordPath);
        }

        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();

        if (rawFrameTexture != 0)
        {
            glDeleteTextures(1, &rawFrameTexture);
        }
        if (topScreenTexture != 0)
        {
            glDeleteTextures(1, &topScreenTexture);
        }
        if (bottomScreenTexture != 0)
        {
            glDeleteTextures(1, &bottomScreenTexture);
        }
    }

    void DebugLayer::OnUpdate(float deltaTime)
    {
        orchestrator->Poll();

        if (isLiveSource)
        {
            std::optional<Core::Frame> frame;
            {
                std::lock_guard<std::mutex> lock(latestFrameMutex);
                frame = std::move(latestFrame);
                latestFrame = std::nullopt;
            }

            if (frame)
            {
                ProcessFrame(*frame);
            }

            // Update FPS estimate once per second
            auto now = std::chrono::steady_clock::now();
            double elapsed = std::chrono::duration<double>(now - lastFpsTime).count();
            if (elapsed >= 1.0)
            {
                size_t grabbed = totalFramesGrabbed.load();
                liveGrabFps = static_cast<float>(static_cast<double>(grabbed - lastFpsCount) / elapsed);
                lastFpsCount = grabbed;
                lastFpsTime = now;
            }

            return;
        }

        bool advanced = playback.Update(deltaTime);
        if (advanced)
        {
            GrabCurrentReplayFrame();
        }
    }

    void DebugLayer::OnRender()
    {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        // Clear background
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        // Full-viewport dockspace
        ImGuiViewport *viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(viewport->Size);
        ImGui::SetNextWindowViewport(viewport->ID);

        ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar
                                       | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize
                                       | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus
                                       | ImGuiWindowFlags_NoNavFocus;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::Begin("DockSpace", nullptr, windowFlags);
        ImGui::PopStyleVar(3);

        ImGuiID dockspaceId = ImGui::GetID("SH3DSDockSpace");
        ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_PassthruCentralNode);

        ImGui::End();

        // Image panels
        RenderImagePanel("Raw Camera", rawFrameTexture, rawWidth, rawHeight);
        RenderImagePanel("Top Screen", topScreenTexture, topWidth, topHeight);
        RenderImagePanel("Bottom Screen", bottomScreenTexture, bottomWidth, bottomHeight);

        // State info panel
        RenderStatePanel();

        // Playback controls
        RenderPlaybackControls();

        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }

    void DebugLayer::ProcessFrame(const Core::Frame &frame)
    {
        rawWidth = frame.image.cols;
        rawHeight = frame.image.rows;

        // Lazy-init recorder on first live frame
        if (!recordPath.empty() && isLiveSource && !isRecording)
        {
            videoWriter.open(recordPath,
                cv::VideoWriter::fourcc('M', 'J', 'P', 'G'),
                static_cast<double>(playback.GetTargetFps()),
                cv::Size(rawWidth, rawHeight));
            if (videoWriter.isOpened())
            {
                isRecording = true;
                LOG_INFO("Recording live stream to {}", recordPath);
            }
            else
            {
                LOG_ERROR("Failed to open VideoWriter at {}", recordPath);
                recordPath.clear(); // don't retry
            }
        }

        if (isRecording)
        {
            videoWriter.write(frame.image);
        }

        TextureUploader::Upload(frame.image, rawFrameTexture);

        view = orchestrator->ProcessFrame(frame);

        if (!view.warpedTop.empty())
        {
            topWidth = view.warpedTop.cols;
            topHeight = view.warpedTop.rows;
            TextureUploader::Upload(view.warpedTop, topScreenTexture);
        }
        if (!view.warpedBottom.empty())
        {
            bottomWidth = view.warpedBottom.cols;
            bottomHeight = view.warpedBottom.rows;
            TextureUploader::Upload(
                applyColorImprovementToDisplay ? Vision::ImproveFrameColors(view.warpedBottom) : view.warpedBottom,
                bottomScreenTexture);
        }
    }

    void DebugLayer::GrabCurrentReplayFrame()
    {
        size_t frameIndex = playback.GetCurrentFrameIndex();
        if (frameIndex == lastProcessedFrame)
        {
            return;
        }

        seeker->Seek(frameIndex);

        auto frame = source->Grab();
        if (!frame)
        {
            return;
        }

        ProcessFrame(*frame);
        lastProcessedFrame = frameIndex;
    }

    void DebugLayer::StartCaptureThread()
    {
        captureRunning = true;
        captureThread = std::thread([this]() {
            while (captureRunning)
            {
                auto frame = source->Grab();
                if (frame)
                {
                    {
                        std::lock_guard<std::mutex> lock(latestFrameMutex);
                        latestFrame = std::move(frame);
                    }
                    ++totalFramesGrabbed;
                }
                else if (!source->IsOpen())
                {
                    // Source permanently closed (exhausted reconnects) — exit capture thread
                    LOG_WARN("DebugLayer: frame source closed, stopping capture thread");
                    captureRunning = false;
                    break;
                }
                else
                {
                    // Transient failure — avoid busy-spin
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
            }
        });
    }

    void DebugLayer::RenderImagePanel(const char *title, GLuint textureId, int width, int height)
    {
        ImGui::Begin(title);

        if (textureId != 0 && width > 0 && height > 0)
        {
            ImVec2 availSize = ImGui::GetContentRegionAvail();
            float aspect = static_cast<float>(width) / static_cast<float>(height);
            float displayWidth = availSize.x;
            float displayHeight = displayWidth / aspect;

            if (displayHeight > availSize.y)
            {
                displayHeight = availSize.y;
                displayWidth = displayHeight * aspect;
            }

            ImGui::Image(static_cast<ImTextureID>(textureId), ImVec2(displayWidth, displayHeight));
        }
        else
        {
            ImGui::TextDisabled("No image");
        }

        ImGui::End();
    }

    void DebugLayer::RenderStatePanel()
    {
        ImGui::Begin("State Info");

        if (isLiveSource)
        {
            ImGui::Text("Frames: %zu", totalFramesGrabbed.load());
        }
        else
        {
            ImGui::Text("Frame: %zu / %zu", playback.GetCurrentFrameIndex() + 1, playback.GetTotalFrames());
        }

        ImGui::Separator();

        if (ImGui::Checkbox("Color Correction (display)", &applyColorImprovementToDisplay))
        {
            lastProcessedFrame = SIZE_MAX; // force re-process with new setting
        }

        ImGui::Separator();

        if (ImGui::Button("Detect screens again"))
        {
            orchestrator->RecalibrateScreens();
        }

        ImGui::Separator();

        ImGui::Text("FSM State: %s", view.state.c_str());
        ImGui::Text("Time in State: %.1f s", static_cast<double>(view.timeInState.count()) / 1000.0);

        ImGui::Separator();

        if (const auto &currentShinyResult = view.shinyResult)
        {
            const char *verdictStr = "Unknown";
            ImVec4 color(1.0f, 1.0f, 1.0f, 1.0f);

            switch (currentShinyResult->verdict)
            {
            case Core::ShinyVerdict::Shiny:
                verdictStr = "SHINY!";
                color = ImVec4(1.0f, 0.84f, 0.0f, 1.0f);
                break;
            case Core::ShinyVerdict::NotShiny:
                verdictStr = "Not Shiny";
                color = ImVec4(0.5f, 0.5f, 0.5f, 1.0f);
                break;
            case Core::ShinyVerdict::Uncertain:
                verdictStr = "Uncertain";
                color = ImVec4(1.0f, 0.5f, 0.0f, 1.0f);
                break;
            }

            ImGui::TextColored(color, "Verdict: %s", verdictStr);
            ImGui::Text("Confidence: %.2f%%", currentShinyResult->confidence * 100.0);
            ImGui::Text("Method: %s", currentShinyResult->method.c_str());

            if (!currentShinyResult->details.empty())
            {
                ImGui::TextWrapped("Details: %s", currentShinyResult->details.c_str());
            }
        }
        else
        {
            ImGui::TextDisabled("No detection result");
        }

        ImGui::Separator();

        RenderAutomationControls();

        ImGui::End();
    }

    void DebugLayer::RenderAutomationControls()
    {
        if (!orchestrator->StopReason().empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.84f, 0.0f, 1.0f));
            ImGui::TextWrapped("%s", orchestrator->StopReason().c_str());
            ImGui::PopStyleColor();
        }
        if (orchestrator->IsAlarmActive() && ImGui::Button("Silence alarm"))
        {
            orchestrator->SilenceAlarm();
        }

        if (!orchestrator->CanAutomate())
        {
            ImGui::BeginDisabled();
            ImGui::Button("Automation");
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            {
                ImGui::SetTooltip("Automation requires live mode");
            }
        }
        else if (orchestrator->IsAutomationRunning())
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.7f, 0.2f, 0.2f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.8f, 0.3f, 0.3f, 1.0f));
            if (ImGui::Button("[] Stop"))
            {
                orchestrator->StopAutomation();
            }
            ImGui::PopStyleColor(2);
        }
        else
        {
            // After an automatic stop, a Pokemon that needs the user can be on the screen. Ask before it is lost.
            const bool needsConfirmation = !orchestrator->StopReason().empty();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.7f, 0.2f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.3f, 0.8f, 0.3f, 1.0f));
            if (ImGui::Button(">> Start"))
            {
                if (needsConfirmation)
                {
                    ImGui::OpenPopup("Continue the hunt?");
                }
                else
                {
                    orchestrator->StartAutomation();
                }
            }
            ImGui::PopStyleColor(2);
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("Go to the title screen or the CONTINUE screen first");
            }

            if (ImGui::BeginPopupModal("Continue the hunt?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::TextUnformatted("The bot resets the game. The Pokemon on the screen is lost.");
                if (ImGui::Button("Reset and continue"))
                {
                    orchestrator->StartAutomation();
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel"))
                {
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }
        }

        const auto stats = orchestrator->Stats();
        const auto seconds = static_cast<unsigned long long>(stats.huntSeconds);
        ImGui::Separator();
        ImGui::Text("Encounters: %llu", static_cast<unsigned long long>(stats.encounters));
        ImGui::Text("Shinies: %llu", static_cast<unsigned long long>(stats.shiniesFound));
        ImGui::Text("Hunt time: %llu:%02llu:%02llu", seconds / 3600, (seconds / 60) % 60, seconds % 60);
        if (stats.encounters > 0 && stats.huntSeconds > 0.0)
        {
            const double secondsPerEncounter = stats.huntSeconds / static_cast<double>(stats.encounters);
            ImGui::Text(
                "Average: %.0f s per encounter, %.1f per hour", secondsPerEncounter, 3600.0 / secondsPerEncounter);
        }
        ImGui::Text("Uncertain checks: %llu", static_cast<unsigned long long>(stats.uncertainChecks));
        ImGui::Text("Forced resets: %llu", static_cast<unsigned long long>(stats.watchdogRecoveries));
    }

    void DebugLayer::RenderPlaybackControls()
    {
        ImGui::Begin("Playback");

        if (isLiveSource)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), "● LIVE");
            ImGui::SameLine();
            ImGui::Text("  %.1f fps | %zu frames", static_cast<double>(liveGrabFps), totalFramesGrabbed.load());
            ImGui::End();
            return;
        }

        // Transport buttons
        if (ImGui::Button("<<"))
        {
            playback.StepBackward();
            GrabCurrentReplayFrame();
        }
        ImGui::SameLine();

        if (playback.IsPlaying())
        {
            if (ImGui::Button("Pause"))
            {
                playback.Pause();
            }
        }
        else
        {
            if (ImGui::Button("Play"))
            {
                playback.Play();
            }
        }
        ImGui::SameLine();

        if (ImGui::Button(">>"))
        {
            playback.StepForward();
            GrabCurrentReplayFrame();
        }

        // Frame scrubber
        int frameIdx = static_cast<int>(playback.GetCurrentFrameIndex());
        int maxFrame = static_cast<int>(playback.GetTotalFrames()) - 1;
        if (maxFrame < 0)
        {
            maxFrame = 0;
        }

        ImGui::SetNextItemWidth(-1);
        if (ImGui::SliderInt("##frame", &frameIdx, 0, maxFrame, "Frame %d"))
        {
            playback.SetFrameIndex(static_cast<size_t>(frameIdx));
            GrabCurrentReplayFrame();
        }

        // Speed control
        float speed = playback.GetPlaybackSpeed();
        ImGui::SetNextItemWidth(200);
        if (ImGui::SliderFloat("Speed", &speed, 0.1f, 4.0f, "%.1fx"))
        {
            playback.SetPlaybackSpeed(speed);
        }
        ImGui::SameLine();
        ImGui::Text("FPS: %.1f", static_cast<double>(playback.GetTargetFps() * speed));

        ImGui::End();
    }

} // namespace SH3DS::App
