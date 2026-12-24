#pragma once
#include "../ProjectModel.h"
#include <iostream>
namespace hachi
{
// Locates a save -> load -> re-save divergence without touching private
// serialisation: both states are written with the public save(), and the first
// differing byte is reported together with an ASCII window around it, so the
// property that failed to round-trip names itself.
inline bool runRoundTripProbe(const juce::File& output)
{
    if (output.createDirectory().failed()) return false;
    const auto firstDifference = [](const juce::File& a, const juce::File& b) -> juce::String
    {
        juce::MemoryBlock left, right;
        if (!a.loadFileAsData(left) || !b.loadFileAsData(right)) return "unreadable";
        const auto* x = static_cast<const char*>(left.getData());
        const auto* y = static_cast<const char*>(right.getData());
        std::size_t at = 0;
        const auto shorter = std::min(left.getSize(), right.getSize());
        while (at < shorter && x[at] == y[at]) ++at;
        if (at == left.getSize() && at == right.getSize()) return "none";
        const auto from = at > 64 ? at - 64 : 0;
        const auto window = [&](const char* data, std::size_t size)
        {
            const auto length = std::min<std::size_t>(200, size - from);
            juce::String text;
            for (std::size_t i = 0; i < length; ++i)
            {
                const auto c = data[from + i];
                text += (c >= 32 && c < 127) ? juce::String::charToString(c) : juce::String(".");
            }
            return text;
        };
        // Hex window: the value-level differences are binary (doubles, ints,
        // hashes), so an ASCII window shows two identical-looking strings.
        const auto hexWindow = [&](const char* data, std::size_t size, std::size_t start)
        {
            juce::String text;
            const auto length = std::min<std::size_t>(32, size - start);
            for (std::size_t i = 0; i < length; ++i)
                text += juce::String::toHexString(static_cast<int>(
                    static_cast<unsigned char>(data[start + i]))).paddedLeft('0', 2) + " ";
            return text;
        };
        return "size " + juce::String(left.getSize()) + " vs " + juce::String(right.getSize())
            + " firstDiff@" + juce::String(static_cast<juce::int64>(at))
            + " A=[" + window(x, left.getSize()) + "] B=[" + window(y, right.getSize()) + "]"
            + " hexA=[" + hexWindow(x, left.getSize(), at) + "]"
            + " hexB=[" + hexWindow(y, right.getSize(), at) + "]";
    };
    const auto probe = [&](const char* label, ProjectModel& model, const juce::String& tag)
    {
        juce::String error;
        const auto saved = output.getChildFile(juce::String(tag) + "-before.hjpx");
        const auto resaved = output.getChildFile(juce::String(tag) + "-after.hjpx");
        if (!model.save(saved, error)) { std::cout << label << "_save_failed=" << error << std::endl; return false; }
        ProjectModel cold; juce::String coldError;
        if (!cold.load(saved, coldError)) { std::cout << label << "_load_failed=" << coldError << std::endl; return false; }
        if (!cold.save(resaved, error)) { std::cout << label << "_resave_failed=" << error << std::endl; return false; }
        std::cout << label << "_divergence=" << firstDifference(saved, resaved) << std::endl;
        return true;
    };
    const auto ust = output.getChildFile("probe.ust");
    ust.replaceWithText("#NAME=probe\n#TONE100\n#TEMPO=120\n[#0000]\nLength=240\nLyric=a\nNoteNum=60\n");
    {
        ProjectModel model; juce::String error, imported; juce::StringArray warnings;
        if (!model.addUstFile(ust, error, warnings, ProjectModel::UstImportMode::replaceProject,
                              &imported, 0, TrackType::hachi))
        { std::cout << "probe_import_failed=" << error << std::endl; return false; }
        if (!probe("imported_lane", model, "import")) return false;
    }
    {
        ProjectModel model; juce::String error;
        model.resetDocument(ProjectData{});
        if (model.addTypedTrack(TrackType::hachi, "Runtime lane").isEmpty())
        { std::cout << "add_track_failed" << std::endl; return false; }
        if (!probe("runtime_track", model, "runtime")) return false;
    }
    // Case 3: the actual delivered project. A synthetic construct diverging says
    // little; a real project diverging is the case that matters.
    {
        const auto delivered = juce::File(
            juce::SystemStats::getEnvironmentVariable("HACHI_PROBE_PROJECT", {}));
        if (delivered.existsAsFile())
        {
            ProjectModel model; juce::String error;
            if (!model.load(delivered, error)) { std::cout << "delivered_load_failed=" << error << std::endl; return false; }
            if (!probe("delivered_project", model, "delivered")) return false;
        }
        else std::cout << "delivered_project_skipped=set HACHI_PROBE_PROJECT" << std::endl;
    }
    return true;
}
}
