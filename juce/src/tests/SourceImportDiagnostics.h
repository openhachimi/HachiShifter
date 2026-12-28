#pragma once
#include "NativeEditingDiagnostics.h"
#include "../AiChatPanel.h"
#include "../SettingsComponent.h"
#include "../backend/AudioFileReader.h"
#include "../backend/RenderService.h"
#include <future>
#include "../backend/AnalysisService.h"
#include "TtsTransferSmoke.h"

namespace hachi::editingChecks
{
inline bool sidebar()
{
    I18n strings; AiChatPanel panel(strings); panel.setSize(400,650);
    int lists=0,sends=0; panel.onListThreads=[&]{++lists;}; panel.onSend=[&](auto){++sends;};
    panel.replaceTranscript({{"user","visible-question"},{"assistant","visible-answer"},{"tool","private-payload"}});
    bool visible=false;
    for(auto* child:panel.getChildren())if(auto* field=dynamic_cast<juce::TextEditor*>(child))
    {
        const auto text=field->getText(); if(text.contains("private-payload"))return false;
        visible|=text.contains("visible-question")&&text.contains("visible-answer");
    }
    panel.showLinkPage(true); if(!visible||!panel.linkPageVisible()||lists!=1)return false;
    panel.requestApproval("fixture"); panel.showLinkPage(true);
    if(panel.linkPageVisible()||panel.allowsAll())return false;
    panel.clearChat(); panel.showLinkPage(true);
    return panel.linkPageVisible()&&sends==0&&!panel.allowsAll();
}

inline bool modelCheck()
{
    juce::TemporaryFile temp(".settings"); juce::PropertiesFile::Options opts;
    opts.applicationName="hachi-model-check"; opts.storageFormat=juce::PropertiesFile::storeAsXML;
    juce::PropertiesFile props(temp.getFile(),opts); I18n strings; juce::AudioDeviceManager audio;
    SettingsComponent page(strings,audio,props,{}); page.selectPage(2);
    const auto flag=juce::SystemStats::getEnvironmentVariable("HACHI_UI_SETTINGS_ANALYSIS_STATUS",{});
    const auto text=page.diagnosticAnalysisStatusText(); const bool ready=page.diagnosticAnalysisStatusReady();
    if(flag=="0"||flag=="off"||flag.equalsIgnoreCase("false"))return !ready&&text.isEmpty();
    const auto status=backend::AnalysisService::status({}); std::cout<<text<<std::endl;
    return ready==(status.gameModelReady&&status.fcpeModelReady&&status.onnxRuntimeReady)
        &&text.isNotEmpty()&&!text.contains("settings.analysis")&&!text.contains("{")
        &&!props.containsKey("algorithm.gamePath")&&!props.containsKey("algorithm.fcpePath");
}

inline bool compressed(const juce::File& out,const juce::File& input)
{
    const auto copy=out.getChildFile("private.mp3");
    if(!input.hasFileExtension("mp3")||!out.createDirectory()||!input.copyFileTo(copy))return false;
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    auto a=backend::createAudioReader(formats,copy),b=backend::openProjectReader(formats,copy);
    if(!a||!b||a->lengthInSamples<8192||a->lengthInSamples!=b->lengthInSamples||a->sampleRate!=b->sampleRate
        ||a->numChannels!=b->numChannels||a->numChannels<1||a->numChannels>2)return false;
    if(!backend::sharedPcm(*a)||backend::sharedPcm(*b)!=backend::sharedPcm(*a))return false;
    std::unique_ptr<juce::AudioFormatReader> sequential(formats.createReaderFor(copy));
    if(!sequential||sequential->lengthInSamples!=a->lengthInSamples)return false;
    const int count=int(std::min<juce::int64>(a->lengthInSamples,480000));
    juce::AudioBuffer<float> reference(int(a->numChannels),count),slice(int(a->numChannels),1024);
    if(!sequential->read(&reference,0,count,0,true,true)||!(reference.getMagnitude(0,count)>0))return false;
    for(int from:{count-1024,0,2048,count/2,0})
    {
        if(!b->read(&slice,0,1024,from,true,true))return false;
        for(int ch=0;ch<slice.getNumChannels();++ch)for(int i=0;i<1024;++i)
            if(!std::isfinite(slice.getSample(ch,i))||slice.getSample(ch,i)!=reference.getSample(ch,from+i))return false;
    }
    if(!input.hasIdenticalContentTo(copy))return false;
    sequential.reset();
    if(!a->read(&slice,0,1024,a->lengthInSamples-1024,true,true))return false;

    // An independent decoder can seek to the wrong syllable far into a long MP3.
    // Exercise the actual file job, including its fractional-sample alignment read.
    backend::RenderService renderer;
    const auto frames = int(std::min<juce::int64>(32768, a->lengthInSamples / 8));
    const auto start = a->lengthInSamples / 5 * 4;
    juce::AudioBuffer<float> expected(int(a->numChannels), frames + 1);
    if (!a->read(&expected, 0, frames + 1, start, true, true)) return false;
    for (auto mode : { backend::PitchRenderBackend::speech, backend::PitchRenderBackend::mld5 })
    {
        const auto fraction = mode == backend::PitchRenderBackend::speech ? 0.75f : 0.f;
        backend::Mld5FileRenderRequest request;
        request.pitchBackend = mode;
        request.sourceFile = copy;
        request.sourceOffsetSeconds = (static_cast<double>(start) + fraction) / a->sampleRate;
        request.sourceDurationSeconds = request.targetDurationSeconds = frames / a->sampleRate;
        request.preserveUneditedSource = true;
        auto result = std::make_shared<std::promise<backend::RenderedAudio>>();
        auto future = result->get_future();
        renderer.renderMld5File(std::move(request), [result](backend::RenderedAudio audio)
        {
            result->set_value(std::move(audio));
        });
        if (future.wait_for(std::chrono::seconds(30)) != std::future_status::ready) return false;
        const auto rendered = future.get();
        if (rendered.backend != "native-source-preserved" || rendered.warning.isNotEmpty()
            || rendered.sampleRate != a->sampleRate || rendered.buffer.getNumSamples() != frames
            || rendered.buffer.getNumChannels() != expected.getNumChannels()) return false;
        for (int ch = 0; ch < expected.getNumChannels(); ++ch)
            for (int i = 0; i < frames; ++i)
            {
                const float x = expected.getSample(ch, i), y = expected.getSample(ch, i + 1);
                const float actual = rendered.buffer.getSample(ch, i);
                if (!std::isfinite(actual) || std::abs(actual - (x + (y - x) * fraction)) > 1.e-6f)
                    return false;
            }
        std::cout << (fraction > 0 ? "speech_fractional_crop" : "mld5_integer_crop")
                  << "_matches_analysis_pcm=PASS" << std::endl;
    }
    const auto oldStamp=backend::audioSourceStamp(copy);
    if(!copy.setLastModificationTime(copy.getLastModificationTime()+juce::RelativeTime::seconds(3.)))return false;
    auto replaced=backend::openProjectReader(formats,copy);
    if(!replaced||backend::audioSourceStamp(copy)==oldStamp||backend::sharedPcm(*replaced)==backend::sharedPcm(*a))return false;
    return replaced->read(&slice,0,1024,0,true,true)&&a->read(&slice,0,1024,0,true,true);
}

inline bool trackPitch(const juce::File& out)
{
    const auto source=out.getChildFile("220.wav"); if(!out.createDirectory()||!tone(source))return false;
    auto data=pairFixture(source); auto& note=data.tracks[0].clips[0].notes[0];
    note.pitchControlPoints={{0,63.f},{1,64.f}}; note.sourceMidiCenter=91;
    auto second=data.tracks.front(); second.id="untouched"; second.clips[0].id="other";
    for(auto& n:second.clips[0].notes)n.id+="-other";
    data.tracks.push_back(second); ProjectModel model; model.resetDocument(data);
    auto staged=model.snapshot(); staged.tracks.resize(1); juce::String error;
    const auto rev=model.revisionNumber(); const auto doc=model.documentIdentity();
    if(!backend::AnalysisService::reanalyseProjectSourcePitch(staged,backend::AnalysisService::configFromEnvironment(),error))
    {std::cerr<<error<<std::endl;return false;}
    auto merged=model.snapshot(); merged.tracks[0]=staged.tracks[0];
    if(!model.replaceIfCurrent(merged,doc,rev)||model.replaceIfCurrent(data,doc,rev))return false;
    const auto result=model.snapshot(); const auto& n=result.tracks[0].clips[0].notes[0];
    return n.sourcePitchMeasured&&std::abs(n.sourceMidiCenter-57)<1&&n.pitchControlPoints.size()==2
        &&n.pitchControlPoints.back().targetMidi==64&&result.tracks[1].clips[0].notes[0].sourceMidiCenter==91
        &&model.undo()&&model.snapshot().tracks[0].clips[0].notes[0].sourceMidiCenter==91&&model.redo()
        &&model.save(out.getChildFile("reanalysed.hjpx"),error);
}

inline bool importDisplay(const juce::File& out,const juce::File& input,bool tts)
{
    if(!input.existsAsFile()||!out.createDirectory())return false;
    const auto hash=juce::SHA256(input).toHexString(); juce::String error;
    ProjectModel model; I18n strings; juce::PropertiesFile::Options options; options.applicationName="import-check";
    juce::PropertiesFile prefs(out.getChildFile("test.settings"),options);
    const auto initial=model.snapshot(); const auto owner=initial.materialBrowserSessionId;
    const auto pending=TtsMaterialMove::pendingFolder(prefs.getFile(),initial.ttsStagingId());
    auto file=out.getChildFile(input.getFileName());
    if(tts)
    {
        if(!input.hasFileExtension("wav")||pending==juce::File{})return false;
        AssetManagerComponent manager(strings,prefs); manager.setProjectVoicebanks(initial);
        manager.getTtsMaterialFolder=[&](const auto& key){return key==owner?pending:juce::File{};};
        manager.onBrowserStateChanged=[&](const auto& state,const auto& key){return model.setMaterialBrowserState(state,key);};
        file=manager.importGeneratedAudio(input,owner,error);
        if(file.getParentDirectory()!=pending||!file.hasIdenticalContentTo(input)||!manager.materialRoots().contains(pending.getFullPathName()))return false;
    }
    else if(!input.copyFileTo(file))return false;
    juce::AudioFormatManager formats; formats.registerBasicFormats(); auto reader=backend::createAudioReader(formats,file);
    if(!reader||reader->sampleRate<=0||reader->lengthInSamples<=0)return false;
    const auto id=model.addAudioFile(file,reader->lengthInSamples/reader->sampleRate);
    const auto seed=model.snapshot(); if(id.isEmpty()||seed.tracks.empty()||seed.tracks[0].clips.empty())return false;
    const auto& clip=seed.tracks[0].clips[0]; if(clip.id!=id||clip.sourceFile!=file)return false;
    PianoRollComponent roll(model,strings); roll.setFocusedTrack(seed.tracks[0].id); roll.setFocusedClip(id);
    roll.setSize(1200,2700); roll.setShowNativeWaveforms(true); roll.setPixelsPerSecond(250);
    const auto picture=[&](const char* name){model.dispatchPendingMessages();roll.diagnosticRefresh();
        auto stream=out.getChildFile(name).createOutputStream();return stream&&juce::PNGImageFormat{}.writeImageToStream(roll.createComponentSnapshot(roll.getLocalBounds()),*stream);};
    if(!picture("pending.png"))return false;
    auto config=backend::AnalysisService::configFromEnvironment(); config.preserveFullSourcePitch=true;
    const auto facts=backend::AnalysisService::analyse(file,config,error);
    if(facts.notes.empty()||!model.setClipAudioAnalysis(id,facts.notes,clip,model.documentIdentity()))return false;
    if(!facts.sourcePitchNotes.empty())model.setNativeTrimSourceAnalysis(file,facts.sourcePitchNotes);
    if(!picture("analysed.png")||roll.diagnosticNotes().empty())return false;
    const auto measured=model.snapshot(); const auto& notes=measured.tracks[0].clips[0].notes;
    if(!std::any_of(notes.begin(),notes.end(),[](const auto& n){return n.sourcePitchMeasured&&!n.nativeUnpitched&&!n.contour.empty();}))return false;
    const auto project=out.getChildFile(tts?"tts.hjpx":"import.hjpx");
    if(tts)
    {
        ProjectModel::SavePoint point; std::uint64_t rev; std::shared_ptr<TtsMaterialMove> published;
        auto captured=model.persistenceSnapshot(point,rev);
        if(!ProjectModel::saveWithPendingTts(captured,project,pending,published,error)||!published||!model.adoptTtsSave(*published,point,rev))return false;
    }
    else if(!model.save(project,error))return false;
    ProjectModel cold; if(!cold.load(project,error))return false;
    const auto reopened=cold.snapshot(); if(reopened.tracks.empty()||reopened.tracks[0].clips.empty())return false;
    const auto& result=reopened.tracks[0].clips[0];
    return result.notes.size()==notes.size()&&result.sourceFile.hasIdenticalContentTo(input)&&juce::SHA256(input).toHexString()==hash
        &&(!tts||(result.sourceFile.getParentDirectory()==project.getSiblingFile(juce::String::fromUTF8("无中生有"))
            &&runTtsTransferSmoke(out.getChildFile("transfer"))));
}
}
