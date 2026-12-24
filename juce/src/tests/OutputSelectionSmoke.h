#pragma once
#include "../SettingsComponent.h"
#include "../AudioEngine.h"
#include "../backend/McpServer.h"
#include <iostream>

namespace hachi {
inline bool SettingsComponent::diagnosticOutputSelection(const juce::File& folder)
{
    if(folder.exists()||folder.createDirectory().failed())return false;
    bool ok=true;
    const auto check=[&](const char* key,bool pass){ok&=pass;std::cout<<key<<'='<<pass<<std::endl;};
    const auto tool=folder.getChildFile("chosen.exe"),wave=folder.getChildFile("mix.cmd");
    const auto invalid=folder.getChildFile("invalid.txt"),helper=folder.getChildFile("WCSNDM-CS.exe");
    for(auto f:{tool,wave,invalid,helper})if(!f.replaceWithText("placeholder only; never executed"))return false;
    const auto quoted="  \""+tool.getFullPathName()+"\"  ";
    const auto valid=AudioEngine::configuredUtauResampler;
    check("quoted_path",valid(quoted)==tool);
    check("reject_invalid",valid("relative.exe")==juce::File{}&&valid(invalid.getFullPathName())==juce::File{}
          &&valid(helper.getFullPathName())==juce::File{}&&valid(juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName())==juce::File{});
    juce::PropertiesFile::Options options;options.applicationName="output-fixture";options.storageFormat=juce::PropertiesFile::storeAsXML;
    juce::PropertiesFile prefs(folder.getChildFile("isolated.xml"),options);
    AudioEngine engine(false);engine.applyUtauOutputPreferences(prefs);
    using E=UtauOutputEngine;
    check("unconfigured_hifi",engine.currentUtauOutputEngine()==E::pcNsfHifigan);
    prefs.setValue("algorithm.utauResampler",quoted);prefs.setValue("algorithm.utauOutputEngine","pc-nsf-hifigan");
    prefs.setValue("algorithm.utauWavtool",wave.getFullPathName());
    I18n strings;int calls=0;
    {
        SettingsComponent panel(strings,engine.devices(),prefs,[&]{++calls;engine.applyUtauOutputPreferences(prefs);});
        panel.updateUtauResampler();
        check("manual_hifi_stays",panel.utauOutputEngine.getSelectedId()==2&&panel.utauOutputEngine.isItemEnabled(1));
        panel.updateUtauResampler(true);
        check("repick_activates_external",panel.utauOutputEngine.getSelectedId()==1);
        panel.utauResamplerPath.setText(invalid.getFullPathName());panel.updateUtauResampler();
        check("invalid_disables_external",!panel.utauOutputEngine.isItemEnabled(1)&&panel.utauOutputEngine.getSelectedId()==2);
        panel.utauResamplerPath.setText(quoted);
    }
    check("close_applies_pending_paste",calls>0&&engine.currentUtauOutputEngine()==E::resampler&&engine.currentUtauResamplerFile()==tool&&engine.currentUtauWavtoolFile()==wave);
    auto offline=engine.createExportSession();engine.setUtauOutputDefaults(E::pcNsfHifigan,wave);
    check("export_frozen",offline->currentUtauOutputEngine()==E::resampler&&engine.currentUtauOutputEngine()==E::pcNsfHifigan);
    ProjectModel model;const auto id=model.addTypedTrack(TrackType::utau,"test");
    model.setTrackOutputEngine(id,E::resampler,tool,wave);model.setTrackOutputEngine(id,E::pcNsfHifigan,tool,wave);
    auto t=model.trackListSnapshot().tracks.front();
    check("track_tools_survive_hifi",t.outputResampler==tool&&t.outputWavtool==wave&&t.outputEngine==E::pcNsfHifigan);
    check("undo_track_independent",model.undo()&&model.trackListSnapshot().tracks.front().outputEngine==E::resampler&&engine.currentUtauOutputEngine()==E::pcNsfHifigan);
    backend::McpServer server(model,&engine);
    juce::var args(new juce::DynamicObject());auto* fields=args.getDynamicObject();
    fields->setProperty("track_id",id);fields->setProperty("name","renamed");fields->setProperty("output_engine","resampler");
    fields->setProperty("output_resampler",invalid.getFullPathName());
    const auto revision=model.revisionNumber();
    auto reply=server.executeTool("set_track",args);
    check("invalid_track_path_no_partial_rename",bool(reply["isError"])&&revision==model.revisionNumber());
    fields->setProperty("output_resampler",quoted);fields->setProperty("output_wavtool",wave.getFullPathName());
    reply=server.executeTool("set_track",args);
    t=model.trackListSnapshot().tracks.front();
    check("mcp_normalized_paths",!bool(reply["isError"])&&t.name=="renamed"&&t.outputResampler==tool&&t.outputWavtool==wave);
    const auto saved=folder.getChildFile("track.hjpx");ProjectModel cold;juce::String error;
    check("per_track_paths_cold_reopen",model.save(saved,error)&&cold.load(saved,error)&&cold.trackListSnapshot().tracks.front().outputWavtool==wave
        &&cold.trackListSnapshot().tracks.front().outputResampler==tool);
    engine.setUtauResamplerFile(tool);
    if(!tool.replaceWithData("",0))return false;
    check("stale_detected",engine.utauResamplerDisappeared());
    engine.syncProject(ProjectData{});
    check("stale_falls_back",engine.currentUtauOutputEngine()==E::pcNsfHifigan&&!engine.utauResamplerDisappeared());
    return ok;
}
}
