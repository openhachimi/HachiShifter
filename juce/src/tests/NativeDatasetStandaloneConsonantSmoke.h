#pragma once
#include "../CommunityDatasetIO.h"
#include "../NativeContextMaterialViews.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
// Self-owned media only. Known C-only spans remain explicit protected C sources,
// not fabricated CVs, vowels, silence/breath, or source transcription repairs.
inline bool runNativeDatasetStandaloneConsonantSmoke(const juce::File& output)
{
    using IO=CommunityDatasetIO;const auto root=output.getChildFile("standalone-C-"+juce::Uuid().toString());
    if(root.getChildFile("wavs").createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass)
    {ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+name+(pass||error.isEmpty()?juce::String{}:" | "+error)+"\n";};
    const auto wave=[](const juce::File& file)
    {
        auto stream=file.createOutputStream();juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
        juce::AudioBuffer<float> pcm(1,24000);for(int i=0;i<pcm.getNumSamples();++i)pcm.setSample(0,i,float(.05*std::sin(i*.035)));
        return writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples());
    };
    bool waves=true;for(const auto* name:{"orphan","normal","cluster","consecutive"})waves&=wave(root.getChildFile("wavs").getChildFile(juce::String(name)+".wav"));
    check("self_owned_WAV_fixtures",waves);
    const auto csv=root.getChildFile("transcriptions.csv"),dictionary=root.getChildFile("dictionary.json");
    check("self_owned_source_CSV",csv.replaceWithText("name,ph_seq,ph_dur,ph_num\n"
        "orphan,e cl k AP g a,0.120000 0.030000 0.081013 0.040000 0.050000 0.178987,1 1 1 1 2\n"
        "normal,k a,0.040000 0.460000,2\n"
        "cluster,k y a,0.020000 0.030000 0.450000,3\n"
        "consecutive,e k t a,0.100000 0.050000 0.050000 0.300000,1 1 2\n"));
    check("self_owned_declared_inventory",dictionary.replaceWithText(R"({"syllables":{"e":["e"],"a":["a"],"ka":["k","a"],"ka_alias":["k","a"],"ga":["g","a"],"ya":["y","a"],"kya":["k","y","a"],"ta":["t","a"]},"vowels":["e","a"],"consonants":["k","g","y","t"],"special":["SP","AP","EP","GS","cl"]})"));
    std::map<juce::String,juce::String> hashes;hashes[csv.getFullPathName()]=juce::SHA256(csv).toHexString();hashes[dictionary.getFullPathName()]=juce::SHA256(dictionary).toHexString();
    for(const auto* name:{"orphan","normal","cluster","consecutive"})
    {const auto f=root.getChildFile("wavs").getChildFile(juce::String(name)+".wav");hashes[f.getFullPathName()]=juce::SHA256(f).toHexString();}
    IO::Dataset data;IO::Dictionary dict;IO::Report report;
    const bool read=IO::read(root,data,report)&&IO::readDictionary(dictionary,dict,report);
    check("default_strict_read_unchanged",read);
    IO::Options options;options.confirmNucleusAsAlignmentAndConsonant=true;options.specials=IO::Specials::preserveDeclaredEvents;
    std::vector<IO::Selection> selected;
    const bool matched=read&&IO::autoSelections(data,dict,options,selected,report);
    check("declared_orphan_C_has_unique_typed_partition",matched);
    bool orphan=false,normal=false,cluster=false,consecutive=false;
    for(const auto& s:selected)
    {
        if(s.recordingName=="orphan"&&s.firstPhone==2)orphan=s.standaloneConsonant&&s.alias=="k"&&s.phoneCount==1&&s.nucleusOffset==-1;
        if(s.recordingName=="normal")normal=!s.standaloneConsonant&&s.alias=="ka"&&s.phoneCount==2&&s.additionalAliases.contains("ka_alias");
        if(s.recordingName=="cluster")cluster=!s.standaloneConsonant&&s.alias=="kya"&&s.phoneCount==3;
        if(s.recordingName=="consecutive"&&s.firstPhone==1)consecutive=s.standaloneConsonant&&s.alias=="k"&&s.phoneCount==1;
    }
    check("cl_k_AP_is_C_not_invented_ku_or_V",orphan);
    check("ordinary_ka_not_ambiguous_C_plus_a",normal);
    check("declared_multi_C_rule_wins_before_single_C_fallback",cluster);
    check("unmatched_known_C_before_other_C_preserved",consecutive);
    auto unknown=data;unknown.recordings.resize(1);unknown.recordings[0].phones[2].symbol="unknown-phone";
    auto sentinel=selected;const auto oldSize=sentinel.size();
    check("unknown_phone_still_rejected_transactionally",!IO::autoSelections(unknown,dict,options,sentinel,report)&&sentinel.size()==oldSize);
    IO::Plan plan;const bool planned=matched&&IO::planImport(data,dict,selected,options,plan,report);
    check("all_recordings_import_without_dropping_known_C",planned&&plan.audio.size()==4);
    if(!planned){log+=report.errors.joinIntoString("\n");root.getChildFile("verification.txt").replaceWithText(log);return false;}
    bool nativeC=false,ledger=false,raw=false,noConnections=true;juce::String orphanAudioId;
    for(const auto& audio:plan.document.audio)if(audio.sourceAnnotation.getProperty("name",{}).toString()=="orphan")
    {
        orphanAudioId=audio.id;
        for(const auto& row:audio.rows)if(row.name=="k")
        {
            const auto segments=SampleSettings::nativeSegmentsFor(row);
            nativeC=row.pronunciationKind==PronunciationKind::normal&&row.nativeUnpitched&&row.role==NativeSegmentRole::consonant
                &&std::abs(row.regionStartSeconds-.15)<1.e-9&&std::abs(row.regionEndSeconds-.231013)<1.e-9
                &&row.alignmentSeconds==row.regionStartSeconds&&std::abs(row.fixedDurationSeconds-.081013)<1.e-9
                &&segments.size()==1&&segments.front().role==NativeSegmentRole::consonant&&!segments.front().stretchable;
            noConnections&=row.connectedNextRegionId.isEmpty();
            const auto ordinary=audio.sourceAnnotation.getProperty("syllables",{});if(const auto* a=ordinary.getArray())
                for(const auto& s:*a)if(s.getProperty("rowId",{}).toString()==row.materialRegionId)noConnections=false;
        }
        const auto declarations=audio.sourceAnnotation.getProperty("declaredConsonants",{});const auto* cs=declarations.getArray();
        ledger=cs&&cs->size()==1&&(*cs)[0].getProperty("role",{}).toString()=="consonant"
            &&int((*cs)[0].getProperty("firstPhone",-1))==2&&!(*cs)[0].hasProperty("nucleusOffset");
        const auto values=audio.sourceAnnotation.getProperty("phones",{});const auto* phones=values.getArray();
        raw=phones&&phones->size()==6&&(*phones)[2].getProperty("symbol",{}).toString()=="k"
            &&(*phones)[2].getProperty("durationText",{}).toString()=="0.081013"
            &&!(*phones)[2].hasProperty("eventKind"); // raw C not relabelled as AP/SP
    }
    check("native_C_is_complete_protected_unpitched_not_V",nativeC);
    check("typed_C_ledger_has_no_vowel_nucleus",ledger&&noConnections);
    check("raw_consonant_times_and_lexeme_unchanged",raw);
    auto invalid=selected;for(auto& s:invalid)if(s.recordingName=="normal")
    {s.firstPhone=1;s.phoneCount=1;s.alias="a";s.standaloneConsonant=true;s.nucleusOffset=-1;}
    IO::Plan refused;check("explicit_standalone_flag_cannot_reclassify_V_as_C",!IO::planImport(data,dict,invalid,options,refused,report));
    auto fake=plan;
    for(auto& audio:fake.document.audio)if(audio.id==orphanAudioId)
    {
        audio.sourceAnnotation=audio.sourceAnnotation.clone();auto values=audio.sourceAnnotation.getProperty("declaredConsonants",{}).clone();
        if(auto* a=values.getArray())(*a)[0].getDynamicObject()->setProperty("nucleusOffset",0);
        audio.sourceAnnotation.getDynamicObject()->setProperty("declaredConsonants",values);
    }
    NativeContextMaterialViews::Report context;
    check("Context_rejects_fake_V_nucleus_on_typed_C",!NativeContextMaterialViews::append(fake,{},context,error));
    const bool contextReady=NativeContextMaterialViews::append(plan,{},context,error);
    check("Context_accounts_for_C_only_phone_without_fake_silence",contextReady);
    bool blocked=contextReady;
    for(const auto& audio:plan.document.audio)
    {
        const auto name=audio.sourceAnnotation.getProperty("name",{}).toString(),kind=audio.sourceAnnotation.getProperty("viewKind",{}).toString();
        if((name=="orphan"||name=="consecutive")&&(kind=="context"||kind=="bridge")&&!audio.rows.empty())blocked=false;
    }
    check("typed_C_and_AP_block_crossing_VCV_VV_VC",blocked);
    check("typed_C_plan_publishes_without_source_repair",contextReady&&IO::publish(plan,report));
    OttoMaterialIO::Document cold;const bool loaded=OttoMaterialIO::loadDocument(plan.manifest,cold,error);bool coldC=false;
    for(const auto& audio:cold.audio)if(audio.id==orphanAudioId)
        coldC=audio.sourceAnnotation.getProperty("declaredConsonants",{}).isArray()
            &&std::any_of(audio.rows.begin(),audio.rows.end(),[](const auto& r){return r.name=="k"&&r.nativeUnpitched&&r.role==NativeSegmentRole::consonant;});
    check("C_ledger_and_playable_C_survive_cold_codec",loaded&&coldC);
    bool unchanged=true;for(const auto& [path,hash]:hashes)unchanged&=juce::SHA256(juce::File(path)).toHexString()==hash;
    check("all_original_CSV_dictionary_WAV_bytes_unchanged",unchanged);
    const auto written=root.getChildFile("verification.txt").replaceWithText(log);
    std::cout<<"native_dataset_standalone_consonant="<<ok<<"|fixture="<<root.getFullPathName()<<std::endl;
    if(!ok)std::cerr<<log<<std::endl;return ok&&written;
}
}
