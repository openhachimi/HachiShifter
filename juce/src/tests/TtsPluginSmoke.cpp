#include "TtsPluginSmoke.h"
#include "../AssetManagerComponent.h"
#include "../ProjectModel.h"
#include "../TtsPluginLocation.h"
#include <iostream>

namespace hachi
{
bool runTtsPluginSmoke(const juce::File& output, const juce::File& supplied)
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
    auto activeSession = session;
    juce::File currentFile;
    const auto projectFile = output.getChildFile("saved.hjpx");
    const auto folderName = juce::String::fromUTF8("无中生有");
    manager.getTtsMaterialFolder = [&](const juce::String& owner) {
        if (owner != activeSession) return juce::File{};
        return currentFile == juce::File{} ? AssetManagerComponent::pendingTtsFolder(
            properties.getFile(), activeSession) : currentFile.getSiblingFile(folderName);
    };
    const auto target = projectFile.getSiblingFile(folderName);
    TtsGeneratorPlugin plugin;
    juce::String error;
    std::vector<juce::File> imported;
    const auto editor = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
    const auto manifest = supplied != juce::File{} ? supplied : TtsPluginLocation::find(editor, properties);
    if (manifest == juce::File{}) { std::cout << "No usable TTS plugin" << std::endl; return false; }
    std::cout << "tts_manifest=" << manifest.getFullPathName() << std::endl;
    if (!plugin.open(manifest, output.getChildFile("sessions"), session, "test",
        [&](const juce::File& source, juce::String& issue) {
            const auto result = manager.importGeneratedAudio(source, session, issue);
            if (result.existsAsFile()) imported.push_back(result);
            return result;
        }, error)) { std::cout << error << std::endl; return false; }
    TtsPluginLocation::remember(editor, manifest, properties);
    properties.saveIfNeeded();
    if (!model.save(projectFile, error)) return false;
    currentFile = projectFile;
    const auto directory = plugin.sessionDirectory();
    for (int i = 0; i < 300 && !directory.getChildFile("worker-done.json").existsAsFile(); ++i)
    { plugin.poll(); juce::Thread::sleep(30); }
    const auto report = juce::JSON::parse(directory.getChildFile("worker-done.json"));
    bool ok = imported.size() == 2 && bool(report["ok"]);
    std::cout << "actual_WAV_transfer_collision_and_replay=" << ok << std::endl;
    if (imported.size() != 2) { plugin.projectChanged("closed"); return false; }
    ok &= imported[0] != imported[1] && imported[0].getParentDirectory() == target
        && imported[1].getParentDirectory() == target;
    // Byte equality is checked by the worker against the original TTS result.
    ok &= model.save(projectFile, error);
    const auto newDirectory = output.getChildFile("saved-as");
    const auto newProject = newDirectory.getChildFile("copy.hjpx");
    if (!newDirectory.createDirectory() || !model.save(newProject, error)) return false;
    currentFile = newProject;
    ProjectModel savedAs;
    ok &= !newProject.getSiblingFile(folderName).exists() && savedAs.load(newProject, error)
        && juce::JSON::parse(savedAs.snapshot().materialBrowserState)["folders"].toString()
            .contains(target.getFullPathName())
        && imported[0].existsAsFile() && imported[1].existsAsFile();
    std::cout << "save_as_keeps_existing_WAVs_at_their_original_paths=" << ok << std::endl;
    const auto afterSaveAs = manager.importGeneratedAudio(imported[0], session, error);
    ok &= afterSaveAs.existsAsFile() && afterSaveAs.getParentDirectory() == newProject.getSiblingFile(folderName)
        && imported[0].existsAsFile();
    std::cout << "save_as_redirects_next_WAV=" << ok << std::endl;
    currentFile = projectFile;
    ok &= model.load(projectFile, error);
    manager.setProjectVoicebanks(model.snapshot());
    ok &= manager.materialRoots().contains(target.getFullPathName())
        && manager.diagnosticMembersOf(0).size() == 2;
    std::cout << "save_reopen_materials=" << ok << std::endl;
    ProjectModel other;
    manager.setProjectVoicebanks(other.snapshot());
    const auto rejected = manager.importGeneratedAudio(imported[0], session, error);
    ok &= rejected == juce::File{} && error.isNotEmpty() && manager.materialRoots().isEmpty();
    currentFile = juce::File{};
    const auto otherSession = other.snapshot().materialBrowserSessionId;
    activeSession = otherSession;
    const auto temporary = manager.importGeneratedAudio(imported[0], otherSession, error);
    const auto pending = AssetManagerComponent::pendingTtsFolder(properties.getFile(), otherSession);
    ok &= temporary.existsAsFile() && temporary.getParentDirectory() == pending
        && pending != AssetManagerComponent::pendingTtsFolder(properties.getFile(), session);
    std::cout << "unsaved_projects_have_separate_pending_WAVs=" << ok << std::endl;
    plugin.projectChanged(other.snapshot().materialBrowserSessionId);
    ok &= !bool(juce::JSON::parse(directory.getChildFile("session.json"))["active"]);
    std::cout << "new_project_rejects_old_transfer=" << ok << std::endl;
    // Tell the isolated test worker to finish; never touch the user's workbench.
    directory.getChildFile("worker-stop").replaceWithText("stop");
    return ok;
}
}
