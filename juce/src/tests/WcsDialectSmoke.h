#pragma once
#include "../ProjectFileIO.h"
#include "../ProjectModel.h"
#include "../backend/WcsNativeFlags.h"
#include <iostream>

namespace hachi {
inline bool runWcsDialectSmoke(const juce::File& folder)
{
    if(folder.exists()||folder.createDirectory().failed())return false;
    bool ok=true;juce::String error;
    const auto check=[&](const char* label,bool pass){std::cout<<label<<'='<<pass<<std::endl;ok&=pass;};
    const juce::String legacy="Mo25Mt-30Mb40Mg52Mc38MG27MC14";
    const auto fixture=[&](int dialect){
        juce::ValueTree root("HachiShifterProject");
        if(dialect>1)root.setProperty("wcsFlagDialect",dialect,nullptr);
        for(const auto* engine:{"WCSNDM.exe","other.exe"}){
            juce::ValueTree t("Track"),c("Clip"),n("Note");
            t.setProperty("id",engine,nullptr);t.setProperty("utauGlobalFlags",legacy,nullptr);
            t.setProperty("pitchAlgorithm","utau",nullptr);t.setProperty("outputEngine","resampler",nullptr);
            t.setProperty("outputResampler",folder.getChildFile(engine).getFullPathName(),nullptr);
            n.setProperty("durationSeconds",1.,nullptr);
            for(const auto* key:{"utauFlags","utauRegionFlags1","utauRegionFlags2","utauRegionFlags3","utauRegionFlags4","nativeWcsFlags"})
                n.setProperty(key,legacy,nullptr);
            for(const auto* key:{"Mt","WCS:Mb","RE:g","DS:DYN","Mg","WCS:Mc"}){
                juce::ValueTree p("FlagCurvePoint");p.setProperty("flag",key,nullptr);
                p.setProperty("value",85.,nullptr);n.addChild(p,-1,nullptr);
            }
            c.addChild(n,-1,nullptr);t.addChild(c,-1,nullptr);root.addChild(t,-1,nullptr);
        }
        juce::MemoryOutputStream bytes;root.writeToStream(bytes);return juce::MemoryBlock(bytes.getMemoryBlock());
    };
    for(int dialect:{1,2,3}){
        ProjectModel m;const auto file=folder.getChildFile(juce::String(dialect)+".hjpx");
        if(!m.loadSerializedState(fixture(dialect),file,error)){std::cerr<<error<<std::endl;return false;}
        auto data=m.snapshot();if(data.tracks.size()!=2)return false;
        const auto expected=dialect==1?juce::String("MO25MT-30MB40NG52NC38MG27MC14"):
            dialect==2?juce::String("Mo25Mt-30Mb40NG52NC38MG27MC14"):legacy;
        std::cout<<"dialect="<<dialect<<std::endl;
        auto& n=data.tracks.at(0).clips.at(0).notes.at(0);
        check("track_note_and_regions",data.tracks[0].utauGlobalFlags==expected&&n.utauFlags==expected
            &&n.utauRegionFlags1==expected&&n.utauRegionFlags2==expected&&n.utauRegionFlags3==expected&&n.utauRegionFlags4==expected);
        check("other_resampler_unchanged",data.tracks[1].utauGlobalFlags==legacy&&data.tracks[1].clips[0].notes[0].utauFlags==legacy);
        check("native_flags_retained",n.nativeWcsFlags==expected);
        if(dialect<3){
            const auto tone=n.wcsTone.at(.5);
            check("legacy_noise_keeps_other_tone_controls",tone[dialect==1?1:7]==25&&tone[dialect==1?5:8]==-30&&tone[dialect==1?6:9]==40&&tone[12]==27&&tone[13]==14);
            check("legacy_noise_not_reinterpreted_as_growl",tone[10]==0&&tone[11]==0);
            const auto ng=flagCurvePointsFor(n,"NG"),nc=flagCurvePointsFor(n,"WCS:NC");
            check("legacy_noise_not_clamped_as_gender",ng.size()==1&&nc.size()==1&&ng[0].value==85&&nc[0].value==85);
        }
        const auto points=flagCurvePointsFor(n,dialect==1?"MT":"Mt");
        check("curve_names_and_ranges",!points.empty()&&points.front().value==85.f&&!flagCurvePointsFor(n,dialect==1?"WCS:MB":"WCS:Mb").empty()
            &&!flagCurvePointsFor(n,"RE:g").empty()&&!flagCurvePointsFor(n,"DS:DYN").empty());
        if(dialect==3){
            check("native_scalar_into_dev_lane",n.wcsTone.at(.5)[7]==25.f&&n.wcsTone.at(.5)[10]==52.f);
            n.wcsTone.set({7,0,true,{{0.,-20.f},{1.,60.f}}});m.replace(data);
        }
        ProjectModel reopened;if(!m.save(file,error)||!reopened.load(file,error))return false;
        const auto saved=reopened.snapshot().tracks[0].clips[0].notes[0];
        check("reopen_no_second_migration",saved.nativeWcsFlags==expected&&saved.utauFlags==expected);
        if(dialect<3)check("mixed_legacy_tone_survives_reopen",saved.wcsTone.at(.5)==n.wcsTone.at(.5)&&flagCurvePointsFor(saved,"NG").at(0).value==85);
        if(dialect==3){
            check("dev_curve_wins",saved.wcsTone.at(.5)[7]==20.f);
            n.wcsTone={};m.replace(data);check("explicit_reset_survives",reopened.loadSerializedState(m.serializeState(file),file,error)
                &&reopened.snapshot().tracks[0].clips[0].notes[0].wcsTone.lanes.empty());
        }
    }
    {
        auto root=projectio::validatedTree(fixture(3));auto note=root.getChild(0).getChild(0).getChild(0);
        for(const auto* flags:{"NG50NC40Mo-18Mg23Mc34MG55MC66","NG50NC40Mo-18Bad123","NG50NC40Mo-18Mc"}){
            note.setProperty("nativeWcsFlags",flags,nullptr);juce::MemoryOutputStream buf;root.writeToStream(buf);
            ProjectModel m;if(!m.loadSerializedState(buf.getMemoryBlock(),folder.getChildFile("mixed.hjpx"),error))return false;
            const auto n=m.snapshot().tracks[0].clips[0].notes[0];const auto values=n.wcsTone.at(.5);
            if(juce::String(flags).endsWith("MC66"))check("new_and_legacy_coexist",values[7]==-18&&values[10]==23&&values[11]==34&&values[12]==55&&values[13]==66);
            else check("unknown_or_truncated_token_not_partially_applied",n.nativeWcsFlags==flags&&n.wcsTone.lanes.empty());
        }
    }
    check("standalone_llsm2_stays_disabled",!parsePitchAlgorithm("llsm2")&&defaultPitchAlgorithm()==PitchAlgorithm::mld5);
    check("psola_speech_distinct_from_wcs",parsePitchAlgorithm("psola")==PitchAlgorithm::psola
        &&parsePitchAlgorithm("speech")==PitchAlgorithm::speech && !wcsPickerChoice(psolaItem) && !wcsPickerChoice(speechItem));
    auto legacyTree=projectio::validatedTree(fixture(3));
    legacyTree.getChild(0).setProperty("pitchAlgorithm","llsm2",nullptr);
    juce::MemoryOutputStream bytes;legacyTree.writeToStream(bytes);ProjectModel model;
    check("legacy_file_reads_as_dev_k2",model.loadSerializedState(bytes.getMemoryBlock(),folder.getChildFile("legacy.hjpx"),error)
          &&model.snapshot().tracks.at(0).pitchAlgorithm==PitchAlgorithm::wcsK2);
    ProjectData data;TrackData t;t.id="track";t.trackType=TrackType::utau;t.pitchAlgorithm=PitchAlgorithm::utau;t.compose=true;
    ClipData clip;clip.id="clip";clip.durationSeconds=clip.sourceDurationSeconds=1;
    NoteData n;n.id="re";n.label="a";n.utauFlags="RE";n.durationSeconds=1;n.utauFlagCurveEnabled=true;
    n.midiNote=n.sourceMidiCenter=60;n.sourcePitchMeasured=true;n.contour={{0,0,0,true},{1,0,0,true}};
    auto other=n;other.id="other";other.utauFlags="K2";other.startSeconds=1;
    clip.notes={n,other};t.clips={clip};data.tracks={t};model.resetDocument(data);
    const std::vector<FlagCurvePoint> points{{0,5},{1,95}};
    check("re_neighbour_isolated",model.setNoteUtauFlagCurve("re","RE:B",points)&&!model.setNoteUtauFlagCurve("other","RE:B",points));
    check("utau_rejects_native_key",!model.setNoteUtauFlagCurve("re","WCS:MO",points));
    std::vector<FlagCurvePoint> dense;for(int i=0;i<=100;++i)dense.push_back({i*.01-.1,float(i%2?20:-20)});
    auto& first=data.tracks[0].clips[0].notes[0];first.utauFlagCurves={{"g",dense},{"HIFI:g",dense},{"RE:B",dense},{"WCS:MO",points}};
    const auto requests=AudioEngine::utauRequestNotesForClip(data,"clip");
    if(requests.empty())return false;
    const auto& curves=requests.front().flagCurves;
    check("transport_preserves_ends",curves.size()==3&&curves[0].first=="g"&&curves[0].second.size()<=64
          &&curves[0].second.front().first==dense.front().timeSeconds&&curves[0].second.back().first==dense.back().timeSeconds);
    check("no_truncation_of_other_protocols_or_model",curves.size()==3&&curves[1].second.size()==101&&curves[2].second.size()==101&&first.utauFlagCurves[0].points.size()==101);
    t.trackType=TrackType::hachi;t.pitchAlgorithm=PitchAlgorithm::wcsHF;t.clips[0].notes={n};data.tracks={t};model.resetDocument(data);
    check("native_lane_write",model.setNoteUtauFlagCurve("re","WCS:MO",points)&&!model.setNoteUtauFlagCurve("re","RE:B",points));
    auto native=model.snapshot().tracks[0];
    const auto request=AudioEngine::diagnosticNativeRequest(native.clips[0],native);
    check("native_request_uses_flag",!request.wcsTone.empty()&&request.wcsTone.front()[1]==5&&request.wcsTone.back()[1]==95);
    native.clips[0].notes[0].wcsTone.set({1,0,true,{{0.,-20.f},{1.,60.f}}});
    const auto authored=AudioEngine::diagnosticNativeRequest(native.clips[0],native);
    check("dev_tone_curve_has_priority",!authored.wcsTone.empty()&&authored.wcsTone.front()[1]==-20&&authored.wcsTone.back()[1]==60);
    for(size_t i=0;i<backend::wcsNames.size();++i)
        check("lane_vocabulary_matches",juce::String(backend::wcsNames[i])==backend::wcsNativeFlagNames[i]);
    return ok;
}
}
