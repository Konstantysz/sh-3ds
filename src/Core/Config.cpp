#include "Config.h"

#include "Kappa/Logger.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>

namespace SH3DS::Core
{
    namespace
    {
        std::string ToLower(std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
                return static_cast<char>(std::tolower(ch));
            });
            return value;
        }

        ScreenMode ParseScreenMode(const YAML::Node &node, const std::string &context)
        {
            if (!node || !node.IsScalar())
            {
                throw std::runtime_error(
                    context + ": missing required scalar 'screen_mode' (expected 'single' or 'dual')");
            }

            const std::string mode = ToLower(node.as<std::string>(""));
            if (mode == "single")
            {
                return ScreenMode::Single;
            }
            if (mode == "dual")
            {
                return ScreenMode::Dual;
            }

            throw std::runtime_error(
                context + ": invalid screen_mode '" + node.as<std::string>("") + "' (expected 'single' or 'dual')");
        }

        cv::Scalar ParseRequiredScalar(const YAML::Node &node, const std::string &fieldPath)
        {
            if (!node || !node.IsSequence() || node.size() < 3)
            {
                throw std::runtime_error(fieldPath + ": expected sequence [h,s,v]");
            }

            return cv::Scalar(node[0].as<double>(0.0),
                node[1].as<double>(0.0),
                node[2].as<double>(0.0),
                node.size() > 3 ? node[3].as<double>(0.0) : 0.0);
        }

        void ValidateRoiDetectionParams(const RoiDetectionParams &params, const std::string &path)
        {
            const std::string method = ToLower(params.method);
            if (method != "color_histogram" && method != "pixel_ratio" && method != "template_match"
                && method != "intensity_event" && method != "always_true")
            {
                throw std::runtime_error(path + ": unknown method '" + params.method + "'");
            }

            if (params.roi.empty())
            {
                throw std::runtime_error(path + ": missing required field 'roi'");
            }

            if (params.threshold <= 0.0 || params.threshold > 1.0)
            {
                throw std::runtime_error(
                    path + ": threshold must be in (0,1], got " + std::to_string(params.threshold));
            }

            if (method == "template_match")
            {
                if (params.templatePath.empty())
                {
                    throw std::runtime_error(path + ": template_match requires non-empty 'template_path'");
                }
            }
            else if (method != "intensity_event" && method != "always_true")
            {
                if (params.pixelRatioMin < 0.0 || params.pixelRatioMin > 1.0 || params.pixelRatioMax < 0.0
                    || params.pixelRatioMax > 1.0)
                {
                    throw std::runtime_error(path + ": pixel_ratio_min/max must be in [0,1]");
                }
                if (params.pixelRatioMin > params.pixelRatioMax)
                {
                    throw std::runtime_error(path + ": pixel_ratio_min cannot exceed pixel_ratio_max");
                }

                for (int ch = 0; ch < 3; ++ch)
                {
                    if (params.hsvLower[ch] > params.hsvUpper[ch])
                    {
                        throw std::runtime_error(path + ": hsv_lower must be <= hsv_upper for each channel");
                    }
                }
            }
        }

        RoiDetectionParams
            ParseRoiDetectionParams(const YAML::Node &node, const std::string &stateId, const std::string &screen)
        {
            if (!node || !node.IsMap())
            {
                throw std::runtime_error("Config: fsm_states." + stateId + "." + screen + " must be a map");
            }

            const std::string path = "Config: fsm_states." + stateId + "." + screen;

            RoiDetectionParams params;
            params.roi = node["roi"].as<std::string>("");
            params.method = ToLower(node["method"].as<std::string>(""));
            params.templatePath = node["template_path"].as<std::string>("");
            params.threshold = node["threshold"].as<double>(0.7);
            params.pixelRatioMin = node["pixel_ratio_min"].as<double>(0.0);
            params.pixelRatioMax = node["pixel_ratio_max"].as<double>(1.0);

            if (params.method == "color_histogram" || params.method == "pixel_ratio")
            {
                if (!node["hsv_lower"] || !node["hsv_upper"])
                {
                    throw std::runtime_error(
                        path + ": method '" + params.method + "' requires both 'hsv_lower' and 'hsv_upper'");
                }
                params.hsvLower = ParseRequiredScalar(node["hsv_lower"], path + ".hsv_lower");
                params.hsvUpper = ParseRequiredScalar(node["hsv_upper"], path + ".hsv_upper");
            }

            ValidateRoiDetectionParams(params, path);
            return params;
        }

        StateDetectionParams
            ParseStateDetectionParams(const YAML::Node &node, const std::string &stateId, ScreenMode screenMode)
        {
            if (!node || !node.IsMap())
            {
                throw std::runtime_error("Config: fsm_states." + stateId + " must be a map");
            }

            if (node["roi"] || node["method"] || node["hsv_lower"] || node["hsv_upper"] || node["pixel_ratio_min"]
                || node["pixel_ratio_max"] || node["threshold"] || node["template_path"] || node["rois"]
                || node["roi_mode"])
            {
                throw std::runtime_error("Config: fsm_states." + stateId
                                         + " uses legacy state-level detection fields. Use 'top'/'bottom' blocks.");
            }

            StateDetectionParams state;
            if (node["top"])
            {
                state.top = ParseRoiDetectionParams(node["top"], stateId, "top");
            }
            if (node["bottom"])
            {
                state.bottom = ParseRoiDetectionParams(node["bottom"], stateId, "bottom");
            }

            const bool hasTop = state.top.has_value();
            const bool hasBottom = state.bottom.has_value();
            if (screenMode == ScreenMode::Single)
            {
                if (hasTop == hasBottom)
                {
                    throw std::runtime_error("Config: fsm_states." + stateId
                                             + " in single mode must define exactly one of 'top' or 'bottom'");
                }
            }
            else
            {
                if (!hasTop && !hasBottom)
                {
                    throw std::runtime_error("Config: fsm_states." + stateId
                                             + " in dual mode must define at least one of 'top' or 'bottom'");
                }
            }

            return state;
        }

        std::map<std::string, std::vector<InputAction>> ParseInputActions(const YAML::Node &actionsNode)
        {
            std::map<std::string, std::vector<InputAction>> result;
            for (auto it = actionsNode.begin(); it != actionsNode.end(); ++it)
            {
                std::string stateName = it->first.as<std::string>();
                std::vector<InputAction> stateActions;
                for (const auto &actionNode : it->second)
                {
                    InputAction action;
                    if (actionNode["buttons"])
                    {
                        for (const auto &btn : actionNode["buttons"])
                        {
                            action.buttons.push_back(btn.as<std::string>());
                        }
                    }
                    action.holdMs = actionNode["hold_ms"].as<int>(120);
                    action.waitAfterMs = actionNode["wait_after_ms"].as<int>(200);
                    action.repeat = actionNode["repeat"].as<bool>(false);
                    action.waitMs = actionNode["wait_ms"].as<int>(0);
                    if (actionNode["touch_x"] || actionNode["touch_y"])
                    {
                        action.touch = true;
                        action.touchX = actionNode["touch_x"].as<float>(0.0f);
                        action.touchY = actionNode["touch_y"].as<float>(0.0f);
                    }

                    const bool touchInRange = action.touchX >= 0.0f && action.touchX <= 1.0f && action.touchY >= 0.0f
                                              && action.touchY <= 1.0f;
                    if (action.holdMs <= 0 || action.waitAfterMs < 0 || action.waitMs < 0 || !touchInRange)
                    {
                        throw std::runtime_error("Config: actions." + stateName
                                                 + ": hold_ms must be > 0, waits must be >= 0, touch must be in [0,1]");
                    }
                    stateActions.push_back(action);
                }
                result[stateName] = stateActions;
            }
            return result;
        }

        DetectionMethodConfig ParseShinyDetector(const YAML::Node &node)
        {
            const std::string path = "Config: shiny_detector";

            DetectionMethodConfig detector;
            detector.method = node["method"].as<std::string>("");
            if (detector.method != "dominant_color")
            {
                throw std::runtime_error(path + ": unknown method '" + detector.method + "'");
            }

            detector.roi = node["roi"].as<std::string>("");
            const std::string screen = ToLower(node["screen"].as<std::string>(""));
            if (screen != "top" && screen != "bottom")
            {
                throw std::runtime_error(path + ".screen: expected 'top' or 'bottom', got '" + screen + "'");
            }
            detector.screen = screen == "top" ? Screen::Top : Screen::Bottom;

            detector.normalHsvLower = ParseRequiredScalar(node["normal_hsv_lower"], path + ".normal_hsv_lower");
            detector.normalHsvUpper = ParseRequiredScalar(node["normal_hsv_upper"], path + ".normal_hsv_upper");
            detector.shinyHsvLower = ParseRequiredScalar(node["shiny_hsv_lower"], path + ".shiny_hsv_lower");
            detector.shinyHsvUpper = ParseRequiredScalar(node["shiny_hsv_upper"], path + ".shiny_hsv_upper");
            detector.shinyRatioThreshold = node["shiny_ratio_threshold"].as<double>(detector.shinyRatioThreshold);
            detector.normalRatioThreshold = node["normal_ratio_threshold"].as<double>(detector.normalRatioThreshold);
            return detector;
        }

        /// A wrong name here would make the bot wait forever or skip the shiny check, so fail at startup.
        void ValidateReferences(const UnifiedHuntConfig &config)
        {
            const auto requireState = [&config](const std::string &state, const std::string &path) {
                if (!state.empty() && !config.fsmParams.stateParams.contains(state))
                {
                    throw std::runtime_error("Config: " + path + ": unknown FSM state '" + state + "'");
                }
            };
            requireState(config.shinyCheckState, "shiny_check_state");
            requireState(config.onStuck.resumeState, "recovery.on_stuck.resume_state");
            for (const auto &[state, stateActions] : config.actions)
            {
                requireState(state, "actions");
            }

            const auto &roi = config.shinyDetector.roi;
            const bool roiKnown = std::any_of(
                config.rois.begin(), config.rois.end(), [&roi](const RoiDefinition &def) { return def.name == roi; });
            if (!config.shinyDetector.method.empty() && !roiKnown)
            {
                throw std::runtime_error("Config: shiny_detector.roi: unknown ROI '" + roi + "'");
            }
        }
    } // namespace

    HardwareConfig LoadHardwareConfig(const std::string &path)
    {
        YAML::Node root;
        try
        {
            root = YAML::LoadFile(path);
        }
        catch (const YAML::Exception &e)
        {
            throw std::runtime_error("Failed to load hardware config: " + std::string(e.what()));
        }

        HardwareConfig config;

        if (auto camera = root["camera"])
        {
            config.camera.type = camera["type"].as<std::string>(config.camera.type);
            config.camera.uri = camera["uri"].as<std::string>("");
            config.camera.reconnectDelayMs = camera["reconnect_delay_ms"].as<int>(config.camera.reconnectDelayMs);
            config.camera.maxReconnectAttempts =
                camera["max_reconnect_attempts"].as<int>(config.camera.maxReconnectAttempts);
            config.camera.grabTimeoutMs = camera["grab_timeout_ms"].as<int>(config.camera.grabTimeoutMs);
            config.camera.rotationDegrees = camera["rotation_degrees"].as<int>(config.camera.rotationDegrees);
            const int rotation = config.camera.rotationDegrees;
            if (rotation != 0 && rotation != 90 && rotation != 180 && rotation != 270)
            {
                throw std::runtime_error(
                    "Config: camera.rotation_degrees must be 0, 90, 180 or 270, got " + std::to_string(rotation));
            }
        }

        if (auto console = root["console"])
        {
            config.console.type = console["type"].as<std::string>(config.console.type);
            config.console.ip = console["ip"].as<std::string>("");
            config.console.port = console["port"].as<uint16_t>(config.console.port);
            config.console.keepaliveIntervalMs =
                console["keepalive_interval_ms"].as<int>(config.console.keepaliveIntervalMs);
            if (config.console.keepaliveIntervalMs <= 0)
            {
                throw std::runtime_error("Config: console.keepalive_interval_ms must be > 0");
            }
        }

        if (auto calib = root["screen_calibration"])
        {
            config.screenCalibration.targetWidth = calib["target_width"].as<int>(config.screenCalibration.targetWidth);
            config.screenCalibration.targetHeight =
                calib["target_height"].as<int>(config.screenCalibration.targetHeight);
        }

        if (auto bottomCalib = root["bottom_screen_calibration"])
        {
            ScreenCalibrationConfig bottom;
            bottom.targetWidth = bottomCalib["target_width"].as<int>(kBottomScreenWidth);
            bottom.targetHeight = bottomCalib["target_height"].as<int>(kBottomScreenHeight);
            config.bottomScreenCalibration = bottom;
        }

        if (auto orch = root["orchestrator"])
        {
            config.orchestrator.targetFps = orch["target_fps"].as<double>(config.orchestrator.targetFps);
            config.orchestrator.cameraStallTimeoutS =
                orch["camera_stall_timeout_s"].as<int>(config.orchestrator.cameraStallTimeoutS);
            config.orchestrator.dryRun = orch["dry_run"].as<bool>(config.orchestrator.dryRun);
            config.orchestrator.logLevel = orch["log_level"].as<std::string>(config.orchestrator.logLevel);
            config.orchestrator.logFile = orch["log_file"].as<std::string>(config.orchestrator.logFile);
            config.orchestrator.logRotationMb = orch["log_rotation_mb"].as<int>(config.orchestrator.logRotationMb);
            config.orchestrator.logMaxFiles = orch["log_max_files"].as<int>(config.orchestrator.logMaxFiles);
        }

        return config;
    }

    UnifiedHuntConfig LoadUnifiedHuntConfig(const std::string &path)
    {
        YAML::Node root;
        try
        {
            root = YAML::LoadFile(path);
        }
        catch (const YAML::Exception &e)
        {
            throw std::runtime_error("Failed to load unified hunt config: " + std::string(e.what()));
        }

        UnifiedHuntConfig config;

        // Identity
        config.huntId = root["hunt_id"].as<std::string>("");
        config.huntName = root["hunt_name"].as<std::string>("");
        config.targetPokemon = root["target_pokemon"].as<std::string>("");
        config.screenMode = ParseScreenMode(root["screen_mode"], "Config");

        // ROIs
        if (auto rois = root["rois"])
        {
            for (const auto &roiNode : rois)
            {
                RoiDefinition roi;
                roi.name = roiNode["name"].as<std::string>("");
                roi.x = roiNode["x"].as<double>(0.0);
                roi.y = roiNode["y"].as<double>(0.0);
                roi.w = roiNode["w"].as<double>(0.0);
                roi.h = roiNode["h"].as<double>(0.0);
                config.rois.push_back(roi);
            }
        }

        // FSM detection params
        config.fsmParams.screenMode = config.screenMode;
        config.fsmParams.debounceFrames = root["debounce_frames"].as<int>(3);
        if (config.fsmParams.debounceFrames < 1)
        {
            LOG_WARN("Config: debounce_frames ({}) < 1 — clamping to 1", config.fsmParams.debounceFrames);
            config.fsmParams.debounceFrames = 1;
        }
        if (auto states = root["fsm_states"])
        {
            for (auto it = states.begin(); it != states.end(); ++it)
            {
                std::string stateId = it->first.as<std::string>();
                auto node = it->second;
                config.fsmParams.stateParams[stateId] =
                    ParseStateDetectionParams(node, stateId, config.fsmParams.screenMode);
            }
        }

        if (auto det = root["shiny_detector"])
        {
            config.shinyDetector = ParseShinyDetector(det);
        }

        // Input actions per state
        if (auto actions = root["actions"])
        {
            config.actions = ParseInputActions(actions);
        }

        // Hunt behaviour
        config.shinyCheckState = root["shiny_check_state"].as<std::string>("");
        config.shinyCheckFrames = root["shiny_check_frames"].as<int>(config.shinyCheckFrames);
        config.shinyCheckDelayMs = root["shiny_check_delay_ms"].as<int>(config.shinyCheckDelayMs);
        config.shinyCheckTimeoutMs = root["shiny_check_timeout_ms"].as<int>(config.shinyCheckTimeoutMs);

        if (auto alert = root["alert"])
        {
            config.alert.consoleBeep = alert["console_beep"].as<bool>(true);
            config.alert.saveScreenshot = alert["save_screenshot"].as<bool>(true);
        }

        if (auto recovery = root["recovery"])
        {
            if (auto onStuck = recovery["on_stuck"])
            {
                config.onStuck.maxRetries = onStuck["max_retries"].as<int>(config.onStuck.maxRetries);
                config.onStuck.resumeState = onStuck["resume_state"].as<std::string>("");
                config.onStuck.settleMs = onStuck["settle_ms"].as<int>(config.onStuck.settleMs);
            }
        }

        ValidateReferences(config);
        return config;
    }

    HuntConfig ToHuntConfig(const UnifiedHuntConfig &unified)
    {
        HuntConfig config;
        config.huntId = unified.huntId;
        config.targetPokemon = unified.targetPokemon;
        config.shinyCheckState = unified.shinyCheckState;
        config.shinyCheckFrames = unified.shinyCheckFrames;
        config.shinyCheckDelayMs = unified.shinyCheckDelayMs;
        config.shinyCheckTimeoutMs = unified.shinyCheckTimeoutMs;
        config.actions = unified.actions;
        config.onStuck = unified.onStuck;
        return config;
    }

} // namespace SH3DS::Core
