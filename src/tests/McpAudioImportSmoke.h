#pragma once

#include "../backend/McpServer.h"
#include <iostream>

namespace hachi
{
inline bool runMcpAudioImportSmoke(const juce::File& root)
{
    if (root.createDirectory().failed()) return false;
    bool ok = true;
    juce::String log;
    const auto check = [&](const char* name, bool passed)
    {
        ok &= passed;
        log += juce::String(name) + "=" + (passed ? "PASS" : "FAIL") + "\n";
        std::cout << name << "=" << passed << std::endl;
    };
    const auto folder = root.getChildFile(juce::String::fromUTF8("\xE4\xB8\xAD\xE6\x96\x87\xE7\xB4\xA0\xE6\x9D\x90"));
    if (folder.createDirectory().failed()) return false;
    const auto audio = folder.getChildFile("tone.wav");
    {
        juce::AudioBuffer<float> pcm(1, 24000);
        for (int i = 0; i < pcm.getNumSamples(); ++i)
            pcm.setSample(0, i, float(.1 * std::sin(2. * juce::MathConstants<double>::pi * 220 * i / 48000.)));
        juce::WavAudioFormat wav;
        auto stream = audio.createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(), 48000, 1, 24, {}, 0));
        if (!writer || !writer->writeFromAudioSampleBuffer(pcm, 0, pcm.getNumSamples())) return false;
    }

    ProjectModel model;
    const auto targetTrack = model.addTrack("existing");
    backend::McpServer server(model, nullptr, { root.getFullPathName() });
    juce::var import(new juce::DynamicObject());
    import.getDynamicObject()->setProperty("path", audio.getFullPathName());
    import.getDynamicObject()->setProperty("track_id", targetTrack);
    import.getDynamicObject()->setProperty("game_model_dir", root.getChildFile("missing-game-model").getFullPathName());
    import.getDynamicObject()->setProperty("fcpe_model", root.getChildFile("missing-fcpe.onnx").getFullPathName());
    const auto imported = server.executeTool("import_audio", import);
    const auto* content = imported.getProperty("content", {}).getArray();
    const auto message = content != nullptr && !content->isEmpty()
        ? content->getFirst().getProperty("text", {}).toString() : juce::String();
    const auto snapshot = model.snapshot();
    bool placed = false;
    for (const auto& track : snapshot.tracks)
        if (track.id == targetTrack)
            for (const auto& clip : track.clips)
                placed |= clip.sourceFile == audio;
    check("unicode_path_import_reports_real_track_and_clip_ids",
          !bool(imported.getProperty("isError", false)) && message.contains("track_id=" + targetTrack)
              && message.contains("clip_id=") && placed);

    const auto manifest = folder.getChildFile("otto.ini");
    manifest.replaceWithText("[otto]\nversion=999\nunit=ms\n");
    const auto before = model.contentFingerprint();
    const auto rejected = server.executeTool("import_audio", import);
    const auto* rejectedContent = rejected.getProperty("content", {}).getArray();
    const auto rejection = rejectedContent != nullptr && !rejectedContent->isEmpty()
        ? rejectedContent->getFirst().getProperty("text", {}).toString() : juce::String();
    check("bad_native_annotation_is_an_import_error_without_false_success",
          bool(rejected.getProperty("isError", false)) && !rejection.contains("ok;")
              && rejection.isNotEmpty() && model.contentFingerprint() == before);

    juce::var open(new juce::DynamicObject());
    open.getDynamicObject()->setProperty("path", audio.getFullPathName());
    open.getDynamicObject()->setProperty("game_model_dir", root.getChildFile("missing-game-model").getFullPathName());
    open.getDynamicObject()->setProperty("fcpe_model", root.getChildFile("missing-fcpe.onnx").getFullPathName());
    const auto openResult = server.executeTool("project_open", open);
    check("failed_audio_project_open_preserves_existing_document",
          bool(openResult.getProperty("isError", false)) && model.contentFingerprint() == before);

    root.getChildFile("verification.txt").replaceWithText(log);
    return ok;
}
}
