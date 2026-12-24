#pragma once
#include "../AudioEngine.h"
#include "../NativePitchVoicingDisplay.h"
#include "../NativeTrimSource.h"
#include "../backend/FcpeAnalyzer.h"
#include "../ClipParts.h"
#include <iostream>

namespace hachi
{
// Inspect the saved project produced by --smoke-tts-material-import for one
// recording. Run FCPE directly, bypassing GAME and all clip/note projection.
inline bool runFullSourceFcpeSmoke(const juce::File& projectFile, const juce::File& modelFile,
                                    const juce::File& output)
{
    ProjectModel project;
    juce::String error;
    if (!project.load(projectFile, error)) { std::cerr << error << std::endl; return false; }
    const auto data = project.snapshot();
    if (data.tracks.empty() || data.tracks.front().clips.empty()) return false;
    auto track = data.tracks.front();
    track.pitchAlgorithm = PitchAlgorithm::mld5;
    const auto& ordinary = track.clips.front();
    const auto frames = backend::FcpeAnalyzer::analyse(ordinary.sourceFile, modelFile,
        {backend::InferenceBackend::cpu, -1, 4}, error);
    if (frames.empty()) { std::cerr << error << std::endl; return false; }

    int voiced = 0, unvoiced = 0, missing = 0, mismatch = 0;
    // A trim or material annotation may select just part of the input for
    // playback. Each import must still keep the full recording for future trims.
    for (const auto& clip : track.clips)
        for (const auto* region : clipSourceRegions(clip))
        {
            if (!region->nativeSourcePitchComplete) ++missing;
            for (const auto& frame : frames)
            {
                const auto ref = nativeReferencePitchAt(*region, frame.timeSeconds);
                if (frame.voiced) ++voiced;
                else ++unvoiced;
                if (!ref) ++missing;
                else if (ref->voiced != frame.voiced
                         || (frame.voiced && std::abs(ref->midi - frame.midi) > .03f))
                    ++mismatch;
            }
        }

    // The mono-syllable fixtures have a sustained first voiced run. Verify
    // its early frames on the editable display and before MLD5's DSP stage.
    const auto first = std::find_if(frames.begin(), frames.end(), [](const auto& f) { return f.voiced; });
    const auto runEnd = std::find_if(first, frames.end(), [](const auto& f) { return !f.voiced; });
    NativeNoiseRanges display;
    auto raised = ordinary;
    for (auto& note : raised.notes)
    {
        const auto spans = nativePitchDisplayRanges(ordinary, note);
        display.insert(display.end(), spans.begin(), spans.end());
        if (!note.nativeUnpitched) note.midiNote += 12;
    }
    const auto neutral = AudioEngine::diagnosticNativeRequest(ordinary, track);
    const auto edited = AudioEngine::diagnosticNativeRequest(raised, track);
    int headChecks = 0, badHead = 0;
    for (auto f = first; f != runEnd && f->timeSeconds <= first->timeSeconds + .041; ++f)
    {
        if (f == first) continue;
        const auto absolute = ordinary.startSeconds + f->timeSeconds;
        const auto i = static_cast<std::size_t>(std::lround(f->timeSeconds * 1000 / edited.framePeriodMs));
        const auto visible = std::any_of(display.begin(), display.end(), [absolute](const auto& span)
            { return span.first <= absolute + 1.e-7 && span.second >= absolute - 1.e-7; });
        ++headChecks;
        if (!visible || i >= edited.sourceMidi.size() || i >= edited.targetMidi.size() || i >= neutral.targetMidi.size()
            || std::abs(edited.sourceMidi[i] - f->midi) > .15f
            || std::abs(edited.targetMidi[i] - neutral.targetMidi[i] - 12.f) > .01f)
            ++badHead;
    }
    juce::String report;
    report << "raw_fcpe_frames=" << int(frames.size()) << " voiced_compared=" << voiced
           << " unvoiced_compared=" << unvoiced << " missing=" << missing << " mismatch=" << mismatch
           << "\nfirst_fcpe_seconds=" << (first == frames.end() ? -1.0 : first->timeSeconds)
           << " visible_transposed_head_checked=" << headChecks << " head_failures=" << badHead << "\n";
    const bool pass = voiced > 0 && unvoiced > 0 && missing == 0 && mismatch == 0
        && headChecks >= 3 && badHead == 0;
    report << "full_recording_and_editable_onset=" << (pass ? "PASS" : "FAIL") << "\n";
    std::cout << report << std::endl;
    if (!output.createDirectory() || !output.getChildFile("verification.txt").replaceWithText(report)) return false;
    // Leave one isolated MLD5 project for PCM comparison using --render-project.
    raised.startSeconds = 0;
    track.clips = {std::move(raised)};
    auto single = data;
    single.tracks = {std::move(track)};
    ProjectModel editedProject;
    editedProject.replace(std::move(single));
    return editedProject.save(output.getChildFile("onset-up12.hjpx"), error) && pass;
}
}
