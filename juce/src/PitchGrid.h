#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

namespace hachi
{
// A chromatic grid snaps every note to the nearest semitone lane, which is what
// this project did before. Melodyne additionally offers a key/scale grid and a
// chord grid, where the note snaps to the nearest lane that belongs to the
// scale or chord. This type is that grid: a root (0 = C) and the set of pitch
// classes it contains. A chromatic grid is the set of all twelve.
struct PitchGrid
{
    enum class Kind { chromatic = 0, scale = 1, chord = 2, noSnap = 3 };

    Kind kind = Kind::chromatic;
    int root = 0;                        // 0..11, C..B
    juce::String name = "chromatic";     // stable identifier of the preset
    std::array<bool, 12> classes {};     // pitch classes in the grid

    PitchGrid() { for (auto& value : classes) value = true; }

    [[nodiscard]] bool isChromatic() const { return kind == Kind::chromatic; }
    [[nodiscard]] bool isUnsnapped() const { return kind == Kind::noSnap; }
    [[nodiscard]] bool hasPitchClassFilter() const { return kind == Kind::scale || kind == Kind::chord; }

    [[nodiscard]] static PitchGrid makeUnsnapped()
    {
        PitchGrid grid;
        grid.kind = Kind::noSnap;
        grid.name = "no-snap";
        return grid;
    }

    [[nodiscard]] bool containsPitchClass(int pitchClass) const
    {
        return classes[static_cast<std::size_t>(((pitchClass % 12) + 12) % 12)];
    }

    [[nodiscard]] bool containsMidi(double midi) const
    {
        return std::isfinite(midi) && midi >= 0. && midi <= 127.
            && (!hasPitchClassFilter() || containsPitchClass(static_cast<int>(std::llround(midi))));
    }

    // The lane a grid-quantised note lands on. Unlike a plain round, the target
    // is the NEAREST grid lane, so a note sitting between two chord tones moves
    // to the closer one rather than always upward.
    [[nodiscard]] std::optional<double> nearestLane(double midi, double minimum = 0., double maximum = 127.) const
    {
        if (isUnsnapped() || !std::isfinite(midi) || midi < 0. || midi > 127.
            || !std::isfinite(minimum) || !std::isfinite(maximum)) return std::nullopt;
        const auto first = std::ceil(std::max(0., minimum));
        const auto last = std::floor(std::min(127., maximum));
        if (first > last) return std::nullopt;
        if (isChromatic()) return std::clamp(std::round(midi), first, last);
        // A sparse chord can leave several consecutive non-member lanes.
        // Search the entire bounded MIDI domain; clamping an out-of-range
        // candidate afterwards could create a note outside the grid.
        std::optional<double> best;
        double bestDistance = std::numeric_limits<double>::infinity();
        for (int lane = static_cast<int>(first); lane <= static_cast<int>(last); ++lane)
        {
            if (!containsPitchClass(lane)) continue;
            const auto distance = std::abs(midi - double(lane));
            // Ascending order keeps the lower lane on a tie.
            if (distance < bestDistance - 1.e-12)
            {
                best = double(lane);
                bestDistance = distance;
            }
        }
        return best;
    }

    [[nodiscard]] juce::String describe() const
    {
        if (isChromatic()) return "chromatic";
        if (isUnsnapped()) return "no-snap";
        return name;
    }

    [[nodiscard]] juce::String toToken() const
    {
        juce::String token = kind == Kind::chromatic ? "chromatic"
            : (kind == Kind::scale ? "scale:" : "chord:");
        if (isChromatic()) return token;
        if (isUnsnapped()) return "no-snap";
        token << juce::String(root) << ':' << name << ':';
        for (std::size_t i = 0; i < classes.size(); ++i) token << (classes[i] ? '1' : '0');
        return token;
    }

    static PitchGrid fromToken(const juce::String& token)
    {
        PitchGrid grid;
        if (token.isEmpty() || token == "chromatic") return grid;
        if (token == "no-snap") return makeUnsnapped();
        const auto parts = juce::StringArray::fromTokens(token, ":", "");
        if (parts.size() < 4) return grid;
        grid.kind = parts[0] == "chord" ? Kind::chord : Kind::scale;
        grid.root = juce::jlimit(0, 11, parts[1].getIntValue());
        grid.name = parts[2];
        const auto mask = parts[3];
        if (mask.length() != 12) return {};
        for (std::size_t i = 0; i < grid.classes.size(); ++i) grid.classes[i] = mask[int(i)] == '1';
        return grid;
    }

