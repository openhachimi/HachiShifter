#include "TtsGeneratorPlugin.h"
#include "TtsPluginLocation.h"
#include <juce_audio_formats/juce_audio_formats.h>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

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

// Project changes retire the transfer session. All workbenches launched by
// this editor, including those for earlier projects, share its lifetime.
struct TtsGeneratorPlugin::Workbenches
{
   #if JUCE_WINDOWS
    HANDLE job = nullptr;
    HANDLE current = nullptr;

    ~Workbenches()
    {
        if (job != nullptr) CloseHandle(job);
        if (current != nullptr) CloseHandle(current);
    }

    bool isRunning() const
    {
        return current != nullptr && WaitForSingleObject(current, 0) == WAIT_TIMEOUT;
    }

    bool start(const juce::StringArray& arguments)
    {
        if (job == nullptr)
        {
            HANDLE created = CreateJobObjectW(nullptr, nullptr);
            if (created == nullptr) return false;
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            if (!SetInformationJobObject(created, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
            {
                CloseHandle(created);
                return false;
            }
            job = created;
        }

        juce::StringArray quoted;
        for (const auto& argument : arguments) quoted.add(argument.quoted());
        std::wstring command(quoted.joinIntoString(" ").toWideCharPointer());

        // Bind the child at creation, before even a Python venv launcher can
        // spawn its interpreter. The editor alone owns the unnamed job handle.
        SIZE_T bytes = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        if (bytes == 0) return false;
        juce::HeapBlock<char> storage(bytes);
        auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.getData());
        if (!InitializeProcThreadAttributeList(attributes, 1, 0, &bytes)) return false;
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.lpAttributeList = attributes;
        PROCESS_INFORMATION child{};
        const auto launched = UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
                &job, sizeof(job), nullptr, nullptr)
            && CreateProcessW(arguments[0].toWideCharPointer(), command.data(), nullptr, nullptr, FALSE,
                EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, nullptr, &startup.StartupInfo, &child);
        DeleteProcThreadAttributeList(attributes);
        if (!launched) return false;
        CloseHandle(child.hThread);
        if (current != nullptr) CloseHandle(current);
        current = child.hProcess;
        return true;
    }
   #else
    juce::ChildProcess current;
    bool isRunning() { return current.isRunning(); }
    bool start(const juce::StringArray& arguments) { return current.start(arguments, 0); }
   #endif
};

TtsGeneratorPlugin::TtsGeneratorPlugin() : workbenches(std::make_unique<Workbenches>()) {}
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
    // The standalone installer used to write both of its own entry points as
    // absolute paths. Recognise that layout when the workbench moves with its files.
    const auto workbench = manifest.getSiblingFile("studio.py");
    if (manifest.getFileName() == "hachi-tts-plugin.json" && workbench.existsAsFile()
        && juce::File::isAbsolutePath(data["script"].toString())
        && script.getFileName() == "studio.py"
        && executable == script.getSiblingFile("source/.venv/Scripts/pythonw.exe"))
    {
        executable = manifest.getSiblingFile("source/.venv/Scripts/pythonw.exe");
        script = workbench;
    }
    if (!executable.existsAsFile() || !script.existsAsFile())
    { error = "TTS runtime or workbench script is missing. Check " + manifest.getFullPathName(); return false; }
    return true;
}

namespace TtsPluginLocation
{
namespace
{
constexpr auto bindingKey = "tts.pluginBinding";
constexpr auto legacyKey = "tts.pluginManifest";

juce::String savedBinding(const juce::PropertySet& settings)
{
    if (settings.containsKey(bindingKey)) return settings.getValue(bindingKey);
    auto saved = settings.getValue(legacyKey);
    // Older editors saved the absolute path even when discovery was automatic.
    if (juce::File::isAbsolutePath(saved))
    {
        const auto normalized = saved.replaceCharacter('\\', '/');
        for (const auto* relative : { "plugins/tts/index-tts.json", "plugins/tts/index-tts.local.json" })
            if (normalized.endsWithIgnoreCase("/" + juce::String(relative))) return relative;
    }
    return saved;
}

bool usable(const juce::File& manifest)
{
    juce::File executable, script;
    juce::String error;
    return manifest.existsAsFile() && TtsGeneratorPlugin::validateManifest(manifest, executable, script, error);
}
}

juce::File find(const juce::File& editorFolder, const juce::PropertySet& settings)
{
    const auto portable = portableManifest(editorFolder);
    if (usable(portable)) return portable;
    const auto saved = savedBinding(settings);
    if (saved.isNotEmpty())
    {
        const bool external = juce::File::isAbsolutePath(saved);
        const auto file = external ? juce::File(saved) : editorFolder.getChildFile(saved);
        if ((external || file.isAChildOf(editorFolder)) && usable(file)) return file;
    }
    const auto local = portable.getSiblingFile("index-tts.local.json");
    return usable(local) ? local : juce::File{};
}

void remember(const juce::File& editorFolder, const juce::File& manifest, juce::PropertySet& settings)
{
    const auto portable = portableManifest(editorFolder);
    auto saved = savedBinding(settings);
    if (manifest != portable)
    {
        auto target = manifest;
        if (manifest == portable.getSiblingFile("index-tts.local.json"))
        {
            // A local editor shortcut may describe an independently installed workbench.
            // Keep its own manifest when both launch exactly the same program.
            juce::File executable, script, externalExecutable, externalScript;
            juce::String error;
            if (TtsGeneratorPlugin::validateManifest(manifest, executable, script, error)
                && !script.isAChildOf(editorFolder))
            {
                const auto standalone = script.getSiblingFile("hachi-tts-plugin.json");
                if (TtsGeneratorPlugin::validateManifest(standalone, externalExecutable, externalScript, error)
                    && executable == externalExecutable && script == externalScript)
                    target = standalone;
            }
        }
        saved = target.isAChildOf(editorFolder)
            ? target.getRelativePathFrom(editorFolder).replaceCharacter('\\', '/') : target.getFullPathName();
    }
    // Opening the bundled copy must preserve an explicit standalone choice for later.
    if (saved.isNotEmpty()) settings.setValue(bindingKey, saved);
    settings.removeValue(legacyKey);
}
}

