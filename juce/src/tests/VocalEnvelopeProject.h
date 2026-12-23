#pragma once
#include "../NativeVirtualGroupPlan.h"
#include "../NativeMaterialContinuity.h"
#include "../NativeVocalEnvelope.h"
namespace hachi {
inline bool vocalEnvelopeProject(juce::File file,juce::File out,bool write){
    juce::MemoryBlock bytes;ProjectModel model;juce::String error;if(!file.loadFileAsData(bytes)||!model.loadSerializedState(bytes,file,error)){std::cout<<error<<std::endl;return false;}
    auto tree=juce::ValueTree::readFromData(bytes.getData(),bytes.getSize());
    if(!tree.hasType("HachiShifterProject"))return false;
    std::set<juce::String> touched,exposed;
    std::map<juce::String,vocal::Automatic> fades;
    juce::String report="id\tlabel\tstart_s\tend_s\taction\n";
    auto data=model.snapshot();out.createDirectory();juce::String log="group\tleft\tright\tstart\tend\tavailable_ms\tused_ms\tstatus\n";
    int total=0,members=0,windows=0,joins=0,positive=0,bridges=0,retained=0;
    for(auto& t:data.tracks)if(trackShowsAllNativeRegions(t)&&!t.referenceOnly){
        std::map<juce::String,juce::String> names;std::set<juce::String> grouped;
        for(auto& c:t.clips)for(auto& n:c.notes){names[n.id]=n.label;++total;}
        std::cout<<t.name<<" "<<pitchAlgorithmName(t.pitchAlgorithm)<<" notes="<<names.size()<<" N="<<t.normalizeVolume<<" A="<<t.smoothOverlaps<<std::endl;
        for(auto& group:data.nativeVirtualGroups)if(group.enabled&&group.trackId==t.id){
            NativeVirtualConnectionPlan plan;if(!resolveNativeVirtualGroup(t,group,plan,error)){std::cout<<error<<std::endl;return false;}
            for(auto& m:plan.members){grouped.insert(m.noteId);members++;bridges+=m.transition;}
            for(size_t i=0;i<plan.handovers.size();++i){const auto& h=plan.handovers[i];++joins;double a=h.from,b=h.to;
                const bool manual=std::any_of(group.handoverWindows.begin(),group.handoverWindows.end(),[&](auto& w){return w.leftNoteId==h.leftNoteId&&w.rightNoteId==h.rightNoteId;});
                const bool valid=nativeVirtualHandoverWindowSupport(plan,i,a,b)&&b-a>1.e-7;
                double width=std::max(0.,b-a);juce::String status="cut";
                if(valid){++positive;touched.insert(h.leftNoteId);touched.insert(h.rightNoteId);status="auto";if(manual){status="manual";++retained;}else{
                    auto& left=fades[h.leftNoteId];auto& right=fades[h.rightNoteId];
                    for(auto& m:plan.members){
                        if(m.noteId==h.leftNoteId)left.out=m.spliceOut>0?m.spliceOut:std::min(m.to-m.from,m.to-a);
                        if(m.noteId==h.rightNoteId)right.in=m.spliceIn>0?m.spliceIn:std::min(m.to-m.from,b-m.from);
                    }
                    ++windows;
                }}
                log<<group.id<<"\t"<<names[h.leftNoteId]<<"\t"<<names[h.rightNoteId]<<"\t"<<juce::String(a,7)<<"\t"<<juce::String(b,7)<<"\t"<<juce::String((b-a)*1000,4)<<"\t"<<juce::String(width*1000,4)<<"\t"<<status<<"\n";
            }
            auto verified=plan;
            for(auto& m:verified.members)if(fades.contains(m.noteId)){m.spliceIn=fades.at(m.noteId).in;m.spliceOut=fades.at(m.noteId).out;}
            vocal::bindSpliceFades(verified);
            for(const auto& h:verified.handovers)if(h.to>h.from)for(int j=1;j<10;++j){
                const auto time=h.from+(h.to-h.from)*j/10.;double sum=0;
                for(size_t k=0;k<verified.members.size();++k)sum+=nativeVirtualMemberContribution(verified,k,time);
                if(!std::isfinite(sum)||std::abs(sum-1)>1.e-6){std::cout<<"partition failure "<<time<<" "<<sum<<std::endl;return false;}
            }
        }
        const auto lane=tree.getChildWithProperty("id",t.id);
        for(const auto& c:t.clips)for(const auto& n:c.notes){
            auto action=juce::String("splice-fades");const auto start=c.startSeconds+n.startSeconds;
            if(write&&fades.contains(n.id)){
                auto node=lane.getChildWithProperty("id",c.id).getChildWithProperty("id",n.id);if(!node.hasType("Note"))return false;
                const auto& f=fades.at(n.id);
                if(f.in>0)node.setProperty("spliceFadeIn",f.in,nullptr);
                if(f.out>0)node.setProperty("spliceFadeOut",f.out,nullptr);
            }
            if(!touched.contains(n.id)){
                const ClipData* src=&c;if(!c.parts.empty()){src=nullptr;for(auto& part:c.parts)if(part.id==n.clipPartId)src=&part;}
                if(!src||src->sourceFile==juce::File{}||src->sourceFile.hasFileExtension("mid;midi;ust;ustx"))action="score-only";
                else if(n.connectedToPrevious||n.connectedToNext||grouped.contains(n.id))action="continuous-cut";
                else {
                    auto node=lane.getChildWithProperty("id",c.id).getChildWithProperty("id",n.id);if(!node.hasType("Note"))return false;
                    action="exposed-edges";exposed.insert(n.id);
                    if(write&&n.spliceFadeIn==0&&src->fadeInSeconds==0&&src->crossfadeInSeconds==0)node.setProperty("spliceFadeIn",std::min(.003,n.durationSeconds*.04),nullptr);
                    if(write&&n.spliceFadeOut==0&&src->fadeOutSeconds==0&&src->crossfadeOutSeconds==0)node.setProperty("spliceFadeOut",std::min(.008,n.durationSeconds*.06),nullptr);
                }
            }
            report<<n.id<<"\t"<<n.label<<"\t"<<juce::String(start,6)<<"\t"<<juce::String(start+n.durationSeconds,6)<<"\t"<<action<<"\n";
        }
    }
    std::cout<<"notes="<<total<<" grouped="<<members<<" VC="<<bridges<<" joins="<<joins<<" positive="<<positive<<" new="<<windows<<" retained="<<retained<<std::endl;
    if(!out.getChildFile("seams.tsv").replaceWithText(log))return false;
    if(!out.getChildFile("notes.tsv").replaceWithText(report)||!total)return false;
    std::cout<<"covered="<<touched.size()<<" exposed="<<exposed.size()<<std::endl;
    if(!write)return true;
    const auto target=file.getSiblingFile(file.getFileNameWithoutExtension()+"-SpliceFades.hjpx");if(target.exists())return false;
    juce::MemoryOutputStream stream;tree.writeToStream(stream);ProjectModel verify;
    if(!verify.loadSerializedState(stream.getMemoryBlock(),target,error)){std::cout<<error<<std::endl;return false;}
    int count=0;const auto changed=verify.snapshot();
    for(const auto& t:changed.tracks)for(auto& c:t.clips)for(auto& n:c.notes)if(fades.contains(n.id)){
        const auto& f=fades.at(n.id);
        if((f.in>0&&std::abs(n.spliceFadeIn-f.in)>1.e-8)||(f.out>0&&std::abs(n.spliceFadeOut-f.out)>1.e-8))return false;
        ++count;
    }
    if(count!=int(fades.size())||!target.create().wasOk()||!target.replaceWithData(stream.getData(),stream.getDataSize()))return false;
    ProjectModel cold;if(!cold.load(target,error)||cold.contentFingerprint()!=verify.contentFingerprint())return false;
    std::cout<<"verified="<<count<<" "<<target.getFullPathName()<<std::endl;return true;
}
}
