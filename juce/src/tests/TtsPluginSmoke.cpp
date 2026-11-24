#include "TtsPluginSmoke.h"
#include "../AssetManagerComponent.h"
#include "../ProjectModel.h"
#include <iostream>

namespace hachi
{
bool runTtsPluginSmoke(const juce::File& output, const juce::File& manifest)
{
    output.createDirectory();
    I18n strings;
    ProjectModel model;
    juce::PropertiesFile::Options options;
    options.applicationName = "hachi-tts-test"; options.filenameSuffix = "settings";
    juce::PropertiesFile properties(output.getChildFile("test.settings"), options);
    AssetManagerComponent manager(strings, properties);
    manager.setProjectVoicebanks(model.snapshot());
    manager.onBrowserStateChanged = [&](const auto& state, const auto&) { model.setMaterialBrowserState(state); };
    const auto session = model.snapshot().materialBrowserSessionId;
    auto target = output.getChildFile("materials");
    TtsGeneratorPlugin plugin;
    juce::String error;
    std::vector<juce::File> imported;
    if (!plugin.open(manifest, output.getChildFile("sessions"), session, "test",
        [&](const juce::File& source, juce::String& issue) {
            const auto result = manager.importGeneratedAudio(source, target, session, issue);
            if (result.existsAsFile()) imported.push_back(result);
            return result;
        }, error)) { std::cout << error << std::endl; return false; }
    const auto directory = plugin.sessionDirectory();
    for (int i = 0; i < 300 && !directory.getChildFile("worker-done.json").existsAsFile(); ++i)
    { plugin.poll(); juce::Thread::sleep(30); }
    const auto report = juce::JSON::parse(directory.getChildFile("worker-done.json"));
    bool ok = imported.size() == 2 && bool(report["ok"]);
    std::cout << "actual_WAV_transfer_collision_and_replay=" << ok << std::endl;
    if (imported.size() != 2) { plugin.projectChanged("closed"); return false; }
    ok &= imported[0] != imported[1];
    // Byte equality is checked by the worker against the original TTS result.
    const auto projectFile = output.getChildFile("saved.hjpx");
    ok &= model.save(projectFile, error) && model.load(projectFile, error);
    manager.setProjectVoicebanks(model.snapshot());
    ok &= manager.materialRoots().contains(target.getFullPathName())
        && manager.diagnosticMembersOf(0).size() == 2;
    std::cout << "save_reopen_materials=" << ok << std::endl;
    ProjectModel other;
    manager.setProjectVoicebanks(other.snapshot());
    const auto rejected = manager.importGeneratedAudio(imported[0], target, session, error);
    ok &= rejected == juce::File{} && error.isNotEmpty() && manager.materialRoots().isEmpty();
    plugin.projectChanged(other.snapshot().materialBrowserSessionId);
    ok &= !bool(juce::JSON::parse(directory.getChildFile("session.json"))["active"]);
    std::cout << "new_project_rejects_old_transfer=" << ok << std::endl;
    // Tell the isolated test worker to finish; never touch the user's workbench.
    directory.getChildFile("worker-stop").replaceWithText("stop");
    return ok;
}
}
