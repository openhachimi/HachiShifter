#pragma once
#include "../CommunityDatasetIO.h"
#include "../NativeContextMaterialViews.h"
#include "../NativeDatasetAnnotation.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
// All media/CSV/dictionary fixtures are self-owned under output. No user bank,
// USTX, source-audio repair, acoustic analysis or render backend is accessed.
inline bool runNativeDatasetPhysicalProjectionSmoke(const juce::File& output)
{
    using IO=CommunityDatasetIO;using V=NativeContextMaterialViews;
    const auto root=output.getChildFile("physical-projection-"+juce::Uuid().toString());
    if(root.getChildFile("wavs").createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass)
    {ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+name+(pass||error.isEmpty()?juce::String{}:" | "+error)+"\n";};
    const auto wave=[](const juce::File& file)
    {
        auto stream=file.createOutputStream();juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
        juce::AudioBuffer<float> pcm(1,19200);
        for(int i=0;i<pcm.getNumSamples();++i)pcm.setSample(0,i,float(.05*std::sin(i*.03)));
        return writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples());
    };
    const auto sp=root.getChildFile("wavs/tail_sp.wav"),vowel=root.getChildFile("wavs/tail_v.wav"),zero=root.getChildFile("wavs/zero_events.wav");
    check("owned_400ms_WAVs",wave(sp)&&wave(vowel)&&wave(zero));
    const auto csv=root.getChildFile("transcriptions.csv"),dictionary=root.getChildFile("dictionary.json");
    const juce::String text="name,ph_seq,ph_dur,ph_num\r\n"
        "tail_sp,k a SP,0.040000 0.260000 0.103000,2 1\r\n"
        "tail_v,e g a,0.120000 0.050000 0.235000,1 2\r\n"
        "zero_events,e AP g a SP,0.120000 0 0.050000 0.235000 0,1 1 2 1\r\n";
    check("owned_raw_CSV",csv.replaceWithText(text));
    check("owned_dictionary",dictionary.replaceWithText(R"({"syllables":{"ka":["k","a"],"e":["e"],"ga":["g","a"]},"vowels":["e","a"],"consonants":["k","g"],"special":["SP","AP","EP","GS","cl"]})"));
    std::map<juce::String,juce::String> hashes;
    for(const auto& file:{sp,vowel,zero,csv,dictionary})hashes[file.getFullPathName()]=juce::SHA256(file).toHexString();
    juce::MemoryBlock csvBytes,dictBytes;csv.loadFileAsData(csvBytes);dictionary.loadFileAsData(dictBytes);
    IO::Report report;IO::Dataset strict;strict.root=root.getChildFile("strict-output-sentinel");
    check("old_read_API_remains_strict_and_transactional",!IO::read(root,strict,report)
        &&strict.root==root.getChildFile("strict-output-sentinel")&&report.errors.joinIntoString(" ").contains("exceeds physical audio end"));
    IO::Dataset data;
    const bool read=IO::read(root,data,report,{},IO::SourceEndPolicy::retainRawProjectPlayback,.010);
    check("explicit_10ms_policy_retains_all_recordings",read&&data.recordings.size()==3&&!report.warnings.isEmpty());
    bool raw=read;
    for(const auto& r:data.recordings)
    {
        raw&=std::abs(r.physicalDuration-.4)<1.e-12&&r.phones.back().end>r.physicalDuration;
        if(r.name=="tail_sp")raw&=r.phones.back().durationText=="0.103000"&&std::abs(r.phones.back().end-.403)<1.e-12;
        if(r.name=="tail_v")raw&=r.phones.back().durationText=="0.235000"&&std::abs(r.phones.back().end-.405)<1.e-12;
        if(r.name=="zero_events")raw&=r.phones.size()==5&&r.phones[1].durationText=="0"&&r.phones[1].start==r.phones[1].end
            &&r.phones.back().durationText=="0"&&r.phones.back().start==r.phones.back().end;
    }
    check("raw_phone_times_and_duration_lexemes_never_clamped",raw);
    check("exact_CSV_snapshot_bytes_retained",read&&data.sourceFiles.size()==1&&data.sourceFiles[0].bytes==csvBytes);
    IO::Dictionary dict;check("read_declared_dictionary",IO::readDictionary(dictionary,dict,report));
    IO::Options options;options.confirmNucleusAsAlignmentAndConsonant=true;options.specials=IO::Specials::preserveDeclaredEvents;
    IO::Plan plan;const bool planned=read&&IO::planImport(data,dict,{},options,plan,report);
    check("optin_plan_playback_projection",planned&&plan.ready);
    if(!planned)
    {log+=report.errors.joinIntoString("\n");root.getChildFile("verification.txt").replaceWithText(log);return false;}
    bool bounded=true,approved=true,rawMetadata=true,baseProof=false;
    juce::String vowelAudioId;
    for(const auto& audio:plan.document.audio)
    {
        const auto& truth=audio.sourceAnnotation;
        const auto name=truth.getProperty("name",{}).toString();
        NativeDatasetAnnotation::PhysicalEndProjection proof;
        approved&=NativeDatasetAnnotation::physicalEndProjection(truth,proof,error,.4)&&proof.active;
        rawMetadata&=truth.getProperty("audioSHA",{}).toString()==hashes.at(root.getChildFile(audio.relativePath).getFullPathName());
        for(const auto& row:audio.rows)bounded&=row.regionEndSeconds<=.4+1.e-12&&row.regionEndSeconds>row.regionStartSeconds;
        if(name=="tail_v")
        {
            vowelAudioId=audio.id;const auto values=truth.getProperty("phones",{});const auto* phones=values.getArray();
            rawMetadata&=phones&&phones->size()==3&&(*phones)[2].getProperty("durationText",{}).toString()=="0.235000"
                &&std::abs(double((*phones)[2].getProperty("end",{}))-.405)<1.e-12;
            for(const auto& row:audio.rows)if(row.name=="ga")
            {
                bounded&=std::abs(row.regionStartSeconds-.12)<1.e-12&&std::abs(row.alignmentSeconds-.17)<1.e-12
                    &&std::abs(row.fixedDurationSeconds-.05)<1.e-12&&std::abs(row.regionEndSeconds-.4)<1.e-12;
                baseProof=V::validateBaseRowEvidence(row,truth,plan.document.sourceProvenance,error);
                auto noPolicy=truth.clone();noPolicy.getDynamicObject()->removeProperty("playbackProjection");
                check("row_raw_mismatch_without_explicit_policy_rejected",!V::validateBaseRowEvidence(row,noPolicy,plan.document.sourceProvenance,error));
                auto noRows=truth.clone();auto approval=noRows.getProperty("playbackProjection",{}).clone();
                approval.getDynamicObject()->setProperty("rows",juce::Array<juce::var>{});noRows.getDynamicObject()->setProperty("playbackProjection",approval);
                check("missing_exact_projected_row_approval_rejected",!V::validateBaseRowEvidence(row,noRows,plan.document.sourceProvenance,error));
            }
        }
    }
    check("native_rows_bounded_and_P_C_start_unchanged",bounded);
    check("explicit_projection_metadata_binds_policy_bounds_and_SHA",approved&&rawMetadata);
    check("base_context_evidence_accepts_only_approved_playback_end",baseProof);
    const auto files=plan.document.sourceProvenance.getProperty("csvFiles",{});const auto* snapshots=files.getArray();
    check("document_retains_original_CSV_and_dictionary_bytes",snapshots&&snapshots->size()==1
        &&(*snapshots)[0].getProperty("base64",{}).toString()==juce::Base64::toBase64(csvBytes.getData(),csvBytes.getSize())
        &&plan.document.sourceProvenance.getProperty("dictionary",{}).getProperty("base64",{}).toString()
            ==juce::Base64::toBase64(dictBytes.getData(),dictBytes.getSize()));
    const auto rejectMetadata=[&](const char* name,const char* key,const juce::var& value)
    {
        auto bad=plan;
        for(auto& audio:bad.document.audio)if(audio.id==vowelAudioId)
        {
            audio.sourceAnnotation=audio.sourceAnnotation.clone();auto p=audio.sourceAnnotation.getProperty("playbackProjection",{}).clone();
            p.getDynamicObject()->setProperty(key,value);audio.sourceAnnotation.getDynamicObject()->setProperty("playbackProjection",p);
        }
        V::Report context;check(name,!V::append(bad,{},context,error));
    };
    rejectMetadata("unknown_projection_policy_rejected","policy","accept-anything");
    rejectMetadata("metadata_cannot_expand_projection_over_10ms","maximumOverrunSeconds",.020);
    rejectMetadata("wrong_tail_phone_index_rejected","tailPhoneIndex",0);
    rejectMetadata("wrong_projection_audio_SHA_rejected","audioSHA",juce::String::repeatedString("0",64));
    auto wrongPhysical=plan;
    for(auto& audio:wrongPhysical.document.audio)if(audio.id==vowelAudioId)
    {
        audio.sourceAnnotation=audio.sourceAnnotation.clone();audio.sourceAnnotation.getDynamicObject()->setProperty("physicalDuration",.399);
        auto p=audio.sourceAnnotation.getProperty("playbackProjection",{}).clone();p.getDynamicObject()->setProperty("physicalEndSeconds",.399);
        auto rows=p.getProperty("rows",{}).clone();if(auto* a=rows.getArray())for(auto& r:*a)r.getDynamicObject()->setProperty("playbackEndSeconds",.399);
        p.getDynamicObject()->setProperty("rows",rows);audio.sourceAnnotation.getDynamicObject()->setProperty("playbackProjection",p);
    }
    V::Report rejectedContext;check("physical_duration_must_match_real_read_snapshot",!V::append(wrongPhysical,{},rejectedContext,error));
    V::Report context;const bool contextReady=V::append(plan,{},context,error);
    check("context_views_accept_explicit_end_projection",contextReady);
    bool body=false,vcv=false,vc=false,noZeroBridge=true;
    for(const auto& audio:plan.document.audio)
    {
        const auto name=audio.sourceAnnotation.getProperty("name",{}).toString();
        const auto kind=audio.sourceAnnotation.getProperty("viewKind",{}).toString();
        for(const auto& row:audio.rows)
        {
            bounded&=row.regionEndSeconds<=.4+1.e-12;
            if(name=="tail_v"&&kind=="vowelBody")body|=std::abs(row.regionEndSeconds-.4)<1.e-12&&std::abs(row.alignmentSeconds-.17)<1.e-12;
            if(name=="tail_v"&&kind=="context")vcv|=std::abs(row.regionEndSeconds-.4)<1.e-12&&std::abs(row.alignmentSeconds-.17)<1.e-12;
            if(name=="tail_v"&&kind=="bridge")vc|=row.nativeTransition&&std::abs(row.regionEndSeconds-.17)<1.e-12
                &&std::abs(row.nativeTransition->boundarySourceSeconds-.12)<1.e-12;
        }
        if(name=="zero_events"&&(kind=="context"||kind=="bridge")&&!audio.rows.empty())noZeroBridge=false;
    }
    check("VCV_and_vowel_body_use_approved_native_end",contextReady&&body&&vcv&&bounded);
    check("VC_middle_and_full_consonant_end_not_retimed",contextReady&&vc);
    check("zero_event_barrier_never_gets_context_or_bridge",contextReady&&noZeroBridge);
    check("projection_plan_publishes_without_source_rewrite",contextReady&&IO::publish(plan,report));
    OttoMaterialIO::Document cold;check("cold_load_preserves_projection_source_facts",OttoMaterialIO::loadDocument(plan.manifest,cold,error));
    bool coldFacts=false;
    for(const auto& audio:cold.audio)if(audio.sourceAnnotation.getProperty("name",{}).toString()=="zero_events")
    {
        const auto values=audio.sourceAnnotation.getProperty("phones",{});const auto* phones=values.getArray();
        coldFacts|=phones&&phones->size()==5&&(*phones)[1].getProperty("durationText",{}).toString()=="0"
            &&(*phones)[4].getProperty("durationText",{}).toString()=="0"
            &&std::abs(double((*phones)[3].getProperty("end",{}))-.405)<1.e-12
            &&audio.sourceAnnotation.hasProperty("playbackProjection");
    }
    check("zero_events_and_unclamped_raw_end_survive_save_load",coldFacts);
    const auto invalid=root.getChildFile("invalid");invalid.getChildFile("wavs").createDirectory();
    check("owned_invalid_case_audio",wave(invalid.getChildFile("wavs/bad.wav")));
    const auto rejectedRead=[&](const char* name,const juce::String& phones,const juce::String& durations)
    {
        const auto file=invalid.getChildFile("transcriptions.csv");file.replaceWithText("name,ph_seq,ph_dur\nbad,"+phones+","+durations+"\n");
        IO::Dataset bad;IO::Report result;
        check(name,!IO::read(invalid,bad,result,{},IO::SourceEndPolicy::retainRawProjectPlayback,.010)&&!result.errors.isEmpty());
    };
    rejectedRead("more_than_10ms_overrun_stays_rejected","e g a","0.120 0.050 0.241");
    rejectedRead("multiple_positive_phones_beyond_EOF_rejected","e a SP","0.120 0.283 0.001");
    rejectedRead("vowel_nucleus_outside_real_PCM_rejected","g a","0.400 0.005");
    rejectedRead("unknown_bad_numeric_field_stays_strict","e g a","0.120 0.050 NaN");
    IO::Dataset badPolicy;check("caller_cannot_request_more_than_10ms",!IO::read(root,badPolicy,report,{},IO::SourceEndPolicy::retainRawProjectPlayback,.011));
    bool unchanged=true;for(const auto& [path,hash]:hashes)unchanged&=juce::SHA256(juce::File(path)).toHexString()==hash;
    check("original_WAV_CSV_dictionary_bytes_unchanged",unchanged);
    const auto written=root.getChildFile("verification.txt").replaceWithText(log);
    std::cout<<"native_dataset_physical_projection="<<ok<<"|fixture="<<root.getFullPathName()<<std::endl;
    if(!ok)std::cerr<<log<<std::endl;return ok&&written;
}
}
