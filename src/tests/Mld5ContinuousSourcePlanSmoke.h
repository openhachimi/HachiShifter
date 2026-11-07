#pragma once
#include "../Mld5ContinuousSource.h"
#include <iostream>

namespace hachi
{
// Handwritten facts only. Imaginary paths deliberately prove planning has no
// dependency on file existence, media decoding, models or an audio device.
inline bool runMld5ContinuousSourcePlanSmoke(const juce::File& out)
{
    using Request = backend::Mld5FileRenderRequest;
    struct Fixture
    {
        ClipData a, b; Request x, y;
        std::map<juce::String, juce::String> owners;
        Mld5ContinuousSourcePlan plan() const
        { return planMld5ContinuousSource({ &a, &b }, { x, y }, owners); }
    };
    const auto fixture = [](bool overlap)
    {
        Fixture f;
        f.a.id = "left"; f.b.id = "right";
        f.a.sourceFile = f.b.sourceFile = juce::File::getCurrentWorkingDirectory().getChildFile("imaginary-mld5-source.wav");
        f.a.startSeconds = 3; f.b.startSeconds = 3.5;
        f.a.durationSeconds = f.a.sourceDurationSeconds = overlap ? .52 : .5;
        f.b.durationSeconds = f.b.sourceDurationSeconds = .5; f.b.sourceOffsetSeconds = .5;
        f.a.materialSourceUsageGroupId = f.b.materialSourceUsageGroupId = "one-source-use";
        f.a.materialSourceFingerprint = f.b.materialSourceFingerprint = "handwritten-source-byte-identity";
        NoteData n; n.materialAudioId = "annotation-variant-A"; f.a.notes = f.b.notes = { n };
        // Nonlinear only before the common overlap: target F0 must NOT be
        // source-warped a second time when the request curves are concatenated.
        f.a.sourceTimeMap = { {0,0}, {.25,.2}, {.5,.5} };
        if (overlap) f.a.sourceTimeMap.push_back({.52,.52});
        f.b.sourceTimeMap = { {0,0}, {.5,.5} };
        const auto request = [](const ClipData& c)
        {
            Request r; r.sourceFile = c.sourceFile; r.sourceOffsetSeconds = c.sourceOffsetSeconds;
            r.sourceDurationSeconds = c.sourceDurationSeconds; r.targetDurationSeconds = c.durationSeconds;
            r.pitchBackend = backend::PitchRenderBackend::mld5; r.preserveUneditedSource = true;
            for (const auto& p : c.sourceTimeMap) r.timeMap.push_back({p.targetSeconds,p.sourceSeconds});
            const auto count = std::size_t(std::ceil(c.durationSeconds / .005)) + 1;
            for (std::size_t k = 0; k < count; ++k)
            {
                const double t = c.startSeconds - 3 + std::min(c.durationSeconds,double(k)*.005);
                r.sourceMidi.push_back(float(60+2*t)); r.targetMidi.push_back(float(64+3*t));
                r.formantSemitones.push_back(.75f); r.noteGain.push_back(.8f);
                r.tension.push_back(.1f); r.breath.push_back(.2f); r.robustPitchCurve.push_back(0);
            }
            return r;
        };
        f.x = request(f.a); f.y = request(f.b);
        f.owners = { {f.a.id,"physical-A"}, {f.b.id,"physical-B"} }; return f;
    };
    bool ok = true; juce::String log;
    const auto check = [&](const char* name, bool pass)
    { ok &= pass; log << name << "=" << (pass ? "PASS" : "FAIL") << "\n"; std::cout << name << "=" << pass << std::endl; };
    const auto rejected = [&](const char* name, const Fixture& f)
    { const auto p = f.plan(); check(name,!p.ready && p.error.isNotEmpty() && p.clips.empty()); };
    const auto near = [](double a,double b) { return std::abs(a-b) < 1.e-5; };
    auto adjacent = fixture(false); const auto a = adjacent.plan();
    check("coherent_source_usage_adjacent_without_glide",a.ready && near(a.merged.targetDurationSeconds,1));
    auto overlap = fixture(true); const auto p = overlap.plan();
    check("20ms_overlap_is_one_second_union_not_1_02",p.ready && near(p.startSeconds,3) && near(p.endSeconds,4)
        && near(p.merged.targetDurationSeconds,1) && near(p.merged.sourceDurationSeconds,1));
    bool forward = p.ready;
    for (std::size_t i=1;i<p.merged.timeMap.size();++i)
        forward &= p.merged.timeMap[i].targetSeconds > p.merged.timeMap[i-1].targetSeconds
            && p.merged.timeMap[i].sourceSeconds > p.merged.timeMap[i-1].sourceSeconds;
    check("merged_map_is_strictly_forward_and_has_original_middle_anchor",forward && p.merged.timeMap.size() >= 4
        && near(mld5_continuous_detail::sourceAt(p.merged,.25),.2));
    check("source_and_target_F0_stay_on_target_grid_no_extra_warp",p.ready && p.merged.sourceMidi.size()==201
        && near(p.merged.sourceMidi[50],60.5) && near(p.merged.targetMidi[50],64.75)
        && near(p.merged.sourceMidi[102],61.02) && near(p.merged.targetMidi[102],65.53));
    check("authored_controls_and_metadata_inherited_without_forced_glide",p.ready && p.merged.isGlideMerged
        && p.merged.preserveUneditedSource && near(p.merged.noteGain[102],.8) && near(p.merged.formantSemitones[102],.75));
    check("planner_does_not_mutate_inputs",overlap.a.sourceTimeMap.size()==4 && overlap.x.timeMap.size()==4
        && near(overlap.x.targetDurationSeconds,.52) && overlap.x.sourceMidi.size()==105 && !overlap.x.isGlideMerged);
    {
        auto base=fixture(false);
        const auto makeMember=[&](juce::String id,double start,double duration,double sourceOffset)
        {
            ClipData clip=base.a;clip.id=id;clip.startSeconds=start;clip.durationSeconds=duration;
            clip.sourceOffsetSeconds=sourceOffset;clip.sourceDurationSeconds=duration;
            clip.sourceTimeMap={{0,0},{duration,duration}};
            Request request=base.x;request.sourceOffsetSeconds=sourceOffset;request.sourceDurationSeconds=duration;
            request.targetDurationSeconds=duration;request.timeMap={{0,0},{duration,duration}};
            for(const auto member: mld5_continuous_detail::curves)(request.*member).clear();
            const auto count=std::size_t(std::ceil(duration/.005))+1;
            for(std::size_t k=0;k<count;++k)
            {
                const double t=start-3+std::min(duration,double(k)*.005);
                request.sourceMidi.push_back(float(60+2*t));request.targetMidi.push_back(64.f);
                request.formantSemitones.push_back(.75f);request.noteGain.push_back(.8f);
                request.tension.push_back(.1f);request.breath.push_back(.2f);request.robustPitchCurve.push_back(0);
            }
            return std::make_pair(clip,request);
        };
        auto first=makeMember("long-first",3,1,0),middle=makeMember("short-middle",3.2,.9,.2),last=makeMember("late-last",3.9,.4,.9);
        std::map<juce::String,juce::String> owners{{first.first.id,"physical-A"},{middle.first.id,"physical-B"},{last.first.id,"physical-C"}};
        std::vector<const ClipData*> clips{&first.first};std::vector<Request> requests{first.second};juce::String reason;
        Mld5ContinuousSourceAppendState appendState;beginMld5ContinuousSourceAppend(appendState,first.first);
        const bool appendMiddle=tryAppendMld5ContinuousSource(clips,requests,middle.first,middle.second,owners,appendState,reason);
        const bool appendLast=tryAppendMld5ContinuousSource(clips,requests,last.first,last.second,owners,appendState,reason);
        const auto complete=planMld5ContinuousSource(clips,requests,owners);
        check("incremental_append_matches_full_plan_for_nonadjacent_overlap",appendMiddle&&appendLast&&complete.ready
            &&complete.clips.size()==3&&near(complete.merged.targetDurationSeconds,1.3));
        struct Candidate { ClipData clip; Request request; };
        struct Bucket { std::vector<const ClipData*> clips;std::vector<Request> requests;Mld5ContinuousSourcePlan plan;double end=0;Mld5ContinuousSourceAppendState state; };
        const auto gapFirst=makeMember("gap-first",4.6,.2,1.6),gapLast=makeMember("gap-last",4.7,.3,1.7);
        owners[gapFirst.first.id]="physical-D";owners[gapLast.first.id]="physical-E";
        const auto assign=[&](const std::vector<Candidate>& input,bool incremental)
        {
            std::vector<Bucket> result;
            for(const auto& item:input)
            {
                auto& clip=item.clip;auto request=item.request;bool appended=false;
                for(auto bucket=result.rbegin();bucket!=result.rend();++bucket)
                {
                    if(bucket->clips.front()->sourceFile!=clip.sourceFile||clip.startSeconds>bucket->end+1.e-9)continue;
                    const auto* previous=bucket->clips.back();
                    const auto physicalOwner=[&](const ClipData& value){const auto found=owners.find(value.id);return found==owners.end()?value.id:found->second;};
                    const auto owner=physicalOwner(clip);
                    const bool sameOwner=owner.isNotEmpty()&&owner==physicalOwner(*previous);
                    const bool sameUsage=clip.materialSourceUsageGroupId.isNotEmpty()&&clip.materialSourceUsageGroupId==previous->materialSourceUsageGroupId;
                    if(!sameOwner&&!sameUsage&&!(previous->glideConnectedToNext&&clip.glideConnectedFromPrevious))continue;
                    if(request.sourceOffsetSeconds<=bucket->requests.back().sourceOffsetSeconds+1.e-9
                        ||clip.startSeconds+clip.durationSeconds<=bucket->end+1.e-9)continue;
                    if(incremental)
                    {
                        juce::String appendError;
                        if(!tryAppendMld5ContinuousSource(bucket->clips,bucket->requests,clip,request,owners,bucket->state,appendError))continue;
                    }
                    else
                    {
                        bucket->clips.push_back(&clip);bucket->requests.push_back(request);
                        auto plan=planMld5ContinuousSource(bucket->clips,bucket->requests,owners);
                        if(!plan.ready){bucket->clips.pop_back();bucket->requests.pop_back();continue;}
                        bucket->plan=std::move(plan);
                    }
                    bucket->end=clip.startSeconds+clip.durationSeconds;appended=true;break;
                }
                if(!appended)
                {
                    result.push_back({{&clip},{std::move(request)},{},clip.startSeconds+clip.durationSeconds,{}});
                    beginMld5ContinuousSourceAppend(result.back().state,clip);
                }
            }
            for(auto& bucket:result)if(incremental&&bucket.clips.size()>1)
                bucket.plan=planMld5ContinuousSource(bucket.clips,bucket.requests,owners);
            return result;
        };
        const auto sameMergedRequest=[&](const Request& left,const Request& right)
        {
            if(left.sourceOffsetSeconds!=right.sourceOffsetSeconds||left.sourceDurationSeconds!=right.sourceDurationSeconds
                ||left.targetDurationSeconds!=right.targetDurationSeconds||left.isGlideMerged!=right.isGlideMerged
                ||left.preserveUneditedSource!=right.preserveUneditedSource||left.sourceFile!=right.sourceFile
                ||!mld5_continuous_detail::optionsMatch(left,right)||left.timeMap.size()!=right.timeMap.size())return false;
            for(const auto member:mld5_continuous_detail::curves)if(left.*member!=right.*member)return false;
            for(std::size_t i=0;i<left.timeMap.size();++i)
                if(left.timeMap[i].targetSeconds!=right.timeMap[i].targetSeconds
                    ||left.timeMap[i].sourceSeconds!=right.timeMap[i].sourceSeconds)return false;
            return true;
        };
        const auto compareAssignments=[&](const std::vector<Candidate>& input)
        {
            auto legacy=assign(input,false),incremental=assign(input,true);
            if(legacy.size()!=incremental.size())return false;
            for(std::size_t b=0;b<legacy.size();++b)
            {
                if(legacy[b].clips.size()!=incremental[b].clips.size()
                    ||legacy[b].plan.ready!=incremental[b].plan.ready)return false;
                for(std::size_t i=0;i<legacy[b].clips.size();++i)
                    if(legacy[b].clips[i]->id!=incremental[b].clips[i]->id)return false;
                if(legacy[b].plan.ready&&!sameMergedRequest(legacy[b].plan.merged,incremental[b].plan.merged))return false;
            }
            return true;
        };
        const std::vector<Candidate> differential{{first.first,first.second},{middle.first,middle.second},
            {last.first,last.second},{gapFirst.first,gapFirst.second},{gapLast.first,gapLast.second}};
        check("legacy_and_incremental_groups_and_merged_controls_are_identical",compareAssignments(differential));
        for(const int count:{100,500,2000})
        {
            std::vector<Candidate> stress;stress.reserve(std::size_t(count));
            for(int i=0;i<count;++i)
            {
                const double start=3+double(i)*.01,source=double(i)*.01;
                auto member=makeMember("stress-"+juce::String(i),start,.01,source);
                owners[member.first.id]="stress-owner-"+juce::String(i);
                stress.push_back({std::move(member.first),std::move(member.second)});
            }
            const auto legacyStart=juce::Time::getMillisecondCounterHiRes();auto legacy=assign(stress,false);
            const auto legacyMs=juce::Time::getMillisecondCounterHiRes()-legacyStart;
            const auto incrementalStart=juce::Time::getMillisecondCounterHiRes();auto incremental=assign(stress,true);
            const auto incrementalMs=juce::Time::getMillisecondCounterHiRes()-incrementalStart;
            const bool same=legacy.size()==1&&incremental.size()==1&&legacy[0].plan.ready&&incremental[0].plan.ready
                &&legacy[0].clips.size()==std::size_t(count)&&incremental[0].clips.size()==std::size_t(count)
                &&sameMergedRequest(legacy[0].plan.merged,incremental[0].plan.merged);
            log<<"stress_"<<count<<"_legacy_ms="<<juce::String(legacyMs,3)
                <<",incremental_ms="<<juce::String(incrementalMs,3)<<"\n";
            check("legacy_and_incremental_stress_outputs_match",same);
        }
        for(auto& value:middle.second.targetMidi)value+=.0000075f;
        for(auto& value:last.second.targetMidi)value+=.000015f;
        clips={&first.first};requests={first.second};reason.clear();beginMld5ContinuousSourceAppend(appendState,first.first);
        const bool tolerantMiddle=tryAppendMld5ContinuousSource(clips,requests,middle.first,middle.second,owners,appendState,reason);
        reason.clear();
        const bool acceptsNonAdjacentConflict=tryAppendMld5ContinuousSource(clips,requests,last.first,last.second,owners,appendState,reason);
        const auto rejectedByFull=planMld5ContinuousSource(
            {&first.first,&middle.first,&last.first},{first.second,middle.second,last.second},owners);
        log<<"nonadjacent_details=middle:"<<int(tolerantMiddle)<<",append:"<<int(acceptsNonAdjacentConflict)
            <<",full:"<<int(rejectedByFull.ready)<<",append_error:"<<reason<<",full_error:"<<rejectedByFull.error<<"\n";
        check("incremental_append_checks_nonadjacent_overlap_members",tolerantMiddle&&!acceptsNonAdjacentConflict
            &&!rejectedByFull.ready&&reason==rejectedByFull.error);
    }
    auto f = fixture(true); f.a.materialSourceUsageGroupId.clear(); f.b.materialSourceUsageGroupId.clear();
    f.a.nativePitchGroupId = f.b.nativePitchGroupId = "not-a-source-identity";
    rejected("independent_same_WAV_and_pitch_group_different_owner_rejected",f);
    f.owners[f.b.id] = f.owners[f.a.id]; check("same_physical_owner_without_glide_or_usage_accepted",f.plan().ready);
    f = fixture(true); f.a.materialSourceUsageGroupId.clear(); f.b.materialSourceUsageGroupId.clear();
    f.a.glideConnectedToNext = f.b.glideConnectedFromPrevious = true;
    check("explicit_bidirectional_glide_with_strict_clock_evidence",f.plan().ready);
    f.b.glideConnectedFromPrevious = false; rejected("one_way_glide_is_not_source_identity",f);
    f=fixture(true);f.b=f.a;f.b.id="pasted-layer";f.y=f.x;f.owners[f.b.id]="independent-pasted-owner";rejected("exact_duplicate_layer_is_not_merged_even_if_usage_provenance_was_copied",f);
    f = fixture(true); f.b.sourceFile = f.y.sourceFile = f.b.sourceFile.getSiblingFile("different-physical.wav");
    rejected("different_physical_file_even_same_fingerprint_rejected",f);
    f = fixture(true); f.b.materialSourceFingerprint = "different-bytes"; rejected("different_source_fingerprint_rejected",f);
    f = fixture(true); f.b.notes[0].materialAudioId = "annotation-variant-B"; rejected("different_annotation_variants_rejected",f);
    f = fixture(true); f.a.sourceTimeMap.insert(f.a.sourceTimeMap.end()-1,{.51,.512});
    f.x.timeMap.insert(f.x.timeMap.end()-1,{.51,.512});
    rejected("conflicting_middle_source_anchor_despite_matching_overlap_endpoints",f);
    f = fixture(true); f.y.targetMidi[2] += 1; rejected("conflicting_middle_overlap_target_F0_rejected",f);
    f = fixture(true); f.y.sourceMidi[2] += 1; rejected("conflicting_overlap_source_F0_rejected",f);
    f = fixture(true); f.y.noteGain[2] = .4f; rejected("different_authored_overlap_gain_rejected",f);
    f = fixture(true); f.y.formantSemitones[2] += 1; rejected("different_overlap_formant_rejected",f);
    f = fixture(true); f.y.tension[2] += .1f; rejected("different_overlap_tension_rejected",f);
    f = fixture(true); f.y.breath[2] += .1f; rejected("different_overlap_breath_rejected",f);
    f = fixture(true); f.y.robustPitchCurve[2] = 1; rejected("different_overlap_robust_region_rejected",f);
    f = fixture(false); f.b.startSeconds += .001; rejected("target_gap_rejected",f);
    f = fixture(false); f.b.sourceOffsetSeconds = f.y.sourceOffsetSeconds = .501;
    rejected("touch_requires_same_source_samplepoint",f);
    f = fixture(true); f.y.framePeriodMs = 10; rejected("different_frame_period_rejected",f);
    f = fixture(true); f.y.normalizeVolume = true; rejected("different_engine_options_rejected",f);
    f = fixture(true); f.y.pitchBackend = backend::PitchRenderBackend::world; rejected("different_engine_rejected",f);
    f = fixture(true); f.y.targetDurationSeconds += .001; rejected("clip_request_duration_mismatch_rejected",f);
    f = fixture(true); f.a.sourceTimeMap.insert(f.a.sourceTimeMap.begin()+1,{0,.001});
    rejected("duplicate_target_conflict_not_sort_max_repaired",f);
    f = fixture(true); f.x.sourceOffsetSeconds = f.a.sourceOffsetSeconds = .6;
    rejected("positive_but_backwards_source_offset_rejected",f);
    f = fixture(true); f.y.sourceOffsetSeconds = f.b.sourceOffsetSeconds = -.01; rejected("negative_source_offset_rejected",f);
    f = fixture(true); f.y.preserveUneditedSource = false;
    check("preserve_unedited_source_requires_all_members",f.plan().ready && !f.plan().merged.preserveUneditedSource);
    f = fixture(true); f.x.sourceMidi.clear(); f.y.sourceMidi.clear(); f.x.targetMidi.clear(); f.y.targetMidi.clear();
    const auto uv = f.plan(); check("empty_UV_curves_remain_zero",uv.ready
        && std::all_of(uv.merged.sourceMidi.begin(),uv.merged.sourceMidi.end(),[](float v){return v==0;})
        && std::all_of(uv.merged.targetMidi.begin(),uv.merged.targetMidi.end(),[](float v){return v==0;}));
    check("single_clip_not_ready_with_error",!planMld5ContinuousSource({&f.a},{f.x},f.owners).ready);
    if (out.createDirectory().failed()) return false;
    return out.getChildFile("verification.txt").replaceWithText(log) && ok;
}
}
