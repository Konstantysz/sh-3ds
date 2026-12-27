#pragma once

#include "Core/Config.h"
#include "Core/Types.h"
#include "FSM/GameStateFSM.h"
#include "Vision/IntensityEventDetector.h"
#include "Vision/TemplateMatcher.h"

#include <opencv2/core.hpp>

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <CXXStateTree/StateTree.h>

namespace SH3DS::FSM
{
    /**
     * @brief Adapter that wraps a CXXStateTree instance behind the GameStateFSM interface.
     *
     * States and transitions are defined in C++ via the Builder.
     * Detection parameters (HSV ranges, thresholds) come from YAML config.
     * The CXXStateTree graph validates transition legality.
     */
    class CXXStateTreeFSM : public GameStateFSM
    {
    public:
        /**
         * @brief State definition for the builder.
         */
        struct StateConfig
        {
            std::string id;                                 ///< State identifier
            std::vector<std::string> transitionsTo;         ///< Allowed target states (empty = no transitions)
            int maxDurationS = 60;                          ///< Watchdog timeout
            Core::StateDetectionParams detectionParameters; ///< Detection parameters (from YAML)
        };

        /**
         * @brief Builder for constructing a CXXStateTreeFSM.
         */
        class Builder
        {
        public:
            /**
             * @brief Sets the initial state.
             * @param state The initial state.
             * @return Builder& The builder instance.
             */
            Builder &SetInitialState(const std::string &state);

            /**
             * @brief Sets the debounce frame count.
             * @param frames The debounce frame count.
             * @return Builder& The builder instance.
             */
            Builder &SetDebounceFrames(int frames);

            /**
             * @brief Sets the screen mode used for ROI evaluation.
             * @param mode Single-screen or dual-screen mode.
             * @return Builder& The builder instance.
             */
            Builder &SetScreenMode(Core::ScreenMode mode);

            /**
             * @brief Adds a state configuration.
             * @param config The state configuration.
             * @return Builder& The builder instance.
             */
            Builder &AddState(StateConfig config);

            /**
             * @brief Builds and returns the FSM.
             * @return std::unique_ptr<CXXStateTreeFSM> The built FSM.
             */
            std::unique_ptr<CXXStateTreeFSM> Build();

        private:
            std::string initialState;
            int debounceFrames = 3;
            Core::ScreenMode screenMode = Core::ScreenMode::Single;
            std::vector<StateConfig> stateConfigs;
        };

        ~CXXStateTreeFSM() override = default;

        std::optional<Core::StateTransition> Update(const Core::ROISet &topRois,
            const SH3DS::Core::ROISet &bottomRois) override;

        void Reset() override;

        void ResetTo(const Core::GameState &state) override;

        bool IsStuck() const override;

        const Core::GameState &GetCurrentState() const override;

        const Core::GameState &GetInitialState() const override;

        std::chrono::milliseconds GetTimeInCurrentState() const override;

        const std::vector<Core::StateTransition> &GetTransitionHistory() const override;

    private:
        /**
         * @brief Constructs a new CXXStateTreeFSM.
         * @param tree The CXXStateTree instance.
         * @param initialState The initial state ID.
         * @param debounceFrames The debounce frame count.
         * @param screenMode Single or dual screen detection.
         * @param stateConfigs The state configurations.
         */
        explicit CXXStateTreeFSM(std::unique_ptr<CXXStateTree::StateTree> tree,
            std::string initialState,
            int debounceFrames,
            Core::ScreenMode screenMode,
            std::vector<StateConfig> stateConfigs);

        /**
         * @brief Represents the result of a detection.
         */
        struct DetectionResult
        {
            Core::GameState state;   ///< The detected state.
            double confidence = 0.0; ///< The confidence level of the detection.
        };

        /**
         * @brief Detects the best candidate state from the current ROISet.
         * @param topRois The current top ROISet.
         * @param bottomRois The current bottom ROISet.
         * @return DetectionResult The result of the detection.
         */
        DetectionResult DetectBestCandidateState(const Core::ROISet &topRois,
            const SH3DS::Core::ROISet &bottomRois) const;

        /**
         * @brief Evaluates the template match for a given ROI.
         * @param roi The ROI to evaluate.
         * @param roiDetectionParameters The detection parameters.
         * @return double The template match score.
         */
        double EvaluateTemplateMatch(const cv::Mat &roi, const Core::RoiDetectionParams &roiDetectionParameters) const;

        /**
         * @brief Evaluates the color histogram for a given ROI.
         * @param roi The ROI to evaluate.
         * @param roiDetectionParameters The detection parameters.
         * @return double The color histogram score.
         */
        double EvaluateColorHistogram(const cv::Mat &roi, const Core::RoiDetectionParams &roiDetectionParameters) const;

        /**
         * @brief Advances the intensity detector once per frame using the first configured intensity_event ROI.
         * @param topRois The top-screen ROI set for the current frame.
         */
        void AdvanceIntensityDetectors(const Core::ROISet &topRois);

        /** @brief Returns 1.0 if a new Drop+Raise pair has completed since last transition, else 0.0. */
        double EvaluateIntensityEvent() const;

        /**
         * @brief Computes the average normalised V-channel value [0,1] from a BGR ROI.
         * @param roi BGR image.
         */
        double ComputeAverageV(const cv::Mat &roi) const;

        /**
         * @brief Records a state transition.
         * @param transition The state transition to record.
         */
        void RecordTransition(const Core::StateTransition &transition);

        /**
         * @brief Finds a state configuration by ID.
         * @param id The state ID.
         * @return const StateConfig* A pointer to the state configuration if found, nullptr otherwise.
         */
        const StateConfig *FindStateConfig(const std::string &id) const;

        std::unique_ptr<CXXStateTree::StateTree> tree;          ///< CXXStateTree instance
        std::string initialState;                               ///< Initial state ID
        int debounceFrames;                                     ///< Debounce frame count
        Core::ScreenMode screenMode = Core::ScreenMode::Single; ///< Screen mode for detection
        std::vector<StateConfig> stateConfigs;                  ///< All state configurations

        Core::GameState currentState;                         ///< The current state
        std::chrono::steady_clock::time_point stateEnteredAt; ///< When current state was entered
        Core::GameState pendingState;                         ///< The pending state
        int pendingFrameCount = 0;                            ///< Debounce frame counter
        std::vector<Core::StateTransition> transitionHistory; ///< Transition history
        mutable Vision::TemplateMatcher templateMatcher;      ///< Template matcher for detection

        Vision::IntensityEventDetector
            topIntensityDetector;               ///< Tracks top-screen brightness for intensity_event method
        std::size_t raisesAtLastTransition = 0; ///< events_.size() baseline at last state transition
        uint64_t intensityFrameCounter = 0;     ///< Frame counter fed to IntensityEventDetector
    };
} // namespace SH3DS::FSM
