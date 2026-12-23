#pragma once
#include "../NativeManualMaterialBridge.h"
#include "../NativeAutoMaterialIndex.h"
#include "../NativeContextMaterialViews.h"
#include "../NativeCvvcSyllablePlan.h"
#include "../NativeVirtualSinglePitch.h"
#include "../backend/AnalysisService.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>
#include <map>

namespace hachi
{
// Real Catalog publication, raw phone ledger, signed generated views and Model
// writer. The sine's supplied F0 is an explicit fixture, never a claim of NN work.
inline bool runNativeManualMaterialBridgeSmoke(const juce::File& output)
{
    const auto root=output.getChildFile("manual-material-bridge-"+juce::Uuid().toString());
    if(root.getChildFile("wavs").createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const juce::String& name,bool pass)
    {ok&=pass;log+=(pass?"PASS ":"FAIL ")+name+(pass?juce::String{}:" | "+error)+"\n";};
    const auto wav=[&](const juce::String& name)
    {
        auto stream=root.getChildFile("wavs/"+name+".wav").createOutputStream();juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
        juce::AudioBuffer<float> pcm(1,48000);
        for(int i=0;i<48000;++i)pcm.setSample(0,i,float(.12*std::sin(juce::MathConstants<double>::twoPi*261.625565*i/48000.)));
        return writer&&writer->writeFromAudioSampleBuffer(pcm,0,48000);
    };
    bool fixtures=true;for(const auto* name:{"phrase","otherda","otherre","watashi","otherta"})fixtures&=wav(name);
    const auto dictionary=root.getChildFile("dictionary.json");
    fixtures&=dictionary.replaceWithText(R"({"syllables":{"da":["d","a"],"re":["r","e"],"wa":["w","a"],"ta":["t","a"],"shi":["s","i"],"a":["a"]},"vowels":["a","e","i"],"consonants":["d","r","w","t","s"],"special":["SP","AP","EP","GS","cl"]})");
    fixtures&=root.getChildFile("transcriptions.csv").replaceWithText(
        "name,ph_seq,ph_dur\nphrase,d a r e,0.04 0.26 0.04 0.26\notherda,d a,0.04 0.26\notherre,a r e,0.1 0.04 0.26\nwatashi,w a t a s i,0.04 0.26 0.04 0.26 0.04 0.26\notherta,a t a,0.1 0.04 0.26\n");
    CommunityDatasetIO::Dataset dataset;CommunityDatasetIO::Dictionary dict;CommunityDatasetIO::Report report;
    CommunityDatasetIO::Plan imported;CommunityDatasetIO::Options opts;opts.confirmNucleusAsAlignmentAndConsonant=true;opts.cvvcSegmentation=true;
    NativeContextMaterialViews::Options views;views.contextual=false;views.maximumPrefixSeconds=.03;views.prefixFraction=1;views.minimumPrefixSeconds=.001;
    NativeContextMaterialViews::Report viewReport;
    fixtures=fixtures&&CommunityDatasetIO::read(root,dataset,report)&&CommunityDatasetIO::readDictionary(dictionary,dict,report)
        &&CommunityDatasetIO::planImport(dataset,dict,{},opts,imported,report)&&NativeContextMaterialViews::append(imported,views,viewReport,error)
        &&CommunityDatasetIO::publish(imported,report);
    OttoMaterialIO::Document document;const auto manifest=root.getChildFile("otto.ini");
    fixtures=fixtures&&OttoMaterialIO::loadDocument(manifest,document,error);check("real_signed_raw_phone_Catalog_fixture",fixtures);
    if(!fixtures)return false;
    const auto manifestSHA=juce::SHA256(manifest).toHexString();
    std::map<juce::String,juce::String> originalHashes;
    originalHashes[manifest.getFullPathName()]=manifestSHA;
    for(const auto* name:{"phrase","otherda","otherre","watashi","otherta"})
    {const auto f=root.getChildFile("wavs/"+juce::String(name)+".wav");originalHashes[f.getFullPathName()]=juce::SHA256(f).toHexString();}
    const auto facts=std::make_shared<backend::AnalysisResult>();NoteData sine;
    sine.durationSeconds=1;sine.midiNote=sine.sourceMidiCenter=60;sine.sourcePitchMeasured=true;
    for(int i=0;i<=200;++i)sine.contour.push_back({i*.005,0,0,true});facts->sourcePitchNotes={sine};facts->sourcePitchVoicedPoints=201;
    const auto choice=[&](const juce::String& file,const juce::String& alias,const juce::String& id)
    {
        ProjectModel::MaterialSourceChoice c;c.noteId=id;c.manifest=manifest;c.observedManifestSHA256=manifestSHA;
        for(const auto& audio:document.audio)if(root.getChildFile(audio.relativePath).getFileNameWithoutExtension()==file
            &&audio.sourceAnnotation.getProperty("viewKind",{}).toString().isEmpty())
            for(const auto& row:audio.rows)if(row.name==alias)
            {c.audio=root.getChildFile(audio.relativePath);c.audioId=audio.id;c.regionId=row.materialRegionId;c.alias=row.name;c.completeRows=std::make_shared<const std::vector<SampleRegionSetting>>(audio.rows);}
        c.useSourceTiming=true;c.registeredFacts=facts;c.registeredFactsSourceSHA256=juce::SHA256(c.audio).toHexString();return c;
    };
    const auto seed=[&](bool wts)
    {
        ProjectData data;TrackData track;track.id="manual-track";track.trackType=TrackType::hachi;track.compose=true;
        track.pitchAlgorithm=PitchAlgorithm::world;track.nativeNsfAudio=true;track.stretchAlgorithm=StretchAlgorithm::variableMelHop;
        ClipData score;score.id="manual-score";score.durationSeconds=score.sourceDurationSeconds=2;score.sourceTimeMap={{0,0},{2,2}};
        const juce::StringArray labels=wts?juce::StringArray{"wa","ta","shi"}:juce::StringArray{"da","re"};
        for(int i=0;i<labels.size();++i){NoteData n;n.id=labels[i];n.label=labels[i];n.startSeconds=.5+i*.3;n.durationSeconds=.3;n.midiNote=60+i*.5f;n.contour={{0,0,0,true},{.3,0,0,true}};score.notes.push_back(n);}
        track.clips={score};data.tracks={track};ProjectModel model;model.resetDocument(data);
        std::vector<ProjectModel::MaterialSourceChoice> choices;for(const auto& label:labels)choices.push_back(choice(wts?"watashi":"phrase",label,label));
        auto placed=model.applyAutomaticMaterialSources(choices,{},model.revisionNumber(),error);
        for(const auto& ticket:placed.tickets)(void)model.completeMaterialSourceAnalysis(ticket,{sine},error);
        check(wts?"wa_ta_shi_direct_source_chain_seed":"da_re_direct_source_chain_seed",placed.changed&&!placed.rejected);
        return model.snapshot();
    };
    const auto note=[&](const ProjectData& d,const juce::String& id)->const NoteData*
    {for(const auto& t:d.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==id)return &n;return nullptr;};
    const auto owner=[&](const ProjectData& d,const juce::String& id)->const ClipData*
    {for(const auto& t:d.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==id){if(p.parts.empty())return &p;for(const auto& part:p.parts)if(part.id==n.clipPartId)return &part;}return nullptr;};
    const auto vcIds=[&](const ProjectData& d)
    {std::map<juce::String,juce::String> ids;for(const auto& t:d.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.pronunciationKind==PronunciationKind::transition)ids.emplace(n.materialBoundAlias.isEmpty()?n.label:n.materialBoundAlias,n.id);return ids;};
    const auto tuple=[&](const ProjectData& d,const juce::String& id)
    {
        const auto* n=note(d,id);const auto* o=owner(d,id);if(!n||!o)return juce::String{};
        return n->id+"|"+n->materialAudioId+"|"+n->materialRegionId+"|"+o->sourceFile.getFullPathName()+"|"+o->materialSourceFingerprint
            +"|"+juce::String(n->nativeSourceStartSeconds,17)+"|"+juce::String(n->nativeSourceEndSeconds,17);
    };
    const auto clockLandmarks=[&](const ProjectData& d,const juce::String& id)
    {
        std::vector<double> times;const auto* n=note(d,id);const auto* o=owner(d,id);if(!n||!o)return times;
        double parentStart=0;bool child=false;
        for(const auto& t:d.tracks)for(const auto& p:t.clips)for(const auto& candidate:p.notes)if(candidate.id==id)
        {parentStart=p.startSeconds;child=!p.parts.empty();}
        double pSource=std::numeric_limits<double>::quiet_NaN();
        if(n->nativeTransition)pSource=n->nativeTransition->boundarySourceSeconds;
        else for(const auto& audio:document.audio)if(audio.id==n->materialAudioId)
            for(const auto& row:audio.rows)if(row.materialRegionId==n->materialRegionId)pSource=row.alignmentSeconds;
        const auto clock=nativeClipClock(*o);if(clock.size()<2||!std::isfinite(pSource))return times;
        for(const auto source:{n->nativeSourceStartSeconds,pSource,n->nativeSourceEndSeconds})
        {
            if(source<o->sourceOffsetSeconds+clock.front().sourceSeconds-1.e-10||source>o->sourceOffsetSeconds+clock.back().sourceSeconds+1.e-10)return std::vector<double>{};
            times.push_back(parentStart+(child?o->startSeconds:0)+nativeTargetTimeAt(clock,source-o->sourceOffsetSeconds));
        }
        return times;
    };
    const auto sameClock=[&](const ProjectData& before,const ProjectData& after,const juce::String& id)
    {
        const auto a=clockLandmarks(before,id),b=clockLandmarks(after,id);
        if(a.size()!=3||b.size()!=3)return false;
        for(std::size_t i=0;i<3;++i)if(!std::isfinite(a[i])||!std::isfinite(b[i])||std::abs(a[i]-b[i])>1.e-12)return false;
        return true;
    };
    const auto controlBytes=[&](const NoteData* n)
    {
        juce::MemoryOutputStream bytes;if(!n)return juce::String{};
        bytes.writeBool(n->nativePitchHandlesPlaced);bytes.writeBool(n->pitchSupportAuthored);
        bytes.writeInt(int(n->pitchControlPoints.size()));
        for(const auto& p:n->pitchControlPoints)
        {bytes.writeDouble(p.timeSeconds);bytes.writeFloat(p.targetMidi);bytes.writeInt(int(p.shape));bytes.writeFloat(p.bezierX1);bytes.writeFloat(p.bezierY1);bytes.writeFloat(p.bezierX2);bytes.writeFloat(p.bezierY2);bytes.writeBool(p.diffSingerRestoreSupport);bytes.writeBool(p.highPrecisionBezier);}
        return bytes.getMemoryBlock().toBase64Encoding();
    };
    const auto vcClockBytes=[&](const ProjectData& d,const juce::String& id)
    {
        juce::MemoryOutputStream bytes;const auto* o=owner(d,id);if(!o)return juce::String{};
        bytes.writeDouble(o->startSeconds);bytes.writeDouble(o->durationSeconds);bytes.writeDouble(o->sourceOffsetSeconds);bytes.writeDouble(o->sourceDurationSeconds);
        bytes.writeInt(int(o->sourceTimeMap.size()));for(const auto& p:o->sourceTimeMap){bytes.writeDouble(p.targetSeconds);bytes.writeDouble(p.sourceSeconds);}
        return bytes.getMemoryBlock().toBase64Encoding();
    };
    const auto exactRoute=[&](const ProjectData& d,const std::vector<juce::String>& ordered)
    {return std::any_of(d.nativeVirtualGroups.begin(),d.nativeVirtualGroups.end(),[&](const auto& g){return g.orderedNoteIds==ordered&&g.automaticPitch;});};
    for(const bool wts:{false,true})
    {
        const auto baseline=seed(wts);
        const juce::StringArray targets=wts?juce::StringArray{"ta"}:juce::StringArray{"da","re"};
        for(const auto& target:targets)
        {
            auto editedBaseline=baseline;
            for(auto& t:editedBaseline.tracks)for(auto& p:t.clips)for(auto& n:p.notes)if(n.id!=target)
            {
                // Explicit shaped author edit with a same-X discontinuity; a
                // resampled/heard-curve bake cannot accidentally pass byte identity.
                n.nativePitchHandlesPlaced=true;n.pitchSupportAuthored=true;
                n.pitchControlPoints={{-.02,n.midiNote,PitchCurveShape::customBezier,.13f,.82f,.71f,.29f},
                    {.08,n.midiNote+.13f},{.08,n.midiNote+.21f},{.28,n.midiNote-.12f}};
                n.pitchControlPoints.front().highPrecisionBezier=true;
            }
            ProjectModel model;model.resetDocument(editedBaseline);const auto before=model.contentFingerprint();
            auto c=choice(wts?"otherta":target=="da"?"otherda":"otherre",target,target);
            c.manualIndependentReplacement=true;c.followNewSourcePitch=true;
            auto replacement=model.replaceNotesMaterialSources({c},model.revisionNumber(),error);
            log+=target+" diagnostics="+replacement.diagnostics.joinIntoString(" | ")+"\n";
            const auto after=model.snapshot();const auto ids=vcIds(after);
            check(target+"_manual_source_commit",replacement.changed&&!replacement.rejected&&note(after,target)&&owner(after,target)&&owner(after,target)->sourceFile==c.audio);
            check(target+"_real_bridge_count",ids.size()==std::size_t(wts?2:1));
            if(wts)
            {
                check("wa_ta_shi_exact_a_t_and_a_s_source_rows",ids.count("a_t")==1&&ids.count("a_s")==1);
                if(ids.count("a_t")&&ids.count("a_s"))check("wa_a_t_ta_a_s_shi_exact_semantic_route",exactRoute(after,{"wa",ids.at("a_t"),"ta",ids.at("a_s"),"shi"}));
            }
            else
            {
                check(target+"_real_a_r_source_row",ids.count("a_r")==1);
                if(ids.count("a_r"))check(target+"_da_a_r_re_exact_semantic_route",exactRoute(after,{"da",ids.at("a_r"),"re"}));
            }
            for(const auto& [alias,id]:ids)
            {
                const auto* n=note(after,id);const auto* o=owner(after,id);
                check(target+"_"+alias+"_real_typed_physical_source",n&&o&&n->nativeTransition&&o->sourceFile.existsAsFile()&&n->materialAudioId.isNotEmpty()&&n->materialRegionId.isNotEmpty());
            }
            if(!ids.empty())
            {
                auto detuned=after;
                for(auto& t:detuned.tracks)for(auto& p:t.clips)for(auto& n:p.notes)if(n.pronunciationKind==PronunciationKind::transition)
                {n.midiNote=12;n.nativePitchHandlesPlaced=true;n.pitchControlPoints={{0,12},{n.durationSeconds,12}};}
                const auto originalLines=overlayNativeVirtualSingleLine(after.tracks.front(),sharedPitchLines(after.tracks.front(),after.nativeConnections),after.nativeVirtualGroups);
                const auto detunedLines=overlayNativeVirtualSingleLine(detuned.tracks.front(),sharedPitchLines(detuned.tracks.front(),detuned.nativeConnections),detuned.nativeVirtualGroups);
                const auto* originalLine=originalLines.memberFor(wts?"ta":"da");const auto* detunedLine=detunedLines.memberFor(wts?"ta":"da");
                bool invariant=originalLine&&detunedLine&&originalLine->line&&detunedLine->line;
                if(invariant)for(double t=.5;t<1.4;t+=.005)invariant&=std::abs(originalLine->line->midiAt(t)-detunedLine->line->midiAt(t))<1.e-6;
                check(target+"_VC_is_never_a_third_pitch_owner",invariant);
            }
            for(const auto& t:editedBaseline.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id!=target)
            {
                check(target+"_untouched_"+n.id+"_source_identity",tuple(after,n.id)==tuple(editedBaseline,n.id));
                check(target+"_untouched_"+n.id+"_Cbegin_P_END_actual_clock",sameClock(editedBaseline,after,n.id));
                check(target+"_untouched_"+n.id+"_manual_PC_byte_identity",controlBytes(&n)==controlBytes(note(after,n.id)));
            }
            check(target+"_single_undo_includes_bridges_and_tickets",model.undo()&&model.contentFingerprint()==before&&!model.canUndo());
            model.resetDocument(after);const auto repeatBefore=model.contentFingerprint();
            replacement=model.replaceNotesMaterialSources({c},model.revisionNumber(),error);
            const auto repeated=model.snapshot();const auto repeatedIds=vcIds(repeated);
            check(target+"_repeat_replace_no_duplicate_or_VC_ID_change",replacement.changed&&!replacement.rejected&&ids==repeatedIds);
            for(const auto& [alias,id]:ids)
            {
                check(target+"_repeat_"+alias+"_source_preserved",tuple(after,id)==tuple(repeated,id));
                check(target+"_repeat_"+alias+"_Cbegin_boundary_END_actual_clock",sameClock(after,repeated,id));
                check(target+"_repeat_"+alias+"_complete_owner_clock_byte_identity",vcClockBytes(after,id)==vcClockBytes(repeated,id));
            }
            for(const auto& t:after.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id!=target&&n.pronunciationKind==PronunciationKind::normal)
            {
                check(target+"_repeat_neighbor_"+n.id+"_Cbegin_P_END_actual_clock",sameClock(after,repeated,n.id));
                check(target+"_repeat_neighbor_"+n.id+"_manual_PC_byte_identity",controlBytes(&n)==controlBytes(note(repeated,n.id)));
            }
            check(target+"_repeat_one_undo",model.undo()&&model.contentFingerprint()==repeatBefore&&!model.canUndo());
            // Make existing VCs explicitly author-owned and ensure the same
            // preserved-ID route works regardless of automatic provenance.
            auto authored=after;for(auto& g:authored.nativeVirtualGroups)g.automaticallyCreated=false;
            model.resetDocument(authored);const auto authorBefore=model.contentFingerprint();
            replacement=model.replaceNotesMaterialSources({c},model.revisionNumber(),error);
            const auto authorAfter=model.snapshot();
            check(target+"_manual_VC_preserve_both_sides",!replacement.rejected&&vcIds(authorAfter)==ids);
            for(const auto& [alias,id]:ids)
            {
                check(target+"_manual_"+alias+"_source_and_ID_unchanged",tuple(authorAfter,id)==tuple(authored,id));
                check(target+"_manual_"+alias+"_Cbegin_boundary_END_actual_clock",sameClock(authored,authorAfter,id));
                check(target+"_manual_"+alias+"_complete_owner_clock_byte_identity",vcClockBytes(authored,id)==vcClockBytes(authorAfter,id));
            }
            for(const auto& t:authored.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id!=target&&n.pronunciationKind==PronunciationKind::normal)
            {
                check(target+"_manual_neighbor_"+n.id+"_Cbegin_P_END_actual_clock",sameClock(authored,authorAfter,n.id));
                check(target+"_manual_neighbor_"+n.id+"_manual_PC_byte_identity",controlBytes(&n)==controlBytes(note(authorAfter,n.id)));
            }
            check(target+"_manual_VC_undo",model.undo()&&model.contentFingerprint()==authorBefore&&!model.canUndo());
        }
    }
    // A source-following swap must retire BOTH representations of the old
    // target: handles AND contour.manualTarget. Clearing only the PC vector let
    // keepAuthored bake the previous recording back into the newly measured one.
    {
        auto authored=seed(false);
        for(auto& t:authored.tracks)for(auto& p:t.clips)for(auto& n:p.notes)if(n.id=="da")
        {
            n.nativePitchHandlesPlaced=true;n.pitchSupportAuthored=true;n.nativeIndependentPitch=true;
            n.pitchControlPoints={{0,63},{.3,63}};
            for(auto& point:n.contour){point.hasManualTarget=true;point.manualTargetCents=300;}
        }
        ProjectModel model;model.resetDocument(authored);const auto before=model.contentFingerprint();
        auto c=choice("otherda","da","da");c.manualIndependentReplacement=true;c.followNewSourcePitch=true;
        const auto report=model.replaceNotesMaterialSources({c},model.revisionNumber(),error);
        const auto after=model.snapshot();const auto* changed=note(after,"da");
        check("source_follow_replaces_preexisting_selected_handles_with_cached_facts",report.changed&&!report.rejected&&changed
            &&changed->pitchControlPoints.empty()&&!changed->nativePitchHandlesPlaced&&!changed->pitchSupportAuthored&&!changed->nativeIndependentPitch&&changed->sourcePitchMeasured);
        bool fresh=changed&&!changed->contour.empty();
        if(changed)for(const auto& point:changed->contour)if(point.voiced)
            fresh&=std::isfinite(renderedPitchCents(*changed,point))&&std::abs(renderedPitchCents(*changed,point))<1.f;
        check("source_follow_does_not_retain_old_300cent_manual_contour_target",fresh);
        check("source_follow_selected_authored_contour_one_undo",!report.rejected&&model.undo()&&model.contentFingerprint()==before&&!model.canUndo());
    }
    // No bridge donor exists for this unsigned but playable manual source root.
    // The material choice must still commit and disclose the missing proof.
    {
        const auto empty=root.getChildFile("unsigned");empty.createDirectory();const auto file=empty.getChildFile("re.wav");
        check("missing_bridge_self_owned_recording",root.getChildFile("wavs/otherre.wav").copyFileTo(file));
        auto c=choice("otherre","re","re");c.audio=file;c.manifest=empty.getChildFile("otto.ini");
        OttoMaterialIO::Document unsignedDoc;unsignedDoc.audio={{c.audioId,file.getFileName(),*c.completeRows}};
        check("missing_bridge_unsigned_playable_row",OttoMaterialIO::saveDocument(c.manifest,unsignedDoc,error));
        c.observedManifestSHA256=juce::SHA256(c.manifest).toHexString();c.registeredFactsSourceSHA256=juce::SHA256(file).toHexString();
        c.manualIndependentReplacement=true;c.followNewSourcePitch=true;
        ProjectModel model;model.resetDocument(seed(false));const auto before=model.contentFingerprint();
        const auto r=model.replaceNotesMaterialSources({c},model.revisionNumber(),error);
        check("missing_signed_bridge_is_nonfatal_diagnostic",r.changed&&!r.rejected&&vcIds(model.snapshot()).empty()&&r.diagnostics.joinIntoString(" ").contains("bridge unavailable"));
        check("missing_bridge_one_undo",model.undo()&&model.contentFingerprint()==before&&!model.canUndo());
    }
    bool untouched=true;for(const auto& [path,sha]:originalHashes)untouched&=juce::SHA256(juce::File(path)).toHexString()==sha;
    check("all_source_WAV_and_manifest_bytes_unchanged",untouched);
    std::cout<<"native_manual_material_bridge="<<ok<<"|fixture="<<root.getFullPathName()<<std::endl;
    if(!ok)std::cerr<<log<<std::endl;
    return root.getChildFile("verification.txt").replaceWithText(log)&&ok;
}

// Read-only real-library/HJPX regression. Uses the actual multi-track snapshot,
// original continuous physical owners and the same rank/hydrate/Model path as
// manual selection; no project/media publication, inference or rendering.
inline bool runNativeManualMaterialBridgeRealSmoke(const juce::File& output,
    const juce::File& projectFile,const juce::File& bank)
{
    const auto out=output.getChildFile("manual-material-bridge-real-"+juce::Uuid().toString());
    if(out.createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto mark=[&](const juce::String& line){log+=line+"\n";std::cout<<line<<std::endl;out.getChildFile("progress.txt").replaceWithText(log);};
    const auto check=[&](const juce::String& name,bool pass){ok&=pass;mark((pass?"PASS ":"FAIL ")+name+(pass?juce::String{}:" | "+error));};
    const auto projectSHA=juce::SHA256(projectFile).toHexString(),manifestSHA=juce::SHA256(bank.getChildFile("otto.ini")).toHexString();
    ProjectModel loaded;check("load_actual_multi_track_project",loaded.load(projectFile,error));if(!ok)return false;
    const auto before=loaded.snapshot();
    struct Target {juce::String id,track,alias;std::size_t ownerNotes=0;};
    std::vector<Target> targets;std::size_t mostNotes=0,totalNotes=0;
    for(const auto& t:before.tracks)for(const auto& p:t.clips)
    {
        totalNotes+=p.notes.size();std::map<juce::String,std::vector<const NoteData*>> uses;
        for(const auto& n:p.notes)if(n.nativeScoreMaterialAligned&&n.pronunciationKind==PronunciationKind::normal)
            uses[n.clipPartId].push_back(&n);
        for(auto& [owner,notes]:uses)
        {
            if(notes.size()<2)continue;
            std::stable_sort(notes.begin(),notes.end(),[](const auto* a,const auto* b){return a->startSeconds<b->startSeconds;});
            bool linked=true;for(std::size_t i=1;i<notes.size();++i)
                linked&=notes[i-1]->materialAudioId==notes[i]->materialAudioId&&notes[i-1]->materialConnectedNextRegionId==notes[i]->materialRegionId;
            if(!linked||notes.size()<=mostNotes)continue;
            mostNotes=notes.size();targets.clear();
            for(const auto i:{std::size_t(0),notes.size()/2,notes.size()-1})
            {
                const auto* n=notes[i];if(std::any_of(targets.begin(),targets.end(),[&](const auto& target){return target.id==n->id;}))continue;
                targets.push_back({n->id,t.id,n->materialBoundAlias.isEmpty()?n->label:n->materialBoundAlias,notes.size()});
            }
        }
    }
    check("real_project_keeps_many_notes_and_existing_shared_source_chain",totalNotes>20&&mostNotes>=2&&!targets.empty());
    mark("real_project_notes="+juce::String(int(totalNotes))+" longest_actual_source_chain="+juce::String(int(mostNotes)));
    if(!ok)return false;
    const auto findNote=[](const ProjectData& d,const juce::String& id)->const NoteData*
    {for(const auto& t:d.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==id)return &n;return nullptr;};
    const auto physical=[](const ProjectData& d,const juce::String& id)->const ClipData*
    {for(const auto& t:d.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==id){if(p.parts.empty())return &p;for(const auto& child:p.parts)if(child.id==n.clipPartId)return &child;}return nullptr;};
    for(const auto& target:targets)
    {
        mark("target="+target.alias+" id="+target.id+" stage=manual-rank");
        auto query=before;for(auto& t:query.tracks)for(auto& p:t.clips)for(auto& n:p.notes)if(n.id==target.id)n.label=target.alias;
        NativeAutoMaterialIndex::Options options;options.pitchDurationOnly=true;options.skipDecisionGraph=true;
        options.policy.allOrNone=false;options.policy.topKPerPositionAndKind=0;
        NativeAutoMaterialIndex::Prepared prepared;
        const auto rankingStarted=juce::Time::getMillisecondCounterHiRes();
        const bool ranked=NativeAutoMaterialIndex::prepare(query,target.track,{target.id},{{bank}},options,prepared,error);
        check(target.alias+"_real_Catalog_manual_rank",ranked);if(!ranked)continue;
        mark("rank_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-rankingStarted,2)+" entries="+juce::String(int(prepared.catalogue.entries.size())));
        const auto ranks=NativeAutoMaterialIndex::rankedSingleEntries(prepared,0,false,options.policy);
        const auto* priorOwner=physical(before,target.id);NativeAutoMaterialIndex::HydratedSource hydrated;bool selected=false;
        for(const auto& rank:ranks)
        {
            const auto& e=prepared.catalogue.entries[rank.entryIndex];
            if(e.row.pronunciationKind!=PronunciationKind::normal||!priorOwner||e.audio==priorOwner->sourceFile)continue;
            if(!NativeAutoMaterialIndex::hydrateSelectedSource(prepared,rank.entryIndex,options,hydrated,error))continue;
            selected=true;break;
        }
        check(target.alias+"_different_real_recording_hydrated",selected);if(!selected)continue;
        const auto audioSHA=juce::SHA256(hydrated.entry.audio).toHexString();
        ProjectModel::MaterialSourceChoice c;c.noteId=target.id;c.audio=hydrated.entry.audio;c.completeRows=hydrated.completeRows;
        c.audioId=hydrated.entry.audioId;c.regionId=hydrated.entry.regionId;c.alias=hydrated.entry.alias;
        c.manifest=hydrated.entry.manifest;c.observedManifestSHA256=hydrated.observedManifestSHA256;
        c.registeredFacts=hydrated.registeredFacts;c.registeredFactsSourceSHA256=hydrated.sourceSHA256;
        c.manualIndependentReplacement=true;c.followNewSourcePitch=true;c.useSourceTiming=true;
        ProjectModel model;model.resetDocument(before);const auto fingerprint=model.contentFingerprint();
        mark("target="+target.alias+" stage=actual_Model_commit file="+c.audio.getFileName());
        const auto started=juce::Time::getMillisecondCounterHiRes();
        const auto report=model.replaceNotesMaterialSources({c},model.revisionNumber(),error);
        const auto elapsed=juce::Time::getMillisecondCounterHiRes()-started;
        mark("target="+target.alias+" commit_ms="+juce::String(elapsed,2)+" rejected="+juce::String(report.rejected?1:0)+" error="+error+" diagnostics="+report.diagnostics.joinIntoString(" | "));
        const auto after=model.snapshot();const auto* n=findNote(after,target.id);const auto* own=physical(after,target.id);
        check(target.alias+"_real_continuous_sample_changes_actual_binding",report.changed&&!report.rejected&&n&&own&&own->sourceFile==c.audio&&n->materialAudioId==c.audioId&&n->materialRegionId==c.regionId);
        bool neighbors=true;for(const auto& t:before.tracks)for(const auto& p:t.clips)for(const auto& old:p.notes)if(old.id!=target.id)
        {
            const auto* now=findNote(after,old.id);const auto* oldOwner=physical(before,old.id);const auto* nowOwner=physical(after,old.id);
            neighbors&=now&&oldOwner&&nowOwner&&oldOwner->sourceFile==nowOwner->sourceFile&&now->materialAudioId==old.materialAudioId
                &&now->materialRegionId==old.materialRegionId&&now->nativeSourceStartSeconds==old.nativeSourceStartSeconds&&now->nativeSourceEndSeconds==old.nativeSourceEndSeconds;
        }
        check(target.alias+"_all_real_untouched_note_sources_preserved",neighbors);
        check(target.alias+"_single_real_undo",!report.rejected&&model.undo()&&model.contentFingerprint()==fingerprint&&!model.canUndo());
        // The picker releases its "processing" latch after 120 s and tells the
        // user to retry; a commit that long therefore reads as "clicking does
        // nothing" in real use. Hold this path to a real interactive bound.
        check(target.alias+"_real_commit_within_picker_watchdog",elapsed<90000.);
        check(target.alias+"_selected_library_WAV_readonly",juce::SHA256(c.audio).toHexString()==audioSHA);
    }
    check("input_HJPX_and_full_library_manifest_readonly",juce::SHA256(projectFile).toHexString()==projectSHA&&juce::SHA256(bank.getChildFile("otto.ini")).toHexString()==manifestSHA);
    mark("native_manual_material_bridge_real="+juce::String(ok?1:0));
    return out.getChildFile("verification.txt").replaceWithText(log)&&ok;
}
}
