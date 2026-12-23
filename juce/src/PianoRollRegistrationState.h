#pragma once
#include "CandidateWaveformCache.h"
#include "MaterialAnnotationSession.h"
#include "MaterialMeasuredPitch.h"
#include <atomic>
#include <memory>
#include <set>
#include <thread>

namespace hachi
{
// View state of the piano roll's registration (wrench) mode. Pure view state:
// the only draft is the shared MaterialAnnotationSession.
struct PianoRollRegistrationState
{
    std::shared_ptr<MaterialAnnotationSession> session;
    std::shared_ptr<const MaterialMeasuredPitch> pitch;
    bool pitchPending = true;
    std::shared_ptr<std::atomic<int>> pitchGeneration = std::make_shared<std::atomic<int>>(0);
    std::set<juce::String> selected;
    enum class Drag { none, boundary, start, end, alignment, createRange };
    Drag drag = Drag::none;
    juce::String dragRegion;
    double dragStartSeconds = 0;
    double dragSeconds = 0;
    bool dragMoved = false;
    float fallbackMidi = 60.f;
    juce::Point<int> savedView;
    bool haveSavedView = false;
    struct HeaderButton { juce::Rectangle<float> bounds; int action = 0; };
    std::vector<HeaderButton> headerButtons;
    CandidateWaveformCache waveform;
};
}
