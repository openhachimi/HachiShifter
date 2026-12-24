#pragma once
#include "../NativeAutoMaterialIndex.h"
#include "../NativeContextMaterialViews.h"
#include "../OttoMaterialIO.h"
#include "../ClipParts.h"
#include "../NativeSourceTimeMap.h"
#include "../AudioEngine.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
// Independent, self-owned sparse banks, not st1 or a quality=1/80ms fixture.
// No NN, registry mutation or writes to any supplied source recording.
inline bool runNativeAutoMaterialLowResourceSmoke(const juce::File& output)
{
    namespace A=native_auto_material;
    const auto root=output.getChildFile("low-resource-"+juce::Uuid().toString());
    if(root.createDirectory().failed())return false;
    bool ok=true;juce::String error,log;
    const auto check=[&](const char* name,bool pass)
    {ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+name+" | "+error+"\n";error.clear();};
    const auto wav=[&](const juce::File& file,double seconds)
    {
        auto stream=file.createOutputStream();juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
        if(!writer)return false;juce::AudioBuffer<float> pcm(1,juce::roundToInt(seconds*48000));
        for(int i=0;i<pcm.getNumSamples();++i)pcm.setSample(0,i,float(.08*std::sin(juce::MathConstants<double>::twoPi*173*i/48000.)));
        return writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples());
    };
    const auto score=[&](const juce::StringArray& labels)
    {
        ProjectData p;TrackData t;t.id="score-track";t.trackType=TrackType::hachi;t.compose=true;t.nativeNsfAudio=true;
        t.pitchAlgorithm=PitchAlgorithm::nsfHifigan;t.normalizeVolume=false;t.smoothOverlaps=false;
        t.stretchAlgorithm=StretchAlgorithm::variableMelHop;
        ClipData c;c.id="score-owner";c.durationSeconds=.2+.3*labels.size();
        for(int i=0;i<labels.size();++i)
        {
            NoteData n;n.id="score-"+juce::String(i);n.label=labels[i];n.startSeconds=.2+.3*i;n.durationSeconds=.3;n.midiNote=60.25f+i;
            n.nativePitchHandlesPlaced=true;n.pitchSupportAuthored=true;
            n.pitchControlPoints={{0,n.midiNote},{.11,n.midiNote+.37f},{.3,n.midiNote-.12f}};
            n.contour={{0,0,0,true},{.3,0,0,true}};for(auto& point:n.contour){point.hasManualTarget=true;point.manualTargetCents=17;}
            c.notes.push_back(n);
        }
        t.clips={c};p.tracks={t};return p;
    };
    const auto note=[&](const ProjectData& p,const juce::String& id)->const NoteData*
    {for(const auto& t:p.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==id)return &n;return nullptr;};
    const auto owner=[&](const ProjectData& p,const juce::String& id)->const ClipData*
    {
        for(const auto& t:p.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==id)
        {if(c.parts.empty())return &c;for(const auto& part:c.parts)if(part.id==n.clipPartId)return &part;}
        return nullptr;
    };
    const auto musicEqual=[&](const NoteData& a,const NoteData& b)
    {
        if(a.id!=b.id||a.label!=b.label||a.startSeconds!=b.startSeconds||a.durationSeconds!=b.durationSeconds||a.midiNote!=b.midiNote
            ||a.pitchControlPoints.size()!=b.pitchControlPoints.size()||a.contour.size()!=b.contour.size())return false;
        const auto x=ownPitchPoints(a),y=ownPitchPoints(b);
        for(int i=0;i<=40;++i)if(std::abs(evaluatePitchCurve(x,a.durationSeconds*i/40.)-evaluatePitchCurve(y,b.durationSeconds*i/40.))>1.e-6)return false;
        return true;
    };
    std::map<juce::String,juce::String> hashes;
    const auto remember=[&](const juce::File& f){hashes[f.getFullPathName()]=juce::SHA256(f).toHexString();};

    // Three independent single-WAV pronunciations; no DS annotation or F0.
    const auto cv=root.getChildFile("cv-only");cv.createDirectory();
    OttoMaterialIO::Document cvDoc;
    for(const auto& alias:juce::StringArray{"ka","a","mi"})
    {
        const auto file=cv.getChildFile(alias+".wav");check("create_single_CV_wave",wav(file,.18));remember(file);
        SampleRegionSetting row;row.name=alias;row.materialAudioId="cv-"+alias;row.materialRegionId="row-"+alias;
        row.regionStartSeconds=0;row.regionEndSeconds=.18;row.alignmentSeconds=alias=="a"?0:.012;row.fixedDurationSeconds=alias=="a"?0:.012;
        row.role=NativeSegmentRole::vowel;row.provenance="self-owned-sparse-annotation";
        cvDoc.audio.push_back({row.materialAudioId,file.getFileName(),{row}});
    }
    const auto cvManifest=cv.getChildFile("otto.ini");check("publish_sparse_v1_OTTO",OttoMaterialIO::saveDocument(cvManifest,cvDoc,error));remember(cvManifest);
    auto project=score({juce::String::fromUTF8("か"),"+","absent-phone","mi"});
    NativeAutoMaterialIndex::Options options;options.policy.allOrNone=false;options.policy.topKPerPositionAndKind=1;options.policy.exactCandidateThreshold=0;
    NativeAutoMaterialIndex::Prepared prepared;
    const bool ready=NativeAutoMaterialIndex::prepare(project,"score-track",{},{{cv,UtauMode::classic}},options,prepared,error);
    check("sparse_CV_without_DS_or_measured_quality_is_ready",ready&&prepared.plan.ready&&prepared.plan.steps.size()==3&&prepared.plan.uncovered.size()==1);
    check("unknown_measured_support_is_cost_only_never_hard_exclusion",ready&&std::any_of(prepared.candidates.begin(),prepared.candidates.end(),[&](const auto& c)
        {return c.perNote[0].pitchSupport.status==NativePitchSupportStatus::unknown&&A::qualityEligible(c.perNote[0],options.policy)
            &&A::measuredSupportRisk(c.perNote[0],options.policy)==options.policy.unknownPitchSupportPenalty;}));
    const auto shortRoot=root.getChildFile("ninety-ms-limit");shortRoot.createDirectory();
    bool shortReady=wav(shortRoot.getChildFile("ka.wav"),.09);OttoMaterialIO::Document shortDoc;shortDoc.audio={cvDoc.audio.front()};shortDoc.audio[0].rows[0].regionEndSeconds=.09;
    shortReady=shortReady&&OttoMaterialIO::saveDocument(shortRoot.getChildFile("otto.ini"),shortDoc,error);NativeAutoMaterialIndex::Prepared tooShort;
    // UTAU-style coverage: a 90 ms source for this note is stretched, not
    // silenced. The stretch becomes a ranking cost/warning, never a hole.
    check("original_90ms_fixture_sings_via_stretch_instead_of_silence",shortReady&&NativeAutoMaterialIndex::prepare(score({"ka"}),"score-track",{},{{shortRoot,UtauMode::classic}},options,tooShort,error)
        &&tooShort.plan.uncovered.empty()&&tooShort.plan.steps.size()==1);
    bool unknown=ready,knownPhones=false;
    for(const auto& f:prepared.facts)
    {unknown&=!f.sourceTruthKnown&&!f.metrics.quality&&!f.metrics.stableSeconds&&!f.metrics.toneMidi;knownPhones|=f.pronunciationKnown&&f.consonant=="k"&&f.vowel=="a";}
    check("no_fabricated_quality_pitch_stability_or_dataset_truth",unknown&&knownPhones);
    check("known_CV_extender_uses_only_existing_real_vowel",ready&&prepared.notes.size()==4&&prepared.notes[1].currentVowel=="a"&&prepared.notes[1].currentConsonant.isEmpty());
    const bool resolved=ready&&NativeAutoMaterialIndex::resolve(prepared,error);
    check("sparse_exact_Catalog_resolution_and_missing_scope",resolved&&prepared.choices.size()==3&&prepared.bridgeChoices.empty()
        &&prepared.missingNoteIds==std::vector<juce::String>{"score-2"});
    if(resolved)
    {
        ProjectModel m;m.resetDocument(project);const auto before=m.contentFingerprint();const auto rev=m.revisionNumber();
        const auto preview=m.applyAutomaticMaterialSources(prepared.choices,{},rev,error,false,prepared.missingNoteIds);
        check("mixed_missing_preflight_is_side_effect_free",!preview.rejected&&preview.changed&&m.contentFingerprint()==before&&!m.canUndo()&&m.revisionNumber()==rev);
        const auto applied=m.applyAutomaticMaterialSources(prepared.choices,{},rev,error,true,prepared.missingNoteIds);const auto after=m.snapshot();
        check("sparse_bound_and_missing_in_same_atomic_apply",!applied.rejected&&applied.changed&&m.revisionNumber()==rev+1
            &&owner(after,"score-2")&&owner(after,"score-2")->sourceFile==juce::File{}&&note(after,"score-2")
            &&musicEqual(*note(project,"score-2"),*note(after,"score-2")));
        const auto assignedFingerprint=m.contentFingerprint();
        const auto priorKaTicket=std::find_if(applied.tickets.begin(),applied.tickets.end(),[&](const auto& t){return t.sourceFile==cv.getChildFile("ka.wav");});
        const auto clearAssigned=m.applyAutomaticMaterialSources({}, {},m.revisionNumber(),error,true,{"score-0"});const auto cleared=m.snapshot();
        check("previously_score_assigned_becomes_empty_without_old_sample",!clearAssigned.rejected&&clearAssigned.changed
            &&owner(cleared,"score-0")&&owner(cleared,"score-0")->sourceFile==juce::File{}&&musicEqual(*note(after,"score-0"),*note(cleared,"score-0")));
        const auto clearFingerprint=m.contentFingerprint();
        NoteData measured;measured.id="measured-ka";measured.durationSeconds=.18;measured.midiNote=measured.sourceMidiCenter=60;measured.contour={{0,0,0,true},{.18,0,0,true}};
        const bool oldKaIgnored=priorKaTicket!=applied.tickets.end()&&!m.completeMaterialSourceAnalysis(*priorKaTicket,{measured},error);
        check("old_score_binding_ticket_cannot_revive_source",oldKaIgnored&&m.contentFingerprint()==clearFingerprint);
        check("cleared_assigned_undo_restores_exact_binding",m.undo()&&m.contentFingerprint()==assignedFingerprint);
        check("mixed_one_undo_restores_exact_score",m.undo()&&m.contentFingerprint()==before&&!m.canUndo());
    }
    auto rankOptions=options;rankOptions.skipDecisionGraph=true;NativeAutoMaterialIndex::Prepared ranked;
    check("rank_only_reuses_candidates_without_DP",NativeAutoMaterialIndex::prepare(project,"score-track",{},{{cv,UtauMode::classic}},rankOptions,ranked,error)
        &&!ranked.plan.ready&&ranked.bridges.empty()&&!NativeAutoMaterialIndex::rankedSingleEntries(ranked).empty());

    NativeAutoMaterialIndex::Prepared none;
    check("all_missing_Catalog_plan_and_resolution_are_legal",NativeAutoMaterialIndex::prepare(score({"not-in-any-sample"}),"score-track",{},{{cv,UtauMode::classic}},options,none,error)
        &&none.plan.ready&&none.plan.steps.empty()&&NativeAutoMaterialIndex::resolve(none,error)&&none.choices.empty()
        &&none.missingNoteIds==std::vector<juce::String>{"score-0"});

    // Conventional start/same-V aliases are canonical only when the row itself
    // proves zero C, P=start and vowel-only support. Keep the REAL alias at resolve.
    const auto pureAliasRoot=root.getChildFile("pure-V-aliases");pureAliasRoot.createDirectory();
    const auto pureAliasAudio=pureAliasRoot.getChildFile("pure-v.wav");check("pure_V_alias_owned_wave",wav(pureAliasAudio,.36));remember(pureAliasAudio);
    auto pureStart=cvDoc.audio[1].rows.front();pureStart.name="- a";pureStart.materialAudioId="pure-V-chain";pureStart.materialRegionId="pure-start";
    pureStart.connectedNextRegionId="pure-same";
    auto pureSame=pureStart;pureSame.name="a a";pureSame.materialRegionId="pure-same";pureSame.regionStartSeconds=pureSame.alignmentSeconds=.18;
    pureSame.regionEndSeconds=.36;pureSame.connectedNextRegionId.clear();
    auto differentV=pureStart;differentV.name="i a";differentV.materialAudioId="different-V";differentV.materialRegionId="different-V-row";differentV.connectedNextRegionId.clear();
    auto hasC=cvDoc.audio.front().rows.front();hasC.name="a ka";hasC.materialAudioId="has-C";hasC.materialRegionId="has-C-row";
    auto startWithC=hasC;startWithC.name="- a";startWithC.materialAudioId="unproved-start";startWithC.materialRegionId="unproved-start-row";
    OttoMaterialIO::Document pureAliasDoc;pureAliasDoc.audio={{pureStart.materialAudioId,pureAliasAudio.getFileName(),{pureStart,pureSame}},
        {differentV.materialAudioId,pureAliasAudio.getFileName(),{differentV}},{hasC.materialAudioId,pureAliasAudio.getFileName(),{hasC}},
        {startWithC.materialAudioId,pureAliasAudio.getFileName(),{startWithC}}};
    const auto pureAliasManifest=pureAliasRoot.getChildFile("otto.ini");check("publish_pure_V_alias_geometry_fixture",OttoMaterialIO::saveDocument(pureAliasManifest,pureAliasDoc,error));remember(pureAliasManifest);
    auto pureAliasOptions=options;pureAliasOptions.policy.topKPerPositionAndKind=0;NativeAutoMaterialIndex::Prepared pureAliasPrepared;
    const bool pureAliasReady=NativeAutoMaterialIndex::prepare(score({"a","a"}),"score-track",{},{{pureAliasRoot,UtauMode::classic}},pureAliasOptions,pureAliasPrepared,error);
    const auto pureRanks=NativeAutoMaterialIndex::rankedSingleEntries(pureAliasPrepared);
    bool startRank=false,sameRank=false,noUnsafeAliases=pureAliasReady;
    for(const auto& rank:pureRanks)
    {
        const auto& e=pureAliasPrepared.catalogue.entries[rank.entryIndex];startRank|=e.regionId=="pure-start";sameRank|=e.regionId=="pure-same";
        noUnsafeAliases&=e.audioId=="pure-V-chain";
    }
    check("pure_V_start_and_same_V_aliases_use_one_geometry_proved_Index_normalization",pureAliasReady&&startRank&&sameRank&&noUnsafeAliases);
    bool pureChain=false;for(const auto& c:pureAliasPrepared.candidates)if(c.chainVerified&&c.noteCount==2)
        pureChain|=pureAliasPrepared.catalogue.entries[c.entryIndices.front()].regionId=="pure-start";
    const bool pureResolved=pureAliasReady&&NativeAutoMaterialIndex::resolve(pureAliasPrepared,error);
    check("pure_V_prefix_aliases_keep_true_chain_and_resolve_original_display_aliases",pureChain&&pureResolved&&pureAliasPrepared.choices.size()==2
        &&pureAliasPrepared.choices[0].alias=="- a"&&pureAliasPrepared.choices[1].alias=="a a");

    // Legacy OTO has CV facts and a whitespace VC alias, but no typed boundary.
    // It may use one CV, but must report the other unreachable rather than
    // invent an a->k middle or silently fall back to adjacent unbridged CV.
    const auto legacy=root.getChildFile("legacy-CVVC");legacy.createDirectory();
    check("legacy_owned_waves",wav(legacy.getChildFile("ka.wav"),.18)&&wav(legacy.getChildFile("ak.wav"),.18));
    const auto oto=legacy.getChildFile("oto.ini");check("legacy_owned_OTO",oto.replaceWithText("ka.wav=ka,0,12,-180,12,0\nak.wav=a k,0,30,-180,20,0\n"));
    remember(legacy.getChildFile("ka.wav"));remember(legacy.getChildFile("ak.wav"));remember(oto);
    NativeAutoMaterialIndex::Prepared legacyPlan;
    check("legacy_untyped_VC_reports_missing_not_adjacent_CV_fallback",NativeAutoMaterialIndex::prepare(score({"ka","ka"}),"score-track",{},{{legacy,UtauMode::classic}},options,legacyPlan,error)
        &&legacyPlan.plan.ready&&legacyPlan.plan.uncovered.size()==1&&legacyPlan.plan.steps.size()==1&&legacyPlan.bridges.empty()
        &&!legacyPlan.plan.diagnostics.empty());

    // A real ordinary OTTO source chain plus signed VC/body views and an
    // independent sparse CV: all three capability lanes in the same bank.
    const auto mixed=root.getChildFile("mixed");mixed.getChildFile("wavs").createDirectory();
    check("mixed_four_owned_waves",wav(mixed.getChildFile("wavs/chain.wav"),.6)&&wav(mixed.getChildFile("wavs/bridge.wav"),.4)
        &&wav(mixed.getChildFile("wavs/ga.wav"),.4)&&wav(mixed.getChildFile("wavs/mi.wav"),.18));
    const auto dict=mixed.getChildFile("dictionary.json");
    check("mixed_dictionary",dict.replaceWithText(R"({"syllables":{"da":["d","a"],"re":["r","e"],"ga":["g","a"],"e":["e"]},"vowels":["a","e"],"consonants":["d","r","g"],"special":["SP","AP","EP","GS","cl"]})"));
    check("signed_bridge_input",mixed.getChildFile("transcriptions.csv").replaceWithText(
        "name,ph_seq,ph_dur,ph_num,note_seq,note_dur,note_slur\nchain,d a r e,0.04 0.26 0.04 0.26,2 2,C4 E4,0.3 0.3,0 0\nbridge,e g a,0.12 0.05 0.23,2 1,E4 C6,0.17 0.23,0 0\nga,g a,0.08 0.32,2,G4,0.4,0\n"));
    CommunityDatasetIO::Dataset dataset;CommunityDatasetIO::Dictionary dictionary;CommunityDatasetIO::Report importReport;
    CommunityDatasetIO::Plan imported;CommunityDatasetIO::Options importOptions;importOptions.confirmNucleusAsAlignmentAndConsonant=true;
    NativeContextMaterialViews::Report viewReport;
    const auto importStage=[&](const char* stage,bool pass)
    {
        if(!pass){error=juce::String("Mixed fixture ")+stage+": "+error+" | "+importReport.errors.joinIntoString(" | ");log+=error+"\n";}
        return pass;
    };
    // The e->g recording needs an explicitly declared standalone e rule as
    // well as ga; ph_num is source truth, not permission to guess syllables.
    bool importedOK=importStage("read",CommunityDatasetIO::read(mixed,dataset,importReport));
    if(importedOK)importedOK=importStage("dictionary",CommunityDatasetIO::readDictionary(dict,dictionary,importReport));
    if(importedOK)importedOK=importStage("planImport",CommunityDatasetIO::planImport(dataset,dictionary,{},importOptions,imported,importReport));
    if(importedOK)importedOK=importStage("signed context append",NativeContextMaterialViews::append(imported,{},viewReport,error));
    if(importedOK)importedOK=importStage("publish",CommunityDatasetIO::publish(imported,importReport));
    OttoMaterialIO::Document mixedDoc;const auto mixedManifest=mixed.getChildFile("otto.ini");
    if(importedOK)importedOK=importStage("load document",OttoMaterialIO::loadDocument(mixedManifest,mixedDoc,error));
    if(importedOK)
    {
        // This inventory deliberately has VC/body but NO VCV/VV lane. Remove
        // whole independent variants, never edit a signed row or manufacture a
        // cut. The planner must dynamically fall through to a genuine bridge.
        std::erase_if(mixedDoc.audio,[](const auto& audio)
        {
            const auto values=audio.sourceAnnotation.getProperty("viewRows",{});
            if(const auto* rows=values.getArray())for(const auto& r:*rows)
            {const auto kind=r.getProperty("kind",{}).toString();if(kind=="VCV"||kind=="VV")return true;}
            return false;
        });
        auto mi=cvDoc.audio.back().rows.front();mi.materialAudioId="plain-mi";mi.materialRegionId="plain-mi-row";
        mixedDoc.audio.push_back({"plain-mi","wavs/mi.wav",{mi}});
        importedOK=importStage("append ordinary chain/CV variants",OttoMaterialIO::saveDocument(mixedManifest,mixedDoc,error));
    }
    check("mixed_native_chain_and_signed_context_publication",importedOK);
    if(importedOK)for(const auto& f:{mixed.getChildFile("wavs/chain.wav"),mixed.getChildFile("wavs/bridge.wav"),
        mixed.getChildFile("wavs/ga.wav"),mixed.getChildFile("wavs/mi.wav"),mixedManifest})remember(f);
    NativeAutoMaterialIndex::Prepared mix;auto mixedScore=score({"da","re","ga","mi"});
    mixedScore.tracks[0].clips[0].notes.back().startSeconds+=.02;mixedScore.tracks[0].clips[0].durationSeconds+=.02; // real score gap before independent sparse CV
    bool mixedReady=importedOK&&NativeAutoMaterialIndex::prepare(mixedScore,"score-track",{},{{mixed,UtauMode::classic}},options,mix,error);
    bool chosenChain=false,chosenBridge=false,chosenCV=false;
    for(const auto& s:mix.plan.steps){chosenChain|=s.start==0&&s.count==2;chosenBridge|=s.incomingBridge.has_value();chosenCV|=s.start==3&&s.count==1&&!s.incomingBridge;}
    check("capability_lanes_choose_true_chain_then_CVVC_then_sparse_CV",mixedReady&&mix.plan.ready&&mix.plan.uncovered.empty()&&chosenChain&&chosenBridge&&chosenCV);
    NativeAutoMaterialIndex::Prepared rankedMixed;
    check("rank_only_retains_proved_multi_chain",importedOK&&NativeAutoMaterialIndex::prepare(mixedScore,"score-track",{},{{mixed,UtauMode::classic}},rankOptions,rankedMixed,error)
        &&std::any_of(rankedMixed.candidates.begin(),rankedMixed.candidates.end(),[](const auto& c){return c.chainVerified&&c.noteCount==2;})&&rankedMixed.bridges.empty());
    if(mixedReady&&NativeAutoMaterialIndex::resolve(mix,error))
    {
        ProjectModel m;m.resetDocument(mixedScore);const auto bound=m.applyAutomaticMaterialSources(mix.choices,mix.bridgeChoices,m.revisionNumber(),error,true);
        auto authored=m.snapshot();
        if(!authored.nativeVirtualGroups.empty())authored.nativeVirtualGroups.front().pitchCurve={{0,0},{1,.2f}};
        m.resetDocument(authored);const auto before=m.contentFingerprint();const auto revision=m.revisionNumber();
        const auto protectedReport=m.applyAutomaticMaterialSources(mix.choices,mix.bridgeChoices,revision,error,true);
        check("old_graph_curves_require_explicit_reset",!bound.rejected&&protectedReport.rejected&&m.contentFingerprint()==before&&!m.canUndo());
        const auto reset=m.applyAutomaticMaterialSources(mix.choices,mix.bridgeChoices,revision,error,true,{},true);
        check("explicit_complete_scope_rebuilds_prior_helpers_and_reports",!reset.rejected&&reset.changed&&!reset.diagnostics.isEmpty()
            &&m.snapshot().nativeVirtualGroups.size()==1&&m.snapshot().tracks.front().clips.size()==2);
        check("explicit_reset_one_undo_restores_old_curves",m.undo()&&m.contentFingerprint()==before&&!m.canUndo());
        auto partial=mix.choices;partial.erase(partial.begin()+1);
        const auto part=m.applyAutomaticMaterialSources(partial,{},m.revisionNumber(),error,true,{},true);
        check("explicit_reset_partial_scope_still_atomic_reject",part.rejected&&m.contentFingerprint()==before&&!m.canUndo());
    }
    else check("mixed_real_Model_apply_prerequisite",false);

    // Explicit raw selected use clearing, shared-owner gap, and real callback.
    auto raw=score({"left","missing","right"});auto& rawClip=raw.tracks[0].clips[0];rawClip.sourceFile=root.getChildFile("raw.wav");
    check("raw_gap_owned_wave",wav(rawClip.sourceFile,1.1));remember(rawClip.sourceFile);
    rawClip.durationSeconds=rawClip.sourceDurationSeconds=1.1;rawClip.sourceTimeMap={{0,0},{1.1,1.1}};
    for(auto& n:rawClip.notes){n.nativeUnpitched=true;n.pitchControlPoints.clear();n.contour.clear();n.nativePitchHandlesPlaced=n.pitchSupportAuthored=false;}
    ProjectModel rawModel;rawModel.resetDocument(raw);const auto rawBefore=rawModel.contentFingerprint();
    const auto gap=rawModel.applyAutomaticMaterialSources({}, {},rawModel.revisionNumber(),error,true,{"score-1"});const auto gapData=rawModel.snapshot();
    check("raw_shared_owner_missing_only_clears_selected_physical_use",!gap.rejected&&gap.changed&&owner(gapData,"score-1")
        &&owner(gapData,"score-1")->sourceFile==juce::File{}&&owner(gapData,"score-0")&&owner(gapData,"score-2")
        &&owner(gapData,"score-0")->sourceFile==rawClip.sourceFile&&owner(gapData,"score-2")->sourceFile==rawClip.sourceFile);
    bool support=!gap.rejected;
    for(const auto& p:gapData.tracks.front().clips)for(const auto& source:expandedClipParts(p))if(source.sourceFile!=juce::File{})
    {const auto audio=nativeAudioPreviewClip(source);support&=audio.startSeconds+audio.durationSeconds<=.5+1.e-8||audio.startSeconds>=.8-1.e-8;}
    check("actual_physical_requests_cannot_span_missing_score_hole",support);
    AudioEngine engine(false);engine.prepareToPlay(257,48000);engine.syncProject(gapData);
    const auto deadline=juce::Time::getMillisecondCounterHiRes()+10000;
    while(juce::Time::getMillisecondCounterHiRes()<deadline)
    {const auto progress=engine.renderProgress();if(!progress||*progress>=.999)break;juce::Thread::sleep(2);}
    juce::AudioBuffer<float> rendered(2,52800);rendered.clear();engine.setPosition(0);engine.play();
    for(int offset=0;offset<rendered.getNumSamples();offset+=257)engine.getNextAudioBlock({&rendered,offset,std::min(257,rendered.getNumSamples()-offset)});engine.stop();
    bool silent=engine.activeRenderWarnings().isEmpty();double outerEnergy=0;
    for(int ch=0;ch<2;++ch)for(int i=0;i<rendered.getNumSamples();++i)
    {if(i>=24960&&i<37440)silent&=rendered.getSample(ch,i)==0;else outerEnergy+=std::abs(rendered.getSample(ch,i));}
    check("real_AudioEngine_callback_gap_exact_silence_and_neighbours_audible",silent&&outerEnergy>1);
    const auto gapSaved=root.getChildFile("gap.hjpx");ProjectModel gapCold;
    check("gap_cold_owner_support_and_PB_restored",rawModel.save(gapSaved,error)&&gapCold.load(gapSaved,error)
        &&owner(gapCold.snapshot(),"score-1")&&owner(gapCold.snapshot(),"score-1")->sourceFile==juce::File{});
    const auto gapFingerprint=rawModel.contentFingerprint();const auto gapRevision=rawModel.revisionNumber();
    const auto repeat=rawModel.applyAutomaticMaterialSources({}, {},gapRevision,error,true,{"score-1"});
    check("repeated_already_empty_noop_no_revision_or_history",!repeat.rejected&&!repeat.changed&&rawModel.revisionNumber()==gapRevision
        &&rawModel.contentFingerprint()==gapFingerprint&&rawModel.undo()&&rawModel.contentFingerprint()==rawBefore&&!rawModel.canUndo());

    // Empty means no binding for that note, NOT a silencer over the next CV's
    // independently proven C/P. Compare exactly to the ordinary placement clock.
    auto leadScore=score({"missing-before-ka","ka"});auto& leadParent=leadScore.tracks[0].clips[0];
    leadParent.durationSeconds=.8;leadParent.notes[1].durationSeconds=.078;
    for(auto& n:leadParent.notes){n.pitchControlPoints.clear();n.contour.clear();n.nativePitchHandlesPlaced=n.pitchSupportAuthored=false;}
    ClipData oldMissing;oldMissing.id="old-missing-use";oldMissing.sourceFile=rawClip.sourceFile;oldMissing.durationSeconds=oldMissing.sourceDurationSeconds=.5;
    oldMissing.sourceTimeMap={{0,0},{.5,.5}};
    ClipData nextPlaceholder;nextPlaceholder.id="next-score-use";nextPlaceholder.durationSeconds=.8;
    leadParent.parts={oldMissing,nextPlaceholder};leadParent.notes[0].clipPartId=oldMissing.id;leadParent.notes[1].clipPartId=nextPlaceholder.id;
    // Separate original 90ms PCM fixture: source V and target V are BOTH
    // 78ms, so this callback regression does not accidentally test 2x DSP
    // compression after the general sparse-bank source was lengthened.
    auto cvRow=shortDoc.audio.front().rows.front();cvRow.nativeUnpitched=true; // deterministic PCM-only authority, no NN
    const auto cvRows=std::make_shared<const std::vector<SampleRegionSetting>>(std::vector<SampleRegionSetting>{cvRow});
    const std::vector<ProjectModel::MaterialSourceChoice> cvChoice{{"score-1",shortRoot.getChildFile("ka.wav"),cvRows,cvRow.materialAudioId,cvRow.materialRegionId,cvRow.name}};
    ProjectModel leadBaseline,leadMissing;leadBaseline.resetDocument(leadScore);leadMissing.resetDocument(leadScore);
    const auto baseReport=leadBaseline.applyAutomaticMaterialSources(cvChoice,{},leadBaseline.revisionNumber(),error,true);
    const auto leadReport=leadMissing.applyAutomaticMaterialSources(cvChoice,{},leadMissing.revisionNumber(),error,true,{"score-0"});
    const auto baseData=leadBaseline.snapshot(),leadData=leadMissing.snapshot();
    const auto* baseOwner=owner(baseData,"score-1");const auto* leadOwner=owner(leadData,"score-1");
    const auto* baseNote=note(baseData,"score-1");const auto* leadNote=note(leadData,"score-1");
    bool sameCV=!baseReport.rejected&&!leadReport.rejected&&baseOwner&&leadOwner&&baseNote&&leadNote;
    if(sameCV)
    {
        sameCV=baseOwner->sourceFile==leadOwner->sourceFile&&baseOwner->startSeconds==leadOwner->startSeconds
            &&baseOwner->durationSeconds==leadOwner->durationSeconds&&baseOwner->sourceOffsetSeconds==leadOwner->sourceOffsetSeconds
            &&baseOwner->sourceDurationSeconds==leadOwner->sourceDurationSeconds&&baseOwner->sourceTimeMap.size()==leadOwner->sourceTimeMap.size()
            &&baseNote->nativeSourceStartSeconds==leadNote->nativeSourceStartSeconds&&baseNote->nativeSourceEndSeconds==leadNote->nativeSourceEndSeconds
            &&baseNote->nativeSegments.size()==leadNote->nativeSegments.size()&&baseNote->consonantSeconds==leadNote->consonantSeconds
            &&baseNote->utauPreutteranceSeconds==leadNote->utauPreutteranceSeconds&&baseNote->startSeconds==leadNote->startSeconds;
        for(std::size_t i=0;sameCV&&i<baseOwner->sourceTimeMap.size();++i)
            sameCV=baseOwner->sourceTimeMap[i].targetSeconds==leadOwner->sourceTimeMap[i].targetSeconds&&baseOwner->sourceTimeMap[i].sourceSeconds==leadOwner->sourceTimeMap[i].sourceSeconds;
        for(std::size_t i=0;sameCV&&i<baseNote->nativeSegments.size();++i)
        {
            const auto& a=baseNote->nativeSegments[i];const auto& b=leadNote->nativeSegments[i];
            sameCV=a.id==b.id&&a.role==b.role&&a.sourceStartSeconds==b.sourceStartSeconds&&a.sourceEndSeconds==b.sourceEndSeconds
                &&a.alignmentSeconds==b.alignmentSeconds&&a.overlapSeconds==b.overlapSeconds&&a.stretchable==b.stretchable&&a.stretchWeight==b.stretchWeight;
        }
    }
    check("missing_predecessor_keeps_new_CV_complete_C_P_and_exact_baseline_clock",sameCV&&leadOwner&&std::abs(leadOwner->startSeconds-.488)<1.e-8
        &&owner(leadData,"score-0")&&owner(leadData,"score-0")->sourceFile==juce::File{}&&leadData.nativeVirtualGroups.empty());
    const auto sourceGeometryBytes=[](const ClipData& p,const NoteData& n)
    {
        juce::MemoryOutputStream bytes;bytes.writeString(p.id);bytes.writeString(p.sourceFile.getFullPathName());
        for(const auto v:{p.startSeconds,p.durationSeconds,p.sourceOffsetSeconds,p.sourceDurationSeconds,p.audioStartSeconds,p.audioDurationSeconds,
            n.startSeconds,n.durationSeconds,n.nativeSourceStartSeconds,n.nativeSourceEndSeconds,n.materialSourceStartSeconds,n.materialSourceEndSeconds,
            n.consonantSeconds,n.utauPreutteranceSeconds})bytes.writeDouble(v);
        bytes.writeInt(int(p.sourceTimeMap.size()));for(const auto& point:p.sourceTimeMap){bytes.writeDouble(point.targetSeconds);bytes.writeDouble(point.sourceSeconds);}
        bytes.writeInt(int(n.nativeSegments.size()));for(const auto& s:n.nativeSegments)
        {
            bytes.writeString(s.id);bytes.writeString(s.alias);bytes.writeInt(int(s.role));bytes.writeString(s.provenance);bytes.writeFloat(s.confidence);
            for(const auto v:{s.sourceStartSeconds,s.sourceEndSeconds,s.alignmentSeconds,s.overlapSeconds,s.stretchWeight})bytes.writeDouble(v);
            bytes.writeBool(s.stretchable);
        }
        return bytes.getMemoryBlock();
    };
    const auto independentClear=leadBaseline.applyAutomaticMaterialSources({}, {},leadBaseline.revisionNumber(),error,true,{"score-0"});
    const auto independentData=leadBaseline.snapshot();const auto* independentOwner=owner(independentData,"score-1");const auto* independentNote=note(independentData,"score-1");
    check("already_bound_independent_CV_C_P_bounds_and_clock_are_bitwise_unchanged",!independentClear.rejected&&independentClear.changed
        &&baseOwner&&baseNote&&independentOwner&&independentNote
        &&sourceGeometryBytes(*baseOwner,*baseNote)==sourceGeometryBytes(*independentOwner,*independentNote)
        &&musicEqual(*baseNote,*independentNote));
    AudioEngine leadEngine(false);leadEngine.prepareToPlay(257,48000);leadEngine.syncProject(leadData);
    const auto leadDeadline=juce::Time::getMillisecondCounterHiRes()+10000;
    while(juce::Time::getMillisecondCounterHiRes()<leadDeadline)
    {const auto progress=leadEngine.renderProgress();if(!progress||*progress>=.999)break;juce::Thread::sleep(2);}
    juce::AudioBuffer<float> leadPCM(2,38400);leadPCM.clear();leadEngine.setPosition(0);leadEngine.play();
    for(int offset=0;offset<leadPCM.getNumSamples();offset+=257)leadEngine.getNextAudioBlock({&leadPCM,offset,std::min(257,leadPCM.getNumSamples()-offset)});leadEngine.stop();
    bool noOldV=leadEngine.activeRenderWarnings().isEmpty();double actualC=0,maxOldV=0;
    for(int ch=0;ch<2;++ch)for(int i=0;i<leadPCM.getNumSamples();++i)
    {if(i>=10560&&i<23040){noOldV&=leadPCM.getSample(ch,i)==0;maxOldV=std::max(maxOldV,double(std::abs(leadPCM.getSample(ch,i))));}if(i>=23520&&i<23952)actualC+=std::abs(leadPCM.getSample(ch,i));}
    log+="callback_C_preceding_missing expected: oldVMax[.22,.48)=0, C_abs_sum[.490,.499)>.01; actual: oldVMax="+juce::String(maxOldV,12)
        +", C_abs_sum="+juce::String(actualC,9)+", warnings="+leadEngine.activeRenderWarnings()+"\n";
    check("actual_callback_only_legitimate_next_C_can_precede_missing_end_not_old_V",noOldV&&actualC>.01);

    // An already annotated next C in an OLD shared owner has the same exception.
    // Its source/P must be proved by the original clock, not a guessed 80ms pad.
    auto oldShared=score({"missing","ka"});auto& sharedParent=oldShared.tracks[0].clips[0];
    sharedParent.sourceFile=rawClip.sourceFile;sharedParent.durationSeconds=sharedParent.sourceDurationSeconds=1.1;sharedParent.sourceTimeMap={{0,0},{1.1,1.1}};
    auto& knownNext=sharedParent.notes[1];knownNext.nativeScoreMaterialAligned=true;knownNext.nativeUnpitched=true;
    knownNext.materialAudioId="known-shared-source";knownNext.materialRegionId="known-next-CV";
    knownNext.materialSourceStartSeconds=knownNext.nativeSourceStartSeconds=.47;knownNext.materialSourceEndSeconds=knownNext.nativeSourceEndSeconds=.8;
    knownNext.nativeSegments={{"known-C","ka",NativeSegmentRole::consonant,0,.03,"explicit-owned-fixture",0,.03,0,false,1},
        {"known-V","ka",NativeSegmentRole::vowel,.03,.33,"explicit-owned-fixture",0,.03,0,true,1}};
    ProjectModel sharedModel;sharedModel.resetDocument(oldShared);
    const auto preserveC=sharedModel.applyAutomaticMaterialSources({}, {},sharedModel.revisionNumber(),error,true,{"score-0"});const auto sharedAfter=sharedModel.snapshot();
    const auto* keptOwner=owner(sharedAfter,"score-1");const auto* keptNote=note(sharedAfter,"score-1");
    check("old_shared_real_C_window_survives_clear_without_old_V",!preserveC.rejected&&preserveC.changed&&keptOwner&&keptNote
        &&std::abs(keptOwner->startSeconds-.47)<1.e-8&&std::abs(keptOwner->sourceOffsetSeconds-.47)<1.e-8
        &&std::abs(keptNote->nativeSourceStartSeconds-knownNext.nativeSourceStartSeconds)<1.e-8&&std::abs(keptNote->nativeSourceEndSeconds-knownNext.nativeSourceEndSeconds)<1.e-8
        &&keptNote->nativeSegments.size()==2&&std::abs(keptNote->nativeSegments[0].sourceEndSeconds-.03)<1.e-8
        &&owner(sharedAfter,"score-0")&&owner(sharedAfter,"score-0")->sourceFile==juce::File{});

    // All-missing is a legal source removal, including an in-flight old ticket.
    auto pending=score({"unavailable"});auto& pendingClip=pending.tracks[0].clips[0];pendingClip.sourceFile=rawClip.sourceFile;
    pendingClip.materialSourceFingerprint=juce::SHA256(rawClip.sourceFile).toHexString();pendingClip.materialSourceAnalysisPending=pendingClip.nativeSourcePitchPending=true;
    pendingClip.muted=true;pendingClip.materialSourceResumeMuted=false;
    ProjectModel all;all.resetDocument(pending);const auto oldTicket=all.pendingMaterialSourceAnalyses();const auto allBefore=all.contentFingerprint();
    const auto allClear=all.applyAutomaticMaterialSources({}, {},all.revisionNumber(),error,true,{"score-0"});const auto empty=all.snapshot();
    check("all_missing_clears_previously_assigned_preserves_music",!allClear.rejected&&allClear.changed&&!allClear.pendingAnalysis&&all.pendingMaterialSourceAnalyses().empty()
        &&owner(empty,"score-0")&&owner(empty,"score-0")->sourceFile==juce::File{}&&musicEqual(pendingClip.notes.front(),*note(empty,"score-0")));
    NoteData facts;facts.id="file-analysis";facts.durationSeconds=1.1;facts.midiNote=facts.sourceMidiCenter=60;facts.sourcePitchMeasured=true;facts.contour={{0,0,0,true},{1.1,0,0,true}};
    const auto clearedFingerprint=all.contentFingerprint();
    const bool stale=oldTicket.size()==1&&!all.completeMaterialSourceAnalysis(oldTicket.front(),{facts},error);
    check("late_analysis_cannot_resurrect_explicitly_empty_source",stale&&all.contentFingerprint()==clearedFingerprint&&all.pendingMaterialSourceAnalyses().empty());
    check("all_missing_one_undo_exact_including_pending_owner_and_PB",all.undo()&&all.contentFingerprint()==allBefore&&!all.canUndo());
    auto blank=score({"absent"});ProjectModel blankModel;blankModel.resetDocument(blank);const auto blankFingerprint=blankModel.contentFingerprint();const auto blankRevision=blankModel.revisionNumber();
    const auto blankClear=blankModel.applyAutomaticMaterialSources({}, {},blankRevision,error,true,{"score-0"});
    check("initially_blank_all_missing_is_legal_no_history",!blankClear.rejected&&!blankClear.changed&&blankModel.contentFingerprint()==blankFingerprint
        &&blankModel.revisionNumber()==blankRevision&&!blankModel.canUndo());
    const auto invalid=blankModel.applyAutomaticMaterialSources({}, {},blankRevision,error,true,{"missing-id"});
    check("invalid_missing_scope_atomic_rollback",invalid.rejected&&blankModel.contentFingerprint()==blankFingerprint&&!blankModel.canUndo());
    auto badChoices=prepared.choices;if(!badChoices.empty())badChoices.front().audio=root.getChildFile("not-present.wav");
    auto rollbackData=project;auto& rollbackParent=rollbackData.tracks[0].clips[0];
    ClipData scorePlaceholder;scorePlaceholder.id="rollback-score-placeholder";scorePlaceholder.durationSeconds=rollbackParent.durationSeconds;
    auto oldPhysical=pendingClip;oldPhysical.id="rollback-old-physical";oldPhysical.notes.clear();oldPhysical.startSeconds=0;
    rollbackParent.parts={scorePlaceholder,oldPhysical};
    for(auto& n:rollbackParent.notes)n.clipPartId=n.id=="score-2"?oldPhysical.id:scorePlaceholder.id;
    ProjectModel rollback;rollback.resetDocument(rollbackData);const auto rollbackFingerprint=rollback.contentFingerprint();
    const auto failed=rollback.applyAutomaticMaterialSources(badChoices,{},rollback.revisionNumber(),error,true,{"score-2"});
    check("failed_media_preflight_does_not_partially_clear_live",failed.rejected&&rollback.contentFingerprint()==rollbackFingerprint&&!rollback.canUndo());
    bool unchanged=true;for(const auto& [path,sha]:hashes)unchanged&=juce::SHA256(juce::File(path)).toHexString()==sha;
    check("all_owned_source_PCM_OTTO_OTO_bytes_unchanged",unchanged);
    root.getChildFile("verification.txt").replaceWithText(log);
    std::cout<<"native_auto_material_low_resource="<<ok<<"|fixture="<<root.getFullPathName()<<std::endl;if(!ok)std::cerr<<log<<std::endl;
    return ok;
}
}
