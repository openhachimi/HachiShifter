#pragma once
#include "../AssetManagerComponent.h"
#include "../MaterialPronunciationCatalog.h"
#include "../NativeAutoMaterialIndex.h"
#include <iostream>
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif
#ifdef small
#undef small
#endif
#endif

namespace hachi
{
// Measures the two real slow paths on the message thread: opening the material
// manager on a large registered root, and building the authoritative catalog.
// Read-only: nothing is registered, written or rendered.
inline bool runMaterialPerformanceProfile(const juce::File& root,const juce::File& output)
{
    if(output.createDirectory().failed())return false;
    juce::String log;const auto note=[&](const juce::String& line){log+=line+"\n";std::cout<<line<<std::endl;};
#if !JUCE_WINDOWS
    note("windows_message_pump_required=0");return false;
#else
    const auto now=[]{return juce::Time::getMillisecondCounterHiRes();};
    const auto pump=[&]{MSG m{};for(int i=0;i<256&&PeekMessageW(&m,nullptr,0,0,PM_REMOVE);++i){TranslateMessage(&m);DispatchMessageW(&m);}};
    juce::PropertiesFile::Options options;options.applicationName="material-perf";options.filenameSuffix="settings";
    options.folderName=output.getChildFile("settings").getFullPathName();options.storageFormat=juce::PropertiesFile::storeAsXML;
    auto settingsFile=options.folderName.isNotEmpty()
        ? juce::File(options.folderName).getChildFile(options.applicationName+"."+options.filenameSuffix)
        : juce::File{};
    settingsFile.getParentDirectory().createDirectory();
    juce::PropertiesFile preferences(settingsFile,options);
    I18n strings;
    // 1. Cold catalog index: the path a recommendation/automatic plan starts with.
    const auto indexStart=now();
    auto catalogue=MaterialPronunciationCatalog::index({{root,UtauMode::classic}});
    const auto indexMs=now()-indexStart;
    note("catalog_index_ms="+juce::String(indexMs,1)+" entries="+juce::String(int(catalogue.entries.size()))
        +" ok="+juce::String(int(catalogue.ok()))+" errors="+catalogue.errors.joinIntoString("; ").substring(0,400));
    // 2. Opening the manager on the same root.
    const auto openStart=now();
    AssetManagerComponent manager(strings,preferences);
    const auto constructMs=now()-openStart;
    const auto registerStart=now();
    juce::String error;
    const auto registered=manager.registerMaterialRoot(root,error);
    const auto registerMs=now()-registerStart;
    const auto rowsStart=now();
    manager.setBounds(0,0,320,800);
    manager.resized();
    const auto rowsMs=now()-rowsStart;
    // The manifest arrives on a worker; wait for it the way a user's screen would.
    const auto settleStart=now();
    for(int i=0;i<600&&manager.hasPendingManifestLoad();++i){pump();juce::Thread::sleep(20);}
    const auto settleMs=now()-settleStart;
    note("manager_construct_ms="+juce::String(constructMs,1)+" register_ms="+juce::String(registerMs,1)
        +" tree_rows_ms="+juce::String(rowsMs,1)+" manifest_settle_ms="+juce::String(settleMs,1)
        +" rows="+juce::String(manager.diagnosticTreeRowCount())+" registered="+juce::String(int(registered))
        +" manifest_loads="+juce::String(manager.diagnosticManifestLoadCount())+" error="+error);
    // Capture the actual tree of one base recording, not a hand-drawn mock-up.
    // This makes bridge spelling/order and hidden projection variants auditable.
    for(const auto& entry:catalogue.entries)
        if(!entry.audioId.endsWith("_ctx_v")&&!entry.audioId.endsWith("_ctx_vcv")&&!entry.audioId.endsWith("_ctx_vc"))
        {
            if(manager.diagnosticSelectRegistration(entry.audio,entry.audioId))
            {
                pump();
                output.getChildFile("material-tree.json").replaceWithText(juce::JSON::toString(manager.diagnosticTreeSnapshot()));
                auto image=manager.createComponentSnapshot(manager.getLocalBounds());
                if(auto stream=output.getChildFile("material-tree.png").createOutputStream())
                {stream->setPosition(0);stream->truncate();juce::PNGImageFormat().writeImageToStream(image,*stream);}
                note("captured_recording="+entry.audio.getFileName()+" base_variant="+entry.audioId);
            }
            break;
        }
    output.getChildFile("material-performance.txt").replaceWithText(log);
    return catalogue.ok()&&registered;
#endif
}
}
