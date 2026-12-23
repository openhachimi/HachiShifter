#pragma once
#include "../OttoMaterialIO.h"
#include "../NativeDatasetAnnotation.h"
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>
#include <algorithm>
#include <limits>

namespace hachi
{
// Pure merge/codec fixtures, no external media, worker/NN, or user manifests.
inline bool runOttoMaterialBatchSmoke(const juce::File& output)
{
    using IO=OttoMaterialIO;using juce::String;using juce::var;
    const auto root=output.getChildFile("otto-batch-"+juce::Uuid().toString());if(root.createDirectory().failed())return false;
    const auto manifest=root.getChildFile("otto.ini");bool ok=true;String log,error;
    const auto check=[&](const char* name,bool pass)
    {ok&=pass;log+=String(pass?"PASS ":"FAIL ")+name+(pass||error.isEmpty()?String{}:" | "+error)+"\n";};
    const auto object=[](){return var(new juce::DynamicObject());};
    const auto put=[](var& o,const char* k,const var& value){o.getDynamicObject()->setProperty(k,value);};
    const auto metadata=[&](const char* name)
    {auto m=object();put(m,"schema","hachi.ds-source.v1");put(m,"name",name);return m;};
    const auto row=[](const char* audioId,const char* id,const char* alias)
    {
        SampleRegionSetting r;r.materialAudioId=audioId;r.materialRegionId=id;r.name=alias;
        r.regionEndSeconds=.3;r.alignmentSeconds=.04;r.fixedDurationSeconds=.04;r.role=NativeSegmentRole::vowel;return r;
    };
    IO::Document original;original.sourceProvenance=object();put(original.sourceProvenance,"schema","hachi.ds-provenance.v1");
    put(original.sourceProvenance,"archive",String::repeatedString("original-source-bytes;",512));
    original.fingerprint.append("observed",8);original.existed=true;
    auto retained=metadata("existing");put(retained,"sentinel","immutable-source-truth");
    original.audio.push_back({"a_existing","existing.wav",{row("a_existing","p_existing","ka")},retained});
    check("valid_original_with_observed_fingerprint",IO::validate(original,error));
    auto update=row("","","ka");update.regionEndSeconds=.35; // old unique-name row-ID recovery must remain
    auto second=row("a_second","p_second","re");auto secondMeta=metadata("second");put(secondMeta,"sentinel","new-source-truth");
    auto c=row("a_C","p_C","k");c.regionStartSeconds=c.alignmentSeconds=.05;c.regionEndSeconds=.15;c.fixedDurationSeconds=.10;
    c.nativeUnpitched=true;c.role=NativeSegmentRole::consonant;
    NativeSegment segment;segment.id="C";segment.alias="k";segment.role=NativeSegmentRole::consonant;
    segment.sourceStartSeconds=.05;segment.sourceEndSeconds=.15;segment.alignmentSeconds=.05;segment.stretchable=false;c.segments={segment};
    auto cMeta=metadata("C-only");put(cMeta,"physicalDuration",.2);put(cMeta,"audioSHA",String::repeatedString("0",64));
    juce::Array<var> cPhones;
    const char* symbols[]{"SP","k","SP"};const double cuts[]{0.,.05,.15,.2};
    for(int i=0;i<3;++i){auto p=object();put(p,"symbol",symbols[i]);put(p,"start",cuts[i]);put(p,"end",cuts[i+1]);put(p,"durationText",String(cuts[i+1]-cuts[i],6));cPhones.add(p);}
    put(cMeta,"phones",cPhones);put(cMeta,"syllables",juce::Array<var>{});
    auto declaration=object();put(declaration,"rowId","p_C");put(declaration,"alias","k");
    put(declaration,"firstPhone",1);put(declaration,"phoneCount",1);put(declaration,"role","consonant");put(cMeta,"declaredConsonants",juce::Array<var>{declaration});
    auto tail=row("a_tail","p_tail","a");tail.regionEndSeconds=.2;tail.alignmentSeconds=tail.fixedDurationSeconds=0;
    auto tailMeta=metadata("projected-tail");const auto sha=String::repeatedString("0",64);put(tailMeta,"audioSHA",sha);put(tailMeta,"physicalDuration",.2);
    auto phone=object();put(phone,"symbol","a");put(phone,"start",0.);put(phone,"end",.205);put(phone,"durationText","0.205000");put(tailMeta,"phones",juce::Array<var>{phone});
    auto projection=object();put(projection,"schema","hachi.ds-physical-end.v1");put(projection,"policy","retainRawProjectPlayback");
    put(projection,"maximumOverrunSeconds",.010);put(projection,"rawEndSeconds",.205);put(projection,"physicalEndSeconds",.2);
    put(projection,"tailPhoneIndex",0);put(projection,"audioSHA",sha);
    auto approval=object();put(approval,"rowId","p_tail");put(approval,"firstPhone",0);put(approval,"phoneCount",1);
    put(approval,"rawEndSeconds",.205);put(approval,"playbackEndSeconds",.2);put(approval,"risk","physical_end_projection");
    put(projection,"rows",juce::Array<var>{approval});put(tailMeta,"playbackProjection",projection);
    const std::vector<IO::AudioReplacement> requests{{root.getChildFile("existing.wav"),{update},"",std::nullopt},
        {root.getChildFile("second.wav"),{second},"a_second",secondMeta},
        {root.getChildFile("C.wav"),{c},"a_C",cMeta},{root.getChildFile("tail.wav"),{tail},"a_tail",tailMeta}};
    auto sequential=original,batch=original;
    bool reference=true;const auto t0=juce::Time::getMillisecondCounterHiRes();
    for(const auto& r:requests)
    {
        if(!IO::replaceAudio(sequential,manifest,r.audio,r.rows,error,r.audioId)){reference=false;break;}
        if(r.sourceAnnotation)for(auto& a:sequential.audio)if(a.id==r.audioId)a.sourceAnnotation=r.sourceAnnotation->clone();
    }
    const auto t1=juce::Time::getMillisecondCounterHiRes();const bool merged=IO::replaceAudios(batch,manifest,requests,error);
    const auto t2=juce::Time::getMillisecondCounterHiRes();
    log+="TIMING_ONLY sequentialMs="+String(t1-t0,3)+" batchMs="+String(t2-t1,3)+"\n";
    String a,b;const auto encoded=[&](const IO::Document& d,String& text){return IO::encode(d,text,error);};
    check("batch_output_equals_sequential_shared_single_merge",reference&&merged&&encoded(sequential,a)&&encoded(batch,b)&&a==b);
    check("fingerprint_existed_and_root_archive_unchanged",batch.fingerprint==original.fingerprint&&batch.existed==original.existed
        &&batch.sourceProvenance.getProperty("archive",{}).toString()==original.sourceProvenance.getProperty("archive",{}).toString());
    check("single_editor_keeps_source_truth_and_recovers_exact_row_ID",!batch.audio.empty()&&!batch.audio.front().rows.empty()&&batch.audio.front().rows.front().materialRegionId=="p_existing"
        &&batch.audio.front().sourceAnnotation.getProperty("sentinel",{}).toString()=="immutable-source-truth");
    IO::Document cold;const bool loaded=IO::decode(b,cold,error);bool coldC=false,coldProjection=false;
    for(const auto& audio:cold.audio)
    {
        if(audio.id=="a_C")coldC=audio.rows.size()==1&&audio.rows[0].nativeUnpitched&&audio.rows[0].role==NativeSegmentRole::consonant
            &&audio.sourceAnnotation.getProperty("declaredConsonants",{}).isArray();
        if(audio.id=="a_tail")coldProjection=audio.rows.size()==1&&audio.sourceAnnotation.getProperty("playbackProjection",{}).getProperty("policy",{}).toString()=="retainRawProjectPlayback"
            &&std::abs(audio.rows[0].regionEndSeconds-.2)<1.e-12;
    }
    check("owned_C_and_projection_rows_survive_full_codec",loaded&&coldC&&coldProjection);
    // Invalid batches must not publish even their valid prefix or alter tokens.
    const auto rollback=[&](const char* name,const std::vector<IO::AudioReplacement>& changes,const std::vector<String>& removals=std::vector<String>{})
    {
        auto target=batch;String before,after;const bool baseline=encoded(target,before);const auto fp=target.fingerprint;
        const bool rejected=!IO::replaceAudios(target,manifest,changes,error,removals);const auto reason=error;
        check(name,baseline&&rejected&&reason.isNotEmpty()&&encoded(target,after)&&before==after&&target.fingerprint==fp&&target.existed==batch.existed);
    };
    auto invalid=second;invalid.regionEndSeconds=std::numeric_limits<double>::quiet_NaN();
    rollback("invalid_suffix_rolls_back_valid_prefix",{{root.getChildFile("existing.wav"),{update},"a_existing",std::nullopt},
        {root.getChildFile("second.wav"),{invalid},"a_second",std::nullopt}});
    auto duplicate=second;rollback("duplicate_audio_targets_are_not_hidden_by_last_write",{{root.getChildFile("second.wav"),{second},"a_second",std::nullopt},
        {root.getChildFile("second.wav"),{duplicate},"a_second",std::nullopt}});
    auto badMetadata=metadata("bad");put(badMetadata,"schema","not-a-source-schema");
    rollback("source_metadata_schema_checks_not_removed",{{root.getChildFile("second.wav"),{second},"a_second",badMetadata}});
    rollback("stable_audio_ID_cannot_move_to_another_path",{{root.getChildFile("different.wav"),{second},"a_second",std::nullopt}});
    auto cycle=second;cycle.connectedNextRegionId=cycle.materialRegionId;
    rollback("source_connection_cycle_checks_not_removed",{{root.getChildFile("second.wav"),{cycle},"a_second",std::nullopt}});
    rollback("unknown_exact_removal_rejected_transactionally",{}, {"missing"});
    rollback("removal_cannot_bypass_stable_ID_path_rule",{{root.getChildFile("different.wav"),{second},"a_second",std::nullopt}}, {"a_second"});
    auto ambiguous=batch;auto sibling=row("a_sibling","p_sibling","ka");
    const bool siblingAdded=IO::replaceAudio(ambiguous,manifest,root.getChildFile("existing.wav"),{sibling},error,"a_sibling");
    String ambiguityBefore,ambiguityAfter;encoded(ambiguous,ambiguityBefore);
    check("IDless_ambiguous_physical_path_still_rejected",siblingAdded&&!IO::replaceAudios(ambiguous,manifest,{requests.front()},error)
        &&encoded(ambiguous,ambiguityAfter)&&ambiguityBefore==ambiguityAfter);
    auto empty=batch;check("empty_variant_preserves_source_metadata",IO::replaceAudios(empty,manifest,{{root.getChildFile("existing.wav"),{},"a_existing",std::nullopt}},error)
        &&empty.audio.front().rows.empty()&&empty.audio.front().sourceAnnotation.getProperty("sentinel",{}).toString()=="immutable-source-truth");
    auto cleared=batch;check("engaged_void_explicitly_clears_metadata",IO::replaceAudios(cleared,manifest,{{root.getChildFile("existing.wav"),{update},"a_existing",var{}}},error)
        &&cleared.audio.front().sourceAnnotation.isVoid());
    auto removed=batch;check("exact_owned_cleanup_and_other_merge_share_one_transaction",IO::replaceAudios(removed,manifest,{requests.front()},error,{"a_second"})
        &&removed.audio.size()==batch.audio.size()-1&&std::none_of(removed.audio.begin(),removed.audio.end(),[](const auto& x){return x.id=="a_second";}));
    // New metadata is cloned after bounded schema validation, never shared mutable input.
    auto isolated=batch;auto mutableMeta=metadata("isolated");
    const bool isolatedMerge=IO::replaceAudios(isolated,manifest,{{root.getChildFile("second.wav"),{second},"a_second",mutableMeta}},error);
    put(mutableMeta,"name","mutated-after-call");bool detached=false;
    for(const auto& x:isolated.audio)if(x.id=="a_second")detached=x.sourceAnnotation.getProperty("name",{}).toString()=="isolated";
    check("replacement_source_metadata_snapshot_detached",isolatedMerge&&detached);
    const auto written=root.getChildFile("verification.txt").replaceWithText(log);
    std::cout<<"otto_material_batch="<<ok<<"|fixture="<<root.getFullPathName()<<std::endl;if(!ok)std::cerr<<log<<std::endl;return ok&&written;
}
}
