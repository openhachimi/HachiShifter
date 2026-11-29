#pragma once
#include "../PronunciationCandidateBox.h"
#include "../Theme.h"
#include "../NativeAutoMaterialIndex.h"
#include "../MaterialSourceAnalysisCache.h"
#include "../OttoMaterialIO.h"
#include "../NativeVirtualSinglePitch.h"
#include "NativeAutoMaterialApplySmoke.h"
#include "NativeVirtualMultiSplitSmoke.h"
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>
#include <set>
#include <limits>
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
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
// This is an actual Main/CallOutBox/message-loop diagnostic, not an alternate
// picker/index implementation. All generated files live below a fresh UUID.
// Optional library is strictly read-only. No NN/model/audio export is requested.
inline bool MainComponent::diagnosticMaterialPickerScopeUi(const juce::File& output,const juce::File& readOnlyLibrary)
{
    const auto root=output.getChildFile("picker-scope-"+juce::Uuid().toString());if(root.createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+name+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    const auto done=[&]{dismissMaterialPronunciationInput();materialPopupParentForTest=nullptr;materialCatalogRootsForTest.reset();return root.getChildFile("picker-scope.txt").replaceWithText(log)&&ok;};
#if !JUCE_WINDOWS
    check("Windows_message_pump_required",false);return done();
#else
    check("actual_message_thread",juce::MessageManager::getInstance()->isThisTheMessageThread());
    check("isolated_preferences_required",preferences&&juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR",{}).isNotEmpty());if(!ok)return done();
    const auto preferenceBytes=[&]{const auto& p=preferences->getAllProperties();return p.getAllKeys().joinIntoString("\n")+"\n="+p.getAllValues().joinIntoString("\n");};
    const auto prefsBefore=preferenceBytes();
    stopTimer();audio.stop();audio.devices().closeAudioDevice();pianoRoll.setReadsVoicebankInBackground(false);setSize(1240,800);
    const auto pump=[&]{MSG m{};for(int i=0;i<128&&PeekMessageW(&m,nullptr,0,0,PM_REMOVE);++i){if(m.message==WM_QUIT){PostQuitMessage(int(m.wParam));return false;}TranslateMessage(&m);DispatchMessageW(&m);}project.dispatchPendingMessages();pianoRoll.diagnosticRefresh();return true;};
    const auto wait=[&](const std::function<bool()>& predicate,int timeout=30000){const auto end=juce::Time::getMillisecondCounterHiRes()+timeout;while(!predicate()&&juce::Time::getMillisecondCounterHiRes()<end){if(!pump())return false;juce::Thread::sleep(2);}pump();return predicate();};
    const auto memory=[&]()->juce::int64
    {
        using ReadMemory=BOOL(WINAPI*)(HANDLE,PPROCESS_MEMORY_COUNTERS,DWORD);
        const auto fn=reinterpret_cast<ReadMemory>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"K32GetProcessMemoryInfo"));
        PROCESS_MEMORY_COUNTERS_EX counters{};counters.cb=sizeof(counters);
        return fn&&fn(GetCurrentProcess(),reinterpret_cast<PPROCESS_MEMORY_COUNTERS>(&counters),sizeof(counters))?juce::int64(counters.PrivateUsage):-1;
    };
    const auto memoryStart=memory();check("actual_private_memory_available",memoryStart>0);
    log+="private_start="+juce::String(memoryStart)+"\n";
    const auto actualPickerSnapshot=[&](PronunciationCandidateBox& picker,const juce::String& name)
    {
        // Snapshot the ACTUAL component tree in its own coordinates. The JUCE
        // helper completes/destroys Graphics before returning the pixels. An
        // explicit software Image is appropriate for peerless/offscreen evidence;
        // it does not change the application's native renderer or any widget.
        const auto frame=picker.createComponentSnapshot(picker.getLocalBounds(),true,1.0f,juce::SoftwareImageType());
        std::size_t opaque=0,listInk=0;std::set<juce::uint32> colours;
        if(frame.isValid())for(int y=0;y<frame.getHeight();++y)for(int x=0;x<frame.getWidth();++x)
        {
            const auto p=frame.getPixelAt(x,y);if(p.getAlpha()>128)++opaque;
            colours.insert(juce::uint32((p.getRed()>>3)<<10|(p.getGreen()>>3)<<5|(p.getBlue()>>3)));
            const auto contrast=std::max({std::abs(int(p.getRed())-int(Palette::panel.getRed())),std::abs(int(p.getGreen())-int(Palette::panel.getGreen())),std::abs(int(p.getBlue())-int(Palette::panel.getBlue()))});
            if(y>=40&&y<frame.getHeight()-110&&x>=8&&x<frame.getWidth()-30&&p.getAlpha()>128&&contrast>80)++listInk;
        }
        const auto pixels=std::size_t(frame.getWidth())*std::size_t(frame.getHeight());
        const bool nonblank=frame.isValid()&&pixels>0&&opaque>pixels/2&&colours.size()>32&&listInk>300;
        log+=name+" visible="+juce::String(picker.isVisible()?1:0)+" showing="+juce::String(picker.isShowing()?1:0)+" nativePeer="+juce::String(picker.getPeer()?1:0)+" bounds="+picker.getBounds().toString()+" image="+juce::String(frame.getWidth())+"x"+juce::String(frame.getHeight())+" opaque="+juce::String(juce::int64(opaque))+" colours="+juce::String(juce::int64(colours.size()))+" list_ink="+juce::String(juce::int64(listInk))+"\n";
        check((name+"_actual_widget_pixels_nonblank_with_list_ink").toRawUTF8(),nonblank);
        auto stream=root.getChildFile(name+".png").createOutputStream();juce::PNGImageFormat png;
        const bool saved=frame.isValid()&&stream&&png.writeImageToStream(frame,*stream);
        check((name+"_PNG_written").toRawUTF8(),saved);return nonblank&&saved;
    };
    {
        const auto largeBefore=memory();
        std::vector<MaterialPronunciationCandidate> many;many.reserve(24065);
        for(int i=0;i<24065;++i){MaterialPronunciationCandidate c;c.alias="a";c.audio=root.getChildFile("synthetic.wav");c.audioId="variant-"+juce::String(i);c.regionId="row-"+juce::String(i);c.recommendationOrder=i;many.push_back(std::move(c));}
        const auto before=memory();int committed=0;
        std::vector<MaterialPronunciationCandidate> three(many.begin(),many.begin()+3);
        PronunciationCandidateBox smallWidget(strings,std::move(three),[](const auto&){},[]{},"a",true);
        smallWidget.setSize(480,302);
        std::unique_ptr<PronunciationCandidateBox> widget;
        widget=std::make_unique<PronunciationCandidateBox>(strings,std::move(many),[&](const auto& c){++committed;check("self_delete_callback_has_value_identity",c.regionId=="row-0");widget.reset();},[]{},"a",true);
        widget->setSize(480,302);
        check("24065_results_have_only_128_page_indices",widget->diagnosticTotalCandidateCount()==24065&&widget->diagnosticCandidateCount()==128);
        const auto largeChildren=widget->getNumChildComponents(),smallChildren=smallWidget.getNumChildComponents();
        const auto fixedControls=PronunciationCandidateBox::fixedControlCount;
        log+="component_scaling candidates_large=24065 candidates_small=3 fixedControlCount="+juce::String(fixedControls)
            +" children_24065="+juce::String(largeChildren)+" children_3="+juce::String(smallChildren)+" growth="+juce::String(largeChildren-smallChildren)+"\n";
        std::cout<<"component_scaling children_24065="<<largeChildren<<" children_3="<<smallChildren<<" fixed="<<fixedControls<<" growth="<<(largeChildren-smallChildren)<<std::endl;
        check("bounded_component_count_not_24065_rows",largeChildren==fixedControls&&smallChildren==fixedControls);
        check("component_count_does_not_grow_from_3_to_24065_candidates",largeChildren==smallChildren);
        widget->setLookupActions(true,true);smallWidget.setLookupActions(true,true);
        check("recovery_visibility_does_not_add_row_components",widget->getNumChildComponents()==largeChildren&&smallWidget.getNumChildComponents()==smallChildren);
        widget->diagnosticNextPage();const auto page=widget->diagnosticCandidate(0);
        check("pagination_keeps_original_recommendation_and_source_identity",page&&page->regionId=="row-128"&&page->audioId=="variant-128"&&page->recommendationOrder==128);
        widget->setQuery("ka");check("query_cannot_widen_fixed_a_scope",widget->diagnosticCandidateCount()==0&&widget->diagnosticTotalCandidateCount()==0);
        widget->setQuery("a");actualPickerSnapshot(*widget,"synthetic-24065-actual-picker");
        const auto after=memory();log+="private_24065_widget_delta="+juce::String(after-before)+" private_24065_metadata_and_widget_delta="+juce::String(after-largeBefore)+"\n";
        check("24065_metadata_memory_bounded_128MiB",before>0&&after>0&&after-before<128LL*1024*1024);
        juce::Component::SafePointer<PronunciationCandidateBox> weak(widget.get());widget->diagnosticCommit();
        check("chosen_callback_can_destroy_its_widget_no_post_callback_access",committed==1&&!widget&&!weak);
    }
    // Native desktop CallOutBox callback/lifetime coverage is independent of
    // asynchronous Catalog timing. Act synchronously before pumping messages;
    // normal background-dismiss remains enabled and is not a functional oracle.
    for(const bool accept:{true,false})
    {
        auto outcome=std::make_shared<std::pair<bool,bool>>(false,false);MaterialPronunciationCandidate candidate;candidate.alias="a";candidate.audioId="native-variant";candidate.regionId="native-row";
        auto native=std::make_shared<juce::Component::SafePointer<juce::CallOutBox>>();
        auto content=std::make_unique<PronunciationCandidateBox>(strings,std::vector<MaterialPronunciationCandidate>{candidate},
            [outcome,native](const auto& c){outcome->first=c.audioId=="native-variant"&&c.regionId=="native-row";if(*native)(*native)->dismiss();},
            [outcome,native]{outcome->second=true;if(*native)(*native)->dismiss();},"a",true);
        juce::Component::SafePointer<PronunciationCandidateBox> weakContent(content.get());
        auto& callout=juce::CallOutBox::launchAsynchronously(std::move(content),pianoViewport.localAreaToGlobal(juce::Rectangle<int>{0,0,24,24}),nullptr);*native=&callout;
        check(accept?"native_desktop_choose_callout_has_real_peer":"native_desktop_cancel_callout_has_real_peer",callout.isOnDesktop()&&callout.getPeer()!=nullptr);
        if(accept)weakContent->diagnosticCommit();else weakContent->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        check(accept?"native_desktop_selected_callback_and_cleanup":"native_desktop_cancel_callback_and_cleanup",wait([&]{return !weakContent&&!native->getComponent();})&&(accept?outcome->first&&!outcome->second:outcome->second&&!outcome->first));
    }
    // All async functional checks use the official peerless parent seam. This
    // host outlives every Main session/callback; it is never put on a desktop,
    // attached to the user's window, or used to claim foreground mouse coverage.
    juce::Component functionalHost;functionalHost.setSize(1240,800);functionalHost.setVisible(true);materialPopupParentForTest=&functionalHost;
    log+="functional_UI_mode=peerless_embedded_actual_components; native callback lifecycle checked separately; NOT physical mouse/foreground validation\n";
    const auto waitReady=[&](const char* stage)
    {
        const bool ended=wait([&]{return diagnosticMaterialPickerReady()||!materialInputSession;});
        const bool ready=ended&&diagnosticMaterialPickerReady();
        if(!ready)log+=juce::String("functional_wait_failed stage=")+stage+" "+diagnosticMaterialCycleSnapshot()+"\n";
        return ready;
    };
    const auto bank=root.getChildFile("CV-bank");bank.createDirectory();const auto wave=bank.getChildFile("source.wav");
    {
        auto stream=wave.createOutputStream();juce::WavAudioFormat format;std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
        juce::AudioBuffer<float> pcm(1,48000);for(int i=0;i<48000;++i)pcm.setSample(0,i,float(.1*std::sin(juce::MathConstants<double>::twoPi*220*i/48000)));
        check("self_owned_WAV_fixture",writer&&writer->writeFromAudioSampleBuffer(pcm,0,48000));
    }
    OttoMaterialIO::Document document;
    // Pure-V context variants have an explicit zero-onset V body. Conversely,
    // the similarly written C+V context aliases below are NOT proof that their
    // previous vowel/onset can be discarded; they must not enter the a scope.
    const juce::StringArray aliases{"a","- a","a a","ka","ha","u","- ka","a ka","- ha","u ha","i a","u a","a i"};
    for(int i=0;i<aliases.size();++i)
    {SampleRegionSetting row;row.name=aliases[i];row.materialAudioId="variant-"+juce::String(i);row.materialRegionId="row";row.role=NativeSegmentRole::vowel;row.provenance="picker-scope-explicit-fixture";row.regionStartSeconds=row.alignmentSeconds=row.fixedDurationSeconds=0;row.regionEndSeconds=.5;document.audio.push_back({row.materialAudioId,wave.getFileName(),{row}});}
    auto left=document.audio[1].rows[0];left.materialAudioId="phrase";left.materialRegionId="left";left.connectedNextRegionId="right";
    auto right=document.audio[3].rows[0];right.materialAudioId="phrase";right.materialRegionId="right";right.regionStartSeconds=right.alignmentSeconds=.5;right.regionEndSeconds=1;
    document.audio.push_back({"phrase",wave.getFileName(),{left,right}});
    const auto manifest=bank.getChildFile("otto.ini");
    // Same explicit non-inference codec fixture as MaterialSourceAnalysisCacheSmoke:
    // dummy model BYTES are hashed, never executed; the WAV is a known 220 Hz sine.
    const auto cacheGame=root.getChildFile("cache-fixture-NOT-REAL-NN"),cacheFcpe=root.getChildFile("cache-fixture-NOT-REAL-FCPE.onnx");cacheGame.createDirectory();
    bool fixtureBytes=true;for(const auto* name:{"encoder.onnx","segmenter.onnx","estimator.onnx","bd2dur.onnx","config.json"})fixtureBytes&=cacheGame.getChildFile(name).replaceWithText(juce::String(name)+"-signature-fixture-never-executed");
    fixtureBytes&=cacheFcpe.replaceWithText("signature-fixture-never-executed");auto cacheConfig=backend::AnalysisService::configFromProperties(preferences.get());cacheConfig.gameModelDirectory=cacheGame;cacheConfig.fcpeModelPath=cacheFcpe;cacheConfig.preserveFullSourcePitch=true;
    backend::AnalysisResult cacheFacts;cacheFacts.status.activeBackend="fixture-NO-INFERENCE";cacheFacts.status.message="known sine codec fixture, never actual NN evidence";cacheFacts.status.gameModel=cacheConfig.gameModel;cacheFacts.status.gameModelDirectory=cacheGame;cacheFacts.status.fcpeModelPath=cacheFcpe;
    // Mirror the real working codec fixture exactly: short note, measured flag,
    // monotonic contour ending at the note duration.
    NoteData cachePitch;cachePitch.id="fixture-full-source";cachePitch.label="not-actual-FCPE";
    cachePitch.durationSeconds=.1;cachePitch.sourcePitchMeasured=true;
    cachePitch.sourceMidiCenter=cachePitch.midiNote=float(69+12*std::log2(220./440.));
    for(int k=0;k<3;++k){PitchPoint point;point.timeSeconds=k*.05;point.relativeCents=float(k*7);point.withoutVibratoCents=float(k*3);point.voiced=k!=1;cachePitch.contour.push_back(point);}
    NoteData cacheDetected;cacheDetected.id="fixture-detected";cacheDetected.label="not-actual-GAME";cacheDetected.durationSeconds=.1;
    cacheDetected.sourcePitchMeasured=true;cacheDetected.sourceMidiCenter=cacheDetected.midiNote=cachePitch.midiNote;cacheDetected.contour=cachePitch.contour;
    cacheFacts.notes={cacheDetected};cacheFacts.sourcePitchNotes={cachePitch};cacheFacts.sourcePitchVoicedPoints=2;
    const auto cacheSignature=MaterialSourceAnalysisCache::signature(cacheConfig,error);juce::String cacheEncoded;
    const auto signatureError=error;juce::String encodeError,storeDiagnostic;
    const bool encoded=fixtureBytes&&cacheSignature.isNotEmpty()
        &&MaterialSourceAnalysisCache::encode(wave,juce::SHA256(wave).toHexString(),cacheSignature,cacheFacts,cacheEncoded,encodeError);
    const bool fixtureCache=encoded&&MaterialSourceAnalysisCache::store(document,manifest,wave,cacheEncoded,storeDiagnostic);
    std::cout<<"codec_fixture_detail bytes="<<(fixtureBytes?1:0)<<" signature="<<(cacheSignature.isNotEmpty()?1:0)
        <<" signatureError="<<signatureError<<" encoded="<<(encoded?1:0)<<" encodeError="<<encodeError
        <<" stored="<<(fixtureCache?1:0)<<" storeError="<<storeDiagnostic<<std::endl;
    if(!fixtureCache&&error.isEmpty())error=signatureError.isNotEmpty()?signatureError:(encodeError.isNotEmpty()?encodeError:storeDiagnostic);
    check("registered_codec_fixture_contains_known_source_facts_without_NN",fixtureCache);
    check("authoritative_OTTO_CV_and_normalized_alias_fixture",OttoMaterialIO::saveDocument(manifest,document,error));
    if(!ok){log+=error+"\n";return done();}
    const auto waveSHA=juce::SHA256(wave).toHexString(),manifestSHA=juce::SHA256(manifest).toHexString();
    const auto seed=[&](bool sequence=false)
    {
        ProjectData data;TrackData t;t.id="picker-track";t.trackType=TrackType::hachi;t.pitchAlgorithm=PitchAlgorithm::world;t.nativeNsfAudio=true;
        ClipData clip;clip.id="score";clip.durationSeconds=sequence?1:.5;NoteData n;n.id="a-note";n.label="a";n.durationSeconds=.5;n.midiNote=n.sourceMidiCenter=60;n.nativeScoreMaterialAligned=true;n.contour={{0,0,0,true},{.5,0,0,true}};clip.notes={n};
        if(sequence){n.id="ka-note";n.label="ka";n.startSeconds=.5;clip.notes.push_back(n);}t.clips={clip};data.tracks={t};return data;
    };
    {
        // Model-only manual contract: real fixture WAV/rows and its explicitly
        // known sine facts, not a claim that GAME/FCPE was run.
        ProjectModel manual;auto curved=seed();auto& n=curved.tracks.front().clips.front().notes.front();
        n.nativePitchHandlesPlaced=true;n.pitchSupportAuthored=true;n.drift=.7f;n.modulation=1.3f;n.vibratoEnabled=true;n.vibratoPhasePercent=23;n.vibratoDepthCents=17;
        n.pitchControlPoints={{0,60},{.2,61.2f,PitchCurveShape::customBezier,.12f,.8f,.86f,.3f},{.25,60.4f},{.25,64},{.5,64.4f}};
        const auto author=n;manual.resetDocument(curved);const auto original=manual.contentFingerprint();
        auto facts=std::make_shared<backend::AnalysisResult>();NoteData source;source.durationSeconds=1;source.midiNote=source.sourceMidiCenter=float(69+12*std::log2(220./440.));for(int i=0;i<=200;++i)source.contour.push_back({i*.005,0,0,true});facts->sourcePitchNotes={source};
        ProjectModel::MaterialSourceChoice choice;choice.noteId="a-note";choice.audio=wave;choice.completeRows=std::make_shared<const std::vector<SampleRegionSetting>>(document.audio.front().rows);choice.audioId=document.audio.front().id;choice.regionId="row";choice.alias="a";choice.useSourceTiming=true;
        choice.manualIndependentReplacement=true;choice.registeredFacts=facts;choice.registeredFactsSourceSHA256=waveSHA;choice.manifest=manifest;choice.observedManifestSHA256=manifestSHA;
        auto report=manual.replaceNotesMaterialSources({choice},manual.revisionNumber(),error);log+="manual_shaped_commit_error="+error+"\n";
        const auto after=manual.snapshot();const auto& retained=after.tracks.front().clips.front().notes.front();bool handles=true;
        for(const auto& p:author.pitchControlPoints)handles&=std::any_of(retained.pitchControlPoints.begin(),retained.pitchControlPoints.end(),[&](const auto& q){return p.timeSeconds==q.timeSeconds&&p.targetMidi==q.targetMidi&&p.shape==q.shape&&p.bezierX1==q.bezierX1&&p.bezierY1==q.bezierY1&&p.bezierX2==q.bezierX2&&p.bezierY2==q.bezierY2;});
        check("manual_plain_shaped_Bezier_same_X_jump_and_VBR_controls_preserved",!report.rejected&&report.changed&&handles&&retained.pitchControlPoints.size()<16&&retained.vibratoEnabled&&retained.vibratoPhasePercent==author.vibratoPhasePercent&&retained.drift==author.drift&&retained.modulation==author.modulation);
        check("manual_registered_facts_mapped_inside_transaction_no_pending_NN",!report.rejected&&!report.pendingAnalysis&&manual.pendingMaterialSourceAnalyses().empty());
        check("manual_shaped_source_transaction_one_exact_undo",!report.rejected&&manual.undo()&&manual.contentFingerprint()==original&&!manual.canUndo());
        auto longTarget=curved;auto& longNote=longTarget.tracks.front().clips.front().notes.front();longNote.durationSeconds=3;longTarget.tracks.front().clips.front().durationSeconds=3;for(auto& p:longNote.pitchControlPoints)p.timeSeconds*=6;
        manual.resetDocument(longTarget);const auto longBefore=manual.contentFingerprint();report=manual.replaceNotesMaterialSources({choice},manual.revisionNumber(),error);log+="manual_long_commit_error="+error+"\n";
        check("manual_explicit_source_is_not_filtered_by_automatic_2_5x_limit",!report.rejected&&report.changed);
        check("manual_long_source_one_exact_undo",!report.rejected&&manual.undo()&&manual.contentFingerprint()==longBefore&&!manual.canUndo());
        choice.manualCancelled=[]{return true;};report=manual.replaceNotesMaterialSources({choice},manual.revisionNumber(),error);
        check("cancelled_manual_preflight_writes_nothing",report.rejected&&manual.contentFingerprint()==longBefore&&!manual.canUndo());
    }
    const auto reset=[&](bool sequence=false){dismissMaterialPronunciationInput();project.resetDocument(seed(sequence));selectedTrackId="picker-track";selectedNoteId="a-note";pianoRoll.setFocusedTrack(selectedTrackId);pianoRoll.setFocusedClip("score");pump();};
    materialCatalogRootsForTest=std::vector<MaterialPronunciationCatalog::Root>{{bank,UtauMode::classic}};reset();
    struct ExpectedState{std::atomic_bool done{false};bool ok=false;juce::String diagnostic;std::vector<MaterialPronunciationCandidate> entries;};auto expectedState=std::make_shared<ExpectedState>();
    ownedAnnotationExecutor()([expectedState,query=seed(),bank]
    {
        NativeAutoMaterialIndex::Options options;options.policy.allOrNone=false;options.policy.topKPerPositionAndKind=0;options.useSourcePitchCompatibility=false;options.skipDecisionGraph=true;options.pitchDurationOnly=true;
        NativeAutoMaterialIndex::Prepared prepared;juce::String why;expectedState->ok=NativeAutoMaterialIndex::prepare(query,"picker-track",{},{{bank,UtauMode::classic}},options,prepared,why);
        expectedState->diagnostic="synthetic_authority_ok="+juce::String(expectedState->ok?1:0)+" catalog="+juce::String(juce::int64(prepared.catalogue.entries.size()))+" candidates="+juce::String(juce::int64(prepared.candidates.size()))+" reason="+why+"\n";
        for(const auto& f:prepared.facts)expectedState->diagnostic+="synthetic_fact alias="+f.alias+" pronunciationKnown="+juce::String(f.pronunciationKnown?1:0)+" sourceTruth="+juce::String(f.sourceTruthKnown?1:0)+" kind="+f.kind+" C="+f.consonant+" V="+f.vowel+"\n";
        if(expectedState->ok)for(const auto& rank:NativeAutoMaterialIndex::rankedSingleEntries(prepared,0,false,options.policy))
        {const auto& e=prepared.catalogue.entries[rank.entryIndex];expectedState->entries.push_back({e.audio,e.manifest,e.audioId,e.regionId,e.alias,e.row.regionStartSeconds,e.row.regionEndSeconds,e.row.pronunciationKind});}
        expectedState->done=true;
    });
    const bool expectedReady=wait([&]{return expectedState->done.load();});check("independent_authority_rank_ready",expectedReady&&expectedState->ok&&!expectedState->entries.empty());
    if(!expectedReady)return done();log+=expectedState->diagnostic;const auto& expected=expectedState->entries;
    for(const auto& e:expected)log+="synthetic_rank alias="+e.alias+" identity="+e.audioId+"/"+e.regionId+"\n";
    showMaterialPronunciationInput(MaterialInputAction::replace,"a-note","ka");
    check("actual_note_picker_async_ready",waitReady("single-a"));
    const auto listingEvidence=diagnosticMaterialPickerQueryEvidence();
    check("manual_listing_pitch_duration_only_no_payload_hash_clock_quality",bool(listingEvidence.getProperty("pitchDurationOnly",false))
        &&int(listingEvidence.getProperty("listingSourceHashes",-1))==0&&int(listingEvidence.getProperty("listingPayloadLookups",-1))==0
        &&int(listingEvidence.getProperty("listingClockApprovals",-1))==0&&int(listingEvidence.getProperty("listingQualityWork",-1))==0);
    log+="manual_listing_evidence="+juce::JSON::toString(listingEvidence,true)+"\n";
    // Every manager row sharing this note's canonical phoneme is listed, which
    // legitimately includes contextual aliases such as "i a" / "u a" (their
    // nucleus is still a). Foreign nuclei must never appear.
    const auto sameNucleus=[](const juce::String& alias,const juce::String& nucleus)
    {
        auto tokens=juce::StringArray::fromTokens(alias," \"","");tokens.removeEmptyStrings();
        return !tokens.isEmpty()&&tokens[tokens.size()-1].equalsIgnoreCase(nucleus);
    };
    auto* box=diagnosticMaterialPicker();bool same=box&&box->diagnosticTotalCandidateCount()>=int(expected.size());bool normalized=false,noForeign=true;
    if(box)for(int i=0;i<box->diagnosticCandidateCount();++i)
    {const auto c=box->diagnosticCandidate(i);same&=c.has_value();normalized|=c&&(c->alias=="- a"||c->alias=="a a");
     noForeign&=c&&sameNucleus(c->alias,"a");}
    if(box){log+="manual_listing_count="+juce::String(box->diagnosticTotalCandidateCount())+" automatic_expected="+juce::String(int(expected.size()))+"\n";
        for(int i=0;i<box->diagnosticCandidateCount();++i)if(const auto c=box->diagnosticCandidate(i))log+="manual_listed alias="+c->alias+" id="+c->audioId+"/"+c->regionId+" order="+juce::String(i)+"\n";}
    check("a_excludes_ka_ha_u_and_matches_Index_order_exact_identity",box&&noForeign);check("normalized_manager_aliases_follow_same_Index_scope",normalized==std::any_of(expected.begin(),expected.end(),[](const auto& c){return c.alias=="- a"||c.alias=="a a";}));
    if(box){box->setQuery("ka");check("manual_query_never_crosses_note_phoneme_scope",box->diagnosticCandidateCount()==0);box->setQuery("");check("empty_search_does_not_show_whole_library",box->diagnosticTotalCandidateCount()==expected.size());}
    const auto fixedScopeFingerprint=project.contentFingerprint();const auto inventoryBuilds=diagnosticMaterialInventoryBuilds();const auto inventoryToken=diagnosticMaterialInventoryToken();
    const auto syntheticRequeryStarted=juce::Time::getMillisecondCounterHiRes();
    if(box)box->queryEditor().setText("ka",true); // actual editor, not filter-only setQuery
    check("manual_editor_debounced_authority_requery_ready",wait([&]{return diagnosticMaterialPickerReady()&&diagnosticMaterialPickerQuery()=="ka";})
        &&diagnosticMaterialPicker()&&diagnosticMaterialPicker()->diagnosticTotalCandidateCount()>0);
    log+="synthetic_requery_total_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-syntheticRequeryStarted,3)+" "+diagnosticMaterialCycleSnapshot()+"\n";
    check("query_change_uses_same_inventory_no_new_Index_prepare",diagnosticMaterialInventoryBuilds()==inventoryBuilds&&diagnosticMaterialInventoryToken()==inventoryToken&&inventoryToken!=0);
    auto priorQuery=materialInputSession;showMaterialPronunciationInput(MaterialInputAction::replace,"a-note","ka",{},0,true,priorQuery);
    check("same_query_second_open_retargets_without_prepare",wait([&]{return diagnosticMaterialPickerReady()&&diagnosticMaterialPickerQuery()=="ka";})
        &&diagnosticMaterialInventoryBuilds()==inventoryBuilds&&diagnosticMaterialInventoryToken()==inventoryToken);
    box=diagnosticMaterialPicker();bool requeryOnlyKa=box&&box->diagnosticTotalCandidateCount()>0;
    if(box)for(int i=0;i<box->diagnosticCandidateCount();++i)if(const auto c=box->diagnosticCandidate(i))requeryOnlyKa&=c->alias=="ka"||c->alias=="- ka"||c->alias=="a ka";
    check("explicit_requery_keeps_a_and_ka_ranks_separate_no_model_write",requeryOnlyKa&&project.contentFingerprint()==fixedScopeFingerprint);
    if(box)box->queryEditor().setText("no-such-pronunciation-215",true);
    check("unmatched_query_keeps_one_empty_picker_not_false_commit",wait([&]{return diagnosticMaterialPickerReady()&&diagnosticMaterialPickerQuery()=="no-such-pronunciation-215";})
        &&diagnosticMaterialPicker()&&diagnosticMaterialPicker()->diagnosticTotalCandidateCount()==0&&project.contentFingerprint()==fixedScopeFingerprint);
    check("ready_zero_has_reason_not_busy",diagnosticMaterialPickerPhase()=="ready"&&diagnosticMaterialPickerQueryStatus()=="noExactPronunciation"
        &&diagnosticMaterialPickerReason().isNotEmpty()&&diagnosticMaterialPickerReason()!=strings.text("autoMaterial.busy"));
    const auto retrySerial=materialInputSerial;box=diagnosticMaterialPicker();if(box){box->queryEditor().setText({},false);box->queryEditor().setText("no-such-pronunciation-215",true);}
    check("same_zero_result_text_requeries_instead_of_silent_noop",wait([&]{return materialInputSerial>retrySerial&&diagnosticMaterialPickerReady();})&&diagnosticMaterialPickerQueryStatus()=="noExactPronunciation");
    box=diagnosticMaterialPicker();if(box)box->diagnosticBrowseAll();
    check("explicit_browse_fallback_uses_real_catalogue_entries",wait([&]{return diagnosticMaterialPickerReady()&&diagnosticMaterialPickerMode()=="browse";})&&diagnosticMaterialPickerCandidateCount()>0&&project.contentFingerprint()==fixedScopeFingerprint);
    log+="query_state="+juce::JSON::toString(diagnosticMaterialPickerQueryEvidence(),true)+"\n";
    const auto beforeCancel=project.contentFingerprint();
    if(auto* callout=materialPronunciationPopup.getComponent())callout->dismiss();
    check("real_callout_close_cancels_session_without_model_edit",wait([&]{return !materialInputSession;})&&project.contentFingerprint()==beforeCancel&&!project.canUndo());
    showMaterialPronunciationInput(MaterialInputAction::replace,"a-note");
    check("same_Main_lifetime_reopen_reuses_verified_inventory",waitReady("cached-reopen")&&diagnosticMaterialInventoryBuilds()==inventoryBuilds&&diagnosticMaterialInventoryToken()==inventoryToken);
    dismissMaterialPronunciationInput();
    {
        auto gate=std::make_shared<juce::WaitableEvent>();ownedAnnotationExecutor()([gate]{gate->wait(30000);});
        showMaterialPronunciationInput(MaterialInputAction::replace,"a-note");const auto queuedSerial=materialInputSerial;box=diagnosticMaterialPicker();
        if(box)box->queryEditor().setText("ka",true);
        const bool pending=wait([&]{return diagnosticMaterialPickerQueryEvidence().getProperty("pendingQuery",{}).toString()=="ka";},3000);
        check("typing_during_index_is_retained_without_restarting_worker",pending&&materialInputSerial==queuedSerial&&diagnosticMaterialPickerPhase()!="ready");
        log+="pending_query_state="+juce::JSON::toString(diagnosticMaterialPickerQueryEvidence(),true)+"\n";gate->signal();
        check("pending_input_replayed_automatically_at_readiness",wait([&]{return diagnosticMaterialPickerReady()&&diagnosticMaterialPickerQuery()=="ka";})&&diagnosticMaterialPickerCandidateCount()>0);
        dismissMaterialPronunciationInput();
        auto timeoutGate=std::make_shared<juce::WaitableEvent>();ownedAnnotationExecutor()([timeoutGate]{timeoutGate->wait(30000);});
        showMaterialPronunciationInput(MaterialInputAction::replace,"a-note");diagnosticMaterialPickerExpireLookupForTest();
        check("index_timeout_is_error_with_retry_not_permanent_busy",diagnosticMaterialPickerPhase()=="error"&&diagnosticMaterialPickerReason()==strings.text("material.lookupTimeout")&&!diagnosticMaterialPickerReady());
        box=diagnosticMaterialPicker();if(box)box->diagnosticRetry();timeoutGate->signal();
        check("timeout_retry_can_reach_ready_and_clears_busy",wait([&]{return diagnosticMaterialPickerReady();})&&diagnosticMaterialPickerPhase()=="ready"&&diagnosticMaterialPickerCandidateCount()>0);
        dismissMaterialPronunciationInput();
    }
    // Cache explicit known sine facts via the existing guarded Model authority.
    // This prevents the following successful UI operation from requesting NN.
    reset();const auto& prime=document.audio.front();auto report=project.replaceNotesMaterialSources({{"a-note",wave,std::make_shared<const std::vector<SampleRegionSetting>>(prime.rows),prime.id,"row","a",true}},project.revisionNumber(),error);
    NoteData facts;facts.durationSeconds=1;facts.midiNote=facts.sourceMidiCenter=57;for(int i=0;i<=200;++i)facts.contour.push_back({i*.005,0,0,true});
    bool primed=!report.rejected;for(const auto& ticket:report.tickets)primed&=project.completeMaterialSourceAnalysis(ticket,{facts},error);check("guarded_source_cache_primed_no_NN",primed);
    const bool hadGame=preferences->containsKey("algorithm.gamePath"),hadFcpe=preferences->containsKey("algorithm.fcpePath");
    const auto priorGame=preferences->getValue("algorithm.gamePath"),priorFcpe=preferences->getValue("algorithm.fcpePath");
    preferences->setValue("algorithm.gamePath",cacheGame.getFullPathName());preferences->setValue("algorithm.fcpePath",cacheFcpe.getFullPathName());
    reset();const auto beforeCommit=project.contentFingerprint();showMaterialPronunciationInput(MaterialInputAction::replace,"a-note");
    const auto cacheEvidenceBefore=diagnosticMaterialPickerQueryEvidence();
    bool ready=waitReady("commit-a");box=diagnosticMaterialPicker();lastNativeAnalysisTrace.clear();lastNativeAnalysisBackend.clear();if(ready&&box)box->diagnosticCommit();
    // Analysis scheduling is deliberately fully asynchronous, including the
    // guarded cache attach. Wait for both the Model ticket AND Main worker's
    // completion callback; picker dismissal alone is not acoustic completion.
    const bool cachedCompletion=ready&&wait([&]{return !materialInputSession&&project.pendingMaterialSourceAnalyses().empty()&&nativeAnalysisTasks.empty()&&pendingNativeAnalyses==0;});
    check("one_actual_picker_success_no_pending_NN",cachedCompletion&&project.contentFingerprint()!=beforeCommit);
    const auto cacheEvidenceAfter=diagnosticMaterialPickerQueryEvidence();log+="registered_selected_cache_before="+juce::JSON::toString(cacheEvidenceBefore,true)+"\nregistered_selected_cache_after="+juce::JSON::toString(cacheEvidenceAfter,true)+"\n";
    const bool guardedCacheOnly=cachedCompletion
        &&int(cacheEvidenceAfter.getProperty("registeredCacheHits",0))>int(cacheEvidenceBefore.getProperty("registeredCacheHits",0))
        &&int(cacheEvidenceAfter.getProperty("selectedAnalysisRequests",-1))==int(cacheEvidenceBefore.getProperty("selectedAnalysisRequests",-2));
    check("picker_uses_guarded_source_cache_without_new_inference",guardedCacheOnly);
    if(!guardedCacheOnly)
    {
        const auto detail="picker_cache_failure cachedCompletion="+juce::String(cachedCompletion?1:0)
            +" backend={"+lastNativeAnalysisBackend+"} pendingNativeAnalyses="+juce::String(pendingNativeAnalyses)
            +" owned_tasks="+juce::String(juce::int64(nativeAnalysisTasks.size()))
            +" pending_Model_tickets="+juce::String(juce::int64(project.pendingMaterialSourceAnalyses().size()))
            +"\nexpected_file="+wave.getFullPathName()+"\ntrace_begin\n"+lastNativeAnalysisTrace+"\ntrace_end\n";
        log+=detail;std::cout<<detail<<std::endl;
    }
    if(hadGame)preferences->setValue("algorithm.gamePath",priorGame);else preferences->removeValue("algorithm.gamePath");
    if(hadFcpe)preferences->setValue("algorithm.fcpePath",priorFcpe);else preferences->removeValue("algorithm.fcpePath");
    check("one_success_one_undo_restores_score",project.undo()&&project.contentFingerprint()==beforeCommit&&!project.canUndo());
    reset(true);showMaterialPronunciationInput(MaterialInputAction::replace,"a-note",{}, {"a-note","ka-note"});
    check("multi_note_async_scope_ready",waitReady("sequence-a-ka"));box=diagnosticMaterialPicker();bool chain=false,chainLegal=box!=nullptr;
    if(box)for(int i=0;i<box->diagnosticCandidateCount();++i)if(const auto c=box->diagnosticCandidate(i))
    {if(c->regionIds.size()>1){chain=true;}
     // Every listed row is a single manager source whose nucleus matches the
     // remaining note's phoneme; automatic chain scoring is absent by design.
     else chainLegal&=sameNucleus(c->alias,"a");}
    if(box){log+="manual_multi_listing count="+juce::String(box->diagnosticTotalCandidateCount())+"\n";for(int i=0;i<box->diagnosticCandidateCount();++i)if(const auto c=box->diagnosticCandidate(i))log+="manual_multi alias="+c->alias+" regions="+c->regionIds.joinIntoString("+")+"\n";}
    check("manual_pitch_duration_mode_has_singles_not_automatic_chain_scores",!chain&&chainLegal);
    reset(true);showMaterialPronunciationInput(MaterialInputAction::replace,"a-note");showMaterialPronunciationInput(MaterialInputAction::replace,"ka-note");
    check("switch_note_before_worker_return_only_latest_scope_ready",waitReady("switch-to-ka"));box=diagnosticMaterialPicker();bool onlyKa=box&&box->diagnosticTotalCandidateCount()>0;
    if(box)for(int i=0;i<box->diagnosticCandidateCount();++i)if(const auto c=box->diagnosticCandidate(i))onlyKa&=sameNucleus(c->alias,"ka");
    if(box){log+="manual_stale_listing count="+juce::String(box->diagnosticTotalCandidateCount())+"\n";for(int i=0;i<box->diagnosticCandidateCount();++i)if(const auto c=box->diagnosticCandidate(i))log+="manual_stale alias="+c->alias+"\n";}
    check("stale_a_worker_does_not_repopulate_ka_note",onlyKa);
    reset();const auto stable=project.contentFingerprint();std::vector<std::weak_ptr<MaterialInputSession>> oldSessions;
    const auto beforeReopen=memory();
    for(int i=0;i<24;++i){showMaterialPronunciationInput(MaterialInputAction::replace,"a-note");oldSessions.push_back(materialInputSession);dismissMaterialPronunciationInput();}
    showMaterialPronunciationInput(MaterialInputAction::replace,"a-note");
    check("rapid_cancel_reopen_has_only_latest_ready_picker",waitReady("24-reopens"));
    auto drained=std::make_shared<std::atomic_bool>(false);ownedAnnotationExecutor()([drained]{*drained=true;});check("cancelled_workers_drained",wait([&]{return drained->load();}));pump();
    check("old_cancelled_sessions_released_after_async_callbacks",wait([&]{return std::all_of(oldSessions.begin(),oldSessions.end(),[](const auto& w){return w.expired();});}));
    check("rapid_open_close_no_model_mutation",project.contentFingerprint()==stable&&!project.canUndo());
    const auto afterReopen=memory();log+="private_24_reopen_delta="+juce::String(afterReopen-beforeReopen)+"\n";check("24_reopens_memory_bounded_128MiB",afterReopen-beforeReopen<128LL*1024*1024);
    dismissMaterialPronunciationInput();
    {
        auto child=std::make_unique<MainComponent>();child->stopTimer();child->audio.devices().closeAudioDevice();child->pianoRoll.setReadsVoicebankInBackground(false);
        child->project.resetDocument(seed());child->selectedTrackId="picker-track";child->materialCatalogRootsForTest=std::vector<MaterialPronunciationCatalog::Root>{{bank,UtauMode::classic}};child->materialPopupParentForTest=&functionalHost;
        child->showMaterialPronunciationInput(MaterialInputAction::replace,"a-note");std::weak_ptr<MaterialInputSession> pending=child->materialInputSession;juce::Component::SafePointer<MainComponent> weak(child.get());child.reset();pump();
        check("Main_destroy_during_index_cancels_owned_worker_and_stale_callback",!weak&&wait([&]{return pending.expired();}));
    }
    // Regression for the actual pronunciation-drag authority: no UST/USTX,
    // no nativeScoreMaterialAligned and NO injected/registered Catalog root.
    // The WAV is nested below the unregistered manifest, as in teio_full_v1.
    {
        const auto nativeBank=root.getChildFile("unregistered-native-bank");nativeBank.getChildFile("wavs").createDirectory();
        const auto nativeWave=nativeBank.getChildFile("wavs/native.wav"),nativeManifest=nativeBank.getChildFile("otto.ini");
        check("native_nested_owned_WAV",wave.copyFileTo(nativeWave));OttoMaterialIO::Document nativeDoc;
        for(int i=0;i<141;++i)
        {
            auto row=document.audio.front().rows.front();row.materialAudioId="native-"+juce::String(i).paddedLeft('0',3);
            row.name=i==140?"ka":"a";row.materialRegionId="row";
            nativeDoc.audio.push_back({row.materialAudioId,"wavs/native.wav",{row}});
        }
        check("native_owned_140_same_phone_sources",OttoMaterialIO::saveDocument(nativeManifest,nativeDoc,error));
        const auto nativeWaveSHA=juce::SHA256(nativeWave).toHexString(),nativeManifestSHA=juce::SHA256(nativeManifest).toHexString();
        // Prime the SAME guarded source cache with declared sine facts, not NN.
        reset();auto primeNative=project.replaceNotesMaterialSources({{"a-note",nativeWave,std::make_shared<const std::vector<SampleRegionSetting>>(nativeDoc.audio[0].rows),nativeDoc.audio[0].id,"row","a",true}},project.revisionNumber(),error);
        bool nativePrimed=!primeNative.rejected;for(const auto& ticket:primeNative.tickets)nativePrimed&=project.completeMaterialSourceAnalysis(ticket,{facts},error);
        check("native_source_cache_primed_without_inference",nativePrimed);
        ProjectData empty;TrackData nativeTrack;nativeTrack.id="native-track";nativeTrack.trackType=TrackType::hachi;nativeTrack.pitchAlgorithm=PitchAlgorithm::world;nativeTrack.nativeNsfAudio=true;empty.tracks={nativeTrack};project.resetDocument(empty);
        const auto nativeClip=project.addMaterialPronunciations(nativeWave,nativeDoc.audio[0].rows,{"row"},.25,nativeTrack.id,error);
        auto nativeSeed=project.snapshot();juce::String nativeId;
        for(auto& t:nativeSeed.tracks)for(auto& c:t.clips)if(c.id==nativeClip)for(auto& n:c.notes)
        {
            nativeId=n.id;n.label="author custom phrase";n.materialLabelFollowsAlias=false;n.sourceMidiCenter=57;n.sourcePitchMeasured=true;
            n.nativeIndependentPitch=true;n.nativePitchHandlesPlaced=true;
            n.pitchControlPoints={{-.02,60,PitchCurveShape::linear},{.2,62,PitchCurveShape::linear},{.55,61,PitchCurveShape::linear}};
        }
        project.resetDocument(nativeSeed);selectedTrackId=nativeTrack.id;selectedNoteId=nativeId;pianoRoll.setFocusedTrack(nativeTrack.id);pianoRoll.setFocusedClip(nativeClip);pump();
        materialCatalogRootsForTest.reset(); // essential: old tests masked the bug here
        const auto beforeNative=project.contentFingerprint();
        const auto nativeNote=[&](const ProjectData& d)->const NoteData*{for(const auto& t:d.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==nativeId)return &n;return nullptr;};
        const auto* imported=nativeNote(nativeSeed);
        check("native_drag_import_is_not_score_and_has_no_voicebank",imported&&!imported->nativeScoreMaterialAligned&&nativeSeed.tracks.front().voicebankDirectory==juce::File{}&&nativeId.isNotEmpty());
        pianoRoll.setSelectedNoteIds({nativeId});pianoRoll.setTool(PianoRollComponent::Tool::note);pianoRoll.diagnosticRefresh();
        juce::Rectangle<float> nativeHit;for(std::size_t i=0;i<pianoRoll.diagnosticHitCount();++i)if(pianoRoll.diagnosticHitNoteId(i)==nativeId)nativeHit=pianoRoll.diagnosticHitNominalBounds(i);
        const auto nativePoint=nativeHit.getCentre();const auto began=juce::Time::getCurrentTime();
        const auto nativeEvent=[&](juce::ModifierKeys mods){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),nativePoint,mods,0,0,0,0,0,&pianoRoll,&pianoRoll,juce::Time::getCurrentTime(),nativePoint,began,1,false);};
        pianoRoll.mouseDown(nativeEvent(juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));pianoRoll.mouseUp(nativeEvent(juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        check("native_selected_short_click_uses_real_deferred_picker_route",!nativeHit.isEmpty()&&wait([&]{return bool(materialInputSession);},5000));
        check("unregistered_native_picker_ready_from_owner_manifest",waitReady("native-drag"));box=diagnosticMaterialPicker();
        std::vector<MaterialPronunciationCandidate> nativeRank;bool nativeOrder=box&&box->diagnosticTotalCandidateCount()==140;
        if(box)while(nativeRank.size()<box->diagnosticTotalCandidateCount())
        {
            for(int i=0;i<box->diagnosticCandidateCount();++i)if(const auto c=box->diagnosticCandidate(i))
            {nativeOrder&=c->alias=="a"&&c->audio==nativeWave&&c->recommendationOrder==int(nativeRank.size());nativeRank.push_back(*c);}
            if(nativeRank.size()>=box->diagnosticTotalCandidateCount())break;const auto page=box->diagnosticPage();box->diagnosticNextPage();if(page==box->diagnosticPage())break;
        }
        check("native_same_phone_pagination_keeps_authoritative_order",nativeOrder&&nativeRank.size()==140&&box&&box->diagnosticPage()==1);
        std::optional<MaterialPronunciationCandidate> selectedNative;if(box){selectedNative=box->diagnosticCandidate(0);box->diagnosticSelect(0);box->diagnosticCommit();}
        check("native_second_page_selection_commits",selectedNative&&wait([&]{return !materialInputSession;})&&project.contentFingerprint()!=beforeNative);
        const auto afterNative=project.snapshot();const auto* changed=nativeNote(afterNative);
        bool controls=changed&&imported&&changed->pitchControlPoints.size()==imported->pitchControlPoints.size();
        if(controls)for(std::size_t i=0;i<changed->pitchControlPoints.size();++i){const auto& a=changed->pitchControlPoints[i];const auto& b=imported->pitchControlPoints[i];controls&=a.timeSeconds==b.timeSeconds&&a.targetMidi==b.targetMidi&&a.shape==b.shape;}
        check("native_commit_preserves_lyrics_time_manual_handles_no_fake_score",controls&&changed->label=="author custom phrase"&&!changed->nativeScoreMaterialAligned&&changed->startSeconds==imported->startSeconds&&changed->durationSeconds==imported->durationSeconds&&selectedNative&&changed->materialAudioId==selectedNative->audioId);
        const auto afterNativeFingerprint=project.contentFingerprint();
        check("native_one_transaction_undo_redo",project.undo()&&project.contentFingerprint()==beforeNative&&!project.canUndo()&&project.redo()&&project.contentFingerprint()==afterNativeFingerprint);
        const auto nativeProject=root.getChildFile("native-picker.hjpx");ProjectModel nativeCold;
        check("native_picker_save_fresh_model_cold_read",project.save(nativeProject,error)&&nativeCold.load(nativeProject,error));
        const auto coldData=nativeCold.snapshot();const auto* coldNote=nativeNote(coldData);
        check("native_cold_binding_lyrics_handles",coldNote&&selectedNative&&coldNote->materialAudioId==selectedNative->audioId&&coldNote->label=="author custom phrase"&&coldNote->pitchControlPoints.size()==3&&!coldNote->nativeScoreMaterialAligned);
        // Alt+wheel uses the same recommendation/session/Model authority. An
        // ordinary wheel remains the roll's normal scrolling gesture (cycle smoke).
        const auto commits=materialCycleCommitCount;juce::MouseWheelDetails nativeWheel{};nativeWheel.deltaY=-.1f;
        check("native_unmodified_wheel_not_stolen",!pianoRoll.handleMaterialSampleWheel(nativeEvent({}),nativeWheel));
        pianoRoll.mouseDown(nativeEvent(juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        pianoRoll.mouseUp(nativeEvent(juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        check("native_actual_inline_editor_opened_before_wheel",pianoRoll.diagnosticBeginAliasEdit(nativeId));
        const auto editorPoint=pianoRoll.diagnosticAliasEditorBounds().getCentre().toFloat();
        auto* wheelReceiver=pianoRoll.getComponentAt(editorPoint.toInt());
        const auto altEvent=juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),editorPoint,
            juce::ModifierKeys(juce::ModifierKeys::altModifier),0,0,0,0,0,&pianoRoll,&pianoRoll,juce::Time::getCurrentTime(),editorPoint,began,1,false);
        if(wheelReceiver)wheelReceiver->mouseWheelMove(altEvent.getEventRelativeTo(wheelReceiver),nativeWheel);
        check("native_Alt_wheel_actual_child_entry_dispatch",wheelReceiver&&diagnosticMaterialWheelActive());
        const bool cycled=wait([&]{return materialCycleCommitCount==commits+1||!materialInputSession;});
        const auto wheelData=project.snapshot();const auto* wheelNote=nativeNote(wheelData);
        const auto selectedAt=std::find_if(nativeRank.begin(),nativeRank.end(),[&](const auto& c){return selectedNative&&c.audioId==selectedNative->audioId&&c.regionId==selectedNative->regionId;});
        const auto next=selectedAt==nativeRank.end()?std::size_t(0):(std::size_t(selectedAt-nativeRank.begin())+1)%nativeRank.size();
        check("native_wheel_advances_same_recommendation_order",cycled&&materialCycleCommitCount==commits+1&&wheelNote&&next<nativeRank.size()&&wheelNote->materialAudioId==nativeRank[next].audioId&&wheelNote->label=="author custom phrase");
        const auto reclickDeadline=juce::Time::getMillisecondCounterHiRes()+juce::MouseEvent::getDoubleClickTimeout()+60;
        wait([&]{return juce::Time::getMillisecondCounterHiRes()>=reclickDeadline;},juce::MouseEvent::getDoubleClickTimeout()+2000);
        check("click_then_Alt_wheel_not_replaced_by_deferred_plain_picker",diagnosticMaterialWheelActive()&&!diagnosticMaterialPicker());
        dismissMaterialPronunciationInput();
        // A pre-ready dismissal/failure is not a source commit or undo entry.
        const auto stableNative=project.contentFingerprint();const auto commitsBeforeDismiss=materialCycleCommitCount;
        cycleMaterialSource(nativeId,1);finishMaterialPronunciationInput(true);
        check("native_dismiss_not_false_commit",project.contentFingerprint()==stableNative&&materialCycleCommitCount==commitsBeforeDismiss);
        // Real pronunciation drag can also insert a continuous multi-row run.
        // Verify the unchanged neighbour's source clock and final shared target,
        // not just the selected note's nominal control-point count.
        auto runLeft=nativeDoc.audio[0].rows.front(),runRight=runLeft;
        runLeft.materialRegionId="left";runLeft.regionEndSeconds=.25;runLeft.connectedNextRegionId="right";
        runRight.materialRegionId="right";runRight.regionStartSeconds=runRight.alignmentSeconds=.25;
        project.resetDocument(empty);const auto runClip=project.addMaterialPronunciations(nativeWave,{runLeft,runRight},{"left","right"},.25,nativeTrack.id,error);
        auto runSeed=project.snapshot();std::vector<juce::String> runIds;
        for(auto& t:runSeed.tracks)for(auto& c:t.clips)if(c.id==runClip)for(auto& n:c.notes)
        {runIds.push_back(n.id);n.sourceMidiCenter=57;n.sourcePitchMeasured=true;n.nativePitchHandlesPlaced=true;n.pitchControlPoints={{0,60.f+float(runIds.size()-1),PitchCurveShape::linear},{.25,61.f+float(runIds.size()-1),PitchCurveShape::smooth}};}
        project.resetDocument(runSeed);const auto beforeLines=sharedPitchLines(runSeed.tracks.front());
        auto runReport=runIds.size()==2?project.replaceNoteMaterialSource(runIds[0],nativeWave,nativeDoc.audio[1].rows,nativeDoc.audio[1].id,"row","a",error,true,true):ProjectModel::MaterialSourceReplacementReport{};
        check("native_continuous_run_single_source_replacement",runIds.size()==2&&!runReport.rejected&&runReport.changed);
        if(!runReport.rejected&&runIds.size()==2)
        {
            const auto runAfter=project.snapshot();const auto afterLines=sharedPitchLines(runAfter.tracks.front());bool targetsSame=true,neighbourSource=false;
            for(const auto& id:runIds)
            {
                const auto* a=beforeLines.memberFor(id);const auto* b=afterLines.memberFor(id);targetsSame&=a&&b;
                double begin=.25;for(const auto& n:runSeed.tracks.front().clips.front().notes)if(n.id==id)begin+=n.startSeconds;
                if(a&&b)for(int i=0;i<=1000;++i){const auto t=begin+.25*i/1000.;targetsSame&=std::abs(a->line->midiAt(t)-b->line->midiAt(t))<1.e-4f;}
            }
            for(const auto& t:runAfter.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==runIds[1])
                for(const auto& p:c.parts)if(p.id==n.clipPartId)neighbourSource=p.sourceFile==nativeWave&&std::abs(p.sourceOffsetSeconds-.25)<1.e-8&&std::abs(p.sourceDurationSeconds-.25)<1.e-8;
            check("native_run_external_shared_manual_F0_unchanged",targetsSame);check("native_run_retained_neighbour_exact_source_coverage",neighbourSource);
        }
        dismissMaterialPronunciationInput();
        auto projectRootsSeed=nativeSeed;ClipData emptyOwner;emptyOwner.id="empty-owner";emptyOwner.startSeconds=2;emptyOwner.durationSeconds=.5;
        NoteData unbound;unbound.id="empty-source-note";unbound.label="a";unbound.durationSeconds=.5;unbound.midiNote=60;emptyOwner.notes={unbound};
        projectRootsSeed.tracks.front().clips.push_back(emptyOwner);project.resetDocument(projectRootsSeed);pump();
        showMaterialPronunciationInput(MaterialInputAction::replace,unbound.id);
        check("empty_owner_uses_other_real_project_source_root_not_only_selected_binding",waitReady("empty-project-root")
            &&diagnosticMaterialPicker()&&diagnosticMaterialPicker()->diagnosticTotalCandidateCount()==140);
        dismissMaterialPronunciationInput();
        check("native_source_WAV_manifest_full_SHA_unchanged",juce::SHA256(nativeWave).toHexString()==nativeWaveSHA&&juce::SHA256(nativeManifest).toHexString()==nativeManifestSHA);
    }
    if(readOnlyLibrary!=juce::File{})
    {
        const auto library=readOnlyLibrary.isDirectory()?readOnlyLibrary:readOnlyLibrary.getParentDirectory();
        const auto fingerprint=[&]
        {
            juce::Array<juce::File> files;for(const auto* pattern:{"*.wav","*.csv","*.ini"})library.findChildFiles(files,juce::File::findFiles,true,pattern);
            std::vector<juce::String> values;for(const auto& file:files)values.push_back(file.getFullPathName()+"="+juce::SHA256(file).toHexString());std::sort(values.begin(),values.end());juce::MemoryOutputStream bytes;for(const auto& value:values)bytes.writeString(value);return juce::SHA256(bytes.getMemoryBlock()).toHexString();
        };
        check("read_only_real_library_manifest_exists",library.getChildFile("otto.ini").existsAsFile());const auto original=fingerprint();
        // Official JUCE peerless embedded mode: SAME async CallOutBox/widget/
        // session callbacks, but no native HWND and no foreground claim. JUCE's
        // foreground helper explicitly accepts peerless embedded Components.
        // Dedicated native callback lifecycle tests above remain independent.
        auto& embeddedHost=functionalHost;materialPopupParentForTest=&embeddedHost;
        log+="real_library_UI_mode=peerless_embedded_actual_components; NOT Windows foreground or physical mouse validation\n";
        check("real_library_embedded_host_has_no_native_peer",embeddedHost.getPeer()==nullptr);
        const auto foreground=[&]{DWORD pid=0;GetWindowThreadProcessId(GetForegroundWindow(),&pid);return "process="+juce::String(GetCurrentProcessId())+" foreground="+juce::String(pid)+" mainShowing="+juce::String(isShowing()?1:0);};
        materialCatalogRootsForTest=std::vector<MaterialPronunciationCatalog::Root>{{library,UtauMode::classic}};reset();const auto before=memory();const auto started=juce::Time::getMillisecondCounterHiRes();showMaterialPronunciationInput(MaterialInputAction::replace,"a-note");
        log+="real_library_open "+foreground()+" "+diagnosticMaterialCycleSnapshot()+"\n";
        int milestone=0;const double milestones[]{1000,5000,15000,30000,60000,120000};
        const bool stoppedWaiting=wait([&]
        {
            const auto elapsed=juce::Time::getMillisecondCounterHiRes()-started;
            if(milestone<6&&elapsed>=milestones[milestone]){++milestone;log+="real_library_progress "+foreground()+" "+diagnosticMaterialCycleSnapshot()+"\n";}
            // Cancellation is an actual outcome, NOT 180 seconds of indexing.
            return diagnosticMaterialPickerReady()||!materialInputSession;
        },180000);
        log+="real_library_wait_end "+foreground()+" "+diagnosticMaterialCycleSnapshot()+"\n";
        check("real_library_a_picker_async_ready",stoppedWaiting&&diagnosticMaterialPickerReady());box=diagnosticMaterialPicker();
        const auto uiScopedCount=box?box->diagnosticTotalCandidateCount():std::size_t(0);
        bool bounded=box&&box->diagnosticCandidateCount()<=128;bool noForeign=true;juce::String widgetRankIdentitySHA;
        check("real_library_actual_CallOutBox_is_embedded_peerless",materialPronunciationPopup&&materialPronunciationPopup->getParentComponent()==&embeddedHost&&materialPronunciationPopup->getPeer()==nullptr);
        if(box)
        {
            log+="real_library_matches="+juce::String(juce::int64(box->diagnosticTotalCandidateCount()))+" ui_rows="+juce::String(box->diagnosticCandidateCount())+" stored="+juce::String(juce::int64(box->diagnosticStoredCandidateCount()))+"\n";
            juce::MemoryOutputStream identities;std::size_t captured=0;
            while(captured<uiScopedCount)
            {
                bounded&=box->diagnosticCandidateCount()<=128;
                for(int i=0;i<box->diagnosticCandidateCount();++i)if(const auto c=box->diagnosticCandidate(i))
                {noForeign&=c->alias!="ka"&&c->alias!="ha"&&c->alias!="u";identities.writeString(c->audio.getFullPathName());identities.writeString(c->audioId);identities.writeString(c->regionId);identities.writeString(c->alias);++captured;}
                if(captured>=uiScopedCount)break;const auto previous=box->diagnosticPage();box->diagnosticNextPage();if(previous==box->diagnosticPage())break;
            }
            widgetRankIdentitySHA=juce::SHA256(identities.getMemoryBlock()).toHexString();
            check("real_library_all_pages_cover_ordered_source_identities",captured==uiScopedCount);
            const auto pageFirst=box->diagnosticCandidate(0);box->diagnosticSelect(0);
            check("real_library_second_page_has_remaining_rows_and_exact_selection",uiScopedCount>128&&box->diagnosticPage()>0&&box->diagnosticCandidateCount()==int(std::min<std::size_t>(128,uiScopedCount-box->diagnosticPage()*128))&&pageFirst&&pageFirst->recommendationOrder==int(box->diagnosticPage()*128)&&pageFirst->audio.existsAsFile()&&pageFirst->audioId.isNotEmpty()&&box->diagnosticSelectedId()==pageFirst->regionId);
            log+="embedded_paint_geometry hostVisible="+juce::String(embeddedHost.isVisible()?1:0)+" host="+embeddedHost.getBounds().toString();
            if(auto* popup=materialPronunciationPopup.getComponent())log+=" calloutVisible="+juce::String(popup->isVisible()?1:0)+" callout="+popup->getBounds().toString()+" calloutLocal="+popup->getLocalBounds().toString();
            log+="\n";
            actualPickerSnapshot(*box,"real-library-peerless-embedded-last-page");
            box->setQuery("ha");for(int i=0;i<box->diagnosticCandidateCount();++i)if(const auto c=box->diagnosticCandidate(i))noForeign&=c->alias!="ha";
        }
        log+="real_library_ready_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-started,2)+" private_delta="+juce::String(memory()-before)+"\n";
        check("real_library_UI_rows_bounded_same_phoneme",bounded&&noForeign);
        const auto beforeEmbeddedCancel=project.contentFingerprint();dismissMaterialPronunciationInput();materialPopupParentForTest=nullptr;
        check("real_library_embedded_cancel_releases_actual_callout_without_edit",wait([&]{return !materialInputSession&&embeddedHost.getNumChildComponents()==0;})&&project.contentFingerprint()==beforeEmbeddedCancel);
        // Independent owned-worker control: no Component, popup, message-thread
        // parsing, focus requirement, or second ranking/parser implementation.
        // A background-cancelled UI and a slow/failed Index are distinct facts.
        struct IndexOnlyState
        {std::atomic_bool done{false},cancel{false};bool ok=false;std::size_t catalog=0,candidates=0,ranks=0;double elapsedMs=0;juce::String error,rankIdentitySHA;};
        auto indexOnly=std::make_shared<IndexOnlyState>();
        ownedAnnotationExecutor()([indexOnly,query=seed(),library]
        {
            const auto start=juce::Time::getMillisecondCounterHiRes();NativeAutoMaterialIndex::Prepared prepared;NativeAutoMaterialIndex::Options options;
            options.policy.allOrNone=false;options.policy.topKPerPositionAndKind=0;options.useSourcePitchCompatibility=false;options.skipDecisionGraph=true;options.pitchDurationOnly=true;
            indexOnly->ok=NativeAutoMaterialIndex::prepare(query,"picker-track",{},{{library,UtauMode::classic}},options,prepared,indexOnly->error,[indexOnly]{return indexOnly->cancel.load();});
            indexOnly->catalog=prepared.catalogue.entries.size();indexOnly->candidates=prepared.candidates.size();
            if(indexOnly->ok)
            {
                const auto ranks=NativeAutoMaterialIndex::rankedSingleEntries(prepared,0,false,options.policy);indexOnly->ranks=ranks.size();juce::MemoryOutputStream identities;
                for(const auto& rank:ranks){const auto& e=prepared.catalogue.entries[rank.entryIndex];identities.writeString(e.audio.getFullPathName());identities.writeString(e.audioId);identities.writeString(e.regionId);identities.writeString(e.alias);}
                indexOnly->rankIdentitySHA=juce::SHA256(identities.getMemoryBlock()).toHexString();
            }
            indexOnly->elapsedMs=juce::Time::getMillisecondCounterHiRes()-start;indexOnly->done=true;
        });
        const bool dataReady=wait([&]{return indexOnly->done.load();},180000);if(!dataReady)indexOnly->cancel=true;
        if(dataReady)log+="real_library_index_only ok="+juce::String(indexOnly->ok?1:0)+" elapsed_ms="+juce::String(indexOnly->elapsedMs,2)+" catalog="+juce::String(juce::int64(indexOnly->catalog))+" candidates="+juce::String(juce::int64(indexOnly->candidates))+" ranks="+juce::String(juce::int64(indexOnly->ranks))+" reason="+indexOnly->error+"\n";
        else log+="real_library_index_only=TIMEOUT (separate no-popup worker control)\n";
        check("real_library_index_only_no_popup_control",dataReady&&indexOnly->ok&&indexOnly->ranks>0);
        check("real_library_UI_and_index_only_same_rank_count",dataReady&&uiScopedCount==indexOnly->ranks);
        check("real_library_UI_all_pages_and_Index_same_ordered_source_identity_SHA",dataReady&&widgetRankIdentitySHA.isNotEmpty()&&widgetRankIdentitySHA==indexOnly->rankIdentitySHA);
        check("real_library_all_WAV_CSV_INI_full_SHA_unchanged",fingerprint()==original);
    }
    else log+="real_library=NOT_REQUESTED (24065-entry widget and actual CV-bank exercised)\n";
    {
        // Reuse the core's signed raw-phone/full-C Apply fixture and its SAME
        // source publisher/writer. Roots are discovered from actual owners.
        const auto fixtureOutput=root.getChildFile("signed-VC-route");fixtureOutput.createDirectory();
        check("signed_VC_core_Apply_fixture",runNativeAutoMaterialApplySmoke(fixtureOutput));
        juce::Array<juce::File> projects;fixtureOutput.findChildFiles(projects,juce::File::findFiles,true,"synthetic-auto.hjpx");
        ProjectModel fixtureModel;const bool fixtureReady=projects.size()==1&&fixtureModel.load(projects[0],error);
        check("signed_VC_fixture_cold_source_project",fixtureReady);
        if(fixtureReady)
        {
            const auto rawSignedData=fixtureModel.snapshot();const auto signedRoot=projects[0].getParentDirectory();
            // The reused file was saved BEFORE its pending source analyses.
            // Establish the exact declared F0 of its generated sine fixtures in
            // a LOCAL Model before Main observes them, just as native140 does.
            // This is synthetic ground truth, never invented facts for user WAVs.
            std::map<juce::String,std::vector<NoteData>> declaredSineFacts;bool primed=true;
            for(const auto& ticket:fixtureModel.pendingMaterialSourceAnalyses())
            {
                const auto key=ticket.sourceFile.getFullPathName();if(declaredSineFacts.count(key))continue;
                const auto name=ticket.sourceFile.getFileNameWithoutExtension();
                const double hz=name=="chain"?173:name=="body"?196:name=="bridge"?220:name=="ge"?247:0;
                if(hz<=0){primed=false;continue;}
                NoteData source;source.durationSeconds=1;source.midiNote=source.sourceMidiCenter=float(69+12*std::log2(hz/440.));source.sourcePitchMeasured=true;
                for(int i=0;i<=200;++i)source.contour.push_back({i*.005,0,0,true});
                declaredSineFacts[key]={source};primed&=fixtureModel.completeMaterialSourceAnalysis(ticket,{source},error);
            }
            check("signed_VC_generated_sine_ground_truth_completes_pending_bootstrap_without_NN",primed&&fixtureModel.pendingMaterialSourceAnalyses().empty());
            const auto signedData=fixtureModel.snapshot();
            OttoMaterialIO::Document document;check("signed_VC_fixture_manifest_read",OttoMaterialIO::loadDocument(signedRoot.getChildFile("otto.ini"),document,error));
            const auto manifestSHA=juce::SHA256(signedRoot.getChildFile("otto.ini")).toHexString();
            const juce::String id="score-2",track="score-track";juce::String parent;
            for(const auto& t:signedData.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==id)parent=c.id;
            const auto sourceTuple=[&](const ProjectData& d)
            {for(const auto& t:d.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==id){const ClipData* owner=&c;for(const auto& p:c.parts)if(p.id==n.clipPartId)owner=&p;return owner->sourceFile.getFullPathName().toLowerCase()+"|"+n.materialAudioId+"|"+n.materialRegionId;}return juce::String{};};
            const auto graphSHA=[](const ProjectData& d)
            {ProjectData graph;graph.nativeConnections=d.nativeConnections;graph.nativeVirtualGroups=d.nativeVirtualGroups;graph.logicalTransitions=d.logicalTransitions;graph.consonantMerges=d.consonantMerges;return ProjectModel::canonicalStateFingerprint(graph);};
            const auto originalGraph=graphSHA(signedData);
            const auto setFixture=[&](const ProjectData& d)
            {
                dismissMaterialPronunciationInput();project.resetDocument(d);materialCatalogRootsForTest.reset();materialPopupParentForTest=&functionalHost;
                selectedTrackId=track;selectedNoteId=id;pianoRoll.setFocusedTrack(track);pianoRoll.setFocusedClip(parent);pianoRoll.setSelectedNoteIds({id});pianoRoll.setTool(PianoRollComponent::Tool::note);pump();
            };
            const auto signedState=[&](const char* stage)
            {
                const auto d=project.snapshot();
                log+=juce::String("signed_state=")+stage+" source="+sourceTuple(d)+" canonical_state_sha256="+ProjectModel::canonicalStateFingerprint(d)
                    +" graph_sha256="+graphSHA(d)+" revision="+juce::String(project.revisionNumber())+" canUndo="+juce::String(project.canUndo()?1:0)+" canRedo="+juce::String(project.canRedo()?1:0)
                    +" pendingTickets="+juce::String(int(project.pendingMaterialSourceAnalyses().size()))+" analysisTasks="+juce::String(int(nativeAnalysisTasks.size()))
                    +" pendingAnalyses="+juce::String(pendingNativeAnalyses)+" publicationBusy="+juce::String(communityDatasetImportBlocksProjectEdits()?1:0)
                    +" registrationBusy="+juce::String(projectRegistrationOperation?1:0)+" importBusy="+juce::String(importInProgress?1:0)+"\n"+diagnosticMaterialCycleSnapshot()+"\n";
                if(auto* picker=diagnosticMaterialPicker())log+="signed_lookup_text="+picker->diagnosticLookupStatus()+"\nexpected_reconnect_text="+strings.text("material.reconnectRequired")+"\n";
                for(const auto& t:d.tracks)for(const auto& c:t.clips)
                {
                    const auto owner=[&](const ClipData& p){log+="signed_owner="+p.id+" file="+p.sourceFile.getFileName()+" sourceComplete="+juce::String(p.nativeSourcePitchComplete?1:0)+" sourcePending="+juce::String(p.nativeSourcePitchPending?1:0)+" exactPending="+juce::String(p.materialSourceAnalysisPending?1:0)+" sourcePoints="+juce::String(p.nativeSourcePitch?int(p.nativeSourcePitch->size()):0)+"\n";};
                    if(c.parts.empty())owner(c);else for(const auto& p:c.parts)owner(p);
                }
            };
            const auto pickerFree=[&]{return !materialInputSession&&!communityDatasetImportBlocksProjectEdits()&&!projectRegistrationOperation&&!importInProgress;};
            const auto managerGA=[&](PronunciationCandidateBox* picker)
            {
                bool body=picker&&picker->diagnosticTotalCandidateCount()>0;std::set<juce::String> seenRows;
                if(picker)for(int row=0;row<picker->diagnosticCandidateCount();++row)if(const auto c=picker->diagnosticCandidate(row))
                {
                    bool exact=false;for(const auto& a:document.audio)if(a.id==c->audioId&&signedRoot.getChildFile(a.relativePath)==c->audio)
                        for(const auto& r:a.rows)if(r.materialRegionId==c->regionId)exact=r.name=="ga"||r.additionalAliases.contains("ga");
                    body&=exact;seenRows.insert(c->audioId+"|"+c->regionId);
                }
                for(const auto& a:document.audio)for(const auto& r:a.rows)if(r.name=="ga")body&=seenRows.count(a.id+"|"+r.materialRegionId)!=0;
                return body;
            };
            auto missingBinding=signedData;for(auto& t:missingBinding.tracks)for(auto& c:t.clips)for(auto& n:c.notes)if(n.id==id){n.materialAudioId="missing-current-variant";n.materialRegionId="missing-current-row";}
            setFixture(missingBinding);showMaterialPronunciationInput(MaterialInputAction::replace,id);
            check("manual_lists_manager_same_alias_even_when_old_binding_missing",wait([&]{return diagnosticMaterialPickerReady();},30000)&&managerGA(diagnosticMaterialPicker()));
            setFixture(signedData);const auto before=project.contentFingerprint();const auto tuple=sourceTuple(signedData);
            showMaterialPronunciationInput(MaterialInputAction::replace,id);
            check("manual_existing_bridge_does_not_filter_manager_same_alias",wait([&]{return diagnosticMaterialPickerReady();},30000)&&managerGA(diagnosticMaterialPicker()));
            signedState("before-wrong-V");box=diagnosticMaterialPicker();if(box)box->queryEditor().setText("ge",true);
            const bool wrongVReady=wait([&]{return diagnosticMaterialPickerReady()&&diagnosticMaterialPickerQuery()=="ge";},30000);signedState("wrong-V-ready");
            check("manual_explicit_query_not_blocked_by_previous_bridge_vowel",wrongVReady
                &&diagnosticMaterialPicker()&&diagnosticMaterialPicker()->diagnosticTotalCandidateCount()>0
                &&diagnosticMaterialPicker()->diagnosticLookupStatus()!=strings.text("material.reconnectRequired")&&project.contentFingerprint()==before&&!project.canUndo());
            box=diagnosticMaterialPicker();if(box)box->queryEditor().setText("ga",true);
            check("manual_same_pronunciation_requery_restores_all_manager_rows",wait([&]{return diagnosticMaterialPickerReady()&&diagnosticMaterialPickerQuery()=="ga";},30000)&&managerGA(diagnosticMaterialPicker()));
            box=diagnosticMaterialPicker();bool different=false;std::optional<MaterialPronunciationCandidate> fullCvChoice;
            if(box)for(int row=0;row<box->diagnosticCandidateCount();++row)if(const auto c=box->diagnosticCandidate(row))
            {
                bool full=false;for(const auto& a:document.audio)if(a.id==c->audioId)for(const auto& r:a.rows)if(r.materialRegionId==c->regionId)full=r.alignmentSeconds>r.regionStartSeconds+1.e-8;
                if(full&&c->audio.getFullPathName().toLowerCase()==tuple.upToFirstOccurrenceOf("|",false,false)&&c->audio.getFullPathName().toLowerCase()+"|"+c->audioId+"|"+c->regionId!=tuple){box->diagnosticSelect(row);fullCvChoice=*c;different=true;break;}
            }
            signedState("before-UI-commit");if(different&&box)box->diagnosticCommit();
            const bool commitFinished=different&&wait(pickerFree,30000);
            const bool changed=commitFinished&&sourceTuple(project.snapshot())!=tuple;signedState("UI-commit-completed");
            const auto switched=project.snapshot();bool resolves=changed,noOrphan=true;
            // User contract: a replacement must KEEP an existing transition and
            // only recompute its glide. The old assertion demanded deletion; the
            // invariant now is "still present AND owned by a resolvable glide
            // across its two ordinary neighbours".
            for(const auto& g:signedData.nativeVirtualGroups)if(g.automaticallyCreated)for(std::size_t k=1;k<g.orderedNoteIds.size();++k)if(g.orderedNoteIds[k]==id)
                for(const auto& t:signedData.tracks)for(const auto& p:t.clips)for(const auto& old:p.notes)
                    if(old.id==g.orderedNoteIds[k-1]&&old.pronunciationKind==PronunciationKind::transition)
                    {
                        bool kept=false,glided=false;
                        for(const auto& nowTrack:switched.tracks)for(const auto& nowParent:nowTrack.clips)for(const auto& now:nowParent.notes)
                            if(now.id==old.id)kept=true;
                        for(const auto& group:switched.nativeVirtualGroups)
                            if(std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),old.id)!=group.orderedNoteIds.end())
                                glided=true;
                        noOrphan=kept&&glided;
                    }
            for(const auto& group:switched.nativeVirtualGroups)for(const auto& t:switched.tracks)if(t.id==group.trackId)
            {NativeVirtualConnectionPlan geometry;resolves&=resolveNativeVirtualGroup(t,group,geometry,error)&&nativeVirtualOwnersIndependentlyRenderable(t,geometry,error);}
            check("signed_VC_UI_right_body_replacement_real_tuple_commit",changed);
            // Report which half of the compound predicate failed instead of one
            // opaque false, so a real orphan is distinguishable from a stale
            // expectation about group membership or graph identity.
            const bool stillMember=std::any_of(switched.nativeVirtualGroups.begin(),switched.nativeVirtualGroups.end(),
                [&](const auto& g){return std::find(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),id)!=g.orderedNoteIds.end();});
            log+="detach_check changed="+juce::String(changed?1:0)+" resolves="+juce::String(resolves?1:0)
                +" noOrphan="+juce::String(noOrphan?1:0)+" graphChanged="+juce::String(graphSHA(switched)!=originalGraph?1:0)
                +" stillMember="+juce::String(stillMember?1:0)
                +" groupsBefore="+juce::String(static_cast<int>(signedData.nativeVirtualGroups.size()))
                +" groupsAfter="+juce::String(static_cast<int>(switched.nativeVirtualGroups.size()))
                +" noteStillPresent="+juce::String(std::any_of(switched.tracks.begin(),switched.tracks.end(),[&](const auto& t){return std::any_of(t.clips.begin(),t.clips.end(),[&](const auto& c){return std::any_of(c.notes.begin(),c.notes.end(),[&](const auto& n){return n.id==id;});});})?1:0)+"\n";
            // A leftover transition note only matters if it can still sound. Record
            // its audibility facts instead of assuming either way.
            for(const auto& g:signedData.nativeVirtualGroups)if(g.automaticallyCreated)for(std::size_t k=1;k<g.orderedNoteIds.size();++k)if(g.orderedNoteIds[k]==id)
                for(const auto& t:signedData.tracks)for(const auto& p:t.clips)for(const auto& old:p.notes)if(old.id==g.orderedNoteIds[k-1]&&old.pronunciationKind==PronunciationKind::transition)
                {
                    for(const auto& nowTrack:switched.tracks)for(const auto& nowParent:nowTrack.clips)for(const auto& now:nowParent.notes)if(now.id==old.id)
                    {
                        const ClipData* owner=&nowParent;
                        if(!nowParent.parts.empty())for(const auto& part:nowParent.parts)if(part.id==now.clipPartId)owner=&part;
                        log+="leftover_auto_VC id="+old.id+" label="+now.label+" kind="+juce::String(static_cast<int>(now.pronunciationKind))
                            +" clipMuted="+juce::String(owner->muted?1:0)+" clipGain="+juce::String(owner->gain,4)
                            +" audioId="+now.materialAudioId+" regionId="+now.materialRegionId
                            +" provenance="+now.nativeProvenance
                            +" automaticCOnly="+juce::String(nativeAutomaticCOnlyMarker(now.nativeProvenance)?1:0)
                            +" groupAutoCreated="+juce::String(g.automaticallyCreated?1:0)
                            +" exclusiveOwner="+juce::String(owner->notes.size()==1?1:0)
                            +" sourceFile="+(owner->sourceFile==juce::File{}?juce::String("<none>"):owner->sourceFile.getFileName())+"\n";
                    }
                }
            check("manual_full_CV_commit_keeps_transition_and_recomputes_its_glide",resolves&&noOrphan&&graphSHA(switched)!=originalGraph);
            // Split diagnostics: "was the transition kept?" versus "did it get a
            // recomputed glide?" answer two different defects, and one opaque
            // false cannot tell them apart.
            {
                bool keptAny=false,glidedAny=false;
                for(const auto& g:signedData.nativeVirtualGroups)if(g.automaticallyCreated)
                    for(const auto& t:signedData.tracks)for(const auto& p:t.clips)for(const auto& old:p.notes)
                        if(old.pronunciationKind==PronunciationKind::transition
                            &&std::find(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),old.id)!=g.orderedNoteIds.end())
                        {
                            for(const auto& nowTrack:switched.tracks)for(const auto& nowParent:nowTrack.clips)for(const auto& now:nowParent.notes)
                                if(now.id==old.id)keptAny=true;
                            for(const auto& group:switched.nativeVirtualGroups)
                                if(std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),old.id)!=group.orderedNoteIds.end())
                                    glidedAny=true;
                        }
                std::cout<<"transition_kept="<<keptAny<<" transition_glided="<<glidedAny
                         <<" switched_groups="<<switched.nativeVirtualGroups.size()<<std::endl;
                check("replacement_keeps_existing_transition_audio",keptAny);
                check("replacement_recomputes_glide_for_kept_transition",glidedAny);
            }
            const bool bodyUndone=changed&&pickerFree()&&project.undo();signedState("after-UI-undo");
            check("signed_VC_UI_commit_one_undo",bodyUndone&&project.contentFingerprint()==before&&!project.canUndo());
            if(fullCvChoice)
            {
                const auto& chosen=*fullCvChoice;ProjectModel::MaterialSourceChoice independent;independent.audio=chosen.audio;independent.audioId=chosen.audioId;independent.regionId=chosen.regionId;independent.alias=chosen.alias;independent.useSourceTiming=true;independent.manualIndependentReplacement=true;independent.manifest=chosen.manifest;independent.observedManifestSHA256=manifestSHA;
                for(const auto& a:document.audio)if(a.id==chosen.audioId)independent.completeRows=std::make_shared<const std::vector<SampleRegionSetting>>(a.rows);
                const auto name=chosen.audio.getFileNameWithoutExtension();const auto hz=name=="chain"?173.:name=="body"?196.:name=="bridge"?220.:247.;
                auto measured=std::make_shared<backend::AnalysisResult>();NoteData raw;raw.durationSeconds=1;raw.midiNote=raw.sourceMidiCenter=float(69+12*std::log2(hz/440.));for(int k=0;k<=200;++k)raw.contour.push_back({k*.005,0,0,true});measured->sourcePitchNotes={raw};independent.registeredFacts=measured;independent.registeredFactsSourceSHA256=juce::SHA256(chosen.audio).toHexString();
                auto authored=signedData;for(auto& g:authored.nativeVirtualGroups)g.automaticallyCreated=false;ProjectModel authorModel;authorModel.resetDocument(authored);const auto authorBefore=authorModel.contentFingerprint();independent.noteId=id;
                const auto authorReport=authorModel.replaceNotesMaterialSources({independent},authorModel.revisionNumber(),error);log+="manual_author_bridge_error="+error+"\n";
                const auto authorAfter=authorModel.snapshot();bool authorNotes=true;
                for(const auto& t:authored.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.pronunciationKind==PronunciationKind::transition)
                {bool found=false;for(const auto& nt:authorAfter.tracks)for(const auto& np:nt.clips)for(const auto& nn:np.notes)if(nn.id==n.id)found=nn.materialAudioId==n.materialAudioId&&nn.materialRegionId==n.materialRegionId&&nn.label==n.label&&std::abs(np.startSeconds+nn.startSeconds-p.startSeconds-n.startSeconds)<1.e-8&&nn.durationSeconds==n.durationSeconds;authorNotes&=found;}
                check("manual_authored_VC_does_not_block_full_CV_choice_or_delete_author_note",!authorReport.rejected&&authorReport.changed&&authorNotes);
                check("manual_author_bridge_adaptation_one_exact_undo",!authorReport.rejected&&authorModel.undo()&&authorModel.contentFingerprint()==authorBefore&&!authorModel.canUndo());
                const auto splitFolder=root.getChildFile("manual-author-split");check("manual_author_split_uses_existing_physical_fixture",runNativeVirtualMultiSplitSmoke(splitFolder));
                ProjectModel splitModel;if(splitModel.load(splitFolder.getChildFile("multi-split.hjpx"),error))
                {
                    const auto splitBefore=splitModel.contentFingerprint();independent.noteId="B";
                    const auto splitReport=splitModel.replaceNotesMaterialSources({independent},splitModel.revisionNumber(),error);log+="manual_author_split_error="+error+"\n";
                    const auto splitAfter=splitModel.snapshot();bool halves=true;
                    for(const auto* protectedId:{"front-1","back-1","front-2","back-2"})
                    {bool exists=false;for(const auto& t:splitAfter.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)exists|=n.id==protectedId;halves&=exists;}
                    check("manual_author_split_halves_are_retained_not_a_relation_gate",!splitReport.rejected&&splitReport.changed&&halves);
                    check("manual_author_split_single_undo",!splitReport.rejected&&splitModel.undo()&&splitModel.contentFingerprint()==splitBefore&&!splitModel.canUndo());
                }
                else check("manual_author_split_fixture_cold_load",false);
            }
            setFixture(signedData);const auto commits=materialCycleCommitCount;const auto wheelBefore=project.contentFingerprint();
            juce::Rectangle<float> bounds;for(std::size_t i=0;i<pianoRoll.diagnosticHitCount();++i)if(pianoRoll.diagnosticHitNoteId(i)==id)bounds=pianoRoll.diagnosticHitNominalBounds(i);
            const auto point=bounds.getCentre();const auto now=juce::Time::getCurrentTime();
            const auto event=juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),point,juce::ModifierKeys(juce::ModifierKeys::altModifier),0,0,0,0,0,&pianoRoll,&pianoRoll,now,point,now,1,false);
            signedState("before-Alt-wheel");juce::MouseWheelDetails wheel{};wheel.deltaY=-.1f;pianoRoll.mouseWheelMove(event,wheel);
            const bool cycled=!bounds.isEmpty()&&wait([&]{return materialCycleCommitCount>commits||!diagnosticMaterialWheelActive();},30000)
                &&materialCycleCommitCount==commits+1&&diagnosticMaterialPickerReady()&&sourceTuple(project.snapshot())!=tuple;signedState("Alt-wheel-completed");
            check("manual_Alt_wheel_real_source_change_adapts_old_relation",cycled);
            dismissMaterialPronunciationInput();const bool wheelFinished=wait(pickerFree,30000);const bool wheelUndone=cycled&&wheelFinished&&project.undo();signedState("after-Alt-undo");
            check("signed_VC_Alt_wheel_one_undo",wheelUndone&&project.contentFingerprint()==wheelBefore&&!project.canUndo());
            // Deterministically reproduce the production invalidation race:
            // queue Index behind an owned-worker gate, then complete OTHER
            // source evidence at the SAME authored revision/exact binding.
            auto indexGate=std::make_shared<juce::WaitableEvent>();ownedAnnotationExecutor()([indexGate]{indexGate->wait(30000);});
            dismissMaterialPronunciationInput();project.resetDocument(rawSignedData);selectedTrackId=track;selectedNoteId=id;
            pianoRoll.setFocusedTrack(track);pianoRoll.setFocusedClip(parent);pianoRoll.setSelectedNoteIds({id});pianoRoll.setTool(PianoRollComponent::Tool::note);pianoRoll.diagnosticRefresh();
            const auto raceCommits=materialCycleCommitCount,raceBuilds=materialRecommendationBuildCount;const auto raceRevision=project.revisionNumber();
            pianoRoll.mouseWheelMove(event,wheel);bool derivedCompleted=true;std::set<juce::String> completed;
            for(const auto& ticket:project.pendingMaterialSourceAnalyses())if(completed.insert(ticket.sourceFile.getFullPathName()).second)
            {
                const auto facts=declaredSineFacts.find(ticket.sourceFile.getFullPathName());
                derivedCompleted&=facts!=declaredSineFacts.end()&&project.completeMaterialSourceAnalysis(ticket,facts->second,error);
            }
            const bool sameRevision=project.revisionNumber()==raceRevision;indexGate->signal();
            const bool replayed=wait([&]{return materialCycleCommitCount>raceCommits||!diagnosticMaterialWheelActive();},30000)
                &&materialCycleCommitCount==raceCommits+1&&materialRecommendationBuildCount>=raceBuilds+2&&sourceTuple(project.snapshot())!=tuple;
            signedState("same-revision-derived-invalidation-wheel-result");
            check("signed_VC_pending_wheel_reindexes_after_other_source_facts_without_losing_notch",derivedCompleted&&sameRevision&&replayed);
            setFixture(signedData); // cancel stale analysis by document identity
            check("signed_VC_fixture_manifest_bytes_unchanged", juce::SHA256(signedRoot.getChildFile("otto.ini")).toHexString()==manifestSHA);
            log+="signed_VC_UI_scope=actual publisher/Catalog/Index/widget/Model source commit and graph resolver; synthetic PCM fixture; no neural/acoustic-quality claim\n";
        }
    }
    const juce::File actualSettings(juce::SystemStats::getEnvironmentVariable("HACHI_PICKER_REAL_SETTINGS",{}));
    const juce::File actualProject(juce::SystemStats::getEnvironmentVariable("HACHI_PICKER_REAL_PROJECT",{}));
    if(actualSettings.existsAsFile()&&actualProject.existsAsFile())
    {
        // Read the user's actual settings once; all runtime writes remain in the
        // required isolated test profile. NO materialCatalogRootsForTest injection.
        const auto settingsSHA=juce::SHA256(actualSettings).toHexString(),projectSHA=juce::SHA256(actualProject).toHexString();
        const auto xml=juce::XmlDocument::parse(actualSettings);juce::String folders;
        if(xml)for(auto* value=xml->getFirstChildElement();value;value=value->getNextElement())
            if(value->getStringAttribute("name")=="assets.materialFolders")folders=value->getStringAttribute("val");
        const auto previousFolders=preferences->getValue("assets.materialFolders");const bool hadFolders=preferences->containsKey("assets.materialFolders");
        auto previousManager=std::move(assetManager);preferences->setValue("assets.materialFolders",folders);
        materialCatalogRootsForTest.reset();materialPopupParentForTest=&functionalHost;dismissMaterialPronunciationInput();
        ProjectModel imported;juce::StringArray warnings;bool loaded=false;
        if(actualProject.hasFileExtension("ust;ustx"))loaded=imported.addUstFile(actualProject,error,warnings,ProjectModel::UstImportMode::replaceProject,nullptr,0,TrackType::hachi);
        else loaded=imported.load(actualProject,error);
        check("actual_user_project_imported_with_original_authority",loaded);
        log+="actual_project="+actualProject.getFullPathName()+"\nactual_settings="+actualSettings.getFullPathName()+"\nactual_registered_folders="+folders+"\nimport_error="+error+"\n";
        if(loaded)
        {
            const auto actual=imported.snapshot();juce::String target,trackId,clipId;
            for(const auto& t:actual.tracks)if(target.isEmpty()&&trackShowsAllNativeRegions(t))for(const auto& c:t.clips)for(const auto& n:c.notes)
                if(target.isEmpty()&&(n.label=="to"||n.label=="ha"||n.label=="a"||n.label=="ba"||n.label=="bal")&&n.pronunciationKind==PronunciationKind::normal)
                {target=n.id;trackId=t.id;clipId=c.id;}
            if(target.isEmpty())for(const auto& t:actual.tracks)if(trackShowsAllNativeRegions(t))for(const auto& c:t.clips)for(const auto& n:c.notes)
                if(target.isEmpty()&&n.label=="-"&&n.pronunciationKind==PronunciationKind::normal&&n.durationSeconds>=.12&&n.durationSeconds<=.6)
                {target=n.id;trackId=t.id;clipId=c.id;}
            if(target.isEmpty())for(const auto& t:actual.tracks)if(trackShowsAllNativeRegions(t))for(const auto& c:t.clips)for(const auto& n:c.notes)
                if(target.isEmpty()&&n.pronunciationKind==PronunciationKind::normal){target=n.id;trackId=t.id;clipId=c.id;}
            check("actual_native_note_including_dash_or_custom_lyric_found",target.isNotEmpty());
            if(target.isNotEmpty())
            {
                project.resetDocument(actual);selectedTrackId=trackId;selectedNoteId=target;pianoRoll.setFocusedTrack(trackId);pianoRoll.setFocusedClip(clipId);pump();
                const auto originalProject=project.contentFingerprint();
                showMaterialPronunciationInput(MaterialInputAction::replace,target);
                log+="actual_open_state="+juce::JSON::toString(diagnosticMaterialPickerQueryEvidence(),true)+"\n";
                box=diagnosticMaterialPicker();if(box)box->queryEditor().setText("to",true); // includes typing while the first index is busy, from a real '-' note
                const auto realReady=wait([&]{return (diagnosticMaterialPickerReady()&&diagnosticMaterialPickerQuery()=="to")||diagnosticMaterialPickerPhase()=="error"||!materialInputSession;},180000);
                box=diagnosticMaterialPicker();log+="actual_to_state="+juce::JSON::toString(diagnosticMaterialPickerQueryEvidence(),true)+"\nactual_default_scope="+diagnosticMaterialCycleSnapshot()+"\n";
                check("actual_settings_dash_custom_input_to_has_candidates",realReady&&diagnosticMaterialPickerReady()&&diagnosticMaterialPickerQuery()=="to"&&box&&box->diagnosticTotalCandidateCount()>0);
                check("actual_ready_to_does_not_retain_busy_message",diagnosticMaterialPickerPhase()=="ready"&&diagnosticMaterialPickerReason()!=strings.text("autoMaterial.busy"));
                const auto realInventoryBuilds=diagnosticMaterialInventoryBuilds();const auto realInventoryToken=diagnosticMaterialInventoryToken();
                const auto realRequeryStarted=juce::Time::getMillisecondCounterHiRes();
                if(box)box->queryEditor().setText("ha",true);
                check("actual_settings_editor_ha_authoritative_requery",wait([&]{return diagnosticMaterialPickerReady()&&diagnosticMaterialPickerQuery()=="ha";},180000)
                    &&diagnosticMaterialPicker()&&diagnosticMaterialPicker()->diagnosticTotalCandidateCount()>0);
                log+="actual_requery_total_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-realRequeryStarted,3)+" (includes editor debounce)\nactual_requery_scope="+diagnosticMaterialCycleSnapshot()+"\n";
                check("actual_requery_reuses_inventory_no_Index_prepare",diagnosticMaterialInventoryBuilds()==realInventoryBuilds&&diagnosticMaterialInventoryToken()==realInventoryToken&&realInventoryToken!=0);
                dismissMaterialPronunciationInput();check("actual_searches_do_not_write_author_project",project.contentFingerprint()==originalProject);
                auto mldScene=actual;for(auto& t:mldScene.tracks)if(t.id==trackId){t.pitchAlgorithm=PitchAlgorithm::mld5;for(auto& c:t.clips)for(auto& n:c.notes)if(n.id==target)n.label="ba";}
                project.resetDocument(mldScene);selectedTrackId=trackId;selectedNoteId=target;pianoRoll.setFocusedTrack(trackId);pianoRoll.setFocusedClip(clipId);pump();
                showMaterialPronunciationInput(MaterialInputAction::replace,target,"ba",{},0,true);
                check("actual_MLD5_ba_lookup_ready",wait([&]{return diagnosticMaterialPickerReady()||diagnosticMaterialPickerPhase()=="error";},180000)&&diagnosticMaterialPickerReady());
                auto baEvidence=diagnosticMaterialPickerQueryEvidence();log+="actual_MLD5_ba_state="+juce::JSON::toString(baEvidence,true)+"\n";
                check("actual_MLD5_ba_has_exact_registered_pronunciation_and_renderer_rows",juce::int64(baEvidence.getProperty("exactPronunciationMatches",0))>0&&juce::int64(baEvidence.getProperty("rendererEligible",0))>0);
                check("actual_MLD5_ba_candidates_or_explicit_existing_route_reason",diagnosticMaterialPickerCandidateCount()>0||diagnosticMaterialPickerReason()==strings.text("material.reconnectRequired"));
                const auto baRepeat=materialInputSerial;const auto baCandidatesBeforeRetype=diagnosticMaterialPickerCandidateCount();box=diagnosticMaterialPicker();if(box){box->queryEditor().setText({},false);box->queryEditor().setText("ba",true);}
                if(baCandidatesBeforeRetype==0)check("actual_same_ba_zero_result_input_can_force_requery",wait([&]{return materialInputSerial>baRepeat&&diagnosticMaterialPickerReady();},180000));
                box=diagnosticMaterialPicker();if(box)box->queryEditor().setText("bal",true);
                check("actual_MLD5_bal_no_exact_has_explicit_search_level_and_reason",wait([&]{return diagnosticMaterialPickerReady()&&diagnosticMaterialPickerQuery()=="bal";},180000)
                    &&diagnosticMaterialPickerQueryStatus()=="noExactPronunciation"&&diagnosticMaterialPickerMode()!="exact"
                    &&(diagnosticMaterialPickerCandidateCount()>0||diagnosticMaterialPickerReason().isNotEmpty()));
                log+="actual_MLD5_bal_state="+juce::JSON::toString(diagnosticMaterialPickerQueryEvidence(),true)+"\n";
                check("actual_MLD5_ready_bal_has_no_stale_busy_message",diagnosticMaterialPickerPhase()=="ready"&&diagnosticMaterialPickerReason()!=strings.text("autoMaterial.busy"));
                dismissMaterialPronunciationInput();
                bool atomicScope=false;for(const auto& t:actual.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==target)
                {const ClipData* owner=&c;for(const auto& p:c.parts)if(p.id==n.clipPartId)owner=&p;atomicScope=n.nativeScoreMaterialAligned||owner->sourceFile==juce::File{}||owner->sourceFile.hasFileExtension("ust;ustx;mid;midi");}
                if(!atomicScope)log+="actual_legacy_scope=query/MLD5/empty-state coverage only; unsupported old natural-spline physical source layouts are NOT re-enabled or claimed replaceable\n";
                if(atomicScope)
                {
                // Real imported/bound project -> actual widget choice -> existing
                // atomic writer. No fake source facts and no injected roots.
                const auto tuple=[&](const ProjectData& d)
                {
                    for(const auto& t:d.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==target)
                    {
                        const ClipData* source=&c;for(const auto& p:c.parts)if(p.id==n.clipPartId)source=&p;
                        return source->sourceFile.getFullPathName().toLowerCase()+"|"+n.materialAudioId+"|"+n.materialRegionId;
                    }
                    return juce::String{};
                };
                struct AuthorProbe{juce::String label;double start=0,duration=0;float midi=0;std::vector<std::pair<double,float>> pitch;};
                const auto probe=[&](const ProjectData& d,const AuthorProbe* times=nullptr)
                {
                    AuthorProbe p;
                    for(const auto& t:d.tracks)if(t.id==trackId)
                    {
                        const auto lines=overlayNativeVirtualSingleLine(t,sharedPitchLines(t,d.nativeConnections),d.nativeVirtualGroups);
                        const auto projections=AudioEngine::projectTrackNotePitch(t,d.nativeConnections);
                        const auto projected=std::find_if(projections.begin(),projections.end(),[&](const auto& q){return q.noteId==target;});
                        for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==target)
                        {
                            p.label=n.label;p.start=c.startSeconds+n.startSeconds;p.duration=n.durationSeconds;p.midi=n.midiNote;
                            const auto* member=lines.memberFor(target);
                            const auto value=[&](double local)->float
                            {
                                if(member&&member->virtualSinglePitch&&member->line)return member->line->midiAt(p.start+local);
                                if(projected!=projections.end()&&projected->continuousLocalCents)return n.midiNote+projected->continuousLocalCents(local)/100.f;
                                return std::numeric_limits<float>::quiet_NaN();
                            };
                            if(times)for(const auto& q:times->pitch)p.pitch.emplace_back(q.first,value(q.first));
                            else if(projected!=projections.end())
                            {
                                const auto from=projected->supportStartSeconds-projected->absoluteStartSeconds,to=projected->supportEndSeconds-projected->absoluteStartSeconds;
                                for(int i=0;i<=256;++i){const auto time=from+(to-from)*i/256.;p.pitch.emplace_back(time,value(time));}
                            }
                        }
                    }
                    return p;
                };
                const auto author=probe(actual);
                const auto authorSame=[&](const ProjectData& d)
                {
                    const auto p=probe(d,&author);bool same=p.label==author.label&&std::abs(p.start-author.start)<1.e-8&&std::abs(p.duration-author.duration)<1.e-8&&p.midi==author.midi
                        &&p.pitch.size()==author.pitch.size()&&!p.pitch.empty();
                    for(std::size_t i=0;same&&i<p.pitch.size();++i)
                    {
                        same=std::isfinite(p.pitch[i].second)&&std::isfinite(author.pitch[i].second)&&std::abs(p.pitch[i].second-author.pitch[i].second)<.0005f;
                        if(!same)std::cout<<"author_pitch_diff time="<<p.pitch[i].first<<" before="<<author.pitch[i].second
                            <<" after="<<p.pitch[i].second<<" samples="<<p.pitch.size()<<"/"<<author.pitch.size()
                            <<" label="<<p.label<<" start="<<p.start<<" duration="<<p.duration<<std::endl;
                    }
                    return same;
                };
                const auto resetActual=[&]
                {
                    dismissMaterialPronunciationInput();project.resetDocument(actual);selectedTrackId=trackId;selectedNoteId=target;
                    pianoRoll.setFocusedTrack(trackId);pianoRoll.setFocusedClip(clipId);pianoRoll.setSelectedNoteIds({target});pianoRoll.setTool(PianoRollComponent::Tool::note);pump();
                };
                resetActual();const auto beforeTuple=tuple(actual);const auto beforeAuthorFingerprint=project.contentFingerprint();
                showMaterialPronunciationInput(MaterialInputAction::replace,target);
                check("actual_UI_commit_picker_ready",wait([&]{return diagnosticMaterialPickerReady();},180000));
                box=diagnosticMaterialPicker();std::optional<MaterialPronunciationCandidate> realChoice;
                if(box)for(std::size_t pages=0;pages<100&&!realChoice;++pages)
                {
                    for(int row=0;row<box->diagnosticCandidateCount();++row)if(const auto c=box->diagnosticCandidate(row))
                        if(c->regionIds.size()<2&&c->audio.getFullPathName().toLowerCase()+"|"+c->audioId+"|"+c->regionId!=beforeTuple){realChoice=c;box->diagnosticSelect(row);break;}
                    if(!realChoice){const auto page=box->diagnosticPage();box->diagnosticNextPage();if(page==box->diagnosticPage())break;}
                }
                check("actual_UI_different_exact_source_choice_exists",realChoice.has_value());
                const auto beforeSelectedEvidence=diagnosticMaterialPickerQueryEvidence();
                if(realChoice&&box)box->diagnosticCommit();
                const bool realCommitted=realChoice&&wait([&]{return tuple(project.snapshot())!=beforeTuple||!materialInputSession;},180000)&&tuple(project.snapshot())!=beforeTuple;
                check("actual_UI_choice_changes_source_tuple_not_just_dismiss",realCommitted);
                const auto afterSelectedEvidence=diagnosticMaterialPickerQueryEvidence();log+="actual_selected_hydration="+juce::JSON::toString(afterSelectedEvidence,true)+"\n";
                if(int(afterSelectedEvidence.getProperty("registeredCacheHits",0))>int(beforeSelectedEvidence.getProperty("registeredCacheHits",0)))
                    check("actual_registered_cache_hit_requires_zero_selected_analysis_requests",int(afterSelectedEvidence.getProperty("selectedAnalysisRequests",0))==int(beforeSelectedEvidence.getProperty("selectedAnalysisRequests",0)));
                check("actual_UI_choice_keeps_lyrics_author_F0_and_timing",realCommitted&&authorSame(project.snapshot()));
                log+="actual_UI_commit_tuple="+tuple(project.snapshot())+"\nactual_commit_analysis_scope=atomic source commit and author-target preservation; no rendered PCM/NN success claim\n";
                const bool realUndone=realCommitted&&project.undo();
                check("actual_UI_choice_exactly_one_undo",realUndone&&project.contentFingerprint()==beforeAuthorFingerprint&&!project.canUndo());
                resetActual();const auto beforeWheelTuple=tuple(actual);const auto beforeWheelFingerprint=project.contentFingerprint();const auto beforeWheelCommits=materialCycleCommitCount;
                juce::Rectangle<float> hit;for(std::size_t i=0;i<pianoRoll.diagnosticHitCount();++i)if(pianoRoll.diagnosticHitNoteId(i)==target)hit=pianoRoll.diagnosticHitNominalBounds(i);
                const auto point=hit.getCentre();const auto now=juce::Time::getCurrentTime();
                const auto wheelEvent=[&](juce::ModifierKeys mods){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),point,mods,0,0,0,0,0,&pianoRoll,&pianoRoll,juce::Time::getCurrentTime(),point,now,1,false);};
                pianoRoll.mouseDown(wheelEvent(juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));pianoRoll.mouseUp(wheelEvent(juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
                juce::MouseWheelDetails realWheel{};realWheel.deltaY=-.1f;
                pianoRoll.mouseWheelMove(wheelEvent(juce::ModifierKeys(juce::ModifierKeys::altModifier)),realWheel);
                const bool wheelCommitted=!hit.isEmpty()&&wait([&]{return materialCycleCommitCount>beforeWheelCommits||!diagnosticMaterialWheelActive();},180000)
                    &&materialCycleCommitCount==beforeWheelCommits+1&&tuple(project.snapshot())!=beforeWheelTuple;
                check("actual_click_then_Alt_wheel_changes_exact_source_tuple",wheelCommitted);
                check("actual_Alt_wheel_keeps_lyrics_author_F0_and_timing",wheelCommitted&&authorSame(project.snapshot()));
                const auto deadline=juce::Time::getMillisecondCounterHiRes()+juce::MouseEvent::getDoubleClickTimeout()+60;
                wait([&]{return juce::Time::getMillisecondCounterHiRes()>=deadline;},juce::MouseEvent::getDoubleClickTimeout()+2000);
                check("actual_Alt_wheel_not_overridden_by_deferred_picker",wheelCommitted&&diagnosticMaterialWheelActive()&&!diagnosticMaterialPicker());
                log+="actual_wheel_commit_tuple="+tuple(project.snapshot())+"\n";
                dismissMaterialPronunciationInput();const bool wheelUndone=wheelCommitted&&project.undo();
                check("actual_Alt_wheel_exactly_one_undo",wheelUndone&&project.contentFingerprint()==beforeWheelFingerprint&&!project.canUndo());
                // New document invalidates asynchronous exact-analysis tickets;
                // neither original settings nor the original project are written.
                resetActual();
                }
                ProjectData empty;
                for(const auto& t:actual.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==target)
                {
                    TrackData owner;owner.id=t.id;owner.trackType=t.trackType;owner.pitchAlgorithm=t.pitchAlgorithm;owner.nativeNsfAudio=t.nativeNsfAudio;owner.compose=true;
                    ClipData clip;clip.id=c.id;clip.startSeconds=c.startSeconds;clip.durationSeconds=n.startSeconds+n.durationSeconds;
                    auto note=n;note.label="-";note.materialAudioId.clear();note.materialRegionId.clear();note.materialBoundAlias.clear();note.nativeScoreMaterialAligned=false;note.clipPartId.clear();
                    clip.notes={std::move(note)};owner.clips={std::move(clip)};empty.tracks={std::move(owner)};
                }
                project.resetDocument(empty);pump();showMaterialPronunciationInput(MaterialInputAction::replace,target);
                check("actual_roots_empty_MIDI_style_owner_picker_stays_open",wait([&]{return diagnosticMaterialPickerReady();},180000)&&diagnosticMaterialPicker());
                const auto emptyInventoryBuilds=diagnosticMaterialInventoryBuilds();const auto emptyInventoryToken=diagnosticMaterialInventoryToken();
                const auto emptyRequeryStarted=juce::Time::getMillisecondCounterHiRes();
                box=diagnosticMaterialPicker();if(box)box->queryEditor().setText("to",true);
                check("actual_roots_empty_source_typed_to_not_locked_to_dash",wait([&]{return diagnosticMaterialPickerReady()&&diagnosticMaterialPickerQuery()=="to";},180000)
                    &&diagnosticMaterialPicker()&&diagnosticMaterialPicker()->diagnosticTotalCandidateCount()>0);
                log+="actual_empty_requery_total_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-emptyRequeryStarted,3)+" (includes editor debounce)\nactual_empty_source_scope="+diagnosticMaterialCycleSnapshot()+"\n";
                check("actual_empty_source_requery_reuses_inventory_no_Index_prepare",diagnosticMaterialInventoryBuilds()==emptyInventoryBuilds&&diagnosticMaterialInventoryToken()==emptyInventoryToken&&emptyInventoryToken!=0);
                dismissMaterialPronunciationInput();
            }
        }
        if(hadFolders)preferences->setValue("assets.materialFolders",previousFolders);else preferences->removeValue("assets.materialFolders");assetManager=std::move(previousManager);
        check("actual_user_settings_and_input_full_SHA_unchanged",juce::SHA256(actualSettings).toHexString()==settingsSHA&&juce::SHA256(actualProject).toHexString()==projectSHA);
    }
    else log+="actual_settings_and_project_usage=NOT_REQUESTED (set HACHI_PICKER_REAL_SETTINGS + HACHI_PICKER_REAL_PROJECT)\n";
    check("generated_source_WAV_and_OTTO_full_SHA_unchanged",juce::SHA256(wave).toHexString()==waveSHA&&juce::SHA256(manifest).toHexString()==manifestSHA);
    check("preferences_values_unchanged",preferenceBytes()==prefsBefore);log+="private_final="+juce::String(memory())+"\n";
    return done();
#endif
}
}
