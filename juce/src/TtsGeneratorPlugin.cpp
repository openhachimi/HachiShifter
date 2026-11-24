#include "TtsGeneratorPlugin.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace hachi
{
namespace
{
bool writeJson(const juce::File& file, const juce::var& value)
{
    juce::TemporaryFile temporary(file);
    return temporary.getFile().replaceWithText(juce::JSON::toString(value))
        && temporary.overwriteTargetFileWithTemporary();
}
juce::File resolve(const juce::File& manifest, const juce::String& path)
{
    return path.isEmpty() ? juce::File{} : manifest.getSiblingFile(path);
}
}

TtsGeneratorPlugin::~TtsGeneratorPlugin() { retire(); }

bool TtsGeneratorPlugin::validateManifest(const juce::File& manifest,
    juce::File& executable, juce::File& script, juce::String& error)
{
    error.clear();
    const auto data = juce::JSON::parse(manifest);
    if (!data.isObject() || int(data["schema"]) != 1
        || data["protocol"].toString() != "hachi-tts-files-v1")
    { error = "Invalid TTS plugin manifest (hachi-tts-files-v1 required)."; return false; }
    executable = resolve(manifest, data["executable"].toString());
    script = resolve(manifest, data["script"].toString());
    if (!executable.existsAsFile() || !script.existsAsFile())
    { error = "TTS runtime or workbench script is missing. Check " + manifest.getFullPathName(); return false; }
    return true;
}

bool TtsGeneratorPlugin::open(const juce::File& manifest, const juce::File& parent,
    const juce::String& projectSession, const juce::String& destinationLabel,
    ImportAudio import, juce::String& error)
{
    error.clear();
    if (session == projectSession && importAudio && process.isRunning())
    {
        directory.getChildFile("focus.request").replaceWithText("focus");
        return true;
    }
    juce::File executable, script;
    if (!validateManifest(manifest, executable, script, error)) return false;
    if (projectSession.isEmpty()) { error = "No active project session."; return false; }
    retire();
    directory = parent.getChildFile(juce::Uuid().toString());
    if (!directory.getChildFile("requests").createDirectory()
        || !directory.getChildFile("responses").createDirectory())
    { error = "Could not create TTS transfer directory."; directory = {}; return false; }
    session = projectSession; label = destinationLabel; importAudio = std::move(import);
    if (!writeState(true)) { error = "Could not publish TTS session."; retire(); return false; }
    // No shell interpolation, stdout pipes or model loading in the editor.
    if (!process.start(juce::StringArray{executable.getFullPathName(), script.getFullPathName(),
                                      "--hachi-session", directory.getFullPathName()}, 0))
    { error = "Could not launch TTS generator."; retire(); return false; }
    startTimer(500);
    return true;
}

bool TtsGeneratorPlugin::writeState(bool active)
{
    auto* state = new juce::DynamicObject;
    state->setProperty("schema", 1);
    state->setProperty("active", active);
    state->setProperty("project_session", session);
    state->setProperty("destination", label);
    state->setProperty("heartbeat_ms", juce::Time::currentTimeMillis());
    return writeJson(directory.getChildFile("session.json"), juce::var(state));
}

void TtsGeneratorPlugin::retire()
{
    stopTimer();
    if (directory != juce::File{}) writeState(false);
    importAudio = {}; session.clear(); directory = {};
    // The independent workbench keeps its generated audio and can still export.
}

void TtsGeneratorPlugin::projectChanged(const juce::String& current)
{
    if (current != session) retire();
}

void TtsGeneratorPlugin::poll()
{
    if (!importAudio || directory == juce::File{}) return;
    writeState(true);
    const auto requests = directory.getChildFile("requests");
    int consumed = 0;
    for (const auto& packet : requests.findChildFiles(juce::File::findFiles, false, "*.json"))
    {
        const auto id = packet.getFileNameWithoutExtension();
        if (id.length() != 32 || !id.containsOnly("0123456789abcdef"))
        { packet.moveFileTo(packet.withFileExtension(".invalid")); continue; }
        if (++consumed > 4) break;
        const auto response = directory.getChildFile("responses").getChildFile(id + ".json");
        if (response.existsAsFile()) { packet.deleteFile(); continue; }
        juce::String error;
        juce::File landed;
        auto request = packet.getSize() <= 16384 ? juce::JSON::parse(packet) : juce::var{};
        const auto name = request["filename"].toString();
        const bool validName = name.isNotEmpty() && name == juce::File::createLegalFileName(name)
                           && !name.containsAnyOf("/\\:") && name.endsWithIgnoreCase(".wav");
        if (!request.isObject() || int(request["schema"]) != 1
            || request["project_session"].toString() != session || !validName)
            error = "Invalid or expired TTS transfer request.";
        else
        {
            const auto source = requests.getChildFile(id).getChildFile(name);
            if (source.getSize() <= 0 || source.getSize() > 100 * 1024 * 1024)
                error = "TTS audio is missing or exceeds 100 MB.";
            else
            {
                juce::WavAudioFormat format;
                auto reader = std::unique_ptr<juce::AudioFormatReader>(
                    format.createReaderFor(source.createInputStream().release(), true));
                if (!reader || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
                    error = "TTS transfer is not a readable WAV.";
                else landed = importAudio(source, error);
                if (landed == juce::File{} && error.isEmpty()) error = "TTS material import failed.";
            }
        }
        auto* result = new juce::DynamicObject;
        result->setProperty("schema", 1);
        result->setProperty("ok", error.isEmpty());
        result->setProperty("error", error);
        result->setProperty("file", landed.getFullPathName());
        if (writeJson(response, juce::var(result))) packet.deleteFile();
    }
    if (!process.isRunning()
        && requests.findChildFiles(juce::File::findFiles, false, "*.json").isEmpty()) retire();
}
}
