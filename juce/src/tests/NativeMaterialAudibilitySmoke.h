#pragma once
#include "../NativeMaterialAudibilityCache.h"
#include "../NativeAutoMaterialPlan.h"
#include "../NativeAutoMaterialIndex.h"
#include "../CommunityDatasetIO.h"
#include <iostream>
namespace hachi
{
inline bool runNativeMaterialAudibilitySmoke(const juce::File& output)
{
    if(output.createDirectory().failed())return false;bool ok=true;juce::String log;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    NativeMaterialRmsProfile sound;sound.durationSeconds=.5;sound.rms.assign(100,.1f);
    const auto audible=nativeMaterialBodyEvidence(sound,0,.5);
    check("ordinary_energy_is_qualified_without_any_F0_input",audible.known&&!audible.hardRejected&&audible.activeFraction>.999&&audible.stableSeconds>.49);
    auto quiet=sound;std::fill(quiet.rms.begin(),quiet.rms.end(),.00001f);
    const auto whisper=nativeMaterialBodyEvidence(quiet,0,.5);
    check("quiet_unvoiced_speech_not_mistaken_for_silence",whisper.known&&!whisper.hardRejected&&whisper.activeFraction>.999);
    auto click=quiet;click.rms[30]=.1f;
    check("isolated_click_cannot_turn_real_whisper_into_hard_unsafe",!nativeMaterialBodyEvidence(click,0,.5).hardRejected);
    auto edge=quiet;edge.rms.assign(100,0.f);edge.rms[0]=.1f;
    check("coarse_boundary_bins_conservatively_keep_not_fabricate_absence",!nativeMaterialBodyEvidence(edge,.004,.024).hardRejected);
    auto silent=sound;std::fill(silent.rms.begin(),silent.rms.end(),0.f);
    check("actual_digital_silent_vowel_is_hard_excluded",nativeMaterialBodyEvidence(silent,0,.5).hardRejected);
    auto tail=silent;for(int i=30;i<90;++i)tail.rms[std::size_t(i)]=.1f;
    const auto body=nativeMaterialBodyEvidence(tail,0,.5);
    check("edge_quiet_not_counted_as_usable_body",body.known&&!body.hardRejected&&std::abs(body.activeSeconds-.3)<1.e-6&&body.leadingQuietSeconds>.149&&body.trailingQuietSeconds>.049);
    check("source_window_crop_is_not_entire_file_duration",nativeMaterialBodyEvidence(tail,.15,.45).activeFraction>.999);
    check("missing_domain_not_fabricated_good_or_bad",!nativeMaterialBodyEvidence(sound,.3,.8).known);
    check("short_consonant_closure_not_rejected_by_vowel_minimum",!nativeMaterialBodyEvidence(silent,0,.01).hardRejected);
    const auto shortCost=nativeMaterialEffectiveLengthCost(.10,.2,1),longCost=nativeMaterialEffectiveLengthCost(.4,.2,1);
    check("equal_log_shortage_penalty_is_three_times_excess",std::abs(shortCost/longCost-3.)<1.e-8);
    namespace A=native_auto_material;A::Metrics bad;bad.durationSeconds=.5;bad.toneMidi=60;bad.unsafe=true;
    A::ScoreNote n;n.id="score";n.label="a";n.midi=60;n.durationSeconds=.5;
    A::Candidate c;c.id="bad";c.firstNote=0;c.entryIndices={0};c.perNote={bad};A::Options options;options.allOrNone=false;
    const auto plan=A::plan({n},{c},{},1,options);
    check("coverage_fallback_never_revives_hard_unsafe",plan.steps.empty()&&!plan.uncovered.empty());
    A::Metrics low=bad;low.unsafe=false;low.audibleBody=body;low.usableSourceSeconds=.3;low.sourceElasticSeconds=.5;low.targetElasticSeconds=.5;
    auto strong=low;strong.audibleBody=audible;
    const auto lowRank=A::metricRecommendation(low,60,.5),strongRank=A::metricRecommendation(strong,64,.5);
    check("qualified_body_tier_cannot_be_bought_by_better_tone_fit",A::recommendationLess(strongRank,lowRank,true));
    // Actual WAV/cache proof, not just metadata vectors.
    const auto file=output.getChildFile("quiet-voice.wav");auto stream=file.createOutputStream();juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,24,{},0):nullptr);
    juce::AudioBuffer<float> pcm(1,24000);for(int i=0;i<24000;++i)pcm.setSample(0,i,float(.0001*std::sin(i*.173)));
    const auto written=writer&&writer->writeFromAudioSampleBuffer(pcm,0,24000);writer.reset();juce::String error;
    const auto sha=juce::SHA256(file).toHexString();const auto first=nativeMaterialRmsProfileFor(file,sha,error),second=nativeMaterialRmsProfileFor(file,sha,error);
    check("full_SHA_cache_shared_and_quiet_actual_PCM_retained",written&&first&&first==second&&!nativeMaterialBodyEvidence(*first,0,.5).hardRejected);
    check("wrong_source_SHA_never_publishes_measured_profile",!nativeMaterialRmsProfileFor(file,juce::String::repeatedString("0",64),error));
    A::Metrics rightMetric;rightMetric.durationSeconds=.2;rightMetric.toneMidi=60;rightMetric.quality=1;
    auto noisy=rightMetric;noisy.quality=0.;auto clear=rightMetric;clear.toneMidi=100;
    const auto noisyRank=A::bridgeSelectionRank(noisy,rightMetric,60,60,.08,.2,options);
    const auto clearRank=A::bridgeSelectionRank(clear,rightMetric,60,60,.08,.2,options);
    check("bridge_quality_precedes_bounded_overrun_for_fixed_endpoints",A::bridgeSelectionLess(clearRank,true,100,"clear",noisyRank,false,1,"noisy",options));
    check("bridge_scalar_pitch_cannot_hide_worse_material_tier",A::bridgeSelectionLess(clearRank,false,100,"clear",noisyRank,false,1,"noisy",options));
    const auto bank=output.getChildFile("bank");bank.getChildFile("wavs").createDirectory();
    const auto recording=[&](const char* name,bool silent)
    {
        const auto f=bank.getChildFile("wavs").getChildFile(juce::String(name)+".wav");auto s=f.createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> w(s?format.createWriterFor(s.release(),48000,1,16,{},0):nullptr);
        juce::AudioBuffer<float> audio(1,24000);audio.clear();
        if(!silent)for(int i=0;i<audio.getNumSamples();++i)audio.setSample(0,i,float(.05*std::sin(i*.05)));
        return w&&w->writeFromAudioSampleBuffer(audio,0,audio.getNumSamples());
    };
    check("integration_real_source_wavs",recording("good",false)&&recording("silent",true));
    const auto dictFile=bank.getChildFile("dictionary.json");
    dictFile.replaceWithText(R"({"syllables":{"a":["a"]},"vowels":["a"],"consonants":[],"special":["SP","AP","EP","GS","cl"]})");
    bank.getChildFile("transcriptions.csv").replaceWithText("name,ph_seq,ph_dur,ph_num,note_seq,note_dur,note_slur\ngood,a,0.5,1,C4,0.5,0\nsilent,a,0.5,1,C4,0.5,0\n");
    CommunityDatasetIO::Dataset ds;CommunityDatasetIO::Dictionary dictionary;CommunityDatasetIO::Report r;CommunityDatasetIO::Plan imported;CommunityDatasetIO::Options io;
    io.confirmNucleusAsAlignmentAndConsonant=true;io.specials=CommunityDatasetIO::Specials::preserveDeclaredEvents;
    const bool published=CommunityDatasetIO::read(bank,ds,r)&&CommunityDatasetIO::readDictionary(dictFile,dictionary,r)
        &&CommunityDatasetIO::planImport(ds,dictionary,{},io,imported,r)&&CommunityDatasetIO::publish(imported,r);
    check("integration_authoritative_native_catalog",published);
    if(!published){const auto why=r.errors.joinIntoString(" | ");log+=why+"\n";std::cout<<why<<std::endl;}
    if(published)
    {
        ProjectData score;TrackData t;t.id="track";t.trackType=TrackType::hachi;t.pitchAlgorithm=PitchAlgorithm::mld5;t.nativeNsfAudio=true;
        ClipData clip;clip.id="score";clip.durationSeconds=.3;NoteData note;note.id="note";note.label="a";note.durationSeconds=.3;note.midiNote=60;clip.notes={note};t.clips={clip};score.tracks={t};
        NativeAutoMaterialIndex::Options opt;opt.useAudibleMaterialQualification=true;opt.policy.topKPerPositionAndKind=0;opt.policy.allOrNone=false;
        NativeAutoMaterialIndex::Prepared selected;const bool ready=NativeAutoMaterialIndex::prepare(score,t.id,{},{{bank,UtauMode::classic}},opt,selected,error);
        check("integration_index_uses_pcm_qualification",ready&&!selected.plan.steps.empty());
        bool badSeen=false,badSelected=false;for(std::size_t i=0;i<selected.facts.size();++i)if(selected.catalogue.entries[i].audio.getFileNameWithoutExtension()=="silent")badSeen|=selected.facts[i].metrics.unsafe;
        for(const auto& step:selected.plan.steps)for(const auto i:step.entryIndices)badSelected|=selected.catalogue.entries[i].audio.getFileNameWithoutExtension()=="silent";
        check("silent_row_hard_rejection_survives_candidate_aliases",ready&&badSeen&&!badSelected);
        NativeAutoMaterialIndex::Prepared requery;const bool retarget=ready&&NativeAutoMaterialIndex::retarget(selected,score,t.id,{},opt,requery,error);
        check("retarget_retains_full_pcm_identity_and_qualified_choice",retarget&&!requery.plan.steps.empty()
            &&requery.facts[requery.plan.steps.front().entryIndices.front()].pcmSourceSHA.length()==64);
        // Replace only this self-owned fixture after preparation. Keep its length
        // and timestamp to prove that source-byte identity, not mtime, rejects it.
        const auto good=bank.getChildFile("wavs/good.wav");const auto mtime=good.getLastModificationTime();recording("good",true);good.setLastModificationTime(mtime);error.clear();
        check("selected_resolve_rejects_same_length_changed_pcm_bytes",retarget&&!NativeAutoMaterialIndex::resolve(requery,error));
    }
    output.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
