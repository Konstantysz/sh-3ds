#pragma once

#include "Constants.h"

#include <opencv2/core.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace SH3DS::Core
{

    /**
     * @brief Camera source configuration.
     */
    struct CameraConfig
    {
        std::string type = "mjpeg"; ///< Type of camera: "mjpeg" for MJPEG stream, "usb" for USB camera
        std::string uri; ///< URI for MJPEG stream (e.g., "http://[IP_ADDRESS]/stream") or device index for USB camera
        int reconnectDelayMs = 2000;   ///< Delay between reconnection attempts in milliseconds
        int maxReconnectAttempts = 10; ///< Maximum number of reconnection attempts
        int grabTimeoutMs = 5000;      ///< Timeout for grabbing a frame in milliseconds
        int rotationDegrees = 0;       ///< Clockwise rotation applied to each frame: 0, 90, 180 or 270
    };

    /**
     * @brief 3DS console connection configuration.
     */
    struct ConsoleConfig
    {
        std::string type =
            "luma3ds";  ///< Type of console connection: "luma3ds" for Luma3DS remote play, "citra" for Citra emulator
        std::string ip; ///< IP address of the 3DS console or emulator
        uint16_t port = 4950;         ///< Port for console connection
        int keepaliveIntervalMs = 50; ///< Interval at which the last command is repeated, in milliseconds
    };

    /**
     * @brief Screen calibration (fixed corners for perspective warp).
     */
    struct ScreenCalibrationConfig
    {
        std::array<cv::Point2f, 4> corners = {}; ///< Four corners of the screen in source image coordinates
                                                 ///< (TL, TR, BR, BL). Defaults to all-zero; populated at
                                                 ///< runtime by ScreenDetector auto-calibration.
        int targetWidth = kTopScreenWidth;       ///< Target width for warped image
        int targetHeight = kTopScreenHeight;     ///< Target height for warped image
    };

    /**
     * @brief What to do when the bot stops and needs the user.
     */
    struct AlertConfig
    {
        bool consoleBeep = true;    ///< Play a sound in a loop until the user silences it.
        bool saveScreenshot = true; ///< Save the raw camera frame (both screens) to screenshots/.
    };

    /**
     * @brief Recovery policy for a stuck FSM state.
     */
    struct RecoveryPolicy
    {
        int maxRetries = 5;      ///< Forced soft resets without a completed encounter before the bot aborts
        std::string resumeState; ///< FSM state after a forced soft reset (empty = initial state)
        int settleMs = 2000;     ///< Time after the forced soft reset during which the FSM ignores frames
        std::vector<std::string> noResetStates; ///< Stuck in these states: stop, because a reset can lose a shiny
    };

    /**
     * @brief 3DS screen selector.
     */
    enum class Screen
    {
        Top,
        Bottom,
    };

    /**
     * @brief Orchestrator runtime configuration.
     */
    struct OrchestratorConfig
    {
        // From hardware.yaml
        double targetFps = 12.0;       ///< Replay and recording FPS
        int cameraStallTimeoutS = 60;  ///< Stop the automation after this time without a camera frame
        bool dryRun = false;           ///< Track the game but send no input and save no statistics
        std::string logLevel = "info"; ///< Log level
        std::string logFile;           ///< Path to log file (empty = console only)
        int logRotationMb = 50;        ///< Log rotation size in megabytes
        int logMaxFiles = 5;           ///< Maximum number of log files

        // From the hunt config
        std::string shinyRoi = "pokemon_sprite"; ///< ROI name used for shiny detection
        Screen shinyScreen = Screen::Top;        ///< Screen that shows the Pokemon
        std::string shinyCheckState;             ///< FSM state in which the detector runs (empty = always)
        AlertConfig alert;                       ///< Alert settings
        RecoveryPolicy recovery;                 ///< Watchdog recovery settings
        std::string statisticsPath;              ///< Hunt statistics file (empty = do not save)
    };

    /**
     * @brief Top-level hardware configuration (loaded from hardware.yaml).
     */
    struct HardwareConfig
    {
        CameraConfig camera;                                            ///< Camera configuration
        ConsoleConfig console;                                          ///< Console configuration
        ScreenCalibrationConfig screenCalibration;                      ///< Top screen calibration
        std::optional<ScreenCalibrationConfig> bottomScreenCalibration; ///< Bottom screen calibration (optional)
        OrchestratorConfig orchestrator;                                ///< Orchestrator configuration
    };

    /**
     * @brief ROI definition (normalized coordinates 0.0 - 1.0).
     */
    struct RoiDefinition
    {
        std::string name; ///< Name of the ROI
        double x = 0.0;   ///< X coordinate of the top-left corner (normalized 0.0 - 1.0)
        double y = 0.0;   ///< Y coordinate of the top-left corner (normalized 0.0 - 1.0)
        double w = 0.0;   ///< Width of the ROI (normalized 0.0 - 1.0)
        double h = 0.0;   ///< Height of the ROI (normalized 0.0 - 1.0)
    };

    /**
     * @brief Single input action in a hunt strategy.
     */
    struct InputAction
    {
        std::vector<std::string> buttons; ///< List of buttons to press together
        int holdMs = 120;                 ///< Hold time in milliseconds
        int waitAfterMs = 200;            ///< Pause between the release and the next action in milliseconds
        bool repeat = false;              ///< The sequence restarts at its first repeat action
        int waitMs = 0;                   ///< For an action without input: time in state to wait for, in milliseconds
        bool touch = false;               ///< Whether to touch the screen instead of pressing buttons
        float touchX = 0.0f;              ///< Touch X coordinate (normalized 0.0-1.0 of bottom screen width)
        float touchY = 0.0f;              ///< Touch Y coordinate (normalized 0.0-1.0 of bottom screen height)
    };

    /**
     * @brief Shiny detector configuration (dominant color method).
     */
    struct DetectionMethodConfig
    {
        std::string method;                 ///< Detection method: "dominant_color"
        std::string roi;                    ///< ROI name to run detection on
        Screen screen = Screen::Top;        ///< Screen that contains the ROI
        cv::Scalar normalHsvLower;          ///< Lower HSV bounds for normal detection
        cv::Scalar normalHsvUpper;          ///< Upper HSV bounds for normal detection
        cv::Scalar shinyHsvLower;           ///< Lower HSV bounds for shiny detection
        cv::Scalar shinyHsvUpper;           ///< Upper HSV bounds for shiny detection
        double shinyRatioThreshold = 0.12;  ///< Threshold for shiny detection
        double normalRatioThreshold = 0.12; ///< Threshold for normal detection
    };

    /**
     * @brief The part of the hunt configuration that SoftResetStrategy needs.
     */
    struct HuntConfig
    {
        std::string huntId;                                      ///< Unique identifier for the hunt
        std::string targetPokemon;                               ///< Target Pokémon for the hunt
        std::map<std::string, std::vector<InputAction>> actions; ///< Map of actions to perform
        std::string shinyCheckState;                             ///< State to check for shiny
        int shinyCheckFrames = 15;                               ///< Consecutive equal verdicts that confirm a result
        int shinyCheckDelayMs = 1500;                            ///< Delay before checking for shiny
        int shinyCheckTimeoutMs = 8000;                          ///< Time for a confirmed verdict after the delay
        RecoveryPolicy onStuck;                                  ///< Recovery policy for stuck state
    };

    /**
     * @brief Screen mode for state detection input.
     */
    enum class ScreenMode
    {
        Single, ///< Single-screen device/config (exactly one ROI block per state)
        Dual,   ///< Dual-screen device/config (top and/or bottom ROI blocks per state)
    };

    /**
     * @brief Detection parameters for a single ROI block (top or bottom).
     */
    struct RoiDetectionParams
    {
        std::string roi;            ///< ROI name to analyze
        std::string method;         ///< Detection method: "color_histogram", "pixel_ratio", "template_match"
        cv::Scalar hsvLower;        ///< Lower HSV bounds
        cv::Scalar hsvUpper;        ///< Upper HSV bounds
        double pixelRatioMin = 0.0; ///< Minimum pixel ratio
        double pixelRatioMax = 1.0; ///< Maximum pixel ratio
        double threshold = 0.7;     ///< Confidence threshold
        std::string templatePath;   ///< Path to template image (for template_match)
    };

    /**
     * @brief Per-state detection parameters loaded from YAML for tuning.
     */
    struct StateDetectionParams
    {
        std::optional<RoiDetectionParams> top;    ///< Optional top-screen ROI detection block
        std::optional<RoiDetectionParams> bottom; ///< Optional bottom-screen ROI detection block
    };

    /**
     * @brief Detection parameters for a complete hunt, keyed by state ID.
     */
    struct HuntDetectionParams
    {
        ScreenMode screenMode = ScreenMode::Single;              ///< Device/config screen mode
        std::map<std::string, StateDetectionParams> stateParams; ///< Detection params per state
        int debounceFrames = 3;                                  ///< Frame debounce count
    };

    /**
     * @brief All configuration needed to run a single hunt, loaded from one YAML file.
     *
     * The state graph itself (states, transitions, time limits) is C++ code in FSM::HuntProfiles.
     * Hardware (camera, console, screen warp) stays in hardware.yaml.
     */
    struct UnifiedHuntConfig
    {
        // Identity
        std::string huntId;                         ///< Unique identifier for this hunt config
        std::string huntName;                       ///< Human-readable name
        std::string targetPokemon;                  ///< Target Pokémon
        ScreenMode screenMode = ScreenMode::Single; ///< Single vs dual-screen detection mode

        // ROIs (fed to FramePreprocessor)
        std::vector<RoiDefinition> rois; ///< Named regions of interest

        // FSM detection params (fed to HuntProfiles factory)
        HuntDetectionParams fsmParams; ///< Per-state HSV/threshold params + debounce

        // Shiny detector params
        DetectionMethodConfig shinyDetector; ///< Dominant-color detector config

        // Input actions per state
        std::map<std::string, std::vector<InputAction>> actions; ///< Buttons to press on each state

        // Hunt behaviour
        std::string shinyCheckState;    ///< State that triggers shiny detection
        int shinyCheckFrames = 15;      ///< Consecutive equal verdicts that confirm a result
        int shinyCheckDelayMs = 1500;   ///< Delay before sampling
        int shinyCheckTimeoutMs = 8000; ///< Time for a confirmed verdict after the delay
        AlertConfig alert;              ///< Alert settings
        RecoveryPolicy onStuck;         ///< Stuck-state recovery policy
    };

    /**
     * @brief Load hardware configuration from YAML file.
     * @param path Path to the hardware configuration file.
     * @return Hardware configuration.
     */
    HardwareConfig LoadHardwareConfig(const std::string &path);

    /**
     * @brief Load a unified hunt configuration from a single YAML file.
     * @param path Path to the hunt config file.
     * @return Unified hunt configuration.
     * @throws std::runtime_error if the file is invalid or refers to an unknown state, ROI or method.
     */
    UnifiedHuntConfig LoadUnifiedHuntConfig(const std::string &path);

    /**
     * @brief Extract a HuntConfig from a UnifiedHuntConfig (for SoftResetStrategy compatibility).
     * @param unified Source unified config.
     * @return HuntConfig with actions, recovery policy, and behaviour fields populated.
     */
    HuntConfig ToHuntConfig(const UnifiedHuntConfig &unified);

} // namespace SH3DS::Core
