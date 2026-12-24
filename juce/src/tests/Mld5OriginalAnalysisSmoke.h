#pragma once
#include "../Mld5OriginalAnalysis.h"
#include "../backend/MelodyneImporter.h"
#include <iostream>
#include <map>

namespace hachi::tests
{
// Real MPD ingress + project codec, not a pitch or audio equivalence test.
inline bool smokeMld5OriginalAnalysis(const juce::File& input,const juce::File& output)
{
    if(!input.existsAsFile()||output.exists()||output.createDirectory().failed())return false;
    juce::String log,error;bool ok=true;
    const auto check=[&](const char* name,bool pass){ok&=pass;log<<name<<"="<<(pass?"PASS":"FAIL")<<"\n";};
    const auto before=juce::SHA256(input).toHexString();
    backend::MelodyneImportOptions options;options.recursiveMediaSearch=false;
    const auto imported=backend::MelodyneImporter::importProject(input,error,{},options);
    check("production_import",imported.has_value());
    using Facts=std::map<juce::String,juce::ValueTree>;
    const auto collect=[&](const ProjectData& data){
        Facts result;
        const auto visit=[&](const auto& self,const ClipData& c,const juce::String& path)->void {
            const auto key=path+"/"+c.id;
            if(const auto& facts=c.mld5OriginalAnalysis){
                check("raw_provenance_matches_input",facts->mpdSha256.equalsIgnoreCase(before)&&validMld5OriginalAnalysis(*facts));
                check("raw_facts_unique_owner_and_encodable",result.emplace(key,mld5OriginalAnalysisToValueTree(*facts)).second&&result.at(key).isValid());
            }
            for(const auto& part:c.parts)self(self,part,key);
        };
        for(const auto& track:data.tracks)for(const auto& clip:track.clips)visit(visit,clip,track.id);
        return result;
    };
    if(imported){
        auto data=imported->project;
        const auto original=collect(data);
        check("original_analysis_present",!original.empty());
        if(!original.empty()){
            auto unsupported=original.begin()->second.createCopy();unsupported.setProperty("version",-1,nullptr);
            check("unsupported_original_analysis_is_not_admitted",!mld5OriginalAnalysisFromValueTree(unsupported));
        }
        ProjectModel live,cold;live.resetDocument(std::move(data));
        const auto file=output.getChildFile("analysis-roundtrip.hjpx");
        const bool reopened=live.save(file,error)&&cold.load(file,error);
        check("cold_reload",reopened);
        auto restored=reopened?collect(cold.snapshot()):Facts{};
        bool same=restored.size()==original.size();
        for(const auto& [id,tree]:original){const auto i=restored.find(id);same&=i!=restored.end()&&tree.isEquivalentTo(i->second);}
        check("original_arrays_and_metadata_equal_after_reload",same&&!original.empty());
        log<<"original_analysis_owners="<<juce::String(juce::int64(original.size()))<<"\n";
        if(reopened && !restored.empty())
        {
            // Corrupt one finite-sized lane in a serialized copy, not the
            // source file. The exact same loader must drop only that fact.
            auto bytes=cold.serializeState(file);
            auto tree=juce::ValueTree::readFromData(bytes.getData(),bytes.getSize());
            juce::ValueTree owner,fact;
            const auto locate=[&](const auto& self,const juce::ValueTree& node)->bool {
                if(node.hasType("Clip"))
                {
                    const auto child=node.getChildWithName("Mld5OriginalAnalysis");
                    if(child.isValid()){owner=node;fact=child;return true;}
                }
                for(const auto& child:node)if(self(self,child))return true;
                return false;
            };
            const bool found=locate(locate,tree);
            auto lane=fact.getChildWithName("Periods");
            const auto* raw=lane.getProperty("f32le").getBinaryData();
            if(found&&raw&&raw->getSize()>0)
            {
                auto corrupt=*raw;static_cast<unsigned char*>(corrupt.getData())[0]^=1u;
                lane.setProperty("f32le",juce::var(corrupt),nullptr);
                juce::MemoryOutputStream damaged;tree.writeToStream(damaged);
                owner.removeChild(fact,nullptr);
                juce::MemoryOutputStream absent;tree.writeToStream(absent);
                ProjectModel bad,expected;
                const bool loaded=bad.loadSerializedState(damaged.getMemoryBlock(),file,error)
                    &&expected.loadSerializedState(absent.getMemoryBlock(),file,error);
                check("cold_corruption_drops_only_the_damaged_original_analysis",loaded
                    &&collect(bad.snapshot()).size()+1==restored.size()
                    &&bad.serializeState(file)==expected.serializeState(file));
            }
            else check("editable_copy_contains_a_binary_period_lane",false);
        }
    }
    check("input_sha_unchanged",juce::SHA256(input).toHexString()==before);
    if(error.isNotEmpty())log<<error<<"\n";
    std::cout<<log<<std::endl;
    return output.getChildFile("verification.txt").replaceWithText(log)&&ok;
}
}