    // Scale presets. Semitone offsets are given from the root.
    struct Preset
    {
        const char* name;
        std::vector<int> steps;
    };

    [[nodiscard]] static const std::vector<Preset>& scalePresets()
    {
        static const std::vector<Preset> presets {
            { "major", { 0, 2, 4, 5, 7, 9, 11 } },
            { "minor", { 0, 2, 3, 5, 7, 8, 10 } },
            { "harmonicMinor", { 0, 2, 3, 5, 7, 8, 11 } },
            { "melodicMinor", { 0, 2, 3, 5, 7, 9, 11 } },
            { "dorian", { 0, 2, 3, 5, 7, 9, 10 } },
            { "phrygian", { 0, 1, 3, 5, 7, 8, 10 } },
            { "lydian", { 0, 2, 4, 6, 7, 9, 11 } },
            { "mixolydian", { 0, 2, 4, 5, 7, 9, 10 } },
            { "locrian", { 0, 1, 3, 5, 6, 8, 10 } },
            { "majorPentatonic", { 0, 2, 4, 7, 9 } },
            { "minorPentatonic", { 0, 3, 5, 7, 10 } },
            { "blues", { 0, 3, 5, 6, 7, 10 } },
            { "wholeTone", { 0, 2, 4, 6, 8, 10 } },
            { "diminished", { 0, 2, 3, 5, 6, 8, 9, 11 } },
            { "chromatic", { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
        };
        return presets;
    }

    [[nodiscard]] static const std::vector<Preset>& chordPresets()
    {
        static const std::vector<Preset> presets {
            { "major", { 0, 4, 7 } },
            { "minor", { 0, 3, 7 } },
            { "diminished", { 0, 3, 6 } },
            { "augmented", { 0, 4, 8 } },
            { "sus2", { 0, 2, 7 } },
            { "sus4", { 0, 5, 7 } },
            { "major6", { 0, 4, 7, 9 } },
            { "minor6", { 0, 3, 7, 9 } },
            { "dominant7", { 0, 4, 7, 10 } },
            { "major7", { 0, 4, 7, 11 } },
            { "minor7", { 0, 3, 7, 10 } },
            { "halfDiminished7", { 0, 3, 6, 10 } },
            { "diminished7", { 0, 3, 6, 9 } },
            { "minorMajor7", { 0, 3, 7, 11 } },
            { "add9", { 0, 2, 4, 7 } },
        };
        return presets;
    }

    static PitchGrid makeScale(int root, const juce::String& presetName)
    {
        PitchGrid grid;
        grid.kind = Kind::scale;
        grid.root = ((root % 12) + 12) % 12;
        grid.name = presetName;
        for (auto& value : grid.classes) value = false;
        for (const auto& preset : scalePresets())
        {
            if (juce::String(preset.name) != presetName) continue;
            for (const auto step : preset.steps)
                grid.classes[static_cast<std::size_t>((grid.root + step) % 12)] = true;
            return grid;
        }
        grid.kind = Kind::chromatic;
        grid.name = "chromatic";
        for (auto& value : grid.classes) value = true;
        return grid;
    }

    static PitchGrid makeChord(int root, const juce::String& presetName)
    {
        PitchGrid grid;
        grid.kind = Kind::chord;
        grid.root = ((root % 12) + 12) % 12;
        grid.name = presetName;
        for (auto& value : grid.classes) value = false;
        for (const auto& preset : chordPresets())
        {
            if (juce::String(preset.name) != presetName) continue;
            for (const auto step : preset.steps)
                grid.classes[static_cast<std::size_t>((grid.root + step) % 12)] = true;
            return grid;
        }
        grid.kind = Kind::chromatic;
        grid.name = "chromatic";
        for (auto& value : grid.classes) value = true;
        return grid;
    }

    [[nodiscard]] static juce::String noteName(int pitchClass)
    {
        static const juce::StringArray names { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return names[((pitchClass % 12) + 12) % 12];
    }
};
}