bool TtsGeneratorPlugin::open(const juce::File& manifest, const juce::File& parent,
    const juce::String& projectSession, const juce::String& destinationLabel,
    ImportAudio import, juce::String& error)
{
    error.clear();
    if (session == projectSession && importAudio && workbenches->isRunning())
    {
        directory.getChildFile("focus.request").replaceWithText("focus");
        return true;
    }
    juce::File executable, script;
    if (!validateManifest(manifest, executable, script, error)) return false;
    if(!beginTransfer(parent,projectSession,destinationLabel,std::move(import),error))return false;
    // No shell interpolation, stdout pipes or model loading in the editor.
    if (!workbenches->start({executable.getFullPathName(), script.getFullPathName(),
                            "--hachi-session", directory.getFullPathName()}))
    { error = "Could not launch TTS generator."; retire(); return false; }
    startTimer(500);
    return true;
}

bool TtsGeneratorPlugin::beginTransfer(const juce::File& parent,const juce::String& projectSession,
    const juce::String& destinationLabel,ImportAudio import,juce::String& error)
{
    error.clear();
    if(projectSession.isEmpty()||parent==juce::File{}||!import){error="No active project session.";return false;}
    retire();
    directory = parent.getChildFile(juce::Uuid().toString());
    if (!directory.getChildFile("requests").createDirectory()
        || !directory.getChildFile("responses").createDirectory())
    { error = "Could not create TTS transfer directory."; directory = juce::File{}; return false; }
    session = projectSession; label = destinationLabel; importAudio = std::move(import);
    if (!writeState(true)) { error = "Could not publish TTS session."; retire(); return false; }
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
    unpublishedReceipts.clear();
    importAudio = {}; session.clear(); directory = juce::File{};
}

void TtsGeneratorPlugin::projectChanged(const juce::String& current)
{
    if (current != session) retire();
}

juce::var TtsGeneratorPlugin::receive(const juce::File& packet)
{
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
        const auto source = packet.getSiblingFile(packet.getFileNameWithoutExtension()).getChildFile(name);
        if (source.isSymbolicLink() || source.getParentDirectory().isSymbolicLink() || !source.existsAsFile()
            || source.getSize() <= 0 || source.getSize() > 100 * 1024 * 1024)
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
    return juce::var(result);
}

void TtsGeneratorPlugin::consumeRequests()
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
        const auto response = directory.getChildFile("responses").getChildFile(id + ".json");
        if (response.existsAsFile()) { unpublishedReceipts.erase(id); packet.deleteFile(); continue; }
        auto receipt = unpublishedReceipts.find(id);
        if (receipt == unpublishedReceipts.end())
        {
            if (consumed >= 4) continue;
            ++consumed;
            // Import is committed before its receipt can be published.
            receipt = unpublishedReceipts.emplace(id, receive(packet)).first;
        }
        if (!response.isDirectory() && writeJson(response, receipt->second))
        {
            unpublishedReceipts.erase(receipt);
            packet.deleteFile();
        }
    }
}

void TtsGeneratorPlugin::poll()
{
    if(!importAudio||directory==juce::File{})return;
    consumeRequests();
    const auto requests=directory.getChildFile("requests");
    if (!workbenches->isRunning()
        && requests.findChildFiles(juce::File::findFiles, false, "*.json").isEmpty()) retire();
}
}
