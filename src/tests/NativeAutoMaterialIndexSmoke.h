#pragma once
#include "../NativeAutoMaterialIndex.h"
#include "../NativeContextMaterialViews.h"
#include "../OttoMaterialIO.h"
#include "../MaterialSourceAnalysisCache.h"
#include "../NativeSourceReplacementPlan.h"
#include "NativeAutomaticMaterialEdgeAudit.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <tuple>

namespace hachi
{
inline bool runNativeAutoMaterialIndexSmoke(const juce::File& output)
{
    output.createDirectory();const auto root=output.getChildFile("index-"+juce::Uuid().toString());
    root.getChildFile("wavs").createDirectory();juce::String log;int failed=0;
    const auto check=[&](const char* name,bool ok){log+=juce::String(ok?"PASS ":"FAIL ")+name+"\n";if(!ok)++failed;};
    const auto writeWav=[&](const juce::File& file,double duration)
    {
        auto stream=file.createOutputStream();
        if(!stream)return false;juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.release(),44100,1,16,{},0));
        if(!writer)return false;juce::AudioBuffer<float> pcm(1,static_cast<int>(std::llround(duration*44100)));
        for(int i=0;i<pcm.getNumSamples();++i)pcm.setSample(0,i,.03f*std::sin(static_cast<float>(i)*.04f));
        return writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples());
    };
    const auto wav=[&](const char* name,double duration)
    {return writeWav(root.getChildFile("wavs").getChildFile(juce::String(name)+".wav"),duration);};
    check("synthetic_recordings",wav("phrase",.8)&&wav("bridge",.4)&&wav("ga",.4)&&wav("nasal",.4)&&wav("watashi",.6)&&wav("ig",.4)&&wav("consonantn",.4)&&wav("vowelo",.4));
    const auto dictionary=root.getChildFile("dictionary.json");
    check("synthetic_dictionary",dictionary.replaceWithText(R"({"syllables":{"da":["d","a"],"re":["r","e"],"ga":["g","a"],"e":["e"],"i":["i"],"n":["N"],"wo":["o"],"wa":["w","a"],"ta":["t","a"],"shi":["sh","i"]},"vowels":["a","i","e","o","N"],"consonants":["d","r","g","n","w","t","sh"],"special":["SP","AP","EP","GS","cl"]})"));
    check("synthetic_csv",root.getChildFile("transcriptions.csv").replaceWithText(
        "name,ph_seq,ph_dur,ph_num,note_seq,note_dur,note_slur\n"
        "phrase,d a r e,0.04 0.36 0.04 0.36,2 2,C4 E4,0.4 0.4,0 0\n"
        "bridge,e g a,0.12 0.05 0.23,2 1,E4 C6,0.17 0.23,0 0\n"
        "ga,g a,0.08 0.32,2,G4,0.4,0\n"
        "nasal,N,0.4,1,G4,0.4,0\n"
        "watashi,w a t a sh i,0.04 0.16 0.04 0.16 0.04 0.16,2 2 2,C4 C4 C4,0.2 0.2 0.2,0 0 0\n"
        "ig,i g a,0.12 0.05 0.23,1 2,C4 C4,0.12 0.28,0 0\n"
        "consonantn,n,0.4,1,G4,0.4,0\n"
        "vowelo,o,0.4,1,G4,0.4,0\n"));
    CommunityDatasetIO::Dataset dataset;CommunityDatasetIO::Dictionary dict;CommunityDatasetIO::Report report;
    CommunityDatasetIO::Plan imported;CommunityDatasetIO::Options importOptions;
    importOptions.confirmNucleusAsAlignmentAndConsonant=true;importOptions.specials=CommunityDatasetIO::Specials::preserveDeclaredEvents;
    juce::String error;NativeContextMaterialViews::Report context;
    const bool prepared=CommunityDatasetIO::read(root,dataset,report)&&CommunityDatasetIO::readDictionary(dictionary,dict,report)
        &&CommunityDatasetIO::planImport(dataset,dict,{},importOptions,imported,report)
        &&NativeContextMaterialViews::append(imported,{},context,error)&&CommunityDatasetIO::publish(imported,report);
    check("real_lossless_import_and_context_publication",prepared);
    if(!prepared){log+=error+"\n"+report.errors.joinIntoString("\n");output.getChildFile("native-auto-material-index.txt").replaceWithText(log);return false;}
    ProjectData project;TrackData track;track.id="track";track.trackType=TrackType::hachi;track.compose=true;
    track.pitchAlgorithm=PitchAlgorithm::nsfHifigan;track.nativeNsfAudio=true;track.stretchAlgorithm=StretchAlgorithm::melodyneHybrid;
    ClipData clip;clip.id="score";clip.durationSeconds=2;
    const char* ids[]{"da","re","ga"};const char* labels[]{"だ","れ","が"};const float pitch[]{60,64,67};
    for(int i=0;i<3;++i){NoteData n;n.id=ids[i];n.label=juce::String::fromUTF8(labels[i]);n.startSeconds=.2+i*.4;n.durationSeconds=.4;n.midiNote=pitch[i];clip.notes.push_back(n);}
    track.clips.push_back(clip);project.tracks.push_back(track);
    NativeAutoMaterialIndex::Prepared selection;NativeAutoMaterialIndex::Options options;options.policy.topKPerPositionAndKind=0;
    // These are build13 source/clock/alias golden regressions. New quality-1
    // eligibility is exercised separately by NativeAutomaticMaterialQualitySmoke.
    options.policy.qualityEpoch.clear();
    check("index_prepare",NativeAutoMaterialIndex::prepare(project,"track",{},{{root,UtauMode::classic}},options,selection,error));
    log+=error+"\n";check("full_score_coverage",selection.plan.ready&&selection.plan.uncovered.empty());
    bool chain=false,bridge=false;
    for(std::size_t i=0;i<selection.plan.steps.size();++i)
    {
        const auto& step=selection.plan.steps[i];bridge|=step.incomingBridge.has_value();
        log+="PLAN start="+juce::String(static_cast<int>(step.start))+" count="+juce::String(static_cast<int>(step.count))
            +" id="+step.candidateId+" cost="+juce::String(step.cost,9)+" bridge="+(step.incomingBridge?step.incomingBridge->bridgeId:juce::String("none"))+"\n";
        if(step.start==0&&step.count>=2)chain=true;
        if(i&&step.start==1&&selection.plan.steps[i-1].start==0&&selection.plan.steps[i-1].count==1)
        {
            const auto& left=selection.candidates[selection.plan.steps[i-1].candidateIndex];const auto& right=selection.candidates[step.candidateIndex];
            chain|=left.sourceIdentity==right.sourceIdentity
                &&std::find(right.continuousPredecessorIds.begin(),right.continuousPredecessorIds.end(),left.id)!=right.continuousPredecessorIds.end();
        }
    }
    check("da_re_has_selected_source_continuity_proof",chain);check("real_e_g_plus_ga_vowel_body",bridge);
    check("selected_exact_sources_resolve",NativeAutoMaterialIndex::resolve(selection,error));log+=error+"\n";
    check("three_score_choices_plus_bridge",selection.choices.size()==3&&selection.bridgeChoices.size()==1);
    if(selection.resolved)
    {
        ProjectModel model;model.resetDocument(project);const auto before=model.contentFingerprint();const auto revision=model.revisionNumber();
        const auto preflight=model.applyAutomaticMaterialSources(selection.choices,selection.bridgeChoices,revision,error,false);
        check("index_plan_native_model_preflight",!preflight.rejected&&model.contentFingerprint()==before&&model.revisionNumber()==revision);log+=error+"\n";
        if(!preflight.rejected)
        {
            const auto applied=model.applyAutomaticMaterialSources(selection.choices,selection.bridgeChoices,revision,error,true);
            check("index_plan_native_model_apply",!applied.rejected&&applied.changed);log+=error+"\n";
            const auto final=model.snapshot();check("actual_virtual_bridge_present",!final.nativeVirtualGroups.empty());
            const NoteData* daNote=nullptr;const NoteData* reNote=nullptr;
            for(const auto& t:final.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)
            {if(n.id=="da")daNote=&n;if(n.id=="re")reNote=&n;}
            check("model_da_re_same_owner_and_connected_region",daNote&&reNote&&daNote->clipPartId.isNotEmpty()
                &&daNote->clipPartId==reNote->clipPartId&&daNote->materialConnectedNextRegionId==reNote->materialRegionId);
        }
    }
    const auto profile=[&](const char* name,const NativeAutoMaterialIndex::Prepared& p)
    {
        const auto& s=p.preparation;
        log+=juce::String("PROFILE ")+name+" totalMs="+juce::String(s.totalMs,3)+" catalogMs="+juce::String(s.catalogueMs,3)
            +" sourceIndexMs="+juce::String(s.sourceIndexMs,3)+" generatedViewMs="+juce::String(s.generatedViewValidationMs,3)
            +" sourcePitchMs="+juce::String(s.sourcePitchMs,3)+" factsMs="+juce::String(s.entryFactsMs,3)
            +" fullCMs="+juce::String(s.fullConsonantProofMs,3)+" inventoryCaptureMs="+juce::String(s.inventoryCaptureMs,3)+" candidatesBridgesMs="+juce::String(s.candidateAndBridgeMs,3)
            +" decisionMs="+juce::String(s.decisionMs,3)+" sharedDocuments="+juce::String(juce::int64(s.sharedDocuments))
            +" indexedVariants="+juce::String(juce::int64(s.audioVariantsIndexed))+" variantLookups="+juce::String(juce::int64(s.variantLookups))
            +" generatedValidations="+juce::String(juce::int64(s.generatedViewValidations))+" fullCProofChecks="+juce::String(juce::int64(s.fullConsonantProofChecks))+" classicGrouped="+juce::String(juce::int64(s.classicEntriesGrouped))
            +" contextSignatures="+juce::String(juce::int64(s.contextGeneratedSignatureChecks))+" contextParses="+juce::String(juce::int64(s.contextVariantParses))
            +" inventoryParses="+juce::String(juce::int64(s.contextInventoryParses))+" contextFullCChecks="+juce::String(juce::int64(s.contextFullConsonantChecks))
            +" fullCAccepted="+juce::String(juce::int64(std::count_if(p.facts.begin(),p.facts.end(),[](const auto& f){return f.fullConsonantBridgeVerified;})))
            +" generatedWorkers="+juce::String(int(s.generatedWorkers))+" sourcePitchWorkers="+juce::String(int(s.sourcePitchWorkers))
            +" retarget="+juce::String(s.retargeted?1:0)+"\n";
    };
    profile("initial_fixture",selection);
    check("query_diagnostics_exact_known_pronunciations",selection.noteQueries.size()==selection.notes.size()
        &&selection.query.exactPronunciationMatches>0&&selection.query.rendererEligible>0&&selection.query.queryStatus=="ok");
    {
        NativeAutoMaterialIndex::Prepared catalogue;MaterialPronunciationCatalog::Entry a,b,c,d;
        a.alias="Alpha";a.row.additionalAliases.add("bALloon");b.alias="BAL";c.alias="other";d.alias="xxbalzz";
        catalogue.catalogue.entries={a,b,c,d};std::vector<std::size_t> matches;
        check("alias_search_substring_case_additional_alias_and_original_order",NativeAutoMaterialIndex::searchAliases(catalogue,"bal",2,matches,error)
            &&matches==std::vector<std::size_t>({0,1}));
        check("alias_search_empty_is_not_browse",NativeAutoMaterialIndex::searchAliases(catalogue,"  ",200,matches,error)&&matches.empty());
        check("explicit_browse_original_catalogue_order",NativeAutoMaterialIndex::browseAliases(catalogue,3,matches,error)&&matches==std::vector<std::size_t>({0,1,2}));
        const auto before=matches;
        check("search_and_browse_bounds_fail_transactionally",!NativeAutoMaterialIndex::searchAliases(catalogue,"bal",201,matches,error)&&matches==before
            &&!NativeAutoMaterialIndex::browseAliases(catalogue,0,matches,error)&&matches==before);
        auto missingQuery=project;missingQuery.tracks[0].clips[0].notes[0].label="bal-no-such-pronunciation";NativeAutoMaterialIndex::Prepared missing;
        auto queryOptions=options;queryOptions.skipDecisionGraph=true;
        check("no_exact_pronunciation_is_distinct_from_quality_filtering",NativeAutoMaterialIndex::retarget(selection,missingQuery,"track",{missingQuery.tracks[0].clips[0].notes[0].id},queryOptions,missing,error)
            &&missing.query.queryStatus=="noExactPronunciation"&&missing.query.exactPronunciationMatches==0&&missing.query.rejectedByQuality==0&&missing.query.rejectedByStretch==0);
    }
    check("linear_variant_index_and_once_per_variant_generated_validation",selection.preparation.sharedDocuments==1
        &&selection.preparation.variantLookups<=selection.preparation.audioVariantsIndexed
        &&selection.preparation.generatedViewValidations<=selection.preparation.variantLookups);
    check("fullC_rows_reuse_same_signature_and_parsed_ledger_without_skipping_checks",selection.preparation.contextGeneratedSignatureChecks==selection.preparation.generatedViewValidations
        &&selection.preparation.contextFullConsonantChecks==selection.preparation.fullConsonantProofChecks
        &&selection.preparation.contextInventoryParses<=selection.preparation.sharedDocuments);
    const auto document=OttoMaterialIO::sharedDocument(root.getChildFile("otto.ini"),error);bool aliased=document!=nullptr;
    for(std::size_t i=0;aliased&&i<selection.facts.size();++i)
    {
        const auto& entry=selection.catalogue.entries[i];const auto a=std::find_if(document->audio.begin(),document->audio.end(),[&](const auto& audio){return audio.id==entry.audioId;});
        aliased=a!=document->audio.end()&&selection.facts[i].rows.get()==&a->rows;
    }
    check("immutable_document_rows_and_manifest_bytes_are_zero_copy_aliases",aliased&&!selection.observedManifests.empty()
        &&selection.observedManifests.begin()->second.get()==&document->fingerprint);
    namespace AM=native_auto_material;
    const auto sameMetric=[](const AM::Metrics& a,const AM::Metrics& b)
    {
        const auto metric=[](const auto& m){return std::tie(m.toneMidi,m.stableSeconds,m.quality,m.durationSeconds,m.riskFlags,m.unsafe,
            m.annotatedPitchSpanSemitones,m.measuredPitchSpreadSemitones,m.unknownMeasuredPitch,m.sourcePitchCompatibility,m.phoneticClarity,m.sourceElasticSeconds,m.targetElasticSeconds);};
        const auto capability=[](const auto& c){return std::tie(c.capability,c.reason,c.sourceSupportSeconds,c.targetBodySeconds,c.protectedTargetSeconds,c.protectedTargetFraction,
            c.protectedEdgeBaselineDeviationSemitones,c.observedSourcePoints,c.substantiveSourceNotes,c.slowBaselineExcursionSemitones,c.substantiveSourcePitchSpanSemitones);};
        return metric(a)==metric(b)&&capability(a.musicalCapability)==capability(b.musicalCapability)
            &&a.targetElasticTailSeconds==b.targetElasticTailSeconds&&a.targetElasticTailEstimated==b.targetElasticTailEstimated&&a.pitchSupport==b.pitchSupport;
    };
    const auto sameRows=[&](const auto& x,const auto& y,const juce::String& id)
    {
        if(x==y)return true;if(!x||!y)return false;
        OttoMaterialIO::Document a,b;a.audio.push_back({id,"fixture.wav",*x});b.audio.push_back({id,"fixture.wav",*y});juce::String aa,bb,why;
        return OttoMaterialIO::encode(a,aa,why)&&OttoMaterialIO::encode(b,bb,why)&&aa==bb;
    };
    const auto equivalent=[&](const NativeAutoMaterialIndex::Prepared& a,const NativeAutoMaterialIndex::Prepared& b,const AM::Options& policy)
    {
        if(a.trackId!=b.trackId||a.notes.size()!=b.notes.size()||a.candidates.size()!=b.candidates.size()||a.bridges.size()!=b.bridges.size()||a.facts.size()!=b.facts.size()
            ||a.observedManifestSHA256!=b.observedManifestSHA256||a.warnings!=b.warnings||a.automaticQuality!=b.automaticQuality||a.quality!=b.quality||a.query!=b.query||a.noteQueries!=b.noteQueries)return false;
        const auto score=[](const auto& n){return std::tie(n.id,n.label,n.previousVowel,n.currentConsonant,n.currentVowel,n.startSeconds,n.durationSeconds,n.midi,n.barrier,n.extend,n.breakAfter,n.musicalIntent,n.unavailableReason);};
        for(std::size_t i=0;i<a.notes.size();++i)if(score(a.notes[i])!=score(b.notes[i]))return false;
        const auto fact=[](const auto& f){return std::tie(f.identity,f.sourceIdentity,f.alias,f.consonant,f.vowel,f.previousVowel,f.kind,f.audioSHA,
            f.sourceTruthKnown,f.startsAfterBarrier,f.verifiedSourceFileMatched,f.sustainEvidence,f.annotatedToneMidi,f.pronunciationKnown,f.fullConsonantBridgeVerified,f.registeredSourcePitchMatched);};
        std::set<std::pair<const void*,const void*>> checkedRows;
        for(std::size_t i=0;i<a.facts.size();++i)
        {
            const auto& x=a.facts[i];const auto& y=b.facts[i];if(!sameMetric(x.metrics,y.metrics)||fact(x)!=fact(y))return false;
            if(checkedRows.emplace(x.rows.get(),y.rows.get()).second&&!sameRows(x.rows,y.rows,a.catalogue.entries[i].audioId))return false;
        }
        const auto candidate=[](const auto& c){return std::tie(c.id,c.firstNote,c.noteCount,c.kind,c.entryIndices,c.sourceIdentity,c.previousVowel,c.leadingConsonant,c.nucleusVowel,c.trailingVowel,
            c.sourceContextKnown,c.contextVerified,c.chainVerified,c.requiresIncomingBridge,c.acceptsIncomingBridge,c.geometryVerified,c.leadSeconds,c.approvedMaxLead,c.previousToneMidi,c.continuousPredecessorIds);};
        for(std::size_t i=0;i<a.candidates.size();++i)
        {
            const auto& x=a.candidates[i];const auto& y=b.candidates[i];if(candidate(x)!=candidate(y)||x.perNote.size()!=y.perNote.size())return false;
            for(std::size_t j=0;j<x.perNote.size();++j)if(!sameMetric(x.perNote[j],y.perNote[j]))return false;
        }
        const auto bridge=[](const auto& c){return std::tie(c.id,c.firstNote,c.entryIndex,c.sourceIdentity,c.previousVowel,c.currentConsonant,c.previousCandidateId,c.currentCandidateId,
            c.compatibleRightCandidateIds,c.contextVerified,c.geometryVerified,c.noDuplicateRelease,c.sourceBeginSeconds,c.sourceEndSeconds,c.fixedSeconds,c.approvedMaxLead);};
        for(std::size_t i=0;i<a.bridges.size();++i)if(bridge(a.bridges[i])!=bridge(b.bridges[i])||!sameMetric(a.bridges[i].metrics,b.bridges[i].metrics))return false;
        const auto plan=[](const auto& p){return std::tie(p.totalCost,p.optimalWithinRetainedCandidates,p.approximate,p.ready,p.cancelled,p.tooComplex,p.malformed,p.diagnosticsTruncated,p.retainedCandidateCount,p.evaluatedEdges,p.error);};
        if(plan(a.plan)!=plan(b.plan)||a.plan.steps.size()!=b.plan.steps.size()||a.plan.uncovered.size()!=b.plan.uncovered.size()||a.plan.diagnostics.size()!=b.plan.diagnostics.size())return false;
        for(std::size_t i=0;i<a.plan.steps.size();++i)
        {
            const auto& x=a.plan.steps[i];const auto& y=b.plan.steps[i];
            if(std::tie(x.start,x.count,x.candidateIndex,x.candidateId,x.entryIndices,x.cost)!=std::tie(y.start,y.count,y.candidateIndex,y.candidateId,y.entryIndices,y.cost)
                ||x.incomingBridge.has_value()!=y.incomingBridge.has_value())return false;
            if(x.incomingBridge&&std::tie(x.incomingBridge->bridgeIndex,x.incomingBridge->entryIndex,x.incomingBridge->bridgeId,x.incomingBridge->cost)
                !=std::tie(y.incomingBridge->bridgeIndex,y.incomingBridge->entryIndex,y.incomingBridge->bridgeId,y.incomingBridge->cost))return false;
        }
        for(std::size_t i=0;i<a.plan.uncovered.size();++i){const auto& x=a.plan.uncovered[i];const auto& y=b.plan.uncovered[i];if(std::tie(x.noteIndex,x.noteId,x.reason,x.barrier)!=std::tie(y.noteIndex,y.noteId,y.reason,y.barrier))return false;}
        for(std::size_t i=0;i<a.plan.diagnostics.size();++i){const auto& x=a.plan.diagnostics[i];const auto& y=b.plan.diagnostics[i];if(std::tie(x.id,x.reason,x.bridge)!=std::tie(y.id,y.reason,y.bridge))return false;}
        for(std::size_t note=0;note<a.notes.size();++note)for(int body=-1;body<2;++body)
        {
            const auto filter=body<0?std::optional<bool>{}:std::optional<bool>{body!=0};
            const auto x=NativeAutoMaterialIndex::rankedSingleEntries(a,note,filter,policy),y=NativeAutoMaterialIndex::rankedSingleEntries(b,note,filter,policy);if(x.size()!=y.size())return false;
            for(std::size_t i=0;i<x.size();++i)if(x[i].entryIndex!=y[i].entryIndex||!AM::recommendationEqual(x[i].cost,y[i].cost)
                ||x[i].sourceElasticSeconds!=y[i].sourceElasticSeconds||x[i].targetElasticSeconds!=y[i].targetElasticSeconds||x[i].clarityKnown!=y[i].clarityKnown||x[i].requiresIncomingBridge!=y[i].requiresIncomingBridge)return false;
        }
        return true;
    };
    auto serialOptions=options,parallelOptions=options;serialOptions.preparationWorkers=1;parallelOptions.preparationWorkers=4;
    NativeAutoMaterialIndex::Prepared serialInventory,parallelInventory;
    const bool parallelReady=NativeAutoMaterialIndex::prepare(project,"track",{},{{root,UtauMode::classic}},serialOptions,serialInventory,error)
        &&NativeAutoMaterialIndex::prepare(project,"track",{},{{root,UtauMode::classic}},parallelOptions,parallelInventory,error);
    check("bounded_1_vs_4_workers_exact_warnings_candidates_metrics_order_plan",parallelReady&&equivalent(serialInventory,parallelInventory,options.policy)
        &&serialInventory.preparation.fullConsonantProofChecks==parallelInventory.preparation.fullConsonantProofChecks
        &&serialInventory.preparation.contextGeneratedSignatureChecks==parallelInventory.preparation.contextGeneratedSignatureChecks);
    if(parallelReady){profile("serial_oracle",serialInventory);profile("parallel_4_oracle",parallelInventory);}
    const auto cachedRoot=output.getChildFile("index-parallel-cache-"+juce::Uuid().toString());
    bool cacheFixture=root.copyDirectoryTo(cachedRoot);OttoMaterialIO::Document cacheDocument;
    cacheFixture=cacheFixture&&OttoMaterialIO::loadDocument(cachedRoot.getChildFile("otto.ini"),cacheDocument,error);
    const auto cacheSignature=juce::SHA256(juce::String("synthetic-codec-signature-NOT-model-identity").toUTF8()).toHexString();
    std::vector<MaterialSourceAnalysisCache::StoreRequest> cacheRequests;
    for(const auto* name:{"phrase","ga","watashi"})if(cacheFixture)
    {
        const auto file=cachedRoot.getChildFile(juce::String("wavs/")+name+".wav");const auto sha=juce::SHA256(file).toHexString();
        backend::AnalysisResult acoustic;NoteData detected;detected.id=juce::String(name)+"-fixture-detected";detected.label="synthetic cache fixture only";
        detected.startSeconds=0;detected.durationSeconds=juce::String(name)=="phrase"?.8:juce::String(name)=="watashi"?.6:.4;detected.sourcePitchMeasured=true;
        const bool uv=juce::String(name)=="watashi";detected.sourceMidiCenter=uv?-1.f:60.f;detected.midiNote=uv?0.f:60.f;
        const auto count=int(std::llround(detected.durationSeconds/.005));
        for(int i=0;i<=count;++i){PitchPoint point;point.timeSeconds=i*.005;point.voiced=!uv;detected.contour.push_back(point);if(point.voiced)++acoustic.sourcePitchVoicedPoints;}
        if(!uv)acoustic.notes={detected};detected.id+="-raw";acoustic.sourcePitchNotes={detected};
        acoustic.status.activeBackend="synthetic-NO-NN";acoustic.status.message="codec/concurrency fixture, never actual inference evidence";
        juce::String encoded;cacheFixture=MaterialSourceAnalysisCache::encode(file,sha,cacheSignature,acoustic,encoded,error);
        if(cacheFixture)cacheRequests.push_back({file,encoded,sha,cacheSignature});
    }
    cacheFixture=cacheFixture&&MaterialSourceAnalysisCache::storeBatch(cacheDocument,cachedRoot.getChildFile("otto.ini"),cacheRequests,error)
        &&OttoMaterialIO::saveDocument(cachedRoot.getChildFile("otto.ini"),cacheDocument,error);
    check("owned_synthetic_cache_fixture_without_NN",cacheFixture);log+="parallel_cache_fixture_actualNNInvoked=false\n";
    auto serialCachedOptions=serialOptions,parallelCachedOptions=parallelOptions;
    serialCachedOptions.registeredAnalysisSignature=parallelCachedOptions.registeredAnalysisSignature=cacheSignature;
    NativeAutoMaterialIndex::Prepared serialCached,parallelCached;
    const bool cachesReady=cacheFixture&&NativeAutoMaterialIndex::prepare(project,"track",{},{{cachedRoot,UtauMode::classic}},serialCachedOptions,serialCached,error)
        &&NativeAutoMaterialIndex::prepare(project,"track",{},{{cachedRoot,UtauMode::classic}},parallelCachedOptions,parallelCached,error);
    check("bounded_source_decode_1_vs_4_workers_exact_fullUV_warnings_metrics_and_plan",cachesReady&&equivalent(serialCached,parallelCached,options.policy)
        &&serialCached.registeredAnalysis.hits==8&&parallelCached.registeredAnalysis.hits==8
        &&serialCached.registeredAnalysis.sourceFileHashes==parallelCached.registeredAnalysis.sourceFileHashes);
    if(cachesReady){profile("serial_cached_oracle",serialCached);profile("parallel_4_cached_oracle",parallelCached);}
    for(int replay=0;replay<4;++replay)
    {
        auto query=project;auto queryOptions=options;
        if(replay==1){auto& n=query.tracks[0].clips[0].notes;n[0].label="ga";n[1].label="n";n[2].label="wo";n[0].durationSeconds=.3;n[1].midiNote=71;}
        if(replay==2){auto& n=query.tracks[0].clips[0].notes;n[0].label="ga";n[1].label="+";n[2].label="a R";}
        if(replay==3){queryOptions.maximumChainNotes=2;queryOptions.policy.pitchWeight=2.75;queryOptions.musicalIntent=AM::MusicalSourceIntent::retainedHeld;query.tracks[0].clips[0].notes[0].utauConsonantVelocity=200;}
        NativeAutoMaterialIndex::Prepared fresh,reused;
        const bool ready=NativeAutoMaterialIndex::prepare(query,"track",{},{{root,UtauMode::classic}},queryOptions,fresh,error)
            &&NativeAutoMaterialIndex::retarget(selection,query,"track",{},queryOptions,reused,error);
        check("retarget_exact_candidate_metric_sort_plan_replay",ready&&equivalent(fresh,reused,queryOptions.policy));
        check("retarget_has_zero_inventory_IO_hash_and_generated_proof_work",ready&&reused.preparation.retargeted&&reused.preparation.catalogueMs==0
            &&reused.preparation.sourceIndexMs==0&&reused.preparation.sourcePitchMs==0&&reused.preparation.generatedViewValidations==0&&reused.preparation.fullConsonantProofMs==0&&reused.preparation.fullConsonantProofChecks==0);
        if(ready){profile("fresh_replay",fresh);profile("retarget_replay",reused);}
        if(ready&&fresh.plan.ready)
        {
            const bool resolved=NativeAutoMaterialIndex::resolve(fresh,error)&&NativeAutoMaterialIndex::resolve(reused,error);bool choices=resolved&&fresh.choices.size()==reused.choices.size()&&fresh.bridgeChoices.size()==reused.bridgeChoices.size();
            for(std::size_t i=0;choices&&i<fresh.choices.size();++i){const auto& x=fresh.choices[i];const auto& y=reused.choices[i];choices=std::tie(x.noteId,x.audio,x.audioId,x.regionId,x.alias,x.useSourceTiming,x.manifest,x.observedManifestSHA256,x.preserveAuthoredTarget)
                ==std::tie(y.noteId,y.audio,y.audioId,y.regionId,y.alias,y.useSourceTiming,y.manifest,y.observedManifestSHA256,y.preserveAuthoredTarget)&&x.sustainEvidence==y.sustainEvidence&&sameRows(x.completeRows,y.completeRows,x.audioId);}
            for(std::size_t i=0;choices&&i<fresh.bridgeChoices.size();++i){const auto& x=fresh.bridgeChoices[i];const auto& y=reused.bridgeChoices[i];choices=std::tie(x.leftNoteId,x.rightNoteId,x.audio,x.audioId,x.regionId,x.alias,x.manifest,x.observedManifestSHA256)
                ==std::tie(y.leftNoteId,y.rightNoteId,y.audio,y.audioId,y.regionId,y.alias,y.manifest,y.observedManifestSHA256)&&sameRows(x.completeRows,y.completeRows,x.audioId);}
            check("retarget_and_fresh_resolve_same_exact_choices_and_bridge_witnesses",choices);
        }
    }
    auto unchanged=selection;auto changedProof=options;changedProof.registeredAnalysisSignature=juce::String::repeatedString("0",64);
    check("retarget_changed_source_proof_configuration_rejects_transactionally",!NativeAutoMaterialIndex::retarget(selection,project,"track",{},changedProof,unchanged,error)&&equivalent(selection,unchanged,options.policy));
    check("retarget_cancel_is_transactional",!NativeAutoMaterialIndex::retarget(selection,project,"track",{},options,unchanged,error,[]{return true;})&&equivalent(selection,unchanged,options.policy));
    // Full CSV -> signed view -> Catalog -> DP -> Model -> disk cold-read
    // regression. These WAVs are synthetic OWNED fixtures, not the user's bank.
    auto watashiProject=project;auto& watashiClip=watashiProject.tracks[0].clips[0];watashiClip.notes.clear();
    for(int i=0;i<4;++i){NoteData n;n.id=juce::String("watashi-")+juce::String(i);n.label=juce::StringArray{"wa","ta","shi","ga"}[i];n.startSeconds=.2+i*.2;n.durationSeconds=.2;n.midiNote=60;watashiClip.notes.push_back(n);}
    NativeAutoMaterialIndex::Prepared watashi;
    const bool watashiReady=NativeAutoMaterialIndex::prepare(watashiProject,"track",{},{{root,UtauMode::classic}},options,watashi,error);
    bool everyPlanEdge=watashiReady&&watashi.plan.ready;std::size_t selectedBridges=0;
    for(std::size_t i=0;i<watashi.plan.steps.size();++i)
    {
        const auto& s=watashi.plan.steps[i];if(s.incomingBridge)++selectedBridges;
        if(!i)continue;const auto& prior=watashi.plan.steps[i-1];
        const auto& l=watashi.candidates[prior.candidateIndex];const auto& r=watashi.candidates[s.candidateIndex];
        const bool continuous=l.sourceIdentity==r.sourceIdentity&&std::find(r.continuousPredecessorIds.begin(),r.continuousPredecessorIds.end(),l.id)!=r.continuousPredecessorIds.end();
        everyPlanEdge&=continuous||s.incomingBridge.has_value();
    }
    check("wa_ta_shi_i_g_ga_each_noncontinuous_plan_edge_has_bridge",everyPlanEdge&&selectedBridges==1);
    const bool watashiResolved=watashiReady&&NativeAutoMaterialIndex::resolve(watashi,error);
    ProjectModel watashiModel;watashiModel.resetDocument(watashiProject);
    const auto watashiApplied=watashiResolved?watashiModel.applyAutomaticMaterialSources(watashi.choices,watashi.bridgeChoices,watashiModel.revisionNumber(),error,true):ProjectModel::MaterialSourceReplacementReport{};
    const auto watashiAudit=auditNativeAutomaticMaterialEdges(watashiModel.snapshot());
    check("wa_ta_shi_partial_cut_and_exact_shi_i_g_ga_Model_edge",watashiResolved&&!watashiApplied.rejected&&watashiApplied.changed&&watashiAudit.ok()&&watashiAudit.continuous==2&&watashiAudit.bridged==1);
    ProjectModel watashiCold;const auto watashiSaved=root.getChildFile("watashi-signed-source.hjpx");
    const bool watashiReload=watashiModel.save(watashiSaved,error)&&watashiCold.load(watashiSaved,error);
    const auto watashiColdAudit=auditNativeAutomaticMaterialEdges(watashiCold.snapshot());
    check("wa_ta_shi_i_g_ga_saved_cold_every_edge_reaudited",watashiReload&&watashiColdAudit.ok()&&watashiColdAudit.continuous==2&&watashiColdAudit.bridged==1);
    auto missingBridgePlan=watashi;missingBridgePlan.plan=native_auto_material::plan(missingBridgePlan.notes,missingBridgePlan.candidates,{},missingBridgePlan.catalogue.entries.size(),options.policy);
    check("registered_full_CV_ga_does_not_mask_missing_i_g",!missingBridgePlan.plan.ready&&!missingBridgePlan.plan.uncovered.empty());
    for(const auto* spelling:{"n","wo"})
    {
        auto pureProject=project;auto& notes=pureProject.tracks[0].clips[0].notes;notes.resize(2);notes[0].label="ga";notes[1].label=spelling;
        NativeAutoMaterialIndex::Prepared pure;
        const bool ready=NativeAutoMaterialIndex::prepare(pureProject,"track",{},{{root,UtauMode::classic}},options,pure,error)
            &&pure.plan.ready&&pure.plan.uncovered.empty()&&NativeAutoMaterialIndex::resolve(pure,error);
        ProjectModel applied;applied.resetDocument(pureProject);
        const auto result=ready?applied.applyAutomaticMaterialSources(pure.choices,pure.bridgeChoices,applied.revisionNumber(),error,true):ProjectModel::MaterialSourceReplacementReport{};
        const auto audit=auditNativeAutomaticMaterialEdges(applied.snapshot());
        check((juce::String("canonical_source_pure_V_alias_DP_Model_agree_")+spelling).toRawUTF8(),ready&&!result.rejected&&result.changed&&pure.bridgeChoices.empty()&&audit.ok()&&audit.pureVowelExceptions==1);
        ProjectModel cold;const auto saved=root.getChildFile(juce::String("pure-V-alias-")+spelling+".hjpx");
        check((juce::String("canonical_source_pure_V_alias_cold_audit_")+spelling).toRawUTF8(),ready&&!result.rejected&&applied.save(saved,error)&&cold.load(saved,error)&&auditNativeAutomaticMaterialEdges(cold.snapshot()).ok());
        if(ready&&juce::String(spelling)=="n")
        {
            bool testedC=false,testedBody=false;
            for(std::size_t ei=0;ei<pure.catalogue.entries.size();++ei)
            {
                const auto& e=pure.catalogue.entries[ei];
                const bool onlyC=e.audio.getFileNameWithoutExtension()=="consonantn";
                const bool gaBody=pure.facts[ei].kind=="vowelBody"&&pure.facts[ei].consonant=="g"&&pure.facts[ei].vowel=="a";
                if((!onlyC&&!gaBody)||(onlyC&&testedC)||(gaBody&&testedBody))continue;
                auto choices=pure.choices;choices[1]={notes[1].id,e.audio,pure.facts[ei].rows,e.audioId,e.regionId,e.alias,true,{},choices[1].manifest,choices[1].observedManifestSHA256};
                ProjectModel invalid;invalid.resetDocument(pureProject);const auto before=invalid.contentFingerprint();const auto rev=invalid.revisionNumber();
                const auto rejected=invalid.applyAutomaticMaterialSources(choices,{},rev,error,true);
                check(onlyC?"lowercase_C_only_n_cannot_bypass_VC_as_nasal_N":"all_V_gaBody_is_not_pure_V_despite_score_n_spelling",rejected.rejected&&!rejected.changed&&rejected.tickets.empty()&&invalid.contentFingerprint()==before&&invalid.revisionNumber()==rev&&!invalid.canUndo());
                testedC|=onlyC;testedBody|=gaBody;if(testedC&&testedBody)break;
            }
            check("pure_V_negative_examples_use_both_real_registered_C_and_body",testedC&&testedBody);
        }
    }
    // A source clock is only co-owned inside one score parent, just as the
    // existing batch Model groups it. Global touching times alone are not proof.
    auto splitProject=project;auto leftParent=clip;auto rightParent=clip;
    leftParent.id="parent-left";leftParent.notes={clip.notes[0]};rightParent.id="parent-right";
    rightParent.notes={clip.notes[1],clip.notes[2]};splitProject.tracks[0].clips={leftParent,rightParent};
    NativeAutoMaterialIndex::Prepared split;
    const bool splitReady=NativeAutoMaterialIndex::prepare(splitProject,"track",{},{{root,UtauMode::classic}},options,split,error);
    bool noCrossParent=splitReady;
    for(const auto& c:split.candidates)
    {
        if(c.firstNote==0&&c.noteCount>1)noCrossParent=false;
        if(c.firstNote==1)for(const auto& predecessor:c.continuousPredecessorIds)
            for(const auto& l:split.candidates)if(l.id==predecessor&&l.firstNote==0)noCrossParent=false;
    }
    check("cross_parent_cannot_claim_partial_cut_or_fallback_without_VC",noCrossParent&&!split.plan.ready&&!split.plan.uncovered.empty());

    auto velocityProject=project;velocityProject.tracks[0].utauConsonantVelocity=100;
    velocityProject.tracks[0].clips[0].notes[0].utauConsonantVelocity=200;
    NativeAutoMaterialIndex::Prepared velocity;
    const bool velocityReady=NativeAutoMaterialIndex::prepare(velocityProject,"track",{},{{root,UtauMode::classic}},options,velocity,error);
    bool clockMatches=velocityReady;double expectedLead=-1;bool checkedVelocity=false;
    for(const auto& c:velocity.candidates)if(c.firstNote==0&&!c.entryIndices.empty())
    {
        const auto at=c.entryIndices.front();const auto& e=velocity.catalogue.entries[at];
        if(velocity.facts[at].kind.isEmpty()&&e.row.name=="da")
        {
            const auto& row=e.row;expectedLead=backend::scaledUtauPreutterance(row.alignmentSeconds-row.regionStartSeconds,
                row.fixedDurationSeconds,row.regionEndSeconds-row.regionStartSeconds,200);
            clockMatches&=std::abs(c.leadSeconds-expectedLead)<1.e-8;checkedVelocity=true;
        }
    }
    check("per_note_velocity_used_by_candidate_clock",clockMatches&&checkedVelocity&&velocity.plan.ready);
    if(velocityReady&&NativeAutoMaterialIndex::resolve(velocity,error))
    {
        ProjectModel model;model.resetDocument(velocityProject);
        const auto applied=model.applyAutomaticMaterialSources(velocity.choices,velocity.bridgeChoices,model.revisionNumber(),error,true);
        const auto final=model.snapshot();bool modelMatches=false;
        for(const auto& t:final.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id=="da")
            for(const auto& owner:p.parts)if(owner.id==n.clipPartId)
                modelMatches=std::abs(n.startSeconds-owner.startSeconds-expectedLead)<1.e-8;
        check("per_note_velocity_agrees_with_committing_Model",!applied.rejected&&modelMatches);
    }
    else check("per_note_velocity_agrees_with_committing_Model",false);

    const auto manifest=root.getChildFile("otto.ini");OttoMaterialIO::Document pristine;
    const bool pristineLoaded=OttoMaterialIO::loadDocument(manifest,pristine,error);
    auto editedDocument=pristine;juce::String editedRegion,editedAudioId;
    for(auto& a:editedDocument.audio)if(a.sourceAnnotation.getProperty("derivedFrom",{}).toString().isEmpty())
        for(auto& row:a.rows)if(row.name=="re")
        {row.alignmentSeconds+=.005;editedRegion=row.materialRegionId;editedAudioId=a.id;}
    NativeAutoMaterialIndex::Prepared edited;
    const bool editedReady=pristineLoaded&&editedRegion.isNotEmpty()&&OttoMaterialIO::saveDocument(manifest,editedDocument,error)
        &&NativeAutoMaterialIndex::prepare(project,"track",{},{{root,UtauMode::classic}},options,edited,error);
    bool downgraded=false,noEditedBridge=editedReady,editedCV=false;
    for(std::size_t ei=0;ei<edited.facts.size();++ei)
        if(edited.catalogue.entries[ei].audioId==editedAudioId&&edited.catalogue.entries[ei].regionId==editedRegion)
        {
            const auto& f=edited.facts[ei];downgraded=!f.sourceTruthKnown&&!f.metrics.toneMidi&&f.vowel.isEmpty();
            for(const auto& c:edited.candidates)if(!c.entryIndices.empty()
                &&edited.catalogue.entries[c.entryIndices.back()].audioId==editedAudioId
                &&edited.catalogue.entries[c.entryIndices.back()].regionId==editedRegion)
            {
                editedCV|=c.noteCount==1&&c.kind==native_auto_material::Kind::CV;
                for(const auto& b:edited.bridges)if(b.previousCandidateId==c.id)noEditedBridge=false;
            }
        }
    // Coverage no longer requires an empty plan; what still matters is that the
    // edited row keeps only a bare CV identity and never supplies the original
    // context/pitch facts or an incoming VC context.
    // An edited base row may still be offered as a bare CV (editedCV) or be left
    // out entirely by the coverage-first path; what must never happen is that it
    // supplies the original context/pitch facts.
    check("edited_base_loses_original_context_and_pitch",editedReady&&downgraded&&(editedCV||noEditedBridge));
    check("edited_base_cannot_supply_incoming_VC_context",noEditedBridge&&downgraded);
    check("stale_fixture_snapshot_cannot_overwrite_current_manifest",pristineLoaded&&!OttoMaterialIO::saveDocument(manifest,pristine,error));
    OttoMaterialIO::Document observedEdit;
    const bool reloadedEdit=OttoMaterialIO::loadDocument(manifest,observedEdit,error);
    if(reloadedEdit){pristine.fingerprint=observedEdit.fingerprint;pristine.existed=observedEdit.existed;}
    check("restore_owned_fixture_manifest",pristineLoaded&&reloadedEdit&&OttoMaterialIO::saveDocument(manifest,pristine,error));

    // Mixed raw kana/roman aliases in ONE recording. The earlier stray da uses
    // a different spelling than the actual contiguous da/re pair. Canonical
    // matching must not pick one global raw spelling and lose the genuine chain.
    const auto aliasRoot=output.getChildFile("index-alias-"+juce::Uuid().toString());aliasRoot.createDirectory();
    const auto aliasAudio=aliasRoot.getChildFile("aliases.wav");check("alias_fixture_audio",writeWav(aliasAudio,1.3));
    const auto row=[&](const char* id,const juce::String& alias,double start,double end)
    {
        SampleRegionSetting r;r.materialAudioId="alias-source";r.materialRegionId=id;r.name=alias;
        r.regionStartSeconds=start;r.regionEndSeconds=end;r.alignmentSeconds=start+.04;r.fixedDurationSeconds=.04;r.role=NativeSegmentRole::vowel;return r;
    };
    auto stray=row("a_stray",juce::String::fromUTF8("だ"),0,.2);
    auto actualDa=row("b_da","da",.3,.6);actualDa.connectedNextRegionId="c_re";
    auto actualRe=row("c_re",juce::String::fromUTF8("れ"),.6,.9);actualRe.additionalAliases={"re",juce::String::fromUTF8("レ")};
    auto otherRe=row("d_re","re",.9,1.2);
    auto capital=row("case_N","N",0,.3);capital.materialAudioId="phone-case";capital.connectedNextRegionId="case_n";
    auto lower=row("case_n","n",.3,.6);lower.materialAudioId="phone-case";
    OttoMaterialIO::Document aliasesDocument;aliasesDocument.sourceProvenance=pristine.sourceProvenance;
    aliasesDocument.audio={{"alias-source",aliasAudio.getFileName(),{stray,actualDa,actualRe,otherRe}},
        {"phone-case",aliasAudio.getFileName(),{capital,lower}}};
    check("mixed_alias_fixture_manifest",OttoMaterialIO::saveDocument(aliasRoot.getChildFile("otto.ini"),aliasesDocument,error));
    auto aliasProject=project;aliasProject.tracks[0].clips[0].notes.resize(2);
    aliasProject.tracks[0].clips[0].notes[0].label=juce::String::fromUTF8("だ");aliasProject.tracks[0].clips[0].notes[1].label="re";
    NativeAutoMaterialIndex::Prepared aliasSelection;
    const bool aliasesReady=NativeAutoMaterialIndex::prepare(aliasProject,"track",{},{{aliasRoot,UtauMode::classic}},options,aliasSelection,error);
    bool actualChain=false;
    for(const auto& c:aliasSelection.candidates)if(c.firstNote==0&&c.noteCount==2)
        actualChain|=aliasSelection.catalogue.entries[c.entryIndices[0]].regionId=="b_da"
            &&aliasSelection.catalogue.entries[c.entryIndices[1]].regionId=="c_re";
    check("canonical_alias_views_find_real_mixed_spelling_chain",aliasesReady&&aliasSelection.plan.ready&&actualChain);
    const bool aliasResolved=aliasesReady&&NativeAutoMaterialIndex::resolve(aliasSelection,error);
    bool realAliases=aliasResolved&&aliasSelection.choices.size()==2;
    for(std::size_t i=0;i<aliasSelection.choices.size();++i)
    {
        const auto& choice=aliasSelection.choices[i];realAliases&=!choice.alias.startsWith("phones_");
        if(choice.regionId=="b_da")realAliases&=choice.alias=="da";
        if(choice.regionId=="c_re")realAliases&=choice.alias=="re";
    }
    check("canonical_match_maps_back_to_real_catalog_aliases",realAliases);
    auto aliasCache=aliasSelection;aliasCache.plan.steps.clear();bool foundCacheAliases=true;
    const juce::String requestedAliases[]{juce::String::fromUTF8("れ"),"re"};
    for(std::size_t j=0;j<2;++j)
    {
        const auto at=std::find_if(aliasCache.catalogue.entries.begin(),aliasCache.catalogue.entries.end(),[&](const auto& e)
        {return e.regionId=="c_re"&&e.alias==requestedAliases[j];});
        if(at==aliasCache.catalogue.entries.end()){foundCacheAliases=false;break;}
        native_auto_material::Step s;s.start=j;s.count=1;s.entryIndices={static_cast<std::size_t>(at-aliasCache.catalogue.entries.begin())};
        aliasCache.plan.steps.push_back(std::move(s));
    }
    aliasCache.plan.ready=foundCacheAliases;
    check("resolve_cache_does_not_substitute_another_alias_of_same_row",foundCacheAliases&&NativeAutoMaterialIndex::resolve(aliasCache,error)
        &&aliasCache.choices.size()==2&&aliasCache.choices[0].alias==requestedAliases[0]&&aliasCache.choices[1].alias==requestedAliases[1]);
    auto capped=options;capped.policy.exactCandidateThreshold=0;capped.policy.topKPerPositionAndKind=2;
    NativeAutoMaterialIndex::Prepared uniqueRows;
    const bool cappedReady=NativeAutoMaterialIndex::prepare(aliasProject,"track",{},{{aliasRoot,UtauMode::classic}},capped,uniqueRows,error);
    std::set<juce::String> physicalRows;std::size_t reCandidates=0;
    for(const auto& c:uniqueRows.candidates)if(c.firstNote==1&&c.noteCount==1)
    {++reCandidates;physicalRows.insert(uniqueRows.catalogue.entries[c.entryIndices.front()].regionId);}
    check("alias_synonyms_do_not_consume_other_physical_rows_TopK",cappedReady&&reCandidates==2&&physicalRows.size()==2);
    auto caseProject=aliasProject;for(auto& n:caseProject.tracks[0].clips[0].notes)n.label="N";
    NativeAutoMaterialIndex::Prepared caseSelection;
    const bool caseReady=NativeAutoMaterialIndex::prepare(caseProject,"track",{},{{aliasRoot,UtauMode::classic}},options,caseSelection,error);
    bool exactCase=caseReady;
    for(const auto& c:caseSelection.candidates)
    {
        if(c.noteCount>1)exactCase=false;
        for(const auto ei:c.entryIndices)exactCase&=caseSelection.catalogue.entries[ei].alias=="N";
    }
    check("canonical_phone_case_N_is_not_n_despite_legacy_matcher",caseReady&&!caseSelection.plan.ready&&exactCase);
    auto extenderProject=project;extenderProject.tracks[0].clips[0].notes.resize(2);
    auto& extenderNotes=extenderProject.tracks[0].clips[0].notes;
    extenderNotes[0].id="extend-ga";extenderNotes[0].label="ga";extenderNotes[0].midiNote=60;
    extenderNotes[1].id="extend-plus";extenderNotes[1].label="+";extenderNotes[1].midiNote=67;
    NativeAutoMaterialIndex::Prepared extended;
    const bool extendedReady=NativeAutoMaterialIndex::prepare(extenderProject,"track",{},{{root,UtauMode::classic}},options,extended,error);
    bool pureExtension=extendedReady&&extended.plan.ready&&extended.notes.size()==2&&extended.notes[1].extend
        &&extended.notes[1].currentVowel=="a"&&extended.notes[1].currentConsonant.isEmpty();
    bool foundExtension=false;
    for(const auto& c:extended.candidates)if(c.firstNote==1)
    {
        foundExtension=true;const auto& e=extended.catalogue.entries[c.entryIndices.front()];
        pureExtension&=c.noteCount==1&&c.kind==native_auto_material::Kind::CV&&c.leadingConsonant.isEmpty()
            &&c.sourceContextKnown&&!c.requiresIncomingBridge&&!c.acceptsIncomingBridge
            &&std::abs(e.row.regionStartSeconds-e.row.alignmentSeconds)<1.e-8&&std::abs(e.row.fixedDurationSeconds)<1.e-8
            &&c.continuousPredecessorIds.empty();
    }
    check("ga_plus_7_semitones_uses_real_V_body_without_new_g",pureExtension&&foundExtension);
    auto slur=extenderProject;slur.tracks[0].clips[0].notes[1].label="+~";
    NativeAutoMaterialIndex::Prepared slurPlan;
    check("ustx_plus_tilde_reuses_vowel_without_new_attack",NativeAutoMaterialIndex::prepare(slur,"track",{},{{root,UtauMode::classic}},options,slurPlan,error)
        &&slurPlan.plan.ready&&slurPlan.notes.size()==2&&slurPlan.notes[1].extend&&slurPlan.notes[1].currentVowel=="a"
        &&slurPlan.notes[1].currentConsonant.isEmpty()&&!isNativeVowelExtension("+ka")&&NativeAutoMaterialIndex::resolve(slurPlan,error)&&slurPlan.bridgeChoices.empty());
    if(extendedReady&&NativeAutoMaterialIndex::resolve(extended,error))
    {
        bool exactAlias=extended.choices.size()==2;
        for(const auto& choice:extended.choices)
        {
            const auto r=std::find_if(choice.completeRows->begin(),choice.completeRows->end(),[&](const auto& row){return row.materialRegionId==choice.regionId;});
            exactAlias&=r!=choice.completeRows->end()&&(r->name==choice.alias||r->additionalAliases.contains(choice.alias));
        }
        ProjectModel model;model.resetDocument(extenderProject);
        const auto applied=model.applyAutomaticMaterialSources(extended.choices,extended.bridgeChoices,model.revisionNumber(),error,true);
        const auto final=model.snapshot();bool preservedPlus=false;
        for(const auto& t:final.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id=="extend-plus")
            preservedPlus=n.label=="+"&&n.midiNote==67&&n.startSeconds==extenderNotes[1].startSeconds
                &&n.durationSeconds==extenderNotes[1].durationSeconds&&n.consonantSeconds==0
                &&std::all_of(n.nativeSegments.begin(),n.nativeSegments.end(),[](const auto& s){return s.role==NativeSegmentRole::vowel;});
        check("extender_exact_source_alias_and_score_label_pitch_preserved",exactAlias&&!applied.rejected&&preservedPlus&&extended.bridgeChoices.empty());
    }
    else check("extender_exact_source_alias_and_score_label_pitch_preserved",false);
    auto gapExtender=extenderProject;gapExtender.tracks[0].clips[0].notes[1].startSeconds+=.01;
    NativeAutoMaterialIndex::Prepared gapExtension;
    check("Index_gap_plus_stays_uncovered",NativeAutoMaterialIndex::prepare(gapExtender,"track",{},{{root,UtauMode::classic}},options,gapExtension,error)
        &&!gapExtension.plan.ready&&!gapExtension.plan.uncovered.empty());
    auto firstExtender=extenderProject;firstExtender.tracks[0].clips[0].notes={extenderNotes[1]};
    NativeAutoMaterialIndex::Prepared firstExtension;
    check("Index_phrase_first_plus_stays_uncovered",NativeAutoMaterialIndex::prepare(firstExtender,"track",{},{{root,UtauMode::classic}},options,firstExtension,error)
        &&!firstExtension.plan.ready&&!firstExtension.plan.uncovered.empty());
    auto repeatedExtender=extenderProject;auto repeated=extenderNotes[1];repeated.id="extend-recursive";repeated.startSeconds=1.0;repeated.label=juce::String::fromUTF8("ー");
    repeatedExtender.tracks[0].clips[0].notes.push_back(repeated);NativeAutoMaterialIndex::Prepared recursive;
    check("Index_recursive_extenders_inherit_only_the_explicit_V",NativeAutoMaterialIndex::prepare(repeatedExtender,"track",{},{{root,UtauMode::classic}},options,recursive,error)
        &&recursive.plan.ready&&recursive.notes[2].extend&&recursive.notes[2].currentVowel=="a"&&recursive.notes[2].currentConsonant.isEmpty());
    auto releasedProject=extenderProject;releasedProject.tracks[0].clips[0].notes[0].label="a R";
    releasedProject.tracks[0].clips[0].notes[1].label="ga";NativeAutoMaterialIndex::Prepared released;
    const bool releaseReady=NativeAutoMaterialIndex::prepare(releasedProject,"track",{},{{root,UtauMode::classic}},options,released,error);
    bool releaseBreak=releaseReady&&released.plan.ready&&released.notes[0].breakAfter&&released.notes[0].currentVowel=="a";
    for(const auto& c:released.candidates)
    {
        if(c.firstNote==0)releaseBreak&=c.noteCount==1&&c.leadingConsonant.isEmpty()&&!c.acceptsIncomingBridge;
        if(c.firstNote==1)releaseBreak&=c.continuousPredecessorIds.empty();
    }
    for(const auto& b:released.bridges)if(b.firstNote==1)releaseBreak=false;
    check("a_R_selects_only_V_and_breaks_following_context_and_chain",releaseBreak);
    auto nasalRelease=releasedProject;nasalRelease.tracks[0].clips[0].notes[0].label="n R";NativeAutoMaterialIndex::Prepared nasalPlan;
    const bool nasalReady=NativeAutoMaterialIndex::prepare(nasalRelease,"track",{},{{root,UtauMode::classic}},options,nasalPlan,error);
    bool pureN=nasalReady&&nasalPlan.plan.ready&&nasalPlan.notes[0].breakAfter&&nasalPlan.notes[0].currentVowel=="N";
    for(const auto& c:nasalPlan.candidates)if(c.firstNote==0)pureN&=c.nucleusVowel=="N"&&c.leadingConsonant.isEmpty();
    check("n_R_uses_declared_vowel_N_without_collapsing_raw_consonant_n",pureN);
    auto breathProject=repeatedExtender;breathProject.tracks[0].clips[0].notes[1].label="br";
    breathProject.tracks[0].clips[0].notes[2].label="ga";NativeAutoMaterialIndex::Prepared breathSelection;
    const bool breathReady=NativeAutoMaterialIndex::prepare(breathProject,"track",{},{{root,UtauMode::classic}},options,breathSelection,error);
    bool breathBarrier=false;
    for(const auto& u:breathSelection.plan.uncovered)breathBarrier|=u.noteId=="extend-plus"&&u.barrier;
    check("br_is_reported_barrier_not_guessed_AP_or_sung_missing_note",breathReady&&breathSelection.plan.ready&&breathBarrier
        &&breathSelection.warnings.joinIntoString(" ").contains("no AP sample"));
    const auto zeroRoot=output.getChildFile("index-zero-event-"+juce::Uuid().toString());zeroRoot.getChildFile("wavs").createDirectory();
    bool zeroReady=writeWav(zeroRoot.getChildFile("wavs/z.wav"),.8)
        &&dictionary.copyFileTo(zeroRoot.getChildFile("dictionary.json"))
        &&zeroRoot.getChildFile("transcriptions.csv").replaceWithText("name,ph_seq,ph_dur\nz,d a SP r e,0.04 0.36 0 0.04 0.36\n");
    CommunityDatasetIO::Dataset zeroData;CommunityDatasetIO::Dictionary zeroDict;CommunityDatasetIO::Report zeroReport;CommunityDatasetIO::Plan zeroImport;
    zeroReady=zeroReady&&CommunityDatasetIO::read(zeroRoot,zeroData,zeroReport)
        &&CommunityDatasetIO::readDictionary(zeroRoot.getChildFile("dictionary.json"),zeroDict,zeroReport)
        &&CommunityDatasetIO::planImport(zeroData,zeroDict,{},importOptions,zeroImport,zeroReport)&&CommunityDatasetIO::publish(zeroImport,zeroReport);
    auto zeroScore=project;zeroScore.tracks[0].clips[0].notes.resize(2);NativeAutoMaterialIndex::Prepared zeroSelection;
    zeroReady=zeroReady&&NativeAutoMaterialIndex::prepare(zeroScore,"track",{},{{zeroRoot,UtauMode::classic}},options,zeroSelection,error);
    bool zeroBarrier=zeroReady&&!zeroSelection.plan.ready;
    for(const auto& c:zeroSelection.candidates)zeroBarrier&=c.kind!=native_auto_material::Kind::Chain&&c.continuousPredecessorIds.empty();
    check("raw_zero_event_cannot_be_bypassed_as_a_phonetic_chain",zeroBarrier);
    const auto dictionaryHash=juce::SHA256(dictionary).toHexString();
    check("source_dictionary_unmodified",dictionaryHash==dict.fingerprint);
    // Refresh after owned fixture edits so this rejection proves AUDIO SHA,
    // not a stale-manifest failure from an earlier independent scenario.
    check("refresh_before_SHA_rejection",NativeAutoMaterialIndex::prepare(project,"track",{},{{root,UtauMode::classic}},options,selection,error)
        &&NativeAutoMaterialIndex::resolve(selection,error));
    const auto classicRoot=output.getChildFile("index-classic-group-"+juce::Uuid().toString());classicRoot.createDirectory();
    const auto classicAudio=classicRoot.getChildFile("classic.wav");
    check("classic_group_owned_fixture",writeWav(classicAudio,.5)&&classicRoot.getChildFile("oto.ini").replaceWithText("classic.wav=ga,0,40,-500,40,10\nclassic.wav=ga_alt,0,40,-500,40,10\n"));
    auto classicScore=project;classicScore.tracks[0].clips[0].notes.resize(1);classicScore.tracks[0].clips[0].notes[0].label="ga";
    auto classicOptions=options;classicOptions.skipDecisionGraph=true;NativeAutoMaterialIndex::Prepared grouped;
    const bool groupedReady=NativeAutoMaterialIndex::prepare(classicScore,"track",{},{{classicRoot,UtauMode::classic}},classicOptions,grouped,error);
    std::map<juce::String,std::vector<juce::String>> orderedRows;
    for(const auto& entry:grouped.catalogue.entries)
    {
        auto& ids=orderedRows[entry.audio.getFullPathName()+"\n"+entry.audioId];if(std::find(ids.begin(),ids.end(),entry.regionId)==ids.end())ids.push_back(entry.regionId);
    }
    bool groupedRows=groupedReady&&!grouped.catalogue.entries.empty();
    for(std::size_t i=0;groupedRows&&i<grouped.facts.size();++i)
    {
        const auto& entry=grouped.catalogue.entries[i];const auto& expected=orderedRows.at(entry.audio.getFullPathName()+"\n"+entry.audioId);
        const auto& rows=*grouped.facts[i].rows;groupedRows=rows.size()==expected.size();
        for(std::size_t j=0;groupedRows&&j<rows.size();++j)groupedRows=rows[j].materialRegionId==expected[j];
    }
    check("classic_rows_grouped_once_keep_old_exact_ID_order",groupedRows&&grouped.preparation.classicEntriesGrouped==grouped.catalogue.entries.size());
    if(groupedReady)profile("classic_group_fixture",grouped);
    // Opt-in read-only real-bank profiling. No NN, publication or user-media
    // edits. Wall-clock budgets are explicit environment choices, not a claimed
    // universal single-second result or a synthetic performance extrapolation.
    const auto performanceRoot=juce::SystemStats::getEnvironmentVariable("HACHI_INDEX_PERF_ROOT",{}).trim();
    if(performanceRoot.isNotEmpty())
    {
        const bool absolute=juce::File::isAbsolutePath(performanceRoot);check("real_performance_root_is_explicit_absolute_path",absolute);
        if(absolute)
        {
            const juce::File bank(performanceRoot);auto score=project;score.tracks[0].clips[0].notes.resize(1);
            score.tracks[0].clips[0].notes[0].label=juce::SystemStats::getEnvironmentVariable("HACHI_INDEX_PERF_LABEL","a");
            NativeAutoMaterialIndex::Options rankOptions;rankOptions.skipDecisionGraph=true;
            NativeAutoMaterialIndex::Prepared inventory,retargeted,fresh;
            const bool first=NativeAutoMaterialIndex::prepare(score,"track",{},{{bank,UtauMode::classic}},rankOptions,inventory,error);
            check("real_bank_read_only_inventory_prepare",first);if(first)profile("real_inventory",inventory);else log+="REAL_ERROR "+error+"\n";
            score.tracks[0].clips[0].notes[0].label=juce::SystemStats::getEnvironmentVariable("HACHI_INDEX_PERF_QUERY","to");
            const bool replay=first&&NativeAutoMaterialIndex::retarget(inventory,score,"track",{},rankOptions,retargeted,error)
                &&NativeAutoMaterialIndex::prepare(score,"track",{},{{bank,UtauMode::classic}},rankOptions,fresh,error);
            check("real_bank_fresh_vs_pure_retarget_candidates_metrics_sort_are_identical",replay&&equivalent(fresh,retargeted,rankOptions.policy));
            if(replay){profile("real_fresh_query",fresh);profile("real_pure_retarget_query",retargeted);}
            auto oneWorker=rankOptions,fourWorkers=rankOptions;oneWorker.preparationWorkers=1;fourWorkers.preparationWorkers=4;
            NativeAutoMaterialIndex::Prepared serialReal,parallelReal;
            const bool parallelExact=first&&NativeAutoMaterialIndex::prepare(score,"track",{},{{bank,UtauMode::classic}},oneWorker,serialReal,error)
                &&NativeAutoMaterialIndex::prepare(score,"track",{},{{bank,UtauMode::classic}},fourWorkers,parallelReal,error);
            check("ALL_real_variants_1_vs_4_workers_exact_warnings_candidates_metrics_order_and_fullC",parallelExact&&equivalent(serialReal,parallelReal,rankOptions.policy)
                &&serialReal.preparation.fullConsonantProofChecks==parallelReal.preparation.fullConsonantProofChecks
                &&serialReal.preparation.contextGeneratedSignatureChecks==parallelReal.preparation.contextGeneratedSignatureChecks);
            if(parallelExact){profile("real_serial_oracle",serialReal);profile("real_parallel_4_oracle",parallelReal);}
            check("real_bank_variant_index_and_proof_counts_are_linear",first&&inventory.preparation.variantLookups<=inventory.preparation.audioVariantsIndexed
                &&inventory.preparation.generatedViewValidations<=inventory.preparation.variantLookups&&inventory.preparation.classicEntriesGrouped<=inventory.catalogue.entries.size());
            check("real_inventory_keeps_all_region_fullC_checks_with_once_per_variant_signatures",first
                &&inventory.preparation.contextFullConsonantChecks==inventory.preparation.fullConsonantProofChecks
                &&inventory.preparation.contextGeneratedSignatureChecks==inventory.preparation.generatedViewValidations
                &&inventory.preparation.contextInventoryParses<=inventory.preparation.sharedDocuments);
            const auto expectedFullC=juce::SystemStats::getEnvironmentVariable("HACHI_INDEX_PERF_EXPECT_FULL_C",{}).getLargeIntValue();
            if(expectedFullC>0)check("explicit_real_complete_C_count_unchanged",first
                &&inventory.preparation.fullConsonantProofChecks==std::size_t(expectedFullC)
                &&std::count_if(inventory.facts.begin(),inventory.facts.end(),[](const auto& f){return f.fullConsonantBridgeVerified;})==expectedFullC);
            const auto maximum=juce::SystemStats::getEnvironmentVariable("HACHI_INDEX_PERF_MAX_MS",{}).getDoubleValue();
            if(maximum>0)check("explicit_real_inventory_wallclock_budget",first&&inventory.preparation.totalMs<=maximum);
            const auto requeryMaximum=juce::SystemStats::getEnvironmentVariable("HACHI_INDEX_PERF_RETARGET_MAX_MS",{}).getDoubleValue();
            if(requeryMaximum>0)check("explicit_real_retarget_wallclock_budget",replay&&retargeted.preparation.totalMs<=requeryMaximum);
            if(first&&replay)for(const auto& [path,bytes]:inventory.observedManifests)
            {
                const auto found=fresh.observedManifests.find(path);
                check("read_only_real_profile_keeps_exact_manifest_snapshot",bytes&&found!=fresh.observedManifests.end()&&found->second&&*bytes==*found->second);
            }
        }
    }
    // A source change after preview may not reuse its old phone/pitch evidence.
    if(!selection.choices.empty())
    {
        const auto changed=selection.choices.front().audio;
        {juce::FileOutputStream append(changed,4096);if(append.openedOk()){append.setPosition(changed.getSize());append.writeByte(0);}}
        check("changed_audio_evidence_rejected",!NativeAutoMaterialIndex::resolve(selection,error)&&error.contains("no longer matches imported"));
    }
    output.getChildFile("native-auto-material-index.txt").replaceWithText(log);return failed==0;
}
}
