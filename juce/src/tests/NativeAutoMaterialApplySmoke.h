#pragma once
#include "../ProjectModel.h"
#include "../SampleSettings.h"
#include "../OttoMaterialIO.h"
#include "../NativeVirtualGroupPlan.h"
#include "../NativeContextMaterialViews.h"
#include "../NativeAutoMaterialIndex.h"
#include "../NativeCvvcSyllablePlan.h"
#include "../NativeMaterialContinuity.h"
#include "../ClipParts.h"
#include "../AudioEngine.h"
#include "NativeAutomaticMaterialEdgeAudit.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
// Synthetic score DTOs + three self-owned WAVs only. Does not create a USTX,
// infer source phones from aliases, invoke a renderer, or touch a user's bank.
inline bool runNativeAutoMaterialApplySmoke(const juce::File& output)
{
    const auto root = output.getChildFile("native-auto-material-apply-" + juce::Uuid().toString());
    if (root.createDirectory().failed()) return false;
    bool ok = true; juce::String log, error;
    const auto check = [&](const char* name, bool pass)
    { ok &= pass; log += juce::String(name) + "=" + (pass ? "PASS" : "FAIL") + (pass || error.isEmpty() ? juce::String{} : " | " + error) + "\n"; };
    const auto wav = [&](const juce::File& file, double hz)
    {
        juce::AudioBuffer<float> pcm(1, 48000);
        for (int i = 0; i < pcm.getNumSamples(); ++i) pcm.setSample(0, i, float(.12 * std::sin(juce::MathConstants<double>::twoPi * hz * i / 48000.0)));
        auto stream = file.createOutputStream(); juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream ? format.createWriterFor(stream.release(), 48000, 1, 16, {}, 0) : nullptr);
        return writer && writer->writeFromAudioSampleBuffer(pcm, 0, pcm.getNumSamples());
    };
    const auto wavs=root.getChildFile("wavs");wavs.createDirectory();
    const auto chainAudio = wavs.getChildFile("chain.wav"), bodyAudio = wavs.getChildFile("body.wav"), bridgeAudio = wavs.getChildFile("bridge.wav"), geAudio=wavs.getChildFile("ge.wav");
    check("self_owned_source_audio", wav(chainAudio, 173) && wav(bodyAudio, 196) && wav(bridgeAudio, 220)&&wav(geAudio,247));
    const auto dictionary=root.getChildFile("dictionary.json");
    bool registered=dictionary.replaceWithText(R"({"syllables":{"da":["d","a"],"re":["r","e"],"ga":["g","a"],"ge":["g","e"],"e":["e"]},"vowels":["a","e"],"consonants":["d","r","g"],"special":["SP","AP","EP","GS","cl"]})")
        &&root.getChildFile("transcriptions.csv").replaceWithText("name,ph_seq,ph_dur\nchain,d a r e,0.04 0.26 0.04 0.26\nbody,g a,0.2 0.3\nbridge,e g a,0.23 0.06 0.21\nge,g e,0.08 0.32\n");
    CommunityDatasetIO::Dataset dataset;CommunityDatasetIO::Dictionary dict;CommunityDatasetIO::Report importReport;CommunityDatasetIO::Plan imported;
    CommunityDatasetIO::Options importOptions;importOptions.confirmNucleusAsAlignmentAndConsonant=true;importOptions.cvvcSegmentation=true;
    NativeContextMaterialViews::Options views;views.contextual=false;views.maximumPrefixSeconds=.03;views.prefixFraction=1;views.minimumPrefixSeconds=.001;
    NativeContextMaterialViews::Report viewReport;
    registered=registered&&CommunityDatasetIO::read(root,dataset,importReport)&&CommunityDatasetIO::readDictionary(dictionary,dict,importReport)
        &&CommunityDatasetIO::planImport(dataset,dict,{},importOptions,imported,importReport)
        &&NativeContextMaterialViews::append(imported,views,viewReport,error)&&CommunityDatasetIO::publish(imported,importReport);
    const auto manifest=root.getChildFile("otto.ini");OttoMaterialIO::Document document;
    registered=registered&&OttoMaterialIO::loadDocument(manifest,document,error);
    SampleRegionSetting da,re,body,vc;
    std::shared_ptr<const std::vector<SampleRegionSetting>> chainRows,bodyRows,bridgeRows;
    for(const auto& a:document.audio)
    {
        const auto file=root.getChildFile(a.relativePath);const auto kind=a.sourceAnnotation.getProperty("viewKind",{}).toString();
        if(file==chainAudio&&kind.isEmpty()){chainRows=std::make_shared<const std::vector<SampleRegionSetting>>(a.rows);for(const auto& r:a.rows){if(r.name=="da")da=r;if(r.name=="re")re=r;}}
        if(file==bodyAudio&&kind=="vowelBody"){bodyRows=std::make_shared<const std::vector<SampleRegionSetting>>(a.rows);for(const auto& r:a.rows)if(r.name=="ga")body=r;}
        if(file==bridgeAudio&&kind=="bridge"){bridgeRows=std::make_shared<const std::vector<SampleRegionSetting>>(a.rows);for(const auto& r:a.rows)if(r.name=="e_g")vc=r;}
    }
    registered=registered&&chainRows&&bodyRows&&bridgeRows&&da.name=="da"&&re.name=="re"&&body.name=="ga"&&vc.name=="e_g";
    check("registered_CSV_phone_facts_and_signed_complete_C_views",registered);
    if(!registered)return false;
    // New CVVC contract: the receiver is the COMPLETE original ga syllable,
    // not the unrelated recording's cropped /a/ body used by the legacy fixture.
    const OttoMaterialIO::Audio* fullGaAudio=nullptr;const OttoMaterialIO::Audio* donorVcAudio=nullptr;
    SampleRegionSetting fullGa;
    for(const auto& audio:document.audio)if(root.getChildFile(audio.relativePath)==bridgeAudio)
    {
        const auto kind=audio.sourceAnnotation.getProperty("viewKind",{}).toString();
        if(kind=="bridge")donorVcAudio=&audio;
        if(kind.isEmpty())for(const auto& r:audio.rows)if(r.name=="ga"){fullGa=r;fullGaAudio=&audio;}
    }
    check("complete_cvvc_fixture_has_original_CV_and_signed_VC",fullGaAudio&&donorVcAudio
        &&validateNativeCvvcSyllablePair(*donorVcAudio,vc.materialRegionId,*fullGaAudio,fullGa.materialRegionId,document.sourceProvenance,error));
    std::map<juce::String, juce::String> hashes;
    for (const auto& file : {chainAudio, bodyAudio, bridgeAudio,geAudio, manifest}) hashes[file.getFullPathName()] = juce::SHA256(file).toHexString();
    ProjectData data; data.bpm = 123.5;
    TrackData track; track.id = "score-track"; track.trackType = TrackType::hachi; track.compose = true;
    track.nativeNsfAudio = true; track.pitchAlgorithm = PitchAlgorithm::nsfHifigan; track.stretchAlgorithm = StretchAlgorithm::variableMelHop;
    ClipData score; score.id = "score-parent"; score.startSeconds = .1; score.durationSeconds = score.sourceDurationSeconds = 1.2;
    score.sourceTimeMap = {{0, 0}, {1.2, 1.2}};
    for (int i = 0; i < 3; ++i)
    {
        NoteData n; n.id = "score-" + juce::String(i); n.label = "author-label-" + juce::String(i);
        n.startSeconds = .2 + i * .3; n.durationSeconds = .3; n.midiNote = 60.25f + i * .5f;
        n.utauPreutteranceOverrideEnabled = true; n.utauPreutteranceSeconds = .2; // wrong old bank timing MUST NOT leak
        n.contour = {{0, 0, 0, true}, {.3, 0, 0, true}};
        if (i == 0)
        {
            n.nativePitchHandlesPlaced = true; n.pitchSupportAuthored = true;
            n.pitchControlPoints = {{0, 60.25f}, {.15, 60.75f}, {.3, 60.25f}};
            n.contour[0].hasManualTarget = n.contour[1].hasManualTarget = true;
            n.contour[0].manualTargetCents = n.contour[1].manualTargetCents = 12.5f;
        }
        score.notes.push_back(n);
    }
    track.clips = {score}; data.tracks = {track};
    using Choice = ProjectModel::MaterialSourceChoice; using Bridge = ProjectModel::MaterialBridgeChoice;
    std::vector<Choice> choices{{"score-0", chainAudio, chainRows, da.materialAudioId, da.materialRegionId, da.name},
        {"score-1", chainAudio, chainRows, re.materialAudioId, re.materialRegionId, re.name},
        {"score-2", bodyAudio, bodyRows, body.materialAudioId, body.materialRegionId, body.name}};
    for(auto& choice:choices){choice.manifest=manifest;choice.observedManifestSHA256=juce::SHA256(document.fingerprint).toHexString();}
    const std::vector<Bridge> bridges{{"score-1", "score-2", bridgeAudio, bridgeRows, vc.materialAudioId, vc.materialRegionId, vc.name,manifest,juce::SHA256(document.fingerprint).toHexString()}};
    if(fullGaAudio&&donorVcAudio)
    {
        auto cvChoices=choices;
        cvChoices.back()={"score-2",bridgeAudio,std::make_shared<const std::vector<SampleRegionSetting>>(fullGaAudio->rows),
            fullGa.materialAudioId,fullGa.materialRegionId,fullGa.name,true,{},manifest,juce::SHA256(document.fingerprint).toHexString()};
        auto cvBridges=bridges;cvBridges.front().completeSyllableCvvc=true;
        auto cropped=*fullGaAudio;
        for(auto& row:cropped.rows)if(row.materialRegionId==fullGa.materialRegionId)
        {row.regionStartSeconds=row.alignmentSeconds;row.fixedDurationSeconds=0;}
        check("complete_cvvc_pair_proof_rejects_CV_cropped_to_pure_V",
            !validateNativeCvvcSyllablePair(*donorVcAudio,vc.materialRegionId,cropped,fullGa.materialRegionId,document.sourceProvenance,error));
        NativeScoreMaterialSource rightSource{"score-2",fullGa.materialAudioId,fullGa.materialRegionId,bridgeAudio,
            fullGa,cvChoices.back().completeRows,.9,.3,false,0,100};
        std::vector<NativeScoreMaterialGroup> rightClocks;
        NativeScoreMaterialGroup overlapClock;
        const bool plannedOverlap=planNativeScoreMaterialClocks({rightSource},rightClocks,error)&&rightClocks.size()==1
            &&planNativeCvvcSyllableOverlap(vc,rightSource,rightClocks.front(),.3,overlapClock,error,.15);
        check("complete_cvvc_clock_preserves_all_C_samples_and_full_VC_prefix",plannedOverlap&&!overlapClock.zeroPrefix
            &&std::abs(overlapClock.sourceBegin-vc.regionStartSeconds)<1.e-9&&std::abs(overlapClock.sourceEnd-vc.regionEndSeconds)<1.e-9);
        if(plannedOverlap)
        {
            auto wrongClock=overlapClock.clock;
            const auto sourceMid=(fullGa.regionStartSeconds+fullGa.alignmentSeconds)*.5;
            const auto targetMid=nativeTargetTimeAt(wrongClock,sourceMid);
            wrongClock.insert(wrongClock.end()-1,{targetMid+.001,sourceMid});
            check("complete_cvvc_rejects_interior_C_clock_mismatch_even_with_same_endpoints",
                !nativeCvvcSharedClockEqual(wrongClock,rightClocks.front().clock,fullGa.regionStartSeconds,fullGa.alignmentSeconds,error));
            const auto frozen=overlapClock.clock;
            check("complete_cvvc_insufficient_real_prefix_rejects_without_mutating_clock",
                !planNativeCvvcSyllableOverlap(vc,rightSource,rightClocks.front(),.3,overlapClock,error,0.)
                &&overlapClock.clock.size()==frozen.size()&&overlapClock.clock.front().sourceSeconds==frozen.front().sourceSeconds);
        }
        ProjectModel complete;complete.resetDocument(data);const auto before=complete.contentFingerprint();
        const auto result=complete.applyAutomaticMaterialSources(cvChoices,cvBridges,complete.revisionNumber(),error,true);
        check("complete_cvvc_actual_Model_accepts_full_syllable_not_V_body",result.changed&&!result.rejected);
        const auto snap=complete.snapshot();const auto audit=auditNativeAutomaticMaterialEdges(snap);
        check("complete_cvvc_live_edge_audit_has_no_unbridged_or_missing",!result.rejected&&audit.ok()&&audit.bridged==1);
        bool overlapping=false,fullSupport=false;
        if(!result.rejected)for(const auto& group:snap.nativeVirtualGroups)
        {
            NativeVirtualConnectionPlan geometry;
            if(!resolveNativeVirtualGroup(snap.tracks.front(),group,geometry,error)||geometry.members.size()!=3)continue;
            const auto& cv=geometry.members.back();const auto& transition=geometry.members[1];
            fullSupport=std::abs(cv.sourceFromSeconds-fullGa.regionStartSeconds)<1.e-8&&cv.from<.9-.001;
            const auto& h=geometry.handovers.back();
            overlapping=h.to-h.from>.001&&std::abs(h.from-cv.from)<1.e-8&&std::abs(h.to-.9)<1.e-8;
            for(int j=0;j<20&&overlapping;++j)
            {
                const auto t=h.from+(h.to-h.from)*(j+.5)/20.;
                const auto weights=nativeVirtualContributions(geometry,t);
                overlapping&=std::abs(weights[1]+weights[2]-1.)<1.e-9&&weights[1]>0&&weights[2]>0;
            }
            overlapping&=transition.from<transition.middle&&transition.middle<transition.to;
        }
        check("complete_cvvc_retains_full_CV_C_and_positive_partitioned_overlap",fullSupport&&overlapping);
        bool actualYellow=false,transitionStaysGreen=false;
        if(!result.rejected)for(const auto& parent:snap.tracks.front().clips)
            for(const auto& child:expandedClipParts(parent,true))for(const auto& note:child.notes)
            {
                const auto span=nativeNoteVisualSpan(note,child);
                if(note.id=="score-2")actualYellow=note.nativeScoreMaterialAligned&&span.p-span.from>.001&&!span.transition;
                if(note.nativeProvenance=="native-auto-cvvc-full-syllable-v1"||note.nativeProvenance=="native-auto-cvvc-full-syllable-v2")
                    transitionStaysGreen=span.transition&&std::abs(span.p-span.from)<1.e-8;
            }
        check("complete_cvvc_full_syllable_shows_real_yellow_preP_even_when_note_C_is_zero",actualYellow);
        check("complete_cvvc_transition_stays_green_without_fake_yellow_donor_V",transitionStaysGreen);
        const auto saved=root.getChildFile("complete-cvvc.hjpx");ProjectModel reopened;
        check("complete_cvvc_cold_read_keeps_full_syllable_route",!result.rejected&&complete.save(saved,error)&&reopened.load(saved,error)
            &&auditNativeAutomaticMaterialEdges(reopened.snapshot()).ok());
        check("complete_cvvc_one_undo_restores_exact_score",!result.rejected&&complete.undo()&&complete.contentFingerprint()==before&&!complete.canUndo());
        const OttoMaterialIO::Audio* independentAudio=nullptr;SampleRegionSetting independentGa;
        for(const auto& a:document.audio)if(root.getChildFile(a.relativePath)==bodyAudio&&a.sourceAnnotation.getProperty("derivedFrom",{}).toString().isEmpty())
            for(const auto& r:a.rows)if(r.name=="ga"){independentAudio=&a;independentGa=r;}
        NativeCvvcConsonantMap phoneticMap;
        const bool independentProof=independentAudio&&validateNativeIndependentCvvcPair(*donorVcAudio,vc.materialRegionId,*independentAudio,independentGa.materialRegionId,
            document.sourceProvenance,document.sourceProvenance,phoneticMap,error);
        check("complete_cvvc_independent_recordings_exact_raw_C_correspondence",independentProof&&phoneticMap.knots.size()==2
            &&std::abs(phoneticMap.knots.front().donorSourceSeconds-phoneticMap.knots.front().cvSourceSeconds)>.01);
        if(independentProof)
        {
            auto independentChoices=cvChoices;independentChoices.back()={"score-2",bodyAudio,std::make_shared<const std::vector<SampleRegionSetting>>(independentAudio->rows),
                independentGa.materialAudioId,independentGa.materialRegionId,independentGa.name,true,{},manifest,juce::SHA256(document.fingerprint).toHexString()};
            ProjectModel different;different.resetDocument(data);
            const auto applied=different.applyAutomaticMaterialSources(independentChoices,cvBridges,different.revisionNumber(),error,true);
            check("complete_cvvc_independent_VC_and_full_CV_Model_and_audit",!applied.rejected&&applied.changed&&auditNativeAutomaticMaterialEdges(different.snapshot()).ok());
        }
        else check("complete_cvvc_independent_VC_and_full_CV_Model_and_audit",false);
        auto wrong=cvChoices;wrong.back()=choices.back();ProjectModel refused;refused.resetDocument(data);
        const auto invalid=refused.applyAutomaticMaterialSources(wrong,cvBridges,refused.revisionNumber(),error,true);
        check("complete_cvvc_rejects_pure_V_receiver_in_new_mode",invalid.rejected&&!invalid.changed&&!refused.canUndo());
        auto scoreData=data;const char* lyrics[]{"da","re","ga"};
        for(int i=0;i<3;++i)scoreData.tracks[0].clips[0].notes[std::size_t(i)].label=lyrics[i];
        NativeAutoMaterialIndex::Options options;options.completeSyllableCvvc=true;
        NativeAutoMaterialIndex::Prepared prepared;
        const bool ready=NativeAutoMaterialIndex::prepare(scoreData,track.id,{},{{root,UtauMode::classic}},options,prepared,error)
            &&prepared.plan.ready&&prepared.plan.uncovered.empty()&&NativeAutoMaterialIndex::resolve(prepared,error);
        check("complete_cvvc_Index_resolves_complete_syllables_and_real_VC",ready&&!prepared.bridgeChoices.empty()
            &&std::all_of(prepared.bridgeChoices.begin(),prepared.bridgeChoices.end(),[](const auto& b){return b.completeSyllableCvvc;}));
        if(ready)
        {
            ProjectModel planned;planned.resetDocument(scoreData);
            const auto committed=planned.applyAutomaticMaterialSources(prepared.choices,prepared.bridgeChoices,planned.revisionNumber(),error,true);
            check("complete_cvvc_Index_to_Model_to_audit_end_to_end",!committed.rejected&&committed.changed&&auditNativeAutomaticMaterialEdges(planned.snapshot()).ok());
        }
        else check("complete_cvvc_Index_to_Model_to_audit_end_to_end",false);
    }
    {
        // Continuous base syllables do NOT need an auxiliary VC. A very short
        // recorded vowel cannot supply the projection's 15ms prefix, but the
        // original partial-cut run remains a legitimate complete-CV route.
        const auto shortRoot=root.getChildFile("short-v-continuous");shortRoot.getChildFile("wavs").createDirectory();
        const auto shortWav=shortRoot.getChildFile("wavs/short.wav"),shortDict=shortRoot.getChildFile("dictionary.json");
        bool fixture=wav(shortWav,210)&&shortDict.replaceWithText(R"({"syllables":{"da":["d","a"],"ga":["g","a"]},"vowels":["a"],"consonants":["d","g"],"special":["SP"]})")
            &&shortRoot.getChildFile("transcriptions.csv").replaceWithText("name,ph_seq,ph_dur\nshort,d a g a,0.04 0.006 0.04 0.21\n");
        CommunityDatasetIO::Dataset ds;CommunityDatasetIO::Dictionary di;CommunityDatasetIO::Plan plan;CommunityDatasetIO::Report rep;
        NativeContextMaterialViews::Options vo;vo.contextual=false;NativeContextMaterialViews::Report vr;
        fixture=fixture&&CommunityDatasetIO::read(shortRoot,ds,rep)&&CommunityDatasetIO::readDictionary(shortDict,di,rep)
            &&CommunityDatasetIO::planImport(ds,di,{},importOptions,plan,rep)&&NativeContextMaterialViews::append(plan,vo,vr,error)&&CommunityDatasetIO::publish(plan,rep);
        auto two=data;two.tracks[0].clips[0].notes.resize(2);
        auto& a=two.tracks[0].clips[0].notes[0];a.label="da";a.startSeconds=.2;a.durationSeconds=.05;a.pitchControlPoints.clear();
        auto& b=two.tracks[0].clips[0].notes[1];b.label="ga";b.startSeconds=.25;b.durationSeconds=.3;
        NativeAutoMaterialIndex::Options opt;opt.completeSyllableCvvc=true;NativeAutoMaterialIndex::Prepared prepared;
        const bool ready=fixture&&vr.bridges==0&&NativeAutoMaterialIndex::prepare(two,track.id,{},{{shortRoot,UtauMode::classic}},opt,prepared,error)
            &&prepared.plan.ready&&prepared.plan.uncovered.empty()&&NativeAutoMaterialIndex::resolve(prepared,error);
        check("complete_cvvc_keeps_true_continuity_when_short_raw_V_has_no_VC_projection",ready&&prepared.bridgeChoices.empty());
        if(ready)
        {
            ProjectModel continuous;continuous.resetDocument(two);
            const auto applied=continuous.applyAutomaticMaterialSources(prepared.choices,{},continuous.revisionNumber(),error,true);
            const auto audit=auditNativeAutomaticMaterialEdges(continuous.snapshot());
            check("complete_cvvc_continuous_short_V_Index_Model_audit",!applied.rejected&&audit.ok()&&audit.continuous==1);
        }
        else check("complete_cvvc_continuous_short_V_Index_Model_audit",false);
    }
    ProjectModel model; model.resetDocument(data);
    const auto before = model.contentFingerprint(); const auto revision = model.revisionNumber();
    const auto preview = model.applyAutomaticMaterialSources(choices, bridges, revision, error, false);
    check("preflight_changes_no_live_history_revision_or_pending_queue", !preview.rejected && preview.changed && model.contentFingerprint() == before
        && model.revisionNumber() == revision && !model.canUndo() && !model.canRedo() && model.pendingMaterialSourceAnalyses().empty());
    const auto applied = model.applyAutomaticMaterialSources(choices, bridges, revision, error, true);
    const auto after = model.snapshot();
    check("single_live_atomic_edit", !applied.rejected && applied.changed && model.revisionNumber() == revision + 1 && model.canUndo());
    bool preserved = !after.tracks.empty(), sharedOwner = false, realBridge = false, routed = false, controls = false;
    juce::String bridgeNoteId, bridgeClipId;
    if (!after.tracks.empty())
    {
        const auto& t = after.tracks.front();
        const auto p = std::find_if(t.clips.begin(), t.clips.end(), [](const auto& c) { return c.id == "score-parent"; });
        if (p == t.clips.end()) preserved = false;
        else
        {
            for (std::size_t i = 0; i < score.notes.size(); ++i)
            {
                const auto& old = score.notes[i]; const auto n = std::find_if(p->notes.begin(), p->notes.end(), [&](const auto& v) { return v.id == old.id; });
                preserved &= n != p->notes.end() && n->label == old.label && n->startSeconds == old.startSeconds
                    && n->durationSeconds == old.durationSeconds && n->midiNote == old.midiNote && n->nativeScoreMaterialAligned;
            }
            if (p->notes.size() == 3)
            {
                sharedOwner = p->notes[0].clipPartId == p->notes[1].clipPartId && p->notes[0].clipPartId != p->notes[2].clipPartId
                    && p->notes[0].materialConnectedNextRegionId == re.materialRegionId;
                controls = p->notes[0].nativePitchHandlesPlaced && p->notes[0].pitchSupportAuthored && p->notes[0].pitchControlPoints.size() == 3
                    && p->notes[0].pitchControlPoints[1].targetMidi == score.notes[0].pitchControlPoints[1].targetMidi
                    && !p->notes[2].utauPreutteranceOverrideEnabled && p->notes[2].utauPreutteranceSeconds == 0
                    && p->notes[2].consonantSeconds == 0;
            }
        }
        for (const auto& c : t.clips) if (c.sourceFile == bridgeAudio && c.notes.size() == 1)
        {
            const auto& n = c.notes.front(); bridgeNoteId = n.id; bridgeClipId = c.id;
            realBridge = n.pronunciationKind == PronunciationKind::transition && n.nativeTransition && c.parts.empty()
                && std::abs(c.startSeconds - .81) < 1.e-8 && std::abs(c.durationSeconds - .09) < 1.e-8
                && std::abs(c.sourceOffsetSeconds - .2) < 1.e-8 && std::abs(c.sourceDurationSeconds - .09) < 1.e-8
                && c.sourceTimeMap.size() == 3 && std::abs(c.sourceTimeMap.back().targetSeconds - c.sourceTimeMap.back().sourceSeconds) < 1.e-8
                && c.materialSourceFingerprint == hashes.at(bridgeAudio.getFullPathName()) && c.materialSourceAnalysisPending;
        }
        if (after.nativeVirtualGroups.size() == 1)
        {
            const auto& g = after.nativeVirtualGroups.front(); NativeVirtualConnectionPlan geometry;
            routed = g.enabled && g.sharedPitch && !g.automaticPitch && g.automaticallyCreated
                && g.orderedNoteIds == std::vector<juce::String>({"score-1", bridgeNoteId, "score-2"})
                && resolveNativeVirtualGroup(t, g, geometry, error) && nativeVirtualOwnersIndependentlyRenderable(t, geometry, error);
            if (routed) routed = geometry.members.size() == 3 && geometry.members[1].transition
                && std::abs(geometry.members[1].middle - .84) < 1.e-8 && std::abs(geometry.members[1].to - .9) < 1.e-8
                && geometry.handovers.size() == 2 && std::abs(geometry.handovers.back().from - .9) < 1.e-8
                && std::abs(geometry.handovers.back().to - .9) < 1.e-8;
        }
    }
    check("score_identity_labels_times_fractional_pitch_preserved", preserved);
    check("da_re_remains_one_authoritatively_planned_source_owner", sharedOwner);
    check("manual_score_curve_and_new_source_timing_preserved", controls);
    check("real_bridge_clip_full_g_1to1_source_clock", realBridge);
    check("actual_virtual_group_and_P_side_geometry", routed);
    const auto edgeAudit=auditNativeAutomaticMaterialEdges(after);
    check("every_selected_noncontinuous_edge_has_exact_real_bridge_group",edgeAudit.ok()&&edgeAudit.continuous==1&&edgeAudit.bridged==1&&edgeAudit.unbridged==0);
    const auto ticket = std::find_if(applied.tickets.begin(), applied.tickets.end(), [&](const auto& t) { return t.noteId == bridgeNoteId && t.parentClipId == bridgeClipId; });
    check("bridge_has_real_reusable_source_analysis_ticket", applied.pendingAnalysis && applied.tickets.size() == 3 && ticket != applied.tickets.end()
        && ticket->sourcePartId == bridgeClipId && ticket->sourceFile == bridgeAudio);
    check("one_undo_restores_exact_pretransaction_score", model.undo() && model.contentFingerprint() == before && !model.canUndo());
    check("one_redo_restores_bridge_transaction", model.redo() && model.snapshot().nativeVirtualGroups.size() == 1);
    const auto saved = root.getChildFile("synthetic-auto.hjpx"); ProjectModel cold;
    check("save_and_cold_load_preserve_real_bridge_route", model.save(saved, error) && cold.load(saved, error)
        && cold.snapshot().nativeVirtualGroups.size() == 1 && cold.snapshot().tracks.front().clips.size() == 2
        && auditNativeAutomaticMaterialEdges(cold.snapshot()).ok()&&auditNativeAutomaticMaterialEdges(cold.snapshot()).bridged==1);
    if (ticket != applied.tickets.end())
    {
        NoteData source; source.id = "full-file-facts"; source.startSeconds = 0; source.durationSeconds = 1;
        source.midiNote = source.sourceMidiCenter = 57; source.sourcePitchMeasured = true;
        source.contour = {{0, 0, 0, true}, {1, 0, 0, true}};
        check("existing_exact_ticket_analysis_consumes_bridge_PCM_source", model.completeMaterialSourceAnalysis(*ticket, {source}, error));
    }
    const auto rejected = [&](const char* name, ProjectData project, const std::vector<Choice>& selectedChoices, const std::vector<Bridge>& selectedBridges, bool stale = false)
    {
        ProjectModel fresh; fresh.resetDocument(std::move(project)); const auto fingerprint = fresh.contentFingerprint(); const auto r = fresh.revisionNumber();
        const auto result = fresh.applyAutomaticMaterialSources(selectedChoices, selectedBridges, stale ? r + 1 : r, error, true);
        check(name, result.rejected && !result.changed && result.tickets.empty() && error.isNotEmpty()
            && fresh.contentFingerprint() == fingerprint && fresh.revisionNumber() == r && !fresh.canUndo() && fresh.pendingMaterialSourceAnalyses().empty());
    };
    rejected("stale_revision_rolls_back", data, choices, bridges, true);
    rejected("direct_Model_call_cannot_omit_real_VC_for_any_cross_source_edge",data,choices,{});
    auto unknownVelocity=data;unknownVelocity.tracks[0].clips[0].notes[2].importedConsonantVelocityAmbiguous=true;
    rejected("nonuniform_imported_phoneme_velocities_not_silently_averaged",unknownVelocity,choices,bridges);
    auto full = body; full.alignmentSeconds = .24; full.fixedDurationSeconds = .04;
    auto fullChoices = choices; fullChoices.back().completeRows = std::make_shared<const std::vector<SampleRegionSetting>>(std::vector<SampleRegionSetting>{full});
    rejected("full_CV_right_cannot_duplicate_bridge_g", data, fullChoices, bridges);
    auto outside = vc; outside.regionStartSeconds = outside.alignmentSeconds = 1.2; outside.regionEndSeconds = 1.29;
    outside.nativeTransition->boundarySourceSeconds = 1.23;
    auto outsideBridges = bridges; outsideBridges[0].completeRows = std::make_shared<const std::vector<SampleRegionSetting>>(std::vector<SampleRegionSetting>{outside});
    rejected("bridge_outside_source_audio_rolls_back", data, choices, outsideBridges);
    auto shortData = data; shortData.tracks[0].clips[0].notes[1].durationSeconds = .05; shortData.tracks[0].clips[0].notes[2].startSeconds = .55;
    shortData.tracks[0].clips[0].notes[2].importedConsonantVelocity=100.;
    rejected("short_previous_note_cannot_silently_override_explicit_g_velocity", shortData, choices, bridges);
    auto unsignedBridges=bridges;unsignedBridges[0].manifest=juce::File{};unsignedBridges[0].observedManifestSHA256.clear();
    rejected("typed_shape_alone_is_not_complete_C_source_identity",data,choices,unsignedBridges);
    auto wrongPhonesData=data;wrongPhonesData.tracks[0].clips[0].notes.erase(wrongPhonesData.tracks[0].clips[0].notes.begin());
    auto wrongPhonesChoices=choices;wrongPhonesChoices.erase(wrongPhonesChoices.begin());wrongPhonesChoices[0].regionId=da.materialRegionId;wrongPhonesChoices[0].alias=da.name;
    rejected("signed_e_g_cannot_impersonate_a_g_for_another_left_vowel",wrongPhonesData,wrongPhonesChoices,bridges);
    auto fractionalVelocity=data;fractionalVelocity.tracks[0].clips[0].notes[2].importedConsonantVelocity=175.5;
    ProjectModel velocityModel;velocityModel.resetDocument(fractionalVelocity);
    const auto velocityApplied=velocityModel.applyAutomaticMaterialSources(choices,bridges,velocityModel.revisionNumber(),error,true);
    NativeScoreMaterialGroup expectedBridgeClock;
    const bool expectedVelocity=planNativeAutomaticBridgeClock(vc,.9,.3,.3,175.5,true,expectedBridgeClock,error);
    bool velocityClock=!velocityApplied.rejected&&expectedVelocity;
    bool velocityFound=false;
    for(const auto& t:velocityModel.snapshot().tracks)for(const auto& c:t.clips)if(c.sourceFile==bridgeAudio&&c.notes.size()==1)
    {
        velocityFound=true;velocityClock&=std::abs(c.startSeconds-expectedBridgeClock.targetBegin)<1.e-8
            &&c.sourceTimeMap.size()==expectedBridgeClock.clock.size();
        for(std::size_t i=0;i<c.sourceTimeMap.size()&&i<expectedBridgeClock.clock.size();++i)
            velocityClock&=std::abs(c.sourceTimeMap[i].targetSeconds+c.startSeconds-expectedBridgeClock.clock[i].targetSeconds)<1.e-8
                &&std::abs(c.sourceTimeMap[i].sourceSeconds+c.sourceOffsetSeconds-expectedBridgeClock.clock[i].sourceSeconds)<1.e-8;
    }
    check("actual_bridge_full_C_uses_right_fractional_imported_velocity",velocityClock&&velocityFound&&auditNativeAutomaticMaterialEdges(velocityModel.snapshot()).ok());
    auto missingAlias = bridges; missingAlias[0].alias = "absent";
    rejected("missing_exact_bridge_alias_rolls_back", data, choices, missingAlias);
    auto mld5 = data; mld5.tracks[0].pitchAlgorithm = PitchAlgorithm::mld5;
    ProjectModel mld5Model;mld5Model.resetDocument(mld5);
    const auto mld5Applied=mld5Model.applyAutomaticMaterialSources(choices,bridges,mld5Model.revisionNumber(),error,true);
    check("MLD5_processed_owner_bridge_is_supported_without_engine_change",!mld5Applied.rejected&&mld5Applied.changed
        &&mld5Model.snapshot().tracks[0].pitchAlgorithm==PitchAlgorithm::mld5);
    auto unsupported = data; unsupported.tracks[0].pitchAlgorithm = PitchAlgorithm::mld3;
    rejected("unsupported_virtual_backend_explicit_reject_no_engine_change", unsupported, choices, bridges);
    auto robust = data; robust.tracks[0].clips[0].notes[1].robustPitchCurve = true;
    rejected("unsupported_robust_control_not_silently_erased", robust, choices, bridges);
    auto breath = data; breath.tracks[0].clips[0].notes[2].breath = .2f;
    rejected("unsupported_breath_control_not_silently_erased", breath, choices, bridges);
    auto duplicate = choices; duplicate.push_back(duplicate.front());
    rejected("duplicate_score_id_rolls_back", data, duplicate, bridges);
    auto noShape = vc; noShape.nativeTransition.reset(); auto noShapeBridges = bridges;
    noShapeBridges[0].completeRows = std::make_shared<const std::vector<SampleRegionSetting>>(std::vector<SampleRegionSetting>{noShape});
    rejected("unknown_bridge_shape_rolls_back", data, choices, noShapeBridges);
    auto grouped = data; NativeVirtualGroup external; external.id = "user-group"; external.trackId = track.id; external.orderedNoteIds = {"score-1", "other-user-note"};
    grouped.nativeVirtualGroups.push_back(external);
    rejected("existing_user_group_never_silently_rewritten", grouped, choices, bridges);
    juce::String capability;
    check("index_and_apply_share_NSF_WORLD_capability", nativeAutomaticMaterialBridgeSupported(track, capability));
    auto world = track; world.pitchAlgorithm = PitchAlgorithm::world;
    check("WORLD_bridge_capability", nativeAutomaticMaterialBridgeSupported(world, capability));
    world.stretchAlgorithm = StretchAlgorithm::wcsNonLoop;
    check("WCS_nonloop_bridge_capability_rejected", !nativeAutomaticMaterialBridgeSupported(world, capability) && capability.isNotEmpty());
    world.stretchAlgorithm = StretchAlgorithm::hifiShifterMel;
    check("HiFiShifter_bridge_capability_rejected", !nativeAutomaticMaterialBridgeSupported(world, capability));
    // Existing-route manual/Alt-wheel writer regression: no renderer/NN is
    // needed to prove exclusive C ownership and exact same-sound replacement.
    const auto registeredChoice=[&](const juce::File& file,const juce::String& kind,const juce::String& alias)
    {
        Choice c;c.noteId="score-2";c.useSourceTiming=true;c.manifest=manifest;c.observedManifestSHA256=juce::SHA256(document.fingerprint).toHexString();
        for(const auto& a:document.audio)if(root.getChildFile(a.relativePath)==file&&a.sourceAnnotation.getProperty("viewKind",{}).toString()==kind)
            for(const auto& row:a.rows)if(row.name==alias)
            {c.audio=file;c.completeRows=std::make_shared<const std::vector<SampleRegionSetting>>(a.rows);c.audioId=a.id;c.regionId=row.materialRegionId;c.alias=row.name;}
        return c;
    };
    const auto alternativeBody=registeredChoice(bridgeAudio,"vowelBody","ga"),actualFullCV=registeredChoice(bodyAudio,{},"ga"),wrongCBody=registeredChoice(chainAudio,"vowelBody","da"),wrongVBody=registeredChoice(geAudio,"vowelBody","ge");
    check("same_sound_and_wrong_C_V_candidates_are_real_signed_Catalog_rows",alternativeBody.completeRows&&actualFullCV.completeRows&&wrongCBody.completeRows&&wrongVBody.completeRows);
    if(alternativeBody.completeRows&&actualFullCV.completeRows&&wrongCBody.completeRows&&wrongVBody.completeRows)
    {
        auto authoredRoute=after;if(!authoredRoute.nativeVirtualGroups.empty())authoredRoute.nativeVirtualGroups.front().pitchCurve={{0,0},{.5,.2f},{1,0}};
        ProjectModel switched;switched.resetDocument(authoredRoute);const auto initial=switched.contentFingerprint();const auto rev=switched.revisionNumber();
        const auto preflight=switched.replaceNotesMaterialSources({alternativeBody},rev,error,false);
        check("existing_VC_route_pending_NN_same_body_preflight_succeeds_without_edit",!preflight.rejected&&preflight.changed&&switched.contentFingerprint()==initial&&!switched.canUndo());
        const auto replacement=switched.replaceNotesMaterialSources({alternativeBody},rev,error,true);const auto changed=switched.snapshot();
        bool allResolve=!replacement.rejected&&replacement.changed&&switched.revisionNumber()==rev+1;
        for(const auto& group:changed.nativeVirtualGroups)for(const auto& t:changed.tracks)if(t.id==group.trackId)
        {NativeVirtualConnectionPlan geometry;allResolve&=resolveNativeVirtualGroup(t,group,geometry,error)&&nativeVirtualOwnersIndependentlyRenderable(t,geometry,error);}
        const auto sourceAt=[](const ProjectData& p,const juce::String& id,double delta)->std::optional<double>
        {
            for(const auto& t:p.tracks)for(const auto& parent:t.clips)for(const auto& n:parent.notes)if(n.id==id)
            {
                const ClipData* owner=parent.parts.empty()?&parent:nullptr;for(const auto& child:parent.parts)if(child.id==n.clipPartId)owner=&child;
                if(!owner)return {};const auto offset=parent.parts.empty()?0.:owner->startSeconds;
                return owner->sourceOffsetSeconds+nativeSourceTimeAt(nativeClipClock(*owner),n.startSeconds+delta-offset);
            }
            return {};
        };
        bool preservedUnselectedClock=true;for(const auto* id:{"score-0","score-1"})for(const auto delta:{0.,.1,.29})
        {const auto a=sourceAt(authoredRoute,id,delta),b=sourceAt(changed,id,delta);preservedUnselectedClock&=a&&b&&std::abs(*a-*b)<1.e-8;}
        check("body_switch_keeps_unselected_CVVC_C_P_clock_and_source_support",preservedUnselectedClock);
        check("existing_VC_route_same_body_switch_keeps_every_group_and_authored_curve",allResolve&&changed.nativeVirtualGroups.size()==1
            &&changed.nativeVirtualGroups.front().id==authoredRoute.nativeVirtualGroups.front().id
            &&changed.nativeVirtualGroups.front().pitchCurve.size()==3&&changed.nativeVirtualGroups.front().pitchCurve[1].targetMidi==.2f
            &&auditNativeAutomaticMaterialEdges(changed).ok());
        const auto switchedFile=root.getChildFile("same-body-route-switch.hjpx");ProjectModel switchedCold;
        check("existing_VC_route_same_body_switch_cold_read_resolves",switched.save(switchedFile,error)&&switchedCold.load(switchedFile,error)
            &&auditNativeAutomaticMaterialEdges(switchedCold.snapshot()).ok()&&switchedCold.snapshot().nativeVirtualGroups.size()==1
            &&switchedCold.snapshot().nativeVirtualGroups.front().id==authoredRoute.nativeVirtualGroups.front().id);
        check("existing_VC_route_same_body_switch_is_one_undo",switched.undo()&&switched.contentFingerprint()==initial&&!switched.canUndo());
        const auto rejectedSwitch=[&](const char* name,const Choice& c)
        {
            ProjectModel fresh;fresh.resetDocument(authoredRoute);const auto fingerprint=fresh.contentFingerprint();const auto beforeRevision=fresh.revisionNumber();
            const auto result=fresh.replaceNotesMaterialSources({c},beforeRevision,error,true);
            check(name,result.rejected&&!result.changed&&result.tickets.empty()&&error.isNotEmpty()&&!fresh.canUndo()
                &&fresh.revisionNumber()==beforeRevision&&fresh.contentFingerprint()==fingerprint);
        };
        rejectedSwitch("existing_VC_direct_API_full_CV_rejected_atomically",actualFullCV);
        rejectedSwitch("existing_VC_direct_API_wrong_C_body_rejected_atomically",wrongCBody);
        rejectedSwitch("existing_VC_direct_API_wrong_V_body_rejected_atomically",wrongVBody);
    }
    const auto rawUstx=root.getChildFile("manual-pb-vbr.ustx");
    const auto rawText=juce::String("ustx_version: '0.10'\nresolution: 480\nbpm: 120\ntracks: [{track_name: manual-target}]\nvoice_parts:\n- track_no: 0\n  position: 0\n  duration: 1440\n  notes:\n  - position: 480\n    duration: 480\n    tone: 60\n    lyric: ga\n    pitch:\n      data: [{x: -40, y: -8, shape: l}, {x: 0, y: 0, shape: l}, {x: 40, y: 6, shape: l}, {x: 120, y: 0, shape: l}]\n      snap_first: false\n    vibrato: {length: 50, period: 180, depth: 40, in: 15, out: 20, shift: 25, drift: -10, vol_link: 30}\n  - position: 960\n    duration: 480\n    tone: 62\n    lyric: ga\n");
    juce::String rawTrackId;juce::StringArray rawWarnings;ProjectModel rawTarget;
    const bool rawImported=rawUstx.replaceWithText(rawText)&&rawTarget.addUstFile(rawUstx,error,rawWarnings,ProjectModel::UstImportMode::replaceProject,&rawTrackId,0,TrackType::hachi);
    check("actual_imported_raw_USTX_PB_VBR_fixture",rawImported);
    if(rawImported)
    {
        const auto rawBefore=rawTarget.snapshot();const auto& n=rawBefore.tracks.front().clips.front().notes.front();
        check("raw_USTX_authored_pitch_has_no_manual_edit_flags",!n.nativePitchHandlesPlaced&&!n.pitchSupportAuthored&&!n.pitchControlPoints.empty()&&n.vibratoEnabled);
        const auto originalHost=AudioEngine::projectTrackNotePitch(rawBefore.tracks.front(),rawBefore.nativeConnections);
        const auto sourceHash=juce::SHA256(rawUstx).toHexString();
        auto replacement=actualFullCV;replacement.noteId=n.id;replacement.preserveAuthoredTarget=true;
        const auto rawFingerprint=rawTarget.contentFingerprint();const auto rawRevision=rawTarget.revisionNumber();
        const auto result=rawTarget.replaceNotesMaterialSources({replacement},rawRevision,error,true);
        const auto changed=rawTarget.snapshot();
        const auto hostEqual=[&](const ProjectData& p)
        {
            if(p.tracks.empty())return false;const auto host=AudioEngine::projectTrackNotePitch(p.tracks.front(),p.nativeConnections);
            if(host.size()!=originalHost.size())return false;
            for(const auto& before:originalHost)
            {
                const auto after=std::find_if(host.begin(),host.end(),[&](const auto& h){return h.noteId==before.noteId;});
                if(after==host.end()||!before.continuousLocalCents||!after->continuousLocalCents)return false;
                const auto from=before.supportStartSeconds-before.absoluteStartSeconds,to=before.supportEndSeconds-before.absoluteStartSeconds;
                for(double t=from;t<=to;t+=.0005)if(std::abs(before.continuousLocalCents(t)-after->continuousLocalCents(t))>.02f)return false;
                for(const auto& point:before.sampledLocalCents)if(std::abs(before.continuousLocalCents(point.timeSeconds)-after->continuousLocalCents(point.timeSeconds))>.02f)return false;
            }
            return true;
        };
        check("manual_source_replacement_preserves_full_host_F0_PB_VBR_not_point_count",!result.rejected&&result.changed&&hostEqual(changed)
            &&changed.tracks.front().ustSourceDocument==rawBefore.tracks.front().ustSourceDocument&&juce::SHA256(rawUstx).toHexString()==sourceHash);
        ProjectModel rawCold;const auto rawSaved=root.getChildFile("manual-pb-vbr-switched.hjpx");
        check("manual_source_replacement_host_F0_cold_roundtrip",!result.rejected&&rawTarget.save(rawSaved,error)&&rawCold.load(rawSaved,error)&&hostEqual(rawCold.snapshot()));
        check("manual_source_replacement_target_freeze_single_undo",!result.rejected&&rawTarget.undo()&&rawTarget.contentFingerprint()==rawFingerprint&&rawTarget.revisionNumber()>rawRevision);
    }
    bool unchanged = true;
    for (const auto& [path, hash] : hashes) unchanged &= juce::SHA256(juce::File(path)).toHexString() == hash;
    check("all_source_PCM_and_OTTO_bytes_unchanged", unchanged);
    const auto written = root.getChildFile("verification.txt").replaceWithText(log);
    std::cout << "native_auto_material_apply=" << ok << "|fixture=" << root.getFullPathName() << std::endl;
    if (!ok) std::cerr << log << std::endl;
    return ok && written;
}
}
