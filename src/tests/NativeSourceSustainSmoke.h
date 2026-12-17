#pragma once
#include "../NativeSourceReplacementPlan.h"
#include "../NativeNoteTiming.h"
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
// Pure clock/evidence and existing Model/edit entry points only. These checks
// do not claim PCM clarity, actual-renderer F0 tracking, or listening acceptance.
inline bool runNativeSourceSustainSmoke(const juce::File& output)
{
    if(output.createDirectory().failed())return false;
    bool ok=true;int checks=0;juce::String log,error;
    const auto check=[&](const juce::String& name,bool pass){++checks;ok&=pass;log+=name+"="+(pass?"PASS":"FAIL")+"\n";};
    const juce::String sha=juce::String::repeatedString("a",64);
    const auto rowFor=[](double duration){SampleRegionSetting row;row.name="fixture";row.materialAudioId="fixture-audio";row.materialRegionId="fixture-row";row.regionStartSeconds=2.3;row.regionEndSeconds=2.3+duration;row.alignmentSeconds=2.3;return row;};
    enum Shape{flat,vibrato,measurementJitter,attackRelease,linearGlide,linearDownGlide,jitterGlideUp,jitterGlideDown,unvoiced,uShape};
    const auto pointsFor=[](const SampleRegionSetting& row,int shape,double centre)
    {
        std::vector<NativeSourcePitchPoint> points;const auto duration=row.regionEndSeconds-row.regionStartSeconds;
        const auto count=static_cast<int>(std::round(duration/.005));
        for(int i=0;i<=count;++i)
        {
            const auto time=duration*i/count;double baseline=centre,midi=centre;
            if(shape==vibrato)midi+=.8*std::sin(juce::MathConstants<double>::twoPi*6*time);
            if(shape==measurementJitter){baseline+=.06*(i%2?1:-1)+.02*std::sin(juce::MathConstants<double>::twoPi*5*time);midi=baseline+.8*std::sin(juce::MathConstants<double>::twoPi*6*time);}
            if(shape==attackRelease){baseline+=time<.04-1.e-9?4:time>duration-.03+1.e-9?-1.5:0;midi=baseline+.25*std::sin(juce::MathConstants<double>::twoPi*6*time);}
            if(shape==linearGlide)baseline=midi=centre+3*time/duration;
            if(shape==linearDownGlide)baseline=midi=centre-3*time/duration;
            if(shape==jitterGlideUp||shape==jitterGlideDown){baseline+=(shape==jitterGlideUp?3:-3)*time/duration+.06*(i%2?1:-1)+.02*std::sin(juce::MathConstants<double>::twoPi*5*time);midi=baseline+.8*std::sin(juce::MathConstants<double>::twoPi*6*time);}
            if(shape==uShape)baseline=midi=centre+4*std::pow(time/duration-.5,2);
            points.push_back({row.regionStartSeconds+time,static_cast<float>(midi),static_cast<float>(baseline),shape!=unvoiced});
        }
        return points;
    };
    const auto samePoints=[](const auto& a,const auto& b)
    {
        if(a.size()!=b.size())return false;for(std::size_t i=0;i<a.size();++i)
            if(a[i].sourceSeconds!=b[i].sourceSeconds||a[i].midi!=b[i].midi||a[i].withoutVibratoMidi!=b[i].withoutVibratoMidi||a[i].voiced!=b[i].voiced)return false;
        return true;
    };
    const auto plan=[&](const SampleRegionSetting& row,double duration,const std::optional<NativeSustainEvidence>& evidence,
        std::vector<NativeScoreMaterialGroup>& result,juce::StringArray* diagnostics=nullptr)
    {
        NativeScoreMaterialSource node;node.noteId="fixture-note";node.audioId=row.materialAudioId;node.regionId=row.materialRegionId;
        node.row=row;node.scoreStart=5;node.scoreDuration=duration;node.sustainEvidence=evidence;
        return planNativeScoreMaterialClocks({node},result,error,diagnostics);
    };
    for(const auto sourceDuration:{.12,.18,.35,.9})for(const auto centre:{45.0,69.0,88.0})
        for(int shape=flat;shape<=uShape;++shape)
        {
            const auto row=rowFor(sourceDuration);const auto points=pointsFor(row,shape,centre);const auto before=points;
            const auto evidence=deriveNativeSustainEvidence(row,points,sha,"synthetic-known-source-grid-v1");
            const auto label="src="+juce::String(sourceDuration)+" midi="+juce::String(centre)+" shape="+juce::String(shape);
            // A 900 ms U has a genuinely slow, >80 ms central kernel; a
            // 120/180/350 ms U does not. Never use target duration to infer it.
            const bool expected=shape==flat||shape==vibrato||shape==measurementJitter||(shape==attackRelease&&sourceDuration>=.18)||(shape==uShape&&sourceDuration>=.9);
            check(label+" honest kernel",bool(evidence)==expected);
            if(evidence)
            {
                check(label+" true source support",validateNativeSustainEvidence(*evidence,row,sha,error)
                    &&evidence->bodyEnd-evidence->bodyBegin>=.08-1.e-8&&evidence->maximumSourceGapSeconds<=.0125+1.e-8);
                if(shape==attackRelease)check(label+" attack release excluded",evidence->bodyBegin>=row.regionStartSeconds+.04-1.e-8&&evidence->bodyEnd<=row.regionEndSeconds-.03+1.e-8);
            }
            for(const auto target:{.12,.5,1.0,2.0,6.0})
            {
                std::vector<NativeScoreMaterialGroup> groups,legacy;juce::StringArray risks;
                const auto planned=plan(row,target,evidence,groups,&risks);const auto old=plan(row,target,{},legacy);
                check(label+" target="+juce::String(target)+" editable",planned&&old&&groups.size()==1&&legacy.size()==1);
                if(!planned||groups.size()!=1||!old||legacy.size()!=1)continue;
                const auto& clock=groups.front().clock;bool monotonic=clock.size()>=2;
                for(std::size_t i=1;i<clock.size();++i)monotonic&=clock[i].targetSeconds>clock[i-1].targetSeconds&&clock[i].sourceSeconds>clock[i-1].sourceSeconds;
                check(label+" full source and P coverage",monotonic&&std::abs(clock.front().sourceSeconds-row.regionStartSeconds)<1.e-8
                    &&std::abs(clock.back().sourceSeconds-row.regionEndSeconds)<1.e-8&&std::abs(clock.front().targetSeconds-5)<1.e-8&&std::abs(clock.back().targetSeconds-(5+target))<1.e-8);
                if(evidence)
                {
                    const auto head=evidence->bodyBegin-row.regionStartSeconds,tail=row.regionEndSeconds-evidence->bodyEnd;
                    if(target>head+tail+1.e-9)
                    {
                        check(label+" edge duration not multiplied20",std::abs(nativeTargetTimeAt(clock,evidence->bodyBegin)-5-head)<1.e-7
                            &&std::abs((5+target)-nativeTargetTimeAt(clock,evidence->bodyEnd)-tail)<1.e-7);
                        if(shape==attackRelease&&target>=.5)
                        {
                            // Source attack still exists at its original pitch;
                            // it is no longer present 200 ms into the target.
                            const auto attackSource=nativeSourceTimeAt(clock,5+.02);
                            const auto laterSource=nativeSourceTimeAt(clock,5+.2);
                            check(label+" attack retained but not sustained",std::abs(attackSource-(row.regionStartSeconds+.02))<1.e-7
                                &&laterSource>=evidence->bodyBegin&&laterSource<=evidence->bodyEnd);
                        }
                    }
                    else
                    {
                        bool same=true;for(int i=0;i<=20;++i){const auto source=row.regionStartSeconds+sourceDuration*i/20;const auto a=nativeTargetTimeAt(clock,source),b=nativeTargetTimeAt(legacy.front().clock,source);same&=std::abs(a-b)<1.e-7;}
                        check(label+" short target legacy fallback",same&&!risks.isEmpty());
                    }
                }
                else
                {
                    bool same=clock.size()==legacy.front().clock.size();for(std::size_t i=0;same&&i<clock.size();++i)same&=clock[i].sourceSeconds==legacy.front().clock[i].sourceSeconds&&clock[i].targetSeconds==legacy.front().clock[i].targetSeconds;
                    check(label+" no evidence keeps original clock",same&&!risks.isEmpty());
                }
            }
            check(label+" immutable rawF0 and baseline",samePoints(points,before));
            if(shape==vibrato){double low=1000,high=-1000;for(const auto& p:points){low=std::min(low,double(p.midi));high=std::max(high,double(p.midi));}check(label+" vibrato depth not reduced",high-low>1.0);}
        }
    auto row=rowFor(.35);auto points=pointsFor(row,attackRelease,69);auto evidence=deriveNativeSustainEvidence(row,points,sha,"synthetic-known-source-grid-v1");
    check("base evidence exists",bool(evidence));if(!evidence)return false;
    check("window regression derivation version observable",evidence->derivationVersion==2);
    auto oldVersion=*evidence;oldVersion.derivationVersion=1;check("old adjacent-difference receipt not reused as v2",!validateNativeSustainEvidence(oldVersion,row,sha,error));
    {
        for(const auto duration:{.12,.35})
        {
            const auto steppedRow=rowFor(duration);auto stepped=pointsFor(steppedRow,flat,69);
            const auto boundary=steppedRow.regionStartSeconds+duration*.5;
            for(auto& p:stepped)if(p.sourceSeconds>=boundary){p.midi+=4;p.withoutVibratoMidi+=4;}
            const auto before=stepped;const auto stepEvidence=deriveNativeSustainEvidence(steppedRow,stepped,sha,"two-level-known-source-grid-v2");
            check("two-level jump cannot become one supported body "+juce::String(duration),duration<.16?!stepEvidence:
                stepEvidence&&(stepEvidence->bodyEnd<boundary||stepEvidence->bodyBegin>=boundary));
            check("two-level source pitch unchanged "+juce::String(duration),samePoints(stepped,before));
        }
        const auto cappedRow=rowFor(.9);const auto cappedPoints=pointsFor(cappedRow,flat,69);NativeSustainConfig cap;cap.maximumSourcePoints=32;
        check("bounded source-domain search refuses oversize without decimation",!deriveNativeSustainEvidence(cappedRow,cappedPoints,sha,"bounded-domain-v2",cap));
        const auto oversizedRow=rowFor(3);const auto oversized=pointsFor(oversizedRow,flat,69);
        check("default budget returns unknown for oversized genuine stable source",!deriveNativeSustainEvidence(oversizedRow,oversized,sha,"oversized-domain-v2"));
        const auto curvedRow=rowFor(.18);auto curved=pointsFor(curvedRow,uShape,69);
        for(std::size_t i=0;i<curved.size();++i){const float jitter=i%2?.01f:-.01f;curved[i].midi+=jitter;curved[i].withoutVibratoMidi+=jitter;}
        const auto curvedBefore=curved;
        check("short symmetric U with measurement noise is not OLS-zero stable",!deriveNativeSustainEvidence(curvedRow,curved,sha,"noisy-U-v2")&&samePoints(curved,curvedBefore));
    }
    auto wrong=*evidence;wrong.audioSha256=juce::String::repeatedString("b",64);check("SHA stale explicitly rejected",!validateNativeSustainEvidence(wrong,row,sha,error)&&error.contains("SHA"));
    wrong=*evidence;wrong.rowBegin+=.001;check("row stale explicitly rejected",!validateNativeSustainEvidence(wrong,row,sha,error)&&error.contains("domain"));
    wrong=*evidence;wrong.vowelBegin+=.001;check("V stale explicitly rejected",!validateNativeSustainEvidence(wrong,row,sha,error));
    wrong=*evidence;wrong.derivationVersion=99;check("unknown algorithm rejected",!validateNativeSustainEvidence(wrong,row,sha,error));
    wrong=*evidence;wrong.bodyEnd=wrong.bodyBegin+.01;check("short forged source support rejected",!validateNativeSustainEvidence(wrong,row,sha,error));
    check("unknown SHA and provenance cannot derive",!deriveNativeSustainEvidence(row,points,"path-only", "receipt")&&!deriveNativeSustainEvidence(row,points,sha,""));
    auto sparse=points;for(auto& p:sparse)p.voiced=false;check("no voiced support is unknown not fake confidence",!deriveNativeSustainEvidence(row,sparse,sha,"receipt"));
    sparse={points.front(),points.back()};check("two endpoints cannot manufacture source support",!deriveNativeSustainEvidence(row,sparse,sha,"receipt"));
    sparse=points;for(auto& p:sparse)if(p.sourceSeconds>row.regionStartSeconds+.08&&p.sourceSeconds<row.regionEndSeconds-.08)p.voiced=false;
    check("UV hole never bridged into kernel",!deriveNativeSustainEvidence(row,sparse,sha,"receipt"));
    sparse=points;sparse[10].sourceSeconds=sparse[9].sourceSeconds;check("duplicate source grid rejected",!deriveNativeSustainEvidence(row,sparse,sha,"receipt"));
    auto authored=row;authored.vowelSplitsExplicit=true;NativeSegment first;first.alias="named-a";first.role=NativeSegmentRole::vowel;first.sourceStartSeconds=authored.regionStartSeconds;first.sourceEndSeconds=authored.regionStartSeconds+.1;first.stretchWeight=2;
    auto second=first;second.alias="named-b";second.sourceStartSeconds=first.sourceEndSeconds;second.sourceEndSeconds=authored.regionEndSeconds;second.stretchWeight=.5;authored.segments={first,second};
    const auto authoredBefore=pronunciationSegmentsFor(authored),authoredAfter=nativeSustainSegmentsFor(authored,evidence);
    bool sameAuthored=authoredBefore.size()==authoredAfter.size();for(std::size_t i=0;sameAuthored&&i<authoredBefore.size();++i)sameAuthored&=authoredBefore[i].sourceStartSeconds==authoredAfter[i].sourceStartSeconds&&authoredBefore[i].sourceEndSeconds==authoredAfter[i].sourceEndSeconds&&authoredBefore[i].stretchWeight==authoredAfter[i].stretchWeight;
    check("author explicit regions and weights not overridden",!deriveNativeSustainEvidence(authored,points,sha,"receipt")&&sameAuthored);
    // C/P/velocity use their existing authority; only post-C/P V is eligible.
    auto cp=row;cp.alignmentSeconds=cp.regionStartSeconds+.03;cp.fixedDurationSeconds=.055;
    auto cpEvidence=deriveNativeSustainEvidence(cp,pointsFor(cp,flat,55),sha,"receipt");
    NativeScoreMaterialSource cpNode;cpNode.noteId="cp";cpNode.row=cp;cpNode.scoreStart=5;cpNode.scoreDuration=2;cpNode.consonantVelocity=150;cpNode.sustainEvidence=cpEvidence;
    std::vector<NativeScoreMaterialGroup> cpGroups;const auto cpOk=planNativeScoreMaterialClocks({cpNode},cpGroups,error);
    check("P and consonant velocity anchors unchanged",cpOk&&cpGroups.size()==1
        &&std::abs(nativeTargetTimeAt(cpGroups.front().clock,cp.alignmentSeconds)-5)<1.e-7
        &&std::abs(nativeTargetTimeAt(cpGroups.front().clock,cp.regionStartSeconds+.055)-nativeTargetTimeAt(cpGroups.front().clock,cp.regionStartSeconds)-.055*backend::consonantVelocityScale(150))<1.e-7);
    // Deliberately huge head/tail: valid kernel exists, but .12 target cannot
    // contain it. Advisory protection must fall back rather than gate the edit.
    auto longRow=rowFor(.9);auto longPoints=pointsFor(longRow,linearGlide,69);
    for(auto& p:longPoints)if(p.sourceSeconds>=longRow.regionStartSeconds+.3&&p.sourceSeconds<=longRow.regionStartSeconds+.4)p.withoutVibratoMidi=69;
    auto longEvidence=deriveNativeSustainEvidence(longRow,longPoints,sha,"receipt");std::vector<NativeScoreMaterialGroup> shortGroups;juce::StringArray shortRisks;
    check("short-target fixture has genuine middle support",bool(longEvidence));
    if(longEvidence)
    {
        NativeScoreMaterialSource q;q.noteId="tight";q.row=longRow;q.scoreStart=5;q.sustainEvidence=longEvidence;
        q.audioId=longRow.materialAudioId;q.regionId=longRow.materialRegionId;
        q.automaticQuality.epoch=nativeAutomaticMaterialQualityEpoch;
        const double span=longRow.regionEndSeconds-longRow.regionStartSeconds;
        const double kernel=longEvidence->bodyEnd-longEvidence->bodyBegin;
        q.scoreDuration=span-kernel+.001;
        std::vector<NativeScoreMaterialGroup> tight;
        const bool guarded=juce::SystemStats::getEnvironmentVariable("HACHI_MLD_BODY_BUDGET",{}).trim()=="1";
        const bool valid=planNativeScoreMaterialClocks({q},tight,error)&&tight.size()==1;
        const double allocated=valid?nativeTargetTimeAt(tight[0].clock,longEvidence->bodyEnd)-nativeTargetTimeAt(tight[0].clock,longEvidence->bodyBegin):0.;
        check("automatic_positive_sliver_does_not_starve_sustain",valid&&std::abs(allocated-(guarded?q.scoreDuration*kernel/span:.001))<1.e-7);
    }
    check("insufficient head-tail budget keeps usable old clock",longEvidence&&plan(longRow,.12,longEvidence,shortGroups,&shortRisks)&&!shortRisks.isEmpty()
        &&std::abs(nativeTargetTimeAt(shortGroups.front().clock,longRow.regionStartSeconds+.45)-5.06)<1.e-7);
    // Canonical score clock survives further stretching; unregistered hand-cut
    // maps do NOT acquire this policy just because a pitch pointer is present.
    std::vector<NativeScoreMaterialGroup> canonical;check("canonical fixture planned",plan(row,1,evidence,canonical));
    ClipData owner;owner.id="owner";owner.startSeconds=0;owner.durationSeconds=1;owner.sourceOffsetSeconds=row.regionStartSeconds;owner.sourceDurationSeconds=.35;
    owner.materialSourceFingerprint=sha;owner.nativeSourcePitchComplete=true;owner.nativeSourcePitch=std::make_shared<const std::vector<NativeSourcePitchPoint>>(points);
    if(!canonical.empty())for(const auto& p:canonical.front().clock)owner.sourceTimeMap.push_back({p.targetSeconds-5,p.sourceSeconds-row.regionStartSeconds});
    NoteData note;note.id="edit";note.startSeconds=0;note.durationSeconds=1;note.label=row.name;note.consonantSeconds=0; // this fixture's row has no C (NoteData otherwise defaults to 40 ms)
    note.nativeScoreMaterialAligned=true;note.nativeSourceStartSeconds=note.materialSourceStartSeconds=row.regionStartSeconds;note.nativeSourceEndSeconds=note.materialSourceEndSeconds=row.regionEndSeconds;note.materialAudioId=row.materialAudioId;note.materialRegionId=row.materialRegionId;note.nativeSegments=SampleSettings::nativeSegmentsFor(row);owner.notes={note};
    const auto enlarged=planNativeNoteMove(owner,{"edit"},5,0,NativeNoteTimeEdit::rightEdge);
    const auto enlargedClock=enlarged?nativeClipClock(enlarged->clip):std::vector<SourceTimePoint>{};
    check("canonical edge budget preserved by existing resize",enlarged&&std::abs(enlarged->delta-5)<1.e-7
        &&std::abs(nativeTargetTimeAt(enlargedClock,evidence->bodyBegin-row.regionStartSeconds)-(evidence->bodyBegin-row.regionStartSeconds))<1.e-7
        &&enlarged->clip.nativeSourcePitch==owner.nativeSourcePitch);
    auto manual=owner;manual.durationSeconds=.7;manual.notes.front().durationSeconds=.7;manual.notes.front().nativeScoreMaterialAligned=false;
    manual.notes.front().materialAudioId.clear();manual.notes.front().materialRegionId.clear();manual.sourceTimeMap={{0,0},{.18,.05},{.42,.25},{.7,.35}};
    for(const bool registered:{false,true})
    {
        auto custom=manual;custom.notes.front().nativeScoreMaterialAligned=registered;
        if(registered){custom.notes.front().materialAudioId=row.materialAudioId;custom.notes.front().materialRegionId=row.materialRegionId;}
        check("custom map recognized as noncanonical "+juce::String(int(registered)),!nativeSustainClockIsCanonical(row,*evidence,nativeClipClock(custom),custom.sourceOffsetSeconds));
        const auto edited=planNativeNoteMove(custom,{"edit"},.4,0,NativeNoteTimeEdit::rightEdge);
        bool preserved=bool(edited)&&std::abs(edited->delta-.4)<1.e-7;
        if(edited)for(const auto& p:custom.sourceTimeMap)
        {
            const auto expected=p.targetSeconds*1.1/.7;
            preserved&=std::abs(nativeTargetTimeAt(nativeClipClock(edited->clip),p.sourceSeconds)-expected)<1.e-7;
            preserved&=std::any_of(edited->clip.sourceTimeMap.begin(),edited->clip.sourceTimeMap.end(),[&](const auto& knot)
                {return std::abs(knot.sourceSeconds-p.sourceSeconds)<1.e-7&&std::abs(knot.targetSeconds-expected)<1.e-7;});
        }
        check("nonzero offset custom map editable and not replaced "+juce::String(int(registered)),preserved&&edited->clip.sourceOffsetSeconds==custom.sourceOffsetSeconds&&edited->clip.nativeSourcePitch==custom.nativeSourcePitch);
    }
    {
        // A raw note may explicitly protect a C prefix. The old editor warp is
        // then PIECEWISE in target time, not whole-note proportional scaling.
        // Keep every original authored source knot and its nonuniform shape;
        // sustain evidence must neither override C nor canonicalize this map.
        auto custom=manual;custom.notes.front().consonantSeconds=.04;
        const auto edited=planNativeNoteMove(custom,{"edit"},.4,0,NativeNoteTimeEdit::rightEdge);
        bool preserved=bool(edited)&&std::abs(edited->delta-.4)<1.e-7;
        if(edited)
        {
            const auto clock=nativeClipClock(edited->clip);
            for(const auto& p:custom.sourceTimeMap)
            {
                const auto expected=p.targetSeconds<=.04?p.targetSeconds:.04+(p.targetSeconds-.04)*(1.1-.04)/(.7-.04);
                preserved&=std::abs(nativeTargetTimeAt(clock,p.sourceSeconds)-expected)<1.e-7;
                preserved&=std::any_of(edited->clip.sourceTimeMap.begin(),edited->clip.sourceTimeMap.end(),[&](const auto& knot)
                    {return std::abs(knot.sourceSeconds-p.sourceSeconds)<1.e-7&&std::abs(knot.targetSeconds-expected)<1.e-7;});
            }
            const auto originalCSource=nativeSourceTimeAt(nativeClipClock(custom),.04);
            preserved&=std::abs(nativeTargetTimeAt(clock,originalCSource)-.04)<1.e-7;
        }
        check("unregistered custom map retains explicit C and every author knot",preserved
            &&edited->clip.sourceOffsetSeconds==custom.sourceOffsetSeconds&&edited->clip.nativeSourcePitch==custom.nativeSourcePitch);
    }
    // Real Model preflight checks the evidence against bytes of the SAME
    // physical file, not its path/alias. Stale evidence is ignored explicitly,
    // never a reason to reject a manual binding or mute it additionally.
    const auto wav=output.getChildFile("sustain-fixture.wav");
    {juce::AudioBuffer<float> pcm(1,144000);for(int i=0;i<pcm.getNumSamples();++i)pcm.setSample(0,i,.1f*std::sin(juce::MathConstants<double>::twoPi*220*i/48000.0));auto stream=wav.createOutputStream();juce::WavAudioFormat format;std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);check("Model SHA fixture written",writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples()));}
    const auto physicalSha=juce::SHA256(wav).toHexString();auto physicalEvidence=deriveNativeSustainEvidence(row,points,physicalSha,"synthetic-known-source-grid-v1");
    {
        auto bare=manual;bare.sourceFile=wav;bare.materialSourceFingerprint.clear();bare.nativeSourcePitchComplete=false;bare.nativeSourcePitch.reset();
        TrackData bareTrack;bareTrack.id="unregistered-track";bareTrack.trackType=TrackType::hachi;bareTrack.clips={bare};ProjectData bareData;bareData.tracks={bareTrack};ProjectModel bareModel;bareModel.resetDocument(bareData);
        const auto originalMidi=bare.notes.front().midiNote;const auto split=bareModel.splitNote("edit",.3);
        bareModel.transposeNote("edit",2);bareModel.resizeNote("edit",0,.4);
        const auto splitData=bareModel.snapshot();bool foundEdited=false,foundSplit=false;
        for(const auto& t:splitData.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)
        {if(n.id=="edit")foundEdited=n.midiNote==originalMidi+2&&std::abs(n.durationSeconds-.4)<1.e-6&&n.materialAudioId.isEmpty();if(n.id==split)foundSplit=true;}
        check("unregistered unknown-pitch handcut split tune resize stay enabled",split.isNotEmpty()&&foundEdited&&foundSplit);
        bareData.tracks.front().clips.clear();ProjectModel imported;imported.resetDocument(bareData);
        check("unregistered WAV import needs no sustain receipt",imported.addAudioFile(wav,3,0,bareTrack.id).isNotEmpty());
    }
    ProjectData data;TrackData track;track.id="score-track";track.trackType=TrackType::hachi;ClipData score;score.id="score";score.sourceFile=output.getChildFile("score.ustx");score.durationSeconds=12;score.sourceDurationSeconds=12;NoteData scoreNote;scoreNote.id="score-note";scoreNote.startSeconds=5;scoreNote.durationSeconds=2;scoreNote.midiNote=69;score.notes={scoreNote};track.clips={score};data.tracks={track};ProjectModel model;model.resetDocument(data);
    auto rows=std::make_shared<const std::vector<SampleRegionSetting>>(std::vector<SampleRegionSetting>{row});ProjectModel::MaterialSourceChoice choice;choice.noteId=scoreNote.id;choice.audio=wav;choice.completeRows=rows;choice.audioId=row.materialAudioId;choice.regionId=row.materialRegionId;choice.alias=row.name;choice.sustainEvidence=physicalEvidence;
    const auto before=model.contentFingerprint();const auto revision=model.revisionNumber();
    const auto good=model.replaceNotesMaterialSources({choice},revision,error,false);check("matching physical SHA accepted without mutation",!good.rejected&&good.changed&&model.contentFingerprint()==before&&model.revisionNumber()==revision);
    choice.sustainEvidence=evidence;const auto stale=model.replaceNotesMaterialSources({choice},revision,error,false);bool explicitStale=false;for(const auto& diagnostic:stale.diagnostics)explicitStale|=diagnostic.contains("Ignored source sustain evidence")&&diagnostic.contains("SHA");
    check("stale SHA ignored explicitly without new manual gate",!stale.rejected&&stale.changed&&explicitStale&&model.contentFingerprint()==before);
    check("test source bytes unchanged",physicalSha==juce::SHA256(wav).toHexString());
    const auto written=output.getChildFile("native-source-sustain-verification.txt").replaceWithText(log);
    std::cout<<"native_source_sustain="<<ok<<" checks="<<checks<<std::endl;if(!ok)std::cerr<<log<<std::endl;return ok&&written;
}
}
