#pragma once
#include "../NativeAutoMaterialIndex.h"
#include "../NativeContextMaterialViews.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
// Self-owned wave/CSV/dictionary only. Known generated F0 is NOT represented as
// model inference. No user project, library, source-centre or raw reference edits.
inline bool runNativeMaterialPitchCompatibilitySmoke(const juce::File& output)
{
    namespace A=native_auto_material;using I=NativeAutoMaterialIndex;using IO=CommunityDatasetIO;
    const auto root=output.getChildFile("material-pitch-compatibility-"+juce::Uuid().toString());
    if(root.getChildFile("wavs").createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+name+(pass||error.isEmpty()?juce::String{}:" | "+error)+"\n";error.clear();};
    const auto wave=[](const juce::File& file,double seconds)
    {
        auto stream=file.createOutputStream();juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
        juce::AudioBuffer<float> pcm(1,juce::roundToInt(seconds*48000));
        for(int i=0;i<pcm.getNumSamples();++i)pcm.setSample(0,i,.02f*std::sin(i*.03f));
        return writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples());
    };
    const auto bad=root.getChildFile("wavs/slide.wav"),stable=root.getChildFile("wavs/stable.wav"),phrase=root.getChildFile("wavs/phrase.wav");
    check("owned_wave_fixtures",wave(bad,1)&&wave(stable,1)&&wave(phrase,1.6));
    const auto dictionary=root.getChildFile("dictionary.json"),csv=root.getChildFile("transcriptions.csv");
    check("owned_original_dictionary",dictionary.replaceWithText(R"({"syllables":{"ho":["h","o"]},"vowels":["o"],"consonants":["h"],"special":["SP","AP","EP","GS","cl"]})"));
    check("owned_original_CSV",csv.replaceWithText("name,ph_seq,ph_dur,ph_num,note_seq,note_dur,note_slur\nslide,h o SP,0.1 0.5 0.4,2 1,C8 C5 G8,0.1 0.5 0.4,0 0 0\nstable,h o SP,0.1 0.5 0.4,2 1,C8 A#4 G8,0.1 0.5 0.4,0 0 0\nphrase,h o h o SP,0.1 0.5 0.1 0.5 0.4,2 2 1,C8 A#4 C8 B4 G8,0.1 0.5 0.1 0.5 0.4,0 0 0 0 0\n"));
    IO::Dataset dataset;IO::Dictionary dict;IO::Report imported;IO::Plan importPlan;IO::Options importOptions;
    importOptions.confirmNucleusAsAlignmentAndConsonant=true;importOptions.specials=IO::Specials::preserveDeclaredEvents;
    juce::String importPhase="read";bool published=IO::read(root,dataset,imported);
    if(published){importPhase="dictionary";published=IO::readDictionary(dictionary,dict,imported);}
    if(published){importPhase="plan";published=IO::planImport(dataset,dict,{},importOptions,importPlan,imported);}
    if(published){importPhase="publish";published=IO::publish(importPlan,imported);}
    if(!published)error=importPhase+": "+imported.errors.joinIntoString(" | ");
    check("authoritative_raw_import",published);
    if(!published)
    {
        root.getChildFile("verification.txt").replaceWithText(log);
        std::cerr<<log<<"importPhase="<<importPhase<<" errors="<<imported.errors.joinIntoString(" | ")<<std::endl;return false;
    }
    const auto manifest=root.getChildFile("otto.ini");std::map<juce::String,juce::String> hashes;
    for(const auto& file:{bad,stable,phrase,dictionary,csv,manifest})hashes[file.getFullPathName()]=juce::SHA256(file).toHexString();
    ProjectData project;TrackData track;track.id="score";track.trackType=TrackType::hachi;track.pitchAlgorithm=PitchAlgorithm::nsfHifigan;track.nativeNsfAudio=true;
    ClipData clip;clip.id="score";clip.sourceFile=root.getChildFile("input.ustx");clip.durationSeconds=1;
    NoteData n;n.id="score-ho";n.label="ho";n.startSeconds=.2;n.durationSeconds=.5;n.midiNote=72;clip.notes={n};track.clips={clip};project.tracks={track};
    I::Options legacy;legacy.policy.topKPerPositionAndKind=0;I::Prepared old;
    check("legacy_annotation_only_path",I::prepare(project,"score",{},{{root,UtauMode::classic}},legacy,old,error)&&old.plan.ready
        &&I::resolve(old,error)&&old.choices.size()==1&&old.choices[0].audio==bad);
    const auto reference=[](bool descending,bool isPhrase)
    {
        auto points=std::make_shared<std::vector<NativeSourcePitchPoint>>();const auto duration=isPhrase?1.6:1.;
        for(int i=0;i<=juce::roundToInt(duration/.005);++i)
        {
            const auto t=i*.005;float midi=100;
            if(t>=.1&&t<.6)midi=descending?float(76-16*(t-.1)/.5):(isPhrase?70.f:71.5f);
            else if(isPhrase&&t>=.7&&t<1.2)midi=71.f;
            points->push_back({t,midi,midi,true});
        }
        return std::shared_ptr<const std::vector<NativeSourcePitchPoint>>(points);
    };
    const auto badRef=reference(true,false),stableRef=reference(false,false),phraseRef=reference(false,true);
    const auto signature=[](const std::vector<NativeSourcePitchPoint>& points)
    {
        juce::MemoryOutputStream bytes;for(const auto& p:points){bytes.writeDouble(p.sourceSeconds);bytes.writeFloat(p.midi);bytes.writeFloat(p.withoutVibratoMidi);bytes.writeBool(p.voiced);}
        return juce::SHA256(bytes.getData(),bytes.getDataSize()).toHexString();
    };
    const auto beforeBad=signature(*badRef),beforeStable=signature(*stableRef),beforePhrase=signature(*phraseRef);
    auto enabled=legacy;enabled.useSourcePitchCompatibility=true;
    enabled.verifiedSourcePitch={{bad,hashes.at(bad.getFullPathName()),badRef},{stable,hashes.at(stable.getFullPathName()),stableRef},{phrase,hashes.at(phrase.getFullPathName()),phraseRef}};
    I::Prepared measured;const bool ready=I::prepare(project,"score",{},{{root,UtauMode::classic}},enabled,measured,error);
    check("trusted_measured_compatibility_prefers_stable_real_source",ready&&measured.plan.ready&&I::resolve(measured,error)
        &&measured.choices.size()==1&&measured.choices[0].audio==stable);
    bool badRetained=false,vOnly=true,known=false,noInventedQuality=true;
    for(std::size_t i=0;i<measured.facts.size();++i)
    {
        const auto& e=measured.catalogue.entries[i];const auto& f=measured.facts[i];if(e.alias!="ho")continue;
        if(e.audio==bad)
        {known|=f.metrics.sourcePitchCompatibility&&!f.metrics.unknownMeasuredPitch&&f.metrics.measuredPitchSpreadSemitones&&*f.metrics.measuredPitchSpreadSemitones>10;
         for(const auto& c:measured.candidates)badRetained|=std::find(c.entryIndices.begin(),c.entryIndices.end(),i)!=c.entryIndices.end()&&!c.perNote.front().unsafe;}
        if(e.audio==stable)vOnly&=f.metrics.toneMidi&&std::abs(*f.metrics.toneMidi-71.5)<1.e-6
            &&f.metrics.annotatedPitchSpanSemitones&&*f.metrics.annotatedPitchSpanSemitones==0
            &&f.metrics.measuredPitchSpreadSemitones&&*f.metrics.measuredPitchSpreadSemitones==0;
        noInventedQuality&=!f.metrics.quality&&!f.metrics.stableSeconds;
    }
    check("large_actual_slide_remains_candidate_not_clamped_or_hard_excluded",badRetained&&known);
    check("V_evidence_excludes_leading_C_and_next_declared_note",vOnly);
    check("pitch_compatibility_is_not_invented_acoustic_quality",noInventedQuality);
    auto unknownOptions=legacy;unknownOptions.useSourcePitchCompatibility=true;I::Prepared unknown;
    bool unknownGood=I::prepare(project,"score",{},{{root,UtauMode::classic}},unknownOptions,unknown,error)&&unknown.plan.ready&&I::resolve(unknown,error)&&unknown.choices[0].audio==bad;
    for(const auto& f:unknown.facts)if(f.metrics.sourcePitchCompatibility)unknownGood&=f.metrics.unknownMeasuredPitch&&!f.metrics.measuredPitchSpreadSemitones;
    check("optin_unknown_facts_stay_annotation_only_explicit_unknown",unknownGood);
    auto staleOptions=enabled;staleOptions.verifiedSourcePitch[0].expectedSHA256=juce::String::repeatedString("0",64);I::Prepared stale;
    bool rejected=I::prepare(project,"score",{},{{root,UtauMode::classic}},staleOptions,stale,error);
    for(std::size_t i=0;i<stale.facts.size();++i)if(stale.catalogue.entries[i].audio==bad&&stale.catalogue.entries[i].alias=="ho")
        rejected&=stale.facts[i].metrics.unknownMeasuredPitch&&!stale.facts[i].metrics.measuredPitchSpreadSemitones&&stale.facts[i].metrics.toneMidi&&*stale.facts[i].metrics.toneMidi==72;
    check("stale_fingerprint_cannot_enable_measured_pitch",rejected&&stale.warnings.joinIntoString(" ").contains("Unverified/stale"));
    auto unvoiced=std::make_shared<std::vector<NativeSourcePitchPoint>>(*stableRef);
    for(auto& p:*unvoiced){p.voiced=false;p.midi=p.withoutVibratoMidi=0;}
    auto pool=legacy;pool.useSourcePitchCompatibility=true;pool.restrictToVerifiedSourceFiles=true;
    pool.verifiedSourcePitch={{stable,hashes.at(stable.getFullPathName()),unvoiced}};I::Prepared poolPlan;
    bool filePool=I::prepare(project,"score",{},{{root,UtauMode::classic}},pool,poolPlan,error)&&poolPlan.plan.ready&&I::resolve(poolPlan,error)
        &&poolPlan.choices.size()==1&&poolPlan.choices[0].audio==stable;
    for(const auto& c:poolPlan.candidates)for(const auto ei:c.entryIndices)filePool&=poolPlan.catalogue.entries[ei].audio==stable&&poolPlan.facts[ei].verifiedSourceFileMatched;
    bool uvUnknown=false;for(std::size_t i=0;i<poolPlan.facts.size();++i)if(poolPlan.catalogue.entries[i].audio==stable&&poolPlan.facts[i].metrics.sourcePitchCompatibility)
        uvUnknown|=poolPlan.facts[i].verifiedSourceFileMatched&&poolPlan.facts[i].metrics.unknownMeasuredPitch&&!poolPlan.facts[i].metrics.measuredPitchSpreadSemitones;
    check("explicit_file_pool_excludes_unknown_files_not_verified_UV",filePool&&uvUnknown&&poolPlan.warnings.joinIntoString(" ").contains("Bounded verified-source-file pool"));
    auto chainScore=project;auto second=n;second.id="second-ho";second.startSeconds=.7;second.midiNote=71;
    chainScore.tracks[0].clips[0].notes.push_back(second);chainScore.tracks[0].clips[0].durationSeconds=1.2;I::Prepared chain;
    bool chainGood=I::prepare(chainScore,"score",{},{{root,UtauMode::classic}},enabled,chain,error);bool hasChain=false;
    for(const auto& c:chain.candidates)if(c.kind==A::Kind::Chain&&c.noteCount==2&&chain.catalogue.entries[c.entryIndices[0]].audio==phrase)
    {hasChain=true;chainGood&=c.entryIndices.size()==2&&c.perNote.size()==2&&!c.perNote[0].unknownMeasuredPitch&&!c.perNote[1].unknownMeasuredPitch
        &&std::abs(*c.perNote[0].toneMidi-70)<1.e-6&&std::abs(*c.perNote[1].toneMidi-71)<1.e-6;}
    check("chain_uses_per_note_original_V_domains_without_source_recuts",chainGood&&hasChain);
    A::Metrics natural;natural.durationSeconds=.5;natural.toneMidi=72;
    const auto oldCost=A::metricCost(natural,72,.5);natural.sourcePitchCompatibility=true;natural.unknownMeasuredPitch=false;natural.measuredPitchSpreadSemitones=12;
    check("soft_spread_cost_is_finite_and_configurable",std::isfinite(A::metricCost(natural,72,.5))
        &&std::abs(A::metricCost(natural,72,.5)-oldCost-15)<1.e-8);
    bool same=signature(*badRef)==beforeBad&&signature(*stableRef)==beforeStable&&signature(*phraseRef)==beforePhrase;
    for(const auto& [path,sha]:hashes)same&=juce::SHA256(juce::File(path)).toHexString()==sha;
    check("raw_refs_source_files_and_score_unchanged",same&&project.tracks[0].clips[0].notes[0].midiNote==72
        &&project.tracks[0].clips[0].notes[0].startSeconds==.2&&project.tracks[0].clips[0].notes[0].durationSeconds==.5);
    const auto written=root.getChildFile("verification.txt").replaceWithText(log);
    std::cout<<"native_material_pitch_compatibility="<<ok<<"|fixture="<<root.getFullPathName()<<std::endl;if(!ok)std::cerr<<log<<std::endl;
    return ok&&written;
}
}
