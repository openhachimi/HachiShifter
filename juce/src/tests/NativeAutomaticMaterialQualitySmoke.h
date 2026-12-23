#pragma once
#include "../NativeAutomaticMaterialQuality.h"
#include "../NativeAutoMaterialPlan.h"
#include "../NativeAutoMaterialIndex.h"
#include "../NativeSourceReplacementPlan.h"
#include "../NativeContextMaterialViews.h"
#include "../TrackGainEnvelope.h"
#include "../NativeSharedEnvelope.h"
#include "NativeAutomaticMaterialEdgeAudit.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
// Read-only evidence mode: exact native codec + the renderer's SAME resolved
// group/clock. No source/project writes, AudioEngine, new NN or inferred phones.
inline bool auditNativeAutomaticConsonantGeometry(const juce::File& input,const juce::File& output,juce::String& error)
{
    ProjectModel model;if(!model.load(input,error))return false;const auto data=model.snapshot();
    juce::Array<juce::var> bridges,own;std::vector<double> bridgeRatios,ownRatios,bridgeTargets,ownTargets,windows,nominalOverlaps,weightedOverlaps;
    int bridgeCompressed=0,ownCompressed=0,bridgeLowerBoundViolations=0,ownLowerBoundViolations=0,crossingC=0,overrunCount=0,bridgeExplicitExempt=0,ownExplicitExempt=0;double maximumOverrun=0,bridgeExplicitTargetError=0,ownExplicitTargetError=0;
    const auto describe=[](const std::vector<double>& values)
    {
        auto* result=new juce::DynamicObject;result->setProperty("count",int(values.size()));if(values.empty())return juce::var(result);
        auto sorted=values;std::sort(sorted.begin(),sorted.end());double sum=0;for(double value:sorted)sum+=value;
        result->setProperty("min",sorted.front());result->setProperty("median",(sorted[(sorted.size()-1)/2]+sorted[sorted.size()/2])*.5);result->setProperty("p95",sorted[std::min(sorted.size()-1,std::size_t(sorted.size()*.95))]);result->setProperty("max",sorted.back());result->setProperty("mean",sum/double(sorted.size()));return juce::var(result);
    };
    for(const auto& track:data.tracks)
    {
        const auto sharedGain=nativeSharedEnvelopes(track);std::map<juce::String,ClipData> expandedGainOwners;
        for(const auto& parent:track.clips)for(auto expanded:expandedClipParts(parent))for(const auto& note:expanded.notes)expandedGainOwners.emplace(note.id,expanded);
        struct Use{const NoteData* note=nullptr;const ClipData* owner=nullptr;double origin=0,ownerOffset=0;};std::map<juce::String,Use> uses;
        for(const auto& parent:track.clips)for(const auto& n:parent.notes)
        {
            const ClipData* owner=parent.parts.empty()?&parent:nullptr;double origin=parent.startSeconds,offset=0;
            for(const auto& part:parent.parts)if(part.id==n.clipPartId){owner=&part;origin+=part.startSeconds;offset=part.startSeconds;}
            if(owner)uses.emplace(n.id,Use{&n,owner,origin,offset});
        }
        for(const auto& [id,use]:uses)
        {
            const auto& n=*use.note;if(n.pronunciationKind!=PronunciationKind::normal||use.owner->sourceFile==juce::File{}||n.nativeSegments.empty())continue;
            const auto clock=nativeClipClock(*use.owner);auto local=n;local.startSeconds-=use.ownerOffset;
            const auto row=nativeNoteSourceTiming(local,*use.owner,clock);const auto timing=pronunciationTimingFor(row);
            const auto length=timing.consonantEndSeconds-timing.sourceStartSeconds;if(length<=1.e-7)continue;
            const auto actual=nativeTargetTimeAt(clock,timing.consonantEndSeconds-use.owner->sourceOffsetSeconds)-nativeTargetTimeAt(clock,timing.sourceStartSeconds-use.owner->sourceOffsetSeconds);
            const auto velocity=n.importedConsonantVelocity.value_or(double(n.utauConsonantVelocity==inheritedUtauConsonantVelocity?track.utauConsonantVelocity:n.utauConsonantVelocity));
            const bool known=n.importedConsonantVelocity.has_value()||n.utauConsonantVelocity!=inheritedUtauConsonantVelocity||track.utauConsonantVelocity!=100;
            const auto natural=length*(known?backend::consonantVelocityScale(velocity):1.);
            auto* value=new juce::DynamicObject;value->setProperty("track",track.name);value->setProperty("note",id);value->setProperty("label",n.label);
            value->setProperty("sourceCSeconds",length);value->setProperty("naturalTargetCSeconds",natural);value->setProperty("actualTargetCSeconds",actual);value->setProperty("compressionRatio",actual/natural);
            value->setProperty("velocityKnown",known);value->setProperty("consonantVelocity",velocity);value->setProperty("explicitClarityFloorExempt",known);value->setProperty("requestedTargetCSeconds",natural);
            ownCompressed+=actual<natural-1.e-7?1:0;
            if(known){++ownExplicitExempt;ownExplicitTargetError=std::max(ownExplicitTargetError,std::abs(actual-natural));}
            else ownLowerBoundViolations+=actual<std::max(.75*natural,.030)-1.e-7?1:0;
            own.add(juce::var(value));ownRatios.push_back(actual/natural);ownTargets.push_back(actual);
        }
        for(const auto& group:data.nativeVirtualGroups)if(group.trackId==track.id&&group.enabled&&group.automaticallyCreated)
        {
            NativeVirtualConnectionPlan geometry;if(!resolveNativeVirtualGroup(track,group,geometry,error))return false;
            for(std::size_t i=1;i+1<geometry.members.size();++i)
            {
                const auto& member=geometry.members[i];if(!member.transition)continue;const auto at=uses.find(member.noteId),left=uses.find(geometry.members[i-1].noteId),right=uses.find(geometry.members[i+1].noteId);
                if(at==uses.end()||left==uses.end()||right==uses.end()||!at->second.note->nativeTransition)continue;
                const auto& n=*at->second.note;const auto& next=*right->second.note;const auto boundary=n.nativeTransition->boundarySourceSeconds;
                const auto sourceC=n.materialSourceEndSeconds-boundary,prefix=boundary-n.materialSourceStartSeconds;
                const auto velocity=next.importedConsonantVelocity.value_or(double(next.utauConsonantVelocity==inheritedUtauConsonantVelocity?track.utauConsonantVelocity:next.utauConsonantVelocity));
                const bool known=next.importedConsonantVelocity.has_value()||next.utauConsonantVelocity!=inheritedUtauConsonantVelocity||track.utauConsonantVelocity!=100;
                const auto natural=sourceC*(known?backend::consonantVelocityScale(velocity):1.);const auto original=sourceC*nativeConsonantTargetScale(sourceC,left->second.note->durationSeconds,prefix,velocity,known);
                const auto target=member.to-member.middle,lead=member.to-member.from;
                auto leftLocal=*left->second.note;leftLocal.startSeconds-=left->second.ownerOffset;const auto localClock=nativeClipClock(*left->second.owner);
                auto leftRow=nativeNoteSourceTiming(leftLocal,*left->second.owner,localClock);leftRow.materialAudioId=left->second.note->materialAudioId;leftRow.materialRegionId=left->second.note->materialRegionId;
                NativeScoreMaterialSource leftSource;leftSource.row=leftRow;leftSource.scoreStart=left->second.origin+leftLocal.startSeconds;leftSource.scoreDuration=leftLocal.durationSeconds;
                const auto& owner=*left->second.owner;
                if(owner.nativeSourcePitchComplete&&!owner.nativeSourcePitchPending&&owner.nativeSourcePitch&&owner.materialSourceFingerprint.isNotEmpty())
                    leftSource.sustainEvidence=deriveNativeSustainEvidence(leftRow,*owner.nativeSourcePitch,owner.materialSourceFingerprint,"verified-native-source-pitch-v1");
                NativeScoreMaterialGroup leftClock;leftClock.clock=localClock;for(auto& point:leftClock.clock){point.sourceSeconds+=owner.sourceOffsetSeconds;point.targetSeconds+=left->second.origin;}
                const auto leftBudget=nativeScoreElasticBudget(leftSource,leftClock);NativeAutomaticMaterialQualityPolicy auditPolicy;
                const auto prefixFraction=juce::SystemStats::getEnvironmentVariable("HACHI_NATIVE_QUALITY_LEAD_TAIL_FRACTION",{}).trim();
                const auto leadFraction=prefixFraction.isEmpty()?auditPolicy.maximumLeadTailFraction:prefixFraction.getDoubleValue();
                auto tail=leftBudget.targetTailSeconds;if(leftBudget.tailEstimated&&tail<=0)tail=std::min(leftLocal.durationSeconds*.5,auditPolicy.defaultEstimatedTailSeconds);
                const auto baseCap=std::min(leftLocal.durationSeconds*.49,tail*leadFraction),overrun=std::max(0.,lead-baseCap);
                if(overrun>1.e-6){++overrunCount;maximumOverrun=std::max(maximumOverrun,overrun);}
                auto* value=new juce::DynamicObject;value->setProperty("track",track.name);value->setProperty("note",member.noteId);value->setProperty("leftLabel",left->second.note->label);value->setProperty("rightLabel",next.label);
                value->setProperty("sourceCSeconds",sourceC);value->setProperty("naturalTargetCSeconds",natural);value->setProperty("originalAdaptiveTargetCSeconds",original);value->setProperty("actualTargetCSeconds",target);
                value->setProperty("sourceAudio",at->second.owner->sourceFile.getFullPathName());value->setProperty("sourceCBeginSeconds",boundary);value->setProperty("sourceCEndSeconds",n.materialSourceEndSeconds);
                value->setProperty("cTargetBeginSeconds",member.middle);value->setProperty("cTargetEndSeconds",member.to);
                // Pure author budget, separate from neural output level. Use the
                // same expanded-clip/shared-note envelope helpers as AudioEngine.
                if(const auto author=expandedGainOwners.find(member.noteId);author!=expandedGainOwners.end())
                {
                    const auto& clip=author->second;const auto note=std::find_if(clip.notes.begin(),clip.notes.end(),[&](const auto& value){return value.id==member.noteId;});
                    auto* gain=new juce::DynamicObject;gain->setProperty("trackVolume",track.volume);gain->setProperty("trackPan",track.pan);gain->setProperty("clipGain",clip.gain);
                    gain->setProperty("clipGainEnvelopePoints",int(clip.gainEnvelope.size()));gain->setProperty("inheritedGainEnvelopeLayers",int(clip.inheritedGainEnvelopes.size()));
                    gain->setProperty("fadeInSeconds",clip.fadeInSeconds);gain->setProperty("fadeOutSeconds",clip.fadeOutSeconds);gain->setProperty("crossfadeInSeconds",clip.crossfadeInSeconds);gain->setProperty("crossfadeOutSeconds",clip.crossfadeOutSeconds);
                    const auto pan=std::clamp(double(track.pan),-1.,1.);const auto monoAveragePan=(std::sqrt(.5*(1-pan))+std::sqrt(.5*(1+pan)))*.5;
                    gain->setProperty("monoRendererToStereoMeanPanGain",monoAveragePan);juce::Array<juce::var> budgetSamples;
                    if(note!=clip.notes.end())
                    {
                        gain->setProperty("noteGain",note->gain);gain->setProperty("amplitudeEnvelopeBasePercent",note->amplitudeEnvelopeBasePercent);gain->setProperty("amplitudeEnvelopePoints",int(note->amplitudeEnvelope.size()));
                        gain->setProperty("nativeEnvelope",backend::nativeEnvelopeToVar(note->nativeEnvelope));const auto shared=sharedGain.find(note->id);
                        gain->setProperty("hasSharedNoteEnvelope",shared!=sharedGain.end());auto plain=note->amplitudeEnvelope;
                        if(plain.empty())plain={{0,0,true},{note->durationSeconds,0,true}};const auto scaled=scaledAmplitudeEnvelope(plain,note->amplitudeEnvelopeBasePercent);
                        for(int index=0;index<9;++index)
                        {
                            const auto time=member.middle+(member.to-member.middle)*(index+.5)/9.,local=time-clip.startSeconds,noteLocal=std::clamp(local-note->startSeconds,0.,note->durationSeconds);
                            const auto db=shared!=sharedGain.end()?nativeEnvelopeDbAt(*shared->second.points,time):nativeEnvelopeDbAt(scaled,noteLocal);
                            const auto amplitude=backend::envelopeGainFromDb(db),native=backend::nativeEnvelopeGain(note->nativeEnvelope,noteLocal,note->durationSeconds),clipEnvelope=clipGainEnvelopeAt(clip,local);
                            const auto expected=double(track.volume)*monoAveragePan*clip.gain*clipEnvelope*note->gain*amplitude*native;
                            auto* point=new juce::DynamicObject;point->setProperty("time",time);point->setProperty("clipEnvelopeGain",clipEnvelope);point->setProperty("noteAmplitudeGain",amplitude);point->setProperty("noteNativeEnvelopeGain",native);point->setProperty("expectedGainExcludingClipFades",expected);point->setProperty("expectedDbExcludingClipFades",20*std::log10(std::max(1.e-12,expected)));budgetSamples.add(juce::var(point));
                        }
                    }
                    gain->setProperty("samples",budgetSamples);gain->setProperty("clipFadesRequireSeparateAccounting",clip.fadeInSeconds>0||clip.fadeOutSeconds>0||clip.crossfadeInSeconds>0||clip.crossfadeOutSeconds>0);
                    value->setProperty("authorGainBudget",juce::var(gain));
                }
                double leftVEnd=geometry.members[i-1].from;
                for(const auto& segment:pronunciationSegmentsFor(leftRow))if(segment.role==NativeSegmentRole::vowel)
                    leftVEnd=std::max(leftVEnd,left->second.origin+nativeTargetTimeAt(localClock,leftRow.regionStartSeconds+segment.sourceEndSeconds-owner.sourceOffsetSeconds));
                double effectiveLeftEnd=std::min(leftVEnd,geometry.members[i-1].to);
                for(const auto& handover:geometry.handovers)if(handover.leftNoteId==geometry.members[i-1].noteId&&handover.rightNoteId==member.noteId)effectiveLeftEnd=std::min(effectiveLeftEnd,handover.to);
                value->setProperty("leftVSupportEndSeconds",leftVEnd);value->setProperty("leftVContributionEndSeconds",effectiveLeftEnd);
                const auto nominalOverlap=std::max(0.,std::min(leftVEnd,member.to)-member.middle),weightedOverlap=std::max(0.,std::min(effectiveLeftEnd,member.to)-member.middle);
                nominalOverlaps.push_back(nominalOverlap);weightedOverlaps.push_back(weightedOverlap);
                value->setProperty("nominalV_COverlapSeconds",nominalOverlap);value->setProperty("weightedV_COverlapSeconds",weightedOverlap);
                double maxLeftGain=0,minCGain=1;juce::Array<juce::var> samples;
                for(int sample=0;sample<9;++sample){const auto time=member.middle+(member.to-member.middle)*(sample+.5)/9.;const auto lg=nativeVirtualMemberContribution(geometry,i-1,time),cg=nativeVirtualMemberContribution(geometry,i,time);
                    maxLeftGain=std::max(maxLeftGain,lg);minCGain=std::min(minCGain,cg);auto* point=new juce::DynamicObject;point->setProperty("time",time);point->setProperty("leftContribution",lg);point->setProperty("CContribution",cg);samples.add(juce::var(point));}
                value->setProperty("maximumLeftContributionInsideC",maxLeftGain);value->setProperty("minimumCContributionInsideC",minCGain);value->setProperty("contributionSamples",samples);
                value->setProperty("rightScoreStartSeconds",right->second.origin+next.startSeconds-right->second.ownerOffset);value->setProperty("rightScoreDurationSeconds",next.durationSeconds);
                value->setProperty("leftNoteId",geometry.members[i-1].noteId);value->setProperty("rightNoteId",geometry.members[i+1].noteId);value->setProperty("alias",n.materialBoundAlias);
                value->setProperty("baseLeadCapSeconds",baseCap);value->setProperty("prefixBudgetOverrunSeconds",overrun);value->setProperty("leftTailEstimated",leftBudget.tailEstimated);
                value->setProperty("leadSeconds",lead);value->setProperty("vPrefixTargetSeconds",member.middle-member.from);value->setProperty("compressionRatio",natural>0?target/natural:0);
                value->setProperty("cOnly",nativeAutomaticCOnlyMarker(n.nativeProvenance));
                double longest=0,intoC=0;
                for(const auto& handover:geometry.handovers)if(handover.leftNoteId==member.noteId||handover.rightNoteId==member.noteId)
                {const auto width=handover.to-handover.from;longest=std::max(longest,width);if(handover.rightNoteId==member.noteId)intoC=std::max(0.,std::min(handover.to,member.to)-std::max(handover.from,member.middle));}
                windows.push_back(longest);value->setProperty("handoverSeconds",longest);value->setProperty("leftHandoverIntoCSeconds",intoC);value->setProperty("handoverCrossesCBody",intoC>1.e-7);
                value->setProperty("velocityKnown",known);value->setProperty("consonantVelocity",velocity);value->setProperty("explicitClarityFloorExempt",known);value->setProperty("requestedTargetCSeconds",natural);
                bridgeCompressed+=target<natural-1.e-7?1:0;crossingC+=intoC>1.e-7?1:0;
                if(known){++bridgeExplicitExempt;bridgeExplicitTargetError=std::max(bridgeExplicitTargetError,std::abs(target-natural));}
                else bridgeLowerBoundViolations+=target<std::max(.75*natural,.030)-1.e-7?1:0;
                bridges.add(juce::var(value));bridgeTargets.push_back(target);if(natural>0)bridgeRatios.push_back(target/natural);
            }
        }
    }
    auto* result=new juce::DynamicObject;result->setProperty("schema","hachi.automatic-consonant-geometry-audit.v1");result->setProperty("project",input.getFullPathName());result->setProperty("projectSHA256",juce::SHA256(input).toHexString());
    result->setProperty("bridgeCompressionRatios",describe(bridgeRatios));result->setProperty("noteOwnCompressionRatios",describe(ownRatios));result->setProperty("bridgeTargetSeconds",describe(bridgeTargets));result->setProperty("noteOwnTargetSeconds",describe(ownTargets));result->setProperty("handoverSeconds",describe(windows));result->setProperty("nominalV_COverlapSeconds",describe(nominalOverlaps));result->setProperty("weightedV_COverlapSeconds",describe(weightedOverlaps));
    result->setProperty("bridges",bridges.size());result->setProperty("compressedC",bridgeCompressed);result->setProperty("compressionRatio",describe(bridgeRatios));
    result->setProperty("naturalTargetCLowerBoundViolations",bridgeLowerBoundViolations);const auto handovers=describe(windows);
    result->setProperty("handoverMedianSeconds",handovers.getProperty("median",{}));result->setProperty("handoverMaxSeconds",handovers.getProperty("max",{}));result->setProperty("handoverCrossingCCount",crossingC);
    result->setProperty("prefixBudgetOverrun",overrunCount);result->setProperty("maximumPrefixBudgetOverrunSeconds",maximumOverrun);
    result->setProperty("prefixBudgetCapEvidence","left row + stored complete source pitch sustain partition + actual loaded owner clock; default .25/.5 fractions unless explicit diagnostic lead override");
    result->setProperty("bridgeVelocityKnown",bridgeExplicitExempt);result->setProperty("bridgeVelocityUnknown",bridges.size()-bridgeExplicitExempt);result->setProperty("bridgeExplicitClarityFloorExempt",bridgeExplicitExempt);
    result->setProperty("bridgeExplicitActualRequestedMaximumErrorSeconds",bridgeExplicitTargetError);result->setProperty("noteOwnVelocityKnown",ownExplicitExempt);result->setProperty("noteOwnVelocityUnknown",own.size()-ownExplicitExempt);
    result->setProperty("noteOwnExplicitClarityFloorExempt",ownExplicitExempt);result->setProperty("noteOwnExplicitActualRequestedMaximumErrorSeconds",ownExplicitTargetError);
    result->setProperty("clarityFloorViolationScope","automatic unknown velocity only; known author target is exempt from floor and separately checked actual vs requested");
    result->setProperty("noteOwnCompressed",ownCompressed);result->setProperty("noteOwnCompressionRatio",describe(ownRatios));result->setProperty("noteOwnNaturalTargetCLowerBoundViolations",ownLowerBoundViolations);
    result->setProperty("bridgeDetails",bridges);result->setProperty("noteOwnC",own);
    result->setProperty("audioEngineInvoked",false);result->setProperty("nnInvoked",false);result->setProperty("projectWritten",false);
    result->setProperty("naturalTargetDefinition","source C at explicit authored consonant velocity, or natural 1:1 when velocity unknown; original budget-adaptive target separately reported, never reused as the uncompressed natural denominator");
    if(output.createDirectory().failed()){error="Cannot create geometry audit output";return false;}
    return output.getChildFile("quality-audit.json").replaceWithText(juce::JSON::toString(juce::var(result),true));
}
// Owned synthetic clock/eligibility/transaction fixtures, NOT an inference,
// listening, spectral-HNR, real-output-quality or twelve-track acceptance claim.
inline bool runNativeAutomaticMaterialQualitySmoke(const juce::File& output)
{
    namespace A=native_auto_material;using juce::String;
    const auto auditProject=juce::SystemStats::getEnvironmentVariable("HACHI_QUALITY_AUDIT_PROJECT",{}).trim();
    if(auditProject.isNotEmpty()){String auditError;const bool audited=auditNativeAutomaticConsonantGeometry(juce::File(auditProject),output,auditError);std::cout<<"readonly_quality_audit="<<audited<<" | "<<auditError<<std::endl;return audited;}
    const auto root=output.getChildFile("automatic-quality-"+juce::Uuid().toString());if(root.createDirectory().failed())return false;
    bool ok=true;int checks=0;String error,log;
    const auto check=[&](const char* name,bool pass){++checks;ok&=pass;log+=String(pass?"PASS ":"FAIL ")+name+(pass||error.isEmpty()?String{}:" | "+error)+"\n";};
    NativeAutomaticMaterialQualityPolicy policy;policy.epoch=nativeAutomaticMaterialQualityEpoch;
    check("new_policy_is_explicit_quality2_with_default_2_5",policy.maximumElasticStretchRatio==2.5&&validateNativeAutomaticQualityPolicy(policy,error));
    // UTAU-style coverage: the preferred band is a rank cost, NOT a silence gate.
    check("ratio_exact_preferred_boundary_admitted",validateNativeElasticBudget({.2,.5,.25,true},policy,error));
    check("ratio_above_preferred_band_still_singable",validateNativeElasticBudget({.2,.50001,.25,true},policy,error)
        &&nativeElasticStretchPreferred({.2,.50001,.25,true},policy));
    check("long_note_behind_short_source_covers_like_utau",validateNativeElasticBudget({.40371,1.724137931,0.86,true},policy,error)
        &&nativeElasticStretchPreferred({.40371,1.724137931,0.86,true},policy));
    check("ratio_beyond_absolute_ceiling_is_still_stretchLimit",!validateNativeElasticBudget({.05,1,.5,true},policy,error)&&error=="stretchLimit");
    auto invalid=policy;invalid.maximumElasticStretchRatio=.99;
    check("ratio_limit_must_be_at_least_one",!validateNativeAutomaticQualityPolicy(invalid,error));
    invalid.maximumElasticStretchRatio=std::numeric_limits<double>::quiet_NaN();
    check("ratio_limit_must_be_finite",!validateNativeAutomaticQualityPolicy(invalid,error));
    auto badCeiling=policy;badCeiling.hardMaximumElasticStretchRatio=2;
    check("hard_ceiling_cannot_be_below_preferred_band",!validateNativeAutomaticQualityPolicy(badCeiling,error));
    NativeAutomaticMaterialQualityPolicy legacy;
    check("empty_epoch_does_not_retroactively_gate_old_clocks",validateNativeElasticBudget({.1,1,.5,true},legacy,error));
    check("convex_penalty_exact_formula",std::abs(nativeElasticStretchPenalty({.2,.3,.15,true},8)-2)<1.e-9
        &&std::abs(nativeElasticStretchPenalty({.2,.4,.2,true},8)-8)<1.e-9);

    const auto metric=[](double source,double target)
    {A::Metrics m;m.durationSeconds=source;m.sourceElasticSeconds=source;m.targetElasticSeconds=target;m.targetElasticTailSeconds=target*.5;return m;};
    const auto note=[](const char* id,double time){A::ScoreNote n;n.id=id;n.label=n.currentVowel="a";n.startSeconds=time;n.durationSeconds=1;n.midi=60;return n;};
    const auto candidate=[&](const char* id,std::size_t first,double source)
    {A::Candidate c;c.id=id;c.firstNote=first;c.sourceIdentity="owned-source";c.sourceContextKnown=c.geometryVerified=true;c.nucleusVowel=c.trailingVowel="a";c.entryIndices={0};c.perNote={metric(source,1)};return c;};
    A::Options options;options.allOrNone=false;options.topKPerPositionAndKind=0;options.continuityBonus=1000000;
    // A 0.2s source for a 1.0s note is 5x: singable with a warning (UTAU-style),
    // so honest-missing is now proven only past the absolute ceiling.
    const auto singable=candidate("short-but-legal",0,.2);const auto covered=A::plan({note("n1",.3)},{singable},{},1,options);
    check("short_source_covers_long_note_instead_of_going_silent",covered.ready&&covered.steps.size()==1&&covered.uncovered.empty());
    const auto bad=candidate("beyond-ceiling",0,.05);const auto gap=A::plan({note("n1",.3)},{bad},{},1,options);
    check("no_representable_source_is_uncovered_stretchLimit_never_forced",gap.ready&&gap.steps.empty()&&gap.uncovered.size()==1&&gap.uncovered[0].reason=="stretchLimit");
    auto chain=bad;chain.id="beyond-ceiling-chain";chain.kind=A::Kind::Chain;chain.noteCount=2;chain.chainVerified=true;chain.entryIndices={0,0};chain.perNote={metric(.05,1),metric(.05,1)};
    const auto noRescue=A::plan({note("n1",.3),note("n2",1.3)},{chain,candidate("good-1",0,.5),candidate("good-2",1,.5)},{},1,options);
    check("continuity_bonus_cannot_rescue_unrepresentable_chain",noRescue.ready&&noRescue.uncovered.empty()&&noRescue.steps.size()==2
        &&std::none_of(noRescue.steps.begin(),noRescue.steps.end(),[](const auto& step){return step.candidateId=="beyond-ceiling-chain";}));
    auto qualifiedChain=chain;qualifiedChain.id="qualified-physical-chain";qualifiedChain.perNote={metric(.9,1),metric(.9,1)};
    const auto continuousFirst=A::plan({note("n1",.3),note("n2",1.3)},{qualifiedChain,candidate("locally-perfect-1",0,1),candidate("locally-perfect-2",1,1)},{},1,options);
    // User policy: continuity is preferred whenever the fit is CLOSE (same
    // tolerance band) because one continuous recording keeps the consonant and
    // vowel naturally coarticulated; it must never buy a clearly worse match.
    check("close_fit_prefers_one_continuous_recording",continuousFirst.ready&&continuousFirst.uncovered.empty()
        &&continuousFirst.steps.size()==1&&continuousFirst.steps[0].candidateId==qualifiedChain.id);
    auto clearlyWorseChain=chain;clearlyWorseChain.id="clearly-worse-chain";
    clearlyWorseChain.perNote={metric(1./3.,1),metric(1./3.,1)};
    const auto clearlyWorse=A::plan({note("n1",.3),note("n2",1.3)},{clearlyWorseChain,candidate("better-1",0,1),candidate("better-2",1,1)},{},1,options);
    check("clearly_worse_fit_never_buys_continuity",clearlyWorse.ready&&clearlyWorse.uncovered.empty()&&clearlyWorse.steps.size()==2
        &&clearlyWorse.steps[0].candidateId!="clearly-worse-chain");
    auto equalChain=qualifiedChain;equalChain.id="equal-fit-continuous";equalChain.perNote={metric(1,1),metric(1,1)};
    const auto equalFit=A::plan({note("n1",.3),note("n2",1.3)},{equalChain,candidate("equal-single-1",0,1),candidate("equal-single-2",1,1)},{},1,options);
    check("exact_same_pitch_and_actual_elastic_fit_still_prefers_continuous",equalFit.ready&&equalFit.steps.size()==1&&equalFit.steps[0].candidateId==equalChain.id);
    auto stretchChain=qualifiedChain;stretchChain.id="legal-2_4x-chain";stretchChain.perNote={metric(1./2.4,1),metric(1./2.4,1)};
    const auto noStretchTrade=A::plan({note("n1",.3),note("n2",1.3)},{stretchChain,candidate("fit-single-1",0,1),candidate("fit-single-2",1,1)},{},1,options);
    check("legal_2_4x_continuous_loses_to_actual_duration_fit_independent",noStretchTrade.ready&&noStretchTrade.uncovered.empty()&&noStretchTrade.steps.size()==2);
    auto pitchChain=equalChain;pitchChain.id="legal-octave-shift-chain";for(auto& m:pitchChain.perNote)m.toneMidi=72;
    auto pitched1=candidate("near-pitch-1",0,1),pitched2=candidate("near-pitch-2",1,1);pitched1.perNote[0].toneMidi=pitched2.perNote[0].toneMidi=60;
    const auto noPitchTrade=A::plan({note("n1",.3),note("n2",1.3)},{pitchChain,pitched1,pitched2},{},1,options);
    check("legal_large_transposition_chain_loses_to_near_pitch_independent",noPitchTrade.ready&&noPitchTrade.uncovered.empty()&&noPitchTrade.steps.size()==2&&noPitchTrade.steps[0].candidateId==pitched1.id);
    auto averageTrap=chain;averageTrap.id="aggregate-must-not-mask-unrepresentable-member";averageTrap.perNote={metric(.2,.047413793103459),metric(.01,.172413793103431)};
    const auto averageRejected=A::plan({note("n1",.3),note("n2",1.3)},{averageTrap},{},1,options);
    check("whole_chain_average_below_cap_never_waives_actual_member_stretch",(.047413793103459+.172413793103431)/(.2+.01)<2.5&&averageRejected.steps.empty());
    auto twoAndHalf=candidate("boundary",0,.4);
    check("planner_exact_2_5_boundary_still_selectable",!A::plan({note("n1",.3)},{twoAndHalf},{},1,options).steps.empty());

    std::vector<NativeSourcePitchPoint> points;
    for(int i=0;i<=160;++i){const auto time=i*.005;points.push_back({time,float(60+.5*std::sin(time*31)),60,true});}
    const auto stable=measureNativePitchSupport(points,0,.8);
    check("raw_vibrato_not_falsely_called_baseline_instability",stable.status==NativePitchSupportStatus::measured&&stable.voicedFraction==1
        &&stable.unvoicedFraction==0&&stable.detrendedResidualCents&&*stable.detrendedResidualCents<1.e-6);
    auto uvPoints=points;for(auto& p:uvPoints){p.voiced=false;p.midi=p.withoutVibratoMidi=0;}
    const auto fullUV=measureNativePitchSupport(uvPoints,0,.8);
    check("fullUV_legal_known_zero_support_without_invented_voicing",fullUV.status==NativePitchSupportStatus::fullUV&&fullUV.voicedFraction==0
        &&fullUV.unvoicedFraction==1&&fullUV.longestUnvoicedSeconds&&std::abs(*fullUV.longestUnvoicedSeconds-.8)<1.e-9&&!fullUV.detrendedResidualCents);
    auto sparse=std::vector<NativeSourcePitchPoint>{{0,60,60,true},{.4,60,60,true},{.8,60,60,true}};
    const auto insufficient=measureNativePitchSupport(sparse,0,.8);
    check("sparse_reference_stays_insufficient_not_fabricated_good_or_fullUV",insufficient.status==NativePitchSupportStatus::insufficient&&!insufficient.voicedFraction&&!insufficient.detrendedResidualCents);
    check("absent_reference_stays_unknown",measureNativePitchSupport(std::vector<NativeSourcePitchPoint>{},0,.8).status==NativePitchSupportStatus::unknown);
    auto broken=points;for(auto& p:broken)if(p.sourceSeconds>=.3&&p.sourceSeconds<=.4)p.voiced=false;
    const auto measuredUV=measureNativePitchSupport(broken,0,.8);
    check("UV_fraction_and_longest_real_UV_run_are_measured",measuredUV.status==NativePitchSupportStatus::measured&&measuredUV.unvoicedFraction
        &&*measuredUV.unvoicedFraction>.12&&*measuredUV.unvoicedFraction<.15&&measuredUV.longestUnvoicedSeconds&&*measuredUV.longestUnvoicedSeconds>=.099);
    auto rough=points;for(std::size_t i=0;i<rough.size();++i)rough[i].withoutVibratoMidi=60+(i%2?.2f:-.2f);
    const auto roughEvidence=measureNativePitchSupport(rough,0,.8);
    auto cleanMetric=metric(.4,.4),uvMetric=cleanMetric,roughMetric=cleanMetric;
    cleanMetric.pitchSupport=stable;uvMetric.pitchSupport=fullUV;roughMetric.pitchSupport=roughEvidence;
    check("measured_UV_and_residual_raise_support_risk_not_phonetic_clarity",A::measuredSupportRisk(uvMetric,options)>A::measuredSupportRisk(cleanMetric,options)
        &&A::measuredSupportRisk(roughMetric,options)>A::measuredSupportRisk(cleanMetric,options)&&!uvMetric.phoneticClarity&&!uvMetric.quality);
    auto uvCandidate=candidate("legal-fullUV",0,.5);uvCandidate.perNote[0].pitchSupport=fullUV;
    auto held=note("held",.3);held.musicalIntent=A::MusicalSourceIntent::retainedHeld;
    check("fullUV_remains_legal_if_only_source_no_voiced_C4_fabrication",!A::plan({held},{uvCandidate},{},1,options).steps.empty());

    SampleRegionSetting chainA;chainA.name="a";chainA.materialAudioId="shared-clock";chainA.materialRegionId="a";chainA.regionEndSeconds=.1;chainA.connectedNextRegionId="ga";chainA.role=NativeSegmentRole::vowel;
    auto chainB=chainA;chainB.name="ga";chainB.materialRegionId="ga";chainB.connectedNextRegionId.clear();chainB.regionStartSeconds=.1;chainB.alignmentSeconds=.22;chainB.fixedDurationSeconds=.12;chainB.regionEndSeconds=.3;
    const auto sharedRows=std::make_shared<const std::vector<SampleRegionSetting>>(std::vector<SampleRegionSetting>{chainA,chainB});const auto sharedFile=root.getChildFile("clock-only-owned-fixture.wav");
    NativeScoreMaterialSource firstNode{"a","shared-clock","a",sharedFile,chainA,sharedRows,.4,.3};firstNode.consonantVelocityKnown=false;
    NativeScoreMaterialSource nextNode{"ga","shared-clock","ga",sharedFile,chainB,sharedRows,.7,.12};nextNode.consonantVelocityKnown=false;
    std::vector<NativeScoreMaterialGroup> isolated,shared;
    const bool sharedClockOK=planNativeScoreMaterialClocks({firstNode},isolated,error)&&planNativeScoreMaterialClocks({firstNode,nextNode},shared,error)&&shared.size()==1&&shared[0].members.size()==2;
    const auto singleBudget=sharedClockOK?nativeScoreElasticBudget(firstNode,isolated[0]):NativeElasticClockBudget{};
    const auto sharedBudget=sharedClockOK?nativeScoreElasticBudget(firstNode,shared[0]):NativeElasticClockBudget{};
    check("continuous_chain_uses_actual_shared_P_C_clock_not_isolated_syllable_budget",sharedClockOK
        &&std::abs(*nativeElasticStretchRatio(singleBudget)-3)<1.e-8&&std::abs(*nativeElasticStretchRatio(sharedBudget)-1.8)<1.e-8
        &&nativeElasticStretchPreferred(singleBudget,policy)&&!nativeElasticStretchPreferred(sharedBudget,policy)
        &&validateNativeElasticBudget(sharedBudget,policy,error));
    auto ownShort=nextNode;ownShort.row.regionStartSeconds=0;ownShort.row.alignmentSeconds=.02;ownShort.row.fixedDurationSeconds=.02;ownShort.row.regionEndSeconds=.22;
    ownShort.scoreStart=.4;ownShort.scoreDuration=.2;ownShort.completeRows.reset();ownShort.automaticQuality=policy;
    std::vector<NativeScoreMaterialGroup> ownClocks;
    const bool ownFloor=planNativeScoreMaterialClocks({ownShort},ownClocks,error)&&ownClocks.size()==1;
    check("new_automatic_note_own_intrinsically_short_C_gets_same_30ms_floor",ownFloor
        &&std::abs(nativeTargetTimeAt(ownClocks[0].clock,.02)-nativeTargetTimeAt(ownClocks[0].clock,0)-.030)<1.e-9);
    SampleRegionSetting vc;vc.name="a_g";vc.regionEndSeconds=.11;vc.pronunciationKind=PronunciationKind::transition;vc.nativeTransition=NativeTransitionShape{1,.06,"owned-fixture"};
    NativeScoreMaterialGroup oldClock,explicitLegacy,newClock;
    const bool old=planNativeAutomaticBridgeClock(vc,1,.2,.2,100,false,oldClock,error);
    auto dirtyLegacy=legacy;dirtyLegacy.maximumElasticStretchRatio=std::numeric_limits<double>::quiet_NaN();dirtyLegacy.minimumTargetPrefixSeconds=.5;
    const bool oldExplicit=planNativeAutomaticBridgeClock(vc,1,.2,.2,100,false,explicitLegacy,error,.001,dirtyLegacy);
    const auto sameClock=[](const NativeScoreMaterialGroup& a,const NativeScoreMaterialGroup& b)
    {if(a.members!=b.members||a.sourceBegin!=b.sourceBegin||a.sourceEnd!=b.sourceEnd||a.targetBegin!=b.targetBegin||a.targetEnd!=b.targetEnd||a.clock.size()!=b.clock.size())return false;
        for(std::size_t i=0;i<a.clock.size();++i)if(a.clock[i].sourceSeconds!=b.clock[i].sourceSeconds||a.clock[i].targetSeconds!=b.clock[i].targetSeconds)return false;return true;};
    check("empty_epoch_matches_build13_bridge_clock_EVERY_field",old&&oldExplicit&&sameClock(oldClock,explicitLegacy)
        &&oldClock.sourceBegin==0&&oldClock.sourceEnd==.11&&std::abs(oldClock.targetBegin-.89)<1.e-12
        &&std::abs(oldClock.clock[1].targetSeconds-.95)<1.e-12&&oldClock.clock[1].sourceSeconds==.06);
    check("zero_V_prefix_keeps_all_C_without_a_duplicate_clock_knot",planNativeAutomaticBridgeClock(vc,1,.2,.2,100,false,newClock,error,.1,policy)
        &&newClock.zeroPrefix&&newClock.clock.size()==2&&newClock.sourceBegin==.06&&newClock.sourceEnd==.11&&!newClock.compressedC);
    check("unknown_C_is_never_shortened_below_its_natural_length",planNativeAutomaticBridgeClock(vc,1,.2,.172,100,false,newClock,error,.086,policy)
        &&newClock.zeroPrefix&&!newClock.compressedC&&newClock.targetConsonantSeconds>=.05-1.e-9
        &&newClock.sourceBegin==.06&&newClock.sourceEnd==.11);
    check("short_lead_is_paid_by_bounded_overrun_not_by_eating_the_attack",planNativeAutomaticBridgeClock(vc,1,.2,.172,100,false,newClock,error,.060,policy)
        &&newClock.zeroPrefix&&newClock.targetConsonantSeconds>=.05-1.e-9&&newClock.prefixBudgetOverrunSeconds>0
        &&newClock.prefixBudgetOverrunSeconds<=policy.maximumPrefixLeadOverrunSeconds+1.e-9);
    check("unknown_tail_is_estimated_not_hard_rejected",planNativeAutomaticBridgeClock(vc,1,.2,.172,100,false,newClock,error,{},policy)
        &&newClock.prefixBudgetEstimated&&newClock.targetConsonantSeconds>=.05-1.e-9);
    check("measured_zero_tail_remains_distinct_from_unknown",!planNativeAutomaticBridgeClock(vc,1,.2,.172,100,false,newClock,error,0.,policy,false)&&error.contains("measured protected release"));
    check("clarity_floor_beyond_bounded_overrun_still_hard_rejected",!planNativeAutomaticBridgeClock(vc,1,.2,.04,100,false,newClock,error,.005,policy)&&error.startsWith("prefixBudget"));
    const bool compressed=planNativeAutomaticBridgeClock(vc,1,.2,.4,100,false,newClock,error,.2,policy);
    check("new_prefix_budget_preserves_ALL_C_samples_and_original_C_speed",compressed&&newClock.sourceBegin==oldClock.sourceBegin&&newClock.sourceEnd==oldClock.sourceEnd
        &&newClock.clock[1].sourceSeconds==.06&&std::abs((newClock.targetEnd-newClock.clock[1].targetSeconds)-.05)<1.e-12
        &&newClock.targetBegin>=1-.2*policy.maximumLeadTailFraction-1.e-9&&newClock.targetBegin>1-.4*.5);

    // Explicit author velocity is NOT subject to automatic clarity floors or
    // target-C compression. Verify actual clock anchors, not just saved values.
    auto authoredVC=vc;authoredVC.nativeTransition->boundarySourceSeconds=.010;authoredVC.regionEndSeconds=.050;
    NativeScoreMaterialGroup authoredClock;
    const bool known200=planNativeAutomaticBridgeClock(authoredVC,1,.2,.4,200.,true,authoredClock,error,.2,policy);
    const auto actualAuthorC=[&](const NativeScoreMaterialGroup& clock,const SampleRegionSetting& source)
        {return clock.targetEnd-nativeTargetTimeAt(clock.clock,source.nativeTransition->boundarySourceSeconds);};
    check("explicit_200_source40ms_actual_C20ms_not_automatic30ms_floor",known200&&std::abs(actualAuthorC(authoredClock,authoredVC)-.020)<1.e-12);
    const auto beforeRejected=authoredClock;auto longAuthorVC=authoredVC;longAuthorVC.regionEndSeconds=.090;
    // Explicit author C is preserved exactly; a 40 ms cap plus the bounded
    // overrun is now enough for 80 ms, so nothing is silently compressed.
    const bool known100Accepted=planNativeAutomaticBridgeClock(longAuthorVC,1,.2,.2,100.,true,authoredClock,error,.080,policy);
    check("explicit_100_source80ms_keeps_exact_C_instead_of_secret60ms",known100Accepted
        &&std::abs(actualAuthorC(authoredClock,longAuthorVC)-.080)<1.e-12);
    auto tighterLead=authoredClock;auto tightVC=longAuthorVC;tightVC.regionEndSeconds=.090;
    const auto beforeTight=tighterLead;
    check("explicit_C_beyond_cap_plus_bounded_overrun_is_rejected",!planNativeAutomaticBridgeClock(tightVC,1,.2,.2,100.,true,tighterLead,error,.020,policy)
        &&error.startsWith("prefixBudget")&&sameClock(tighterLead,beforeTight));
    const bool fractional=planNativeAutomaticBridgeClock(authoredVC,1,.2,.4,134.5,true,authoredClock,error,.2,policy);
    const auto fractionalExpected=.040*std::exp2(1.-134.5/100.);
    check("explicit_fractional_134_5_preserves_original_scale_in_actual_clock",fractional&&std::abs(actualAuthorC(authoredClock,authoredVC)-fractionalExpected)<1.e-12);
    auto shortAuthorVC=authoredVC;shortAuthorVC.regionEndSeconds=.030;NativeScoreMaterialGroup knownShort,unknownShort;
    check("explicit_100_vs_unknown_same20ms_source_preserves_author_distinction",planNativeAutomaticBridgeClock(shortAuthorVC,1,.2,.4,100.,true,knownShort,error,.2,policy)
        &&planNativeAutomaticBridgeClock(shortAuthorVC,1,.2,.4,100.,false,unknownShort,error,.2,policy)
        &&std::abs(actualAuthorC(knownShort,shortAuthorVC)-.020)<1.e-12&&std::abs(actualAuthorC(unknownShort,shortAuthorVC)-.030)<1.e-12);
    auto authoredOwn=ownShort;authoredOwn.consonantVelocityKnown=true;authoredOwn.consonantVelocity=100.;
    std::vector<NativeScoreMaterialGroup> authoredOwnClocks;
    check("note_own_explicit100_shortC_is20ms_while_unknown_has30ms_floor",planNativeScoreMaterialClocks({authoredOwn},authoredOwnClocks,error)
        &&std::abs(nativeTargetTimeAt(authoredOwnClocks[0].clock,.02)-nativeTargetTimeAt(authoredOwnClocks[0].clock,0)-.020)<1.e-12);
    authoredOwn.row.alignmentSeconds=authoredOwn.row.fixedDurationSeconds=.040;authoredOwn.row.regionEndSeconds=.240;authoredOwn.consonantVelocity=200.;
    check("note_own_explicit200_source40ms_is20ms_actual_clock",planNativeScoreMaterialClocks({authoredOwn},authoredOwnClocks,error)
        &&std::abs(nativeTargetTimeAt(authoredOwnClocks[0].clock,.04)-nativeTargetTimeAt(authoredOwnClocks[0].clock,0)-.020)<1.e-12);
    authoredOwn.consonantVelocity=134.5;
    check("note_own_fractional134_5_actual_clock_preserves_formula",planNativeScoreMaterialClocks({authoredOwn},authoredOwnClocks,error)
        &&std::abs(nativeTargetTimeAt(authoredOwnClocks[0].clock,.04)-nativeTargetTimeAt(authoredOwnClocks[0].clock,0)-fractionalExpected)<1.e-12);
    log+="AUTHOR_VELOCITY_HELPER expected200_C=.020 fractional134_5_C="+String(fractionalExpected,12)+" known100_cap40_accepted="+String(known100Accepted?1:0)
        +" unknownC_never_shortened="+String(newClock.targetConsonantSeconds>=.05-1.e-9?1:0)+"\n";
    const auto writeWave=[](const juce::File& file)
    {
        if(file.getParentDirectory().createDirectory().failed())return false;juce::AudioBuffer<float> pcm(1,96000);
        for(int i=0;i<pcm.getNumSamples();++i)pcm.setSample(0,i,float(.05*std::sin(juce::MathConstants<double>::twoPi*220*i/48000.)));
        auto stream=file.createOutputStream();juce::WavAudioFormat format;std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
        return writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples());
    };
    const auto wave=root.getChildFile("owned.wav");check("owned_source_fixture",writeWave(wave));const auto waveSHA=juce::SHA256(wave).toHexString();
    const auto row=[](const char* audioId,double end)
    {SampleRegionSetting r;r.name="ga";r.materialAudioId=audioId;r.materialRegionId="r";r.regionEndSeconds=end;r.alignmentSeconds=.05;r.fixedDurationSeconds=.05;r.role=NativeSegmentRole::vowel;return r;};
    const auto seed=[&](double duration=1,int count=1)
    {ProjectData p;TrackData t;t.id="quality-track";t.trackType=TrackType::hachi;t.pitchAlgorithm=PitchAlgorithm::nsfHifigan;t.nativeNsfAudio=true;
        ClipData c;c.id="quality-score";c.durationSeconds=3;for(int i=0;i<count;++i){NoteData n;n.id="q"+String(i);n.label="ga";n.startSeconds=.4+i*.5;n.durationSeconds=duration;n.midiNote=60;c.notes.push_back(n);}t.clips.push_back(c);p.tracks.push_back(t);return p;};
    const auto rows=std::make_shared<const std::vector<SampleRegionSetting>>(std::vector<SampleRegionSetting>{row("short",.25)});
    ProjectModel model;model.resetDocument(seed(5));const auto before=model.contentFingerprint();const auto revision=model.revisionNumber();
    ProjectModel::MaterialSourceChoice choice{"q0",wave,rows,"short","r","ga",false};choice.automaticQuality=policy;choice.preserveAuthoredTarget=true;
    const auto rejected=model.applyAutomaticMaterialSources({choice},{},revision,error,true);
    check("Model_recomputes_actual_ratio_beyond_absolute_ceiling_rejects",rejected.rejected&&error.contains("stretchLimit")&&model.contentFingerprint()==before&&model.revisionNumber()==revision&&!model.canUndo());
    auto legacyChoice=choice;legacyChoice.automaticQuality=dirtyLegacy;legacyChoice.preserveAuthoredTarget=false;
    const auto allowed=model.applyAutomaticMaterialSources({legacyChoice},{},revision,error,false);
    check("empty_epoch_Model_keeps_old_overlimit_call_behavior",!allowed.rejected&&model.contentFingerprint()==before&&model.revisionNumber()==revision);
    auto pairSeed=seed(.25,2);ProjectModel mismatch;mismatch.resetDocument(pairSeed);auto first=choice,second=choice;second.noteId="q1";second.automaticQuality.maximumElasticStretchRatio=3;
    const auto mismatchBefore=mismatch.contentFingerprint();const auto mismatchRevision=mismatch.revisionNumber();
    const auto inconsistent=mismatch.applyAutomaticMaterialSources({first,second},{},mismatchRevision,error,true);
    check("mixed_numeric_policies_reject_entire_batch_atomically",inconsistent.rejected&&mismatch.contentFingerprint()==mismatchBefore&&mismatch.revisionNumber()==mismatchRevision&&!mismatch.canUndo());
    second.automaticQuality={};const auto mixed=mismatch.applyAutomaticMaterialSources({first,second},{},mismatchRevision,error,true);
    check("active_and_empty_epoch_mixture_rejects_atomically",mixed.rejected&&mismatch.contentFingerprint()==mismatchBefore&&mismatch.revisionNumber()==mismatchRevision);

    OttoMaterialIO::Document bank;bank.audio={{"short","owned.wav",{row("short",.25)}},{"long","owned.wav",{row("long",1.05)}}};
    const auto manifest=root.getChildFile("otto.ini");check("owned_short_and_long_source_bank",OttoMaterialIO::saveDocument(manifest,bank,error));
    NativeAutoMaterialIndex::Options indexOptions;indexOptions.policy.allOrNone=false;indexOptions.policy.topKPerPositionAndKind=1;indexOptions.policy.exactCandidateThreshold=0;
    NativeAutoMaterialIndex::Prepared selected;const auto project=seed();
    const bool selectedOK=NativeAutoMaterialIndex::prepare(project,"quality-track",{},{{root,UtauMode::classic}},indexOptions,selected,error);
    check("Index_scans_library_for_longer_V_before_uncovered",selectedOK&&selected.plan.ready&&selected.plan.uncovered.empty()&&selected.plan.steps.size()==1
        &&selected.catalogue.entries[selected.plan.steps[0].entryIndices[0]].audioId=="long");
    const bool resolved=selectedOK&&NativeAutoMaterialIndex::resolve(selected,error);ProjectModel accepted;accepted.resetDocument(project);
    const auto acceptedResult=resolved?accepted.applyAutomaticMaterialSources(selected.choices,selected.bridgeChoices,accepted.revisionNumber(),error,false):ProjectModel::MaterialSourceReplacementReport{};
    check("Index_and_Model_share_actual_elastic_gate",resolved&&!acceptedResult.rejected&&selected.choices[0].automaticQuality.epoch==nativeAutomaticMaterialQualityEpoch);
    bank.audio.erase(bank.audio.begin()+1);check("owned_remove_only_long_candidate",OttoMaterialIO::saveDocument(manifest,bank,error));
    NativeAutoMaterialIndex::Prepared shortOnly;
    check("Index_uses_remaining_short_source_instead_of_silence",NativeAutoMaterialIndex::prepare(project,"quality-track",{},{{root,UtauMode::classic}},indexOptions,shortOnly,error)
        &&shortOnly.plan.ready&&shortOnly.plan.uncovered.empty()&&shortOnly.plan.steps.size()==1
        &&!NativeAutoMaterialIndex::rankedSingleEntries(shortOnly,0,{},indexOptions.policy).empty());
    // Honest missing remains only when the remaining source cannot represent the
    // target at all (here 0.2 s stretched to a 5 s note = 25x, past the ceiling).
    const auto tooLongScore=seed(5);
    NativeAutoMaterialIndex::Prepared missing;
    check("Index_no_representable_source_outputs_honest_stretchLimit",NativeAutoMaterialIndex::prepare(tooLongScore,"quality-track",{},{{root,UtauMode::classic}},indexOptions,missing,error)
        &&missing.plan.ready&&missing.plan.steps.empty()&&missing.plan.uncovered.size()==1&&missing.plan.uncovered[0].reason=="stretchLimit"
        &&NativeAutoMaterialIndex::rankedSingleEntries(missing,0,{},indexOptions.policy).empty());

    // Real CSV->raw phones->signed VC/body->Index DP, still synthetic PCM. Hide
    // only the donor a alias so this case truly requires an independent bridge;
    // Manual replacement deliberately does not inherit automatic incident/UV/
    // held/2.5 eligibility. No neural payload or full-WAV hash for list ranking.
    auto fastOptions=indexOptions;fastOptions.pitchDurationOnly=true;fastOptions.skipDecisionGraph=true;
    fastOptions.musicalIntent=native_auto_material::MusicalSourceIntent::retainedHeld;NativeAutoMaterialIndex::Prepared manualFast;
    const bool fastReady=NativeAutoMaterialIndex::prepare(project,"quality-track",{},{{root,UtauMode::classic}},fastOptions,manualFast,error);
    const auto fastRanks=NativeAutoMaterialIndex::rankedSingleEntries(manualFast,0,true,fastOptions.policy);
    check("manual_fast_lists_manager_same_alias_even_automatic_stretch_rejected",fastReady&&manualFast.pitchDurationOnly&&!fastRanks.empty()
        &&fastRanks.front().commitEligibilityDeferred&&fastRanks.front().cost.clarity==0&&manualFast.bridges.empty()
        &&manualFast.registeredAnalysis.files==0&&manualFast.registeredAnalysis.sourceFileHashes==0&&manualFast.preparation.sourcePitchMs==0);
    NativeAutoMaterialIndex::HydratedSource hydrated;
    check("manual_selected_cache_miss_is_not_source_rejection_or_fake_hit",fastReady&&!fastRanks.empty()
        &&NativeAutoMaterialIndex::hydrateSelectedSource(manualFast,fastRanks.front().entryIndex,fastOptions,hydrated,error)
        &&hydrated.cacheStatus=="missing"&&!hydrated.registeredFacts&&hydrated.sourceSHA256==waveSHA&&hydrated.completeRows&&!hydrated.completeRows->empty());
    NativeAutoMaterialIndex::Prepared wrongProfile;
    check("manual_light_inventory_cannot_be_reused_as_automatic_proof",!NativeAutoMaterialIndex::retarget(manualFast,project,"quality-track",{},indexOptions,wrongProfile,error));
    // JUCE ArrayTag::isObject() is true: dictionary arrays must never be
    // treated as named objects or collapsed to an empty shared pronunciation.
    std::vector<MaterialPronunciationCatalog::Root> dictionaryShapeRoots;
    for(int shape=0;shape<3;++shape)
    {
        const auto bankRoot=root.getChildFile("dictionary-shape-"+String(shape));bankRoot.getChildFile("wavs").createDirectory();bool fixture=true;
        for(const auto* file:{"ba.wav","fu.wav","ge.wav"})fixture&=writeWave(bankRoot.getChildFile("wavs").getChildFile(file));
        fixture&=bankRoot.getChildFile("transcriptions.csv").replaceWithText("name,ph_seq,ph_dur\nba,b a,.05 .35\nfu,f u,.05 .35\nge,g e,.05 .35\n");
        const auto rules=shape==0?String(R"({"ba":["b","a"],"fu":["f","u"],"ge":["g","e"]})")
            :shape==1?String(R"({"ba":{"phones":["b","a"]},"fu":{"phones":["f","u"]},"ge":{"phones":["g","e"]}})")
            :String(R"({"ba":"b a","fu":"f u","ge":"g e"})");
        fixture&=bankRoot.getChildFile("dictionary.json").replaceWithText("{\"syllables\":"+rules+",\"vowels\":[\"a\",\"u\",\"e\"],\"consonants\":[\"b\",\"f\",\"g\"],\"special\":[]}");
        CommunityDatasetIO::Dataset data;CommunityDatasetIO::Dictionary dict;CommunityDatasetIO::Report rep;CommunityDatasetIO::Plan imported;CommunityDatasetIO::Options opts;opts.confirmNucleusAsAlignmentAndConsonant=true;
        fixture=fixture&&CommunityDatasetIO::read(bankRoot,data,rep)&&CommunityDatasetIO::readDictionary(bankRoot.getChildFile("dictionary.json"),dict,rep)
            &&CommunityDatasetIO::planImport(data,dict,{},opts,imported,rep)&&CommunityDatasetIO::publish(imported,rep);
        check(("dictionary_shape_fixture_"+String(shape)).toRawUTF8(),fixture);if(!fixture)continue;dictionaryShapeRoots.push_back({bankRoot,UtauMode::classic});
        const auto provenanceBefore=juce::JSON::toString(imported.document.sourceProvenance);String c,v;
        const bool phones=NativeContextMaterialViews::declaredScorePhones(imported.document.sourceProvenance,"ba",c,v,error);
        check(("array_object_string_declared_ba_not_fu_or_ge_"+String(shape)).toRawUTF8(),phones&&c=="b"&&v=="a"
            &&juce::JSON::toString(imported.document.sourceProvenance)==provenanceBefore);
        auto score=seed(.2,1);score.tracks[0].clips[0].notes[0].label="ba";NativeAutoMaterialIndex::Prepared fast,automatic;
        const auto beforeManifest=juce::SHA256(bankRoot.getChildFile("otto.ini")).toHexString(),beforeWave=juce::SHA256(bankRoot.getChildFile("wavs/ba.wav")).toHexString();
        const bool prepared=NativeAutoMaterialIndex::prepare(score,"quality-track",{},{{bankRoot,UtauMode::classic}},fastOptions,fast,error);
        const auto ranked=NativeAutoMaterialIndex::rankedSingleEntries(fast,0,{},fastOptions.policy);
        check(("manual_dictionary_shape_lists_only_real_ba_not_fu_ge_"+String(shape)).toRawUTF8(),prepared&&ranked.size()==1
            &&fast.catalogue.entries[ranked[0].entryIndex].alias=="ba"&&fast.notes[0].label=="b a");
        check(("automatic_dictionary_array_object_string_keeps_ba_identity_"+String(shape)).toRawUTF8(),NativeAutoMaterialIndex::prepare(score,"quality-track",{},{{bankRoot,UtauMode::classic}},indexOptions,automatic,error)
            &&automatic.plan.ready&&automatic.plan.uncovered.empty()&&automatic.notes[0].label=="b a"&&automatic.catalogue.entries[automatic.plan.steps[0].entryIndices[0]].alias=="ba");
        score.tracks[0].clips[0].notes[0].label=" ";NativeAutoMaterialIndex::Prepared empty;
        check(("empty_canonical_query_never_matches_whole_inventory_"+String(shape)).toRawUTF8(),NativeAutoMaterialIndex::retarget(fast,score,"quality-track",{},fastOptions,empty,error)
            &&NativeAutoMaterialIndex::rankedSingleEntries(empty,0,{},fastOptions.policy).empty());
        check(("dictionary_ranking_does_not_modify_source_or_manifest_"+String(shape)).toRawUTF8(),beforeManifest==juce::SHA256(bankRoot.getChildFile("otto.ini")).toHexString()
            &&beforeWave==juce::SHA256(bankRoot.getChildFile("wavs/ba.wav")).toHexString());
    }
    if(!dictionaryShapeRoots.empty())
    {
        const auto other=root.getChildFile("dictionary-ambiguous");other.getChildFile("wavs").createDirectory();
        bool fixture=writeWave(other.getChildFile("wavs/ba.wav"))&&writeWave(other.getChildFile("wavs/fu.wav"));
        fixture&=other.getChildFile("transcriptions.csv").replaceWithText("name,ph_seq,ph_dur\nba,f u,.05 .35\nfu,f u,.05 .35\n");
        fixture&=other.getChildFile("dictionary.json").replaceWithText(R"({"syllables":{"ba":["f","u"],"fu":["f","u"]},"vowels":["u"],"consonants":["f"],"special":[]})");
        CommunityDatasetIO::Dataset data;CommunityDatasetIO::Dictionary dict;CommunityDatasetIO::Report rep;CommunityDatasetIO::Plan imported;CommunityDatasetIO::Options opts;opts.confirmNucleusAsAlignmentAndConsonant=true;
        opts.primaryAliases["f u"]="ba";
        fixture=fixture&&CommunityDatasetIO::read(other,data,rep)&&CommunityDatasetIO::readDictionary(other.getChildFile("dictionary.json"),dict,rep)
            &&CommunityDatasetIO::planImport(data,dict,{},opts,imported,rep)&&CommunityDatasetIO::publish(imported,rep);
        auto score=seed(.2,1);score.tracks[0].clips[0].notes[0].label="ba";auto roots=dictionaryShapeRoots;roots.push_back({other,UtauMode::classic});NativeAutoMaterialIndex::Prepared ambiguous;
        const bool prepared=fixture&&NativeAutoMaterialIndex::prepare(score,"quality-track",{},roots,fastOptions,ambiguous,error);
        const auto ranked=NativeAutoMaterialIndex::rankedSingleEntries(ambiguous,0,{},fastOptions.policy);
        check("ambiguous_empty_signature_falls_back_exact_raw_ba_never_fu_ge",prepared&&!ranked.empty()&&ambiguous.notes[0].label.isEmpty()
            &&std::all_of(ranked.begin(),ranked.end(),[&](const auto& r){return ambiguous.catalogue.entries[r.entryIndex].alias=="ba";}));
    }
    // Long ba regression: exact ba is too short, but a different original
    // onset's signed /a/ body is legal ONLY behind a full target /b/ bridge.
    const auto longBodyRoot=root.getChildFile("long-ba-body-bank");longBodyRoot.getChildFile("wavs").createDirectory();
    bool longFixture=true;for(const auto* name:{"left.wav","donor.wav","short.wav","long.wav","wrong.wav"})longFixture&=writeWave(longBodyRoot.getChildFile("wavs").getChildFile(name));
    longFixture&=longBodyRoot.getChildFile("transcriptions.csv").replaceWithText("name,ph_seq,ph_dur\nleft,e,.5\ndonor,e b a,.12 .05 .15\nshort,b a,.05 .15\nlong,m a,.05 1.0\nwrong,m i,.05 1.0\n");
    longFixture&=longBodyRoot.getChildFile("dictionary.json").replaceWithText(R"({"syllables":{"e":["e"],"ba":["b","a"],"ma":["m","a"],"mi":["m","i"]},"vowels":["a","e","i"],"consonants":["b","m"],"special":[]})");
    CommunityDatasetIO::Dataset longDataset;CommunityDatasetIO::Dictionary longDictionary;CommunityDatasetIO::Report longReport;CommunityDatasetIO::Plan longPlan;CommunityDatasetIO::Options longImport;longImport.confirmNucleusAsAlignmentAndConsonant=true;
    NativeContextMaterialViews::Report longViews;
    longFixture=longFixture&&CommunityDatasetIO::read(longBodyRoot,longDataset,longReport)&&CommunityDatasetIO::readDictionary(longBodyRoot.getChildFile("dictionary.json"),longDictionary,longReport)
        &&CommunityDatasetIO::planImport(longDataset,longDictionary,{},longImport,longPlan,longReport)&&NativeContextMaterialViews::append(longPlan,{},longViews,error)&&CommunityDatasetIO::publish(longPlan,longReport);
    auto longScore=seed(.2,2);auto& longNotes=longScore.tracks[0].clips[0].notes;longNotes[0].label="e";longNotes[0].startSeconds=.3;longNotes[1].label="ba";longNotes[1].startSeconds=.5;longNotes[1].durationSeconds=1.72413793103448;
    if(longFixture)
    {
        const auto document=OttoMaterialIO::sharedDocument(longBodyRoot.getChildFile("otto.ini"),error);bool checked=false;
        for(const auto& source:document->audio)if(source.relativePath=="wavs/long.wav"&&source.sourceAnnotation.getProperty("viewKind",{}).toString()=="vowelBody")
        {
            String vowel,origin,canonical,targetC,targetV;const auto& row=source.rows.front();
            const bool body=NativeContextMaterialViews::validateBridgeVowelBodySource(source,row.materialRegionId,document->sourceProvenance,vowel,origin,error);
            const bool notException=!NativeContextMaterialViews::validatePureVowelSource(source,row.materialRegionId,row.name,document->sourceProvenance,canonical,error);
            const bool target=NativeContextMaterialViews::declaredScorePhones(document->sourceProvenance,"ba",targetC,targetV,error);
            check("signed_origin_m_a_body_is_not_pure_V_exception_but_can_supply_a_behind_declared_b",body&&vowel=="a"&&origin=="m"&&notException&&target&&targetC=="b"&&targetV=="a");checked=true;
            auto changed=source;changed.rows.front().regionStartSeconds+=.001;changed.rows.front().alignmentSeconds+=.001;
            check("edited_vowel_body_cannot_keep_generated_signature_proof",!NativeContextMaterialViews::validateBridgeVowelBodySource(changed,row.materialRegionId,document->sourceProvenance,vowel,origin,error));
        }
        check("long_same_a_body_exact_registered_fixture_found",checked);
    }
    NativeAutoMaterialIndex::Prepared longPrepared;
    const bool longReady=longFixture&&NativeAutoMaterialIndex::prepare(longScore,"quality-track",{},{{longBodyRoot,UtauMode::classic}},indexOptions,longPrepared,error);
    const auto longStep=std::find_if(longPrepared.plan.steps.begin(),longPrepared.plan.steps.end(),[](const auto& s){return s.start==1;});
    check("long_ba_exact_short_rejected_but_signed_same_a_body_has_full_b_bridge",longReady&&longPrepared.plan.ready&&longPrepared.plan.uncovered.empty()
        &&longStep!=longPrepared.plan.steps.end()&&longStep->incomingBridge&&longPrepared.catalogue.entries[longStep->entryIndices.front()].alias=="ma"
        &&longPrepared.candidates[longStep->candidateIndex].sameVowelBridgeFallback
        &&longPrepared.candidates[longStep->candidateIndex].perNote[0].targetElasticSeconds.value_or(99)/longPrepared.candidates[longStep->candidateIndex].perNote[0].sourceElasticSeconds.value_or(.001)<=2.5);
    if(longReady&&longPrepared.plan.uncovered.empty()&&NativeAutoMaterialIndex::resolve(longPrepared,error))
    {
        ProjectModel repaired;repaired.resetDocument(longScore);const auto original=ProjectModel::canonicalStateFingerprint(repaired.snapshot());
        const auto tryRejected=[&](std::vector<ProjectModel::MaterialSourceChoice> choices,std::vector<ProjectModel::MaterialBridgeChoice> bridges,const char* name)
        {const auto before=ProjectModel::canonicalStateFingerprint(repaired.snapshot());const auto result=repaired.applyAutomaticMaterialSources(choices,bridges,repaired.revisionNumber(),error,true);check(name,result.rejected&&ProjectModel::canonicalStateFingerprint(repaired.snapshot())==before&&!repaired.canUndo());};
        tryRejected(longPrepared.choices,{},"same_a_fallback_without_full_b_bridge_rejected_atomically");
        auto badSHA=longPrepared.choices;badSHA.back().observedManifestSHA256=juce::String::repeatedString("0",64);tryRejected(badSHA,longPrepared.bridgeChoices,"same_a_fallback_changed_manifest_SHA_rejected_atomically");
        auto badRows=longPrepared.choices;auto changed=std::make_shared<std::vector<SampleRegionSetting>>(*badRows.back().completeRows);for(auto& row:*changed)if(row.materialRegionId==badRows.back().regionId)row.alignmentSeconds+=.001;badRows.back().completeRows=changed;
        tryRejected(badRows,longPrepared.bridgeChoices,"same_a_fallback_changed_signed_row_rejected_atomically");
        const auto doc=OttoMaterialIO::sharedDocument(longBodyRoot.getChildFile("otto.ini"),error);
        for(const auto& variant:doc->audio)if((variant.relativePath=="wavs/long.wav"&&variant.sourceAnnotation.getProperty("derivedFrom",{}).toString().isEmpty())
            ||(variant.relativePath=="wavs/wrong.wav"&&variant.sourceAnnotation.getProperty("viewKind",{}).toString()=="vowelBody"))
        {
            auto wrong=longPrepared.choices;auto& choice=wrong.back();choice.audio=longBodyRoot.getChildFile(variant.relativePath);choice.audioId=variant.id;
            choice.regionId=variant.rows.front().materialRegionId;choice.alias=variant.rows.front().name;choice.completeRows=std::make_shared<const std::vector<SampleRegionSetting>>(variant.rows);choice.sustainEvidence.reset();
            tryRejected(wrong,longPrepared.bridgeChoices,variant.relativePath=="wavs/long.wav"?"full_CV_ma_cannot_pose_as_C_free_same_a_body":"wrong_raw_i_body_cannot_pose_as_target_a");
        }
        juce::MemoryBlock originalWave;const auto selectedWave=longPrepared.choices.back().audio;const bool capturedWave=selectedWave.loadFileAsData(originalWave);const char trailing=1;
        if(capturedWave&&selectedWave.appendData(&trailing,1))
        {
            tryRejected(longPrepared.choices,longPrepared.bridgeChoices,"same_a_actual_selected_WAV_SHA_changed_rejected_atomically");
            check("same_a_owned_WAV_fixture_restored",selectedWave.replaceWithData(originalWave.getData(),originalWave.getSize()));
        }
        else check("same_a_owned_WAV_SHA_negative_fixture",false);
        const auto applied=repaired.applyAutomaticMaterialSources(longPrepared.choices,longPrepared.bridgeChoices,repaired.revisionNumber(),error,true);
        const auto repairedData=repaired.snapshot();const auto audit=auditNativeAutomaticMaterialEdges(repairedData);bool scorePreserved=false;
        for(const auto& t:repairedData.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==longNotes[1].id)
            scorePreserved=n.label=="ba"&&n.midiNote==longNotes[1].midiNote&&std::abs(p.startSeconds+n.startSeconds-.5)<1.e-9&&std::abs(n.durationSeconds-longNotes[1].durationSeconds)<1.e-9&&n.materialBoundAlias=="ma";
        check("typed_b_plus_origin_m_a_body_preserves_author_score_and_real_group",!applied.rejected&&scorePreserved&&audit.missing==0&&audit.unbridged==0&&audit.bridged==1);
        ProjectModel cold;const bool reopened=cold.loadSerializedState(repaired.serializeState(),{},error);const auto coldAudit=auditNativeAutomaticMaterialEdges(cold.snapshot());
        check("same_a_typed_b_route_cold_codec_keeps_exact_proven_group",reopened&&coldAudit.missing==0&&coldAudit.unbridged==0&&coldAudit.bridged==1);
        const bool undo=repaired.undo();check("same_a_typed_b_route_is_one_undo",undo&&ProjectModel::canonicalStateFingerprint(repaired.snapshot())==original&&!repaired.canUndo());
    }
    else check("typed_b_same_a_route_resolve_prerequisite",false);
    // source phones/P/C/rows are not changed by acoustic analysis.
    const auto bridgeRoot=root.getChildFile("prefix-bank");bridgeRoot.getChildFile("wavs").createDirectory();
    bool bridgeFixture=writeWave(bridgeRoot.getChildFile("wavs/left.wav"))&&writeWave(bridgeRoot.getChildFile("wavs/donor.wav"))&&writeWave(bridgeRoot.getChildFile("wavs/right.wav"))
        &&bridgeRoot.getChildFile("transcriptions.csv").replaceWithText("name,ph_seq,ph_dur\nleft,a,.5\ndonor,a g a,.12 .05 .23\nright,g a,.05 .35\n")
        &&bridgeRoot.getChildFile("dictionary.json").replaceWithText(R"({"syllables":{"a":["a"],"ga":["g","a"]},"vowels":["a"],"consonants":["g"],"special":[]})");
    CommunityDatasetIO::Dataset dataset;CommunityDatasetIO::Dictionary dictionary;CommunityDatasetIO::Report importReport;CommunityDatasetIO::Plan plan;CommunityDatasetIO::Options importOptions;importOptions.confirmNucleusAsAlignmentAndConsonant=true;
    bridgeFixture=bridgeFixture&&CommunityDatasetIO::read(bridgeRoot,dataset,importReport)&&CommunityDatasetIO::readDictionary(bridgeRoot.getChildFile("dictionary.json"),dictionary,importReport)
        &&CommunityDatasetIO::planImport(dataset,dictionary,{},importOptions,plan,importReport);
    if(bridgeFixture)for(auto& audio:plan.document.audio)if(audio.relativePath=="wavs/donor.wav")
    {
        for(auto& r:audio.rows)if(r.name=="a")r.name="donor-a-review";
        for(auto& planned:plan.audio)if(planned.audioId==audio.id)planned.rows=audio.rows;
    }
    NativeContextMaterialViews::Report viewReport;
    bridgeFixture=bridgeFixture&&NativeContextMaterialViews::append(plan,{},viewReport,error)&&CommunityDatasetIO::publish(plan,importReport);
    check("signed_complete_C_prefix_fixture",bridgeFixture);
    auto prefixScore=seed(.2,2);auto& prefixNotes=prefixScore.tracks[0].clips[0].notes;prefixNotes[0].label="a";prefixNotes[0].startSeconds=.3;prefixNotes[1].startSeconds=.5;
    NativeAutoMaterialIndex::Prepared prefixMissing;
    const bool prefixReady=bridgeFixture&&NativeAutoMaterialIndex::prepare(prefixScore,"quality-track",{},{{bridgeRoot,UtauMode::classic}},indexOptions,prefixMissing,error);
    check("TopK_retains_independent_C_compatible_body_before_local_fit",prefixReady&&prefixMissing.plan.ready&&prefixMissing.plan.uncovered.empty()
        &&std::any_of(prefixMissing.plan.steps.begin(),prefixMissing.plan.steps.end(),[](const auto& step){return step.incomingBridge.has_value();}));
    // A lead this short cannot host the required consonant even with the bounded
    // overrun, so this still exercises the honest prefixBudget path.
    auto belowFloor=prefixScore;belowFloor.tracks[0].clips[0].notes[0].durationSeconds=.012;belowFloor.tracks[0].clips[0].notes[1].startSeconds=.312;
    NativeAutoMaterialIndex::Prepared floorMissing;
    check("DP_sees_prefixBudget_not_late_Model_failure_or_unbridged",bridgeFixture&&NativeAutoMaterialIndex::prepare(belowFloor,"quality-track",{},{{bridgeRoot,UtauMode::classic}},indexOptions,floorMissing,error)
        &&floorMissing.plan.ready&&floorMissing.quality.prefixRejected>0&&std::any_of(floorMissing.plan.uncovered.begin(),floorMissing.plan.uncovered.end(),[](const auto& gap){return gap.reason=="prefixBudget";}));
    if(NativeAutoMaterialIndex::resolve(floorMissing,error))
    {
        ProjectModel emptyAware;emptyAware.resetDocument(belowFloor);
        const auto applied=emptyAware.applyAutomaticMaterialSources(floorMissing.choices,floorMissing.bridgeChoices,emptyAware.revisionNumber(),error,true,floorMissing.missingNoteIds);
        const auto audit=auditNativeAutomaticMaterialEdges(emptyAware.snapshot());
        check("prefixBudget_uncovered_is_counted_missing_NOT_unbridged",!applied.rejected&&audit.missing>0&&audit.unbridged==0);
    }
    else check("prefixBudget_uncovered_is_counted_missing_NOT_unbridged",false);
    if(prefixReady&&NativeAutoMaterialIndex::resolve(prefixMissing,error))
    {
        ProjectModel cOnly;cOnly.resetDocument(prefixScore);
        const auto applied=cOnly.applyAutomaticMaterialSources(prefixMissing.choices,prefixMissing.bridgeChoices,cOnly.revisionNumber(),error,true);
        const auto snapshot=cOnly.snapshot();const auto audit=auditNativeAutomaticMaterialEdges(snapshot);
        const auto geometry=[](const ProjectData& data)
        {
            juce::MemoryOutputStream stream;
            for(const auto& track:data.tracks)for(const auto& parent:track.clips)
            {
                const auto owner=[&](const ClipData& clip){stream.writeString(clip.id);stream.writeDouble(clip.startSeconds);stream.writeDouble(clip.sourceOffsetSeconds);stream.writeDouble(clip.sourceDurationSeconds);
                    for(const auto& point:clip.sourceTimeMap){stream.writeDouble(point.targetSeconds);stream.writeDouble(point.sourceSeconds);}};
                owner(parent);for(const auto& part:parent.parts)owner(part);
                for(const auto& n:parent.notes)
                {
                    stream.writeString(n.id);stream.writeString(n.nativeProvenance);stream.writeString(n.materialAudioId);stream.writeString(n.materialRegionId);
                    for(double value:{n.startSeconds,n.durationSeconds,n.nativeSourceStartSeconds,n.nativeSourceEndSeconds,n.materialSourceStartSeconds,n.materialSourceEndSeconds})stream.writeDouble(value);
                    stream.writeBool(n.nativeTransition.has_value());if(n.nativeTransition){stream.writeDouble(n.nativeTransition->boundarySourceSeconds);stream.writeString(n.nativeTransition->provenance);}
                    for(const auto& s:n.nativeSegments){stream.writeString(s.id);stream.writeString(s.alias);stream.writeInt(int(s.role));stream.writeString(s.provenance);stream.writeDouble(s.confidence);
                        stream.writeBool(s.stretchable);for(double value:{s.sourceStartSeconds,s.sourceEndSeconds,s.alignmentSeconds,s.overlapSeconds,s.stretchWeight})stream.writeDouble(value);}
                }
            }
            return juce::SHA256(stream.getData(),stream.getDataSize()).toHexString();
        };
        check("zero_prefix_full_C_Model_route_has_no_unbridged_or_missing",!applied.rejected&&audit.missing==0&&audit.unbridged==0&&audit.bridged==1);
        int marked=0;bool withoutMarkerRejected=false;String markedId;
        for(auto track:snapshot.tracks)for(auto& parent:track.clips)for(auto& n:parent.notes)if(n.nativeProvenance==nativeAutomaticCOnlyProvenance)
        {
            ++marked;markedId=n.id;const auto id=n.id;n.nativeProvenance="openvpi-context";NativeVirtualMember member;
            withoutMarkerRejected=!resolveNativeVirtualMember(track,id,member,error);
        }
        check("boundary_at_start_WITHOUT_new_marker_still_strictly_rejected",marked==1&&withoutMarkerRejected);
        const auto beforeDerived=geometry(cOnly.snapshot());bool merged=false;
        for(const auto& ticket:applied.tickets)
        {
            bool bridgeTicket=false;for(const auto& track:snapshot.tracks)for(const auto& parent:track.clips)for(const auto& n:parent.notes)
                if(n.id==ticket.noteId&&n.nativeProvenance==nativeAutomaticCOnlyProvenance)bridgeTicket=true;
            if(!bridgeTicket)continue;
            NoteData raw;raw.id="synthetic-raw-complete-NO-NN";raw.durationSeconds=2;raw.midiNote=raw.sourceMidiCenter=60;raw.sourcePitchMeasured=true;
            for(int i=0;i<=400;++i)raw.contour.push_back({i*.005,0,0,true});
            merged=cOnly.completeMaterialSourceAnalysis(ticket,{raw},error);break;
        }
        check("derived_F0_merge_preserves_C_only_marker_bounds_segments_and_clock_EVERY_field",merged&&geometry(cOnly.snapshot())==beforeDerived);
        const auto bytes=cOnly.serializeState();ProjectModel cold;
        const bool loaded=cold.loadSerializedState(bytes,{},error);int coldMarked=0;bool exact=true;
        if(loaded)for(const auto& track:cold.snapshot().tracks)for(const auto& parent:track.clips)for(const auto& n:parent.notes)if(n.nativeProvenance==nativeAutomaticCOnlyProvenance)
        {++coldMarked;exact&=n.nativeTransition&&std::abs(n.nativeSourceStartSeconds-n.nativeTransition->boundarySourceSeconds)<1.e-9
            &&n.materialSourceStartSeconds<n.nativeSourceStartSeconds&&n.nativeSourceEndSeconds==n.materialSourceEndSeconds;}
        const auto coldAudit=auditNativeAutomaticMaterialEdges(cold.snapshot());
        check("cold_codec_preserves_explicit_C_only_marker_raw_bounds_and_geometry",loaded&&marked==1&&coldMarked==1&&exact&&coldAudit.unbridged==0&&coldAudit.bridged==1&&coldAudit.missing==0);
        auto oldMarkerData=cOnly.snapshot();
        for(auto& track:oldMarkerData.tracks)for(auto& parent:track.clips)for(auto& n:parent.notes)if(n.nativeProvenance==nativeAutomaticCOnlyProvenance)n.nativeProvenance=nativeAutomaticLegacyCOnlyProvenance;
        ProjectModel oldWriter,oldReader;oldWriter.resetDocument(oldMarkerData);const bool oldLoaded=oldReader.loadSerializedState(oldWriter.serializeState(),{},error);
        const auto oldAudit=auditNativeAutomaticMaterialEdges(oldReader.snapshot());
        check("quality2_reader_retains_quality1_C_only_marker_and_cold_geometry",oldLoaded&&oldAudit.bridged==1&&oldAudit.unbridged==0&&oldAudit.missing==0);
        if(!prefixMissing.bridgeChoices.empty()&&!markedId.isEmpty())
        {
            const auto& source=prefixMissing.bridgeChoices.front();
            const auto rebound=cOnly.replaceNoteMaterialSource(markedId,source.audio,*source.completeRows,source.audioId,source.regionId,source.alias,error,true);
            bool markerCleared=false,groupsValid=true;
            const auto reboundData=cOnly.snapshot();
            for(const auto& track:reboundData.tracks)for(const auto& parent:track.clips)for(const auto& n:parent.notes)if(n.id==markedId)markerCleared=n.nativeProvenance!=nativeAutomaticCOnlyProvenance;
            for(const auto& group:reboundData.nativeVirtualGroups)
            {
                const auto track=std::find_if(reboundData.tracks.begin(),reboundData.tracks.end(),[&](const auto& t){return t.id==group.trackId;});NativeVirtualConnectionPlan plan;
                groupsValid&=track!=reboundData.tracks.end()&&resolveNativeVirtualGroup(*track,group,plan,error)&&nativeVirtualOwnersIndependentlyRenderable(*track,plan,error);
            }
            const auto reboundAudit=auditNativeAutomaticMaterialEdges(reboundData);
            check("explicit_raw_VC_rebind_clears_marker_and_rederives_valid_group_geometry",!rebound.rejected&&rebound.changed&&markerCleared&&groupsValid&&reboundAudit.unbridged==0);
            NativeAutoMaterialIndex::Prepared rebuilt;
            const bool readyAgain=NativeAutoMaterialIndex::prepare(reboundData,"quality-track",{},{{bridgeRoot,UtauMode::classic}},indexOptions,rebuilt,error)&&NativeAutoMaterialIndex::resolve(rebuilt,error);
            if(readyAgain)
            {
                auto ambiguous=reboundData;
                for(auto& track:ambiguous.tracks)for(auto& parent:track.clips)if(std::any_of(parent.notes.begin(),parent.notes.end(),[&](const auto& n){return n.id==markedId;})&&!parent.parts.empty())
                {auto extra=parent.parts.front();extra.id="unselected-extra-audio";parent.parts.push_back(std::move(extra));}
                ProjectModel guarded;guarded.resetDocument(ambiguous);const auto unchanged=guarded.contentFingerprint();
                const auto denied=guarded.applyAutomaticMaterialSources(rebuilt.choices,rebuilt.bridgeChoices,guarded.revisionNumber(),error,true,rebuilt.missingNoteIds,true);
                check("explicit_reapply_does_not_delete_multi_owner_authored_audio",denied.rejected&&guarded.contentFingerprint()==unchanged);
            }
            const auto restored=readyAgain?cOnly.applyAutomaticMaterialSources(rebuilt.choices,rebuilt.bridgeChoices,cOnly.revisionNumber(),error,true,rebuilt.missingNoteIds,true):ProjectModel::MaterialSourceReplacementReport{};
            int newMarkers=0;bool sameC=true;const auto restoredData=cOnly.snapshot();
            for(const auto& track:restoredData.tracks)for(const auto& parent:track.clips)for(const auto& n:parent.notes)if(n.nativeProvenance==nativeAutomaticCOnlyProvenance)
            {++newMarkers;sameC&=n.nativeTransition&&std::abs(n.nativeSourceStartSeconds-.12)<1.e-8&&std::abs(n.nativeSourceEndSeconds-.17)<1.e-8;}
            const auto restoredAudit=auditNativeAutomaticMaterialEdges(restoredData);
            check("automatic_reapply_rebuilds_C_only_marker_and_same_complete_C_geometry",readyAgain&&!restored.rejected&&newMarkers==1&&sameC&&restoredAudit.unbridged==0&&restoredAudit.missing==0);
        }
        else check("explicit_rebind_and_automatic_rebuild_prerequisite",false);
    }
    else check("zero_prefix_C_only_Model_and_cold_read_prerequisite",false);
    auto longLeft=prefixScore;longLeft.tracks[0].clips[0].notes[0].durationSeconds=.6;longLeft.tracks[0].clips[0].notes[1].startSeconds=.9;
    NativeAutoMaterialIndex::Prepared prefixAccepted;
    const bool prefixAllowed=bridgeFixture&&NativeAutoMaterialIndex::prepare(longLeft,"quality-track",{},{{bridgeRoot,UtauMode::classic}},indexOptions,prefixAccepted,error);
    check("longer_real_elastic_tail_admits_same_untrimmed_complete_C",prefixAllowed&&prefixAccepted.plan.ready&&prefixAccepted.plan.uncovered.empty()
        &&std::any_of(prefixAccepted.plan.steps.begin(),prefixAccepted.plan.steps.end(),[](const auto& step){return step.incomingBridge.has_value();}));
    if(prefixAllowed&&NativeAutoMaterialIndex::resolve(prefixAccepted,error))
    {
        ProjectModel routed;routed.resetDocument(longLeft);
        const auto applied=routed.applyAutomaticMaterialSources(prefixAccepted.choices,prefixAccepted.bridgeChoices,routed.revisionNumber(),error,true);
        const auto audit=auditNativeAutomaticMaterialEdges(routed.snapshot());
        check("Index_and_Model_prefix_budget_same_clock_fullC_route_unbridged_zero",!applied.rejected&&audit.unbridged==0&&audit.missing==0&&audit.bridged==1);
    }
    else check("Index_and_Model_prefix_budget_same_clock_fullC_route_unbridged_zero",false);
    check("original_fixture_WAV_bytes_unchanged_by_policy",juce::SHA256(wave).toHexString()==waveSHA);
    auto report=juce::var(new juce::DynamicObject());report.getDynamicObject()->setProperty("ok",ok);report.getDynamicObject()->setProperty("checks",checks);
    report.getDynamicObject()->setProperty("epoch",nativeAutomaticMaterialQualityEpoch);report.getDynamicObject()->setProperty("syntheticOnly",true);report.getDynamicObject()->setProperty("actualNNInvoked",false);
    root.getChildFile("verification.json").replaceWithText(juce::JSON::toString(report,true));const auto written=root.getChildFile("verification.txt").replaceWithText(log);
    std::cout<<log;return ok&&written;
}
}
