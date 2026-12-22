#pragma once
#include "../ProjectModel.h"
#include <iostream>

namespace hachi
{
// Exercise a supplied project through save/reopen, without writing to its source.
inline bool duplicateTrackProjectSmoke(const juce::File& source, const juce::File& output)
{
    ProjectModel model;
    juce::String error;
    if (!model.load(source, error)) { std::cerr << error << std::endl; return false; }
    const auto original = model.snapshot();
    if (original.tracks.empty()) return false;
    std::vector<juce::String> copies;
    for (const auto& track : original.tracks)
    {
        const auto id = model.duplicateTrack(track.id);
        if (id.isEmpty() || id == track.id) return false;
        copies.push_back(id);
    }

    const auto folder = output.getNonexistentChildFile("real-project", "", false);
    if (folder.createDirectory().failed()) return false;
    const auto file = folder.getChildFile("track-copies.hjpx");
    ProjectModel reopened;
    if (!model.save(file, error) || !reopened.load(file, error))
    { std::cerr << error << std::endl; return false; }
    const auto saved = reopened.snapshot();
    if (saved.tracks.size() != 2 * original.tracks.size()) return false;
    size_t clips = 0, notes = 0;
    for (size_t i = 0; i < original.tracks.size(); ++i)
    {
        const auto& a = saved.tracks[2 * i];
        const auto& b = saved.tracks[2 * i + 1];
        if (a.id != original.tracks[i].id || b.id != copies[i] || a.name != b.name
            || a.clips.size() != b.clips.size() || a.pitchAlgorithm != b.pitchAlgorithm
            || effectiveTrackType(a) != effectiveTrackType(b) || a.voicebankDirectory != b.voicebankDirectory)
            return false;
        for (size_t n = 0; n < a.clips.size(); ++n)
        {
            const auto& x = a.clips[n];
            const auto& y = b.clips[n];
            if (x.id == y.id || x.sourceFile != y.sourceFile || x.startSeconds != y.startSeconds
                || x.durationSeconds != y.durationSeconds || x.notes.size() != y.notes.size()) return false;
            ++clips;
            notes += x.notes.size();
        }
        // Exercise the score exporter too. A backing/empty track may have no MIDI notes.
        const auto prefix = juce::String(static_cast<int>(i + 1));
        const auto midiA = folder.getChildFile(prefix + "-original.mid");
        const auto midiB = folder.getChildFile(prefix + "-copy.mid");
        juce::String errorA, errorB;
        const bool wroteA = ProjectModel::writeMidiFile(saved, midiA, errorA, a.id, true);
        const bool wroteB = ProjectModel::writeMidiFile(saved, midiB, errorB, b.id, true);
        if (wroteA != wroteB || (!wroteA && errorA != errorB)) return false;
        if (wroteA)
        {
            juce::MemoryBlock dataA, dataB;
            if (!midiA.loadFileAsData(dataA) || !midiB.loadFileAsData(dataB) || dataA != dataB) return false;
        }
    }
    std::cout << "real_project_tracks=" << original.tracks.size() << "|clips=" << clips << "|notes=" << notes
              << "|reopened_and_matched=1" << std::endl;
    return true;
}
}
