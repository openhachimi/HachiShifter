#pragma once
#include "ProjectModel.h"
#include "NativeUtauIndependentSelector.h"
#include <juce_cryptography/juce_cryptography.h>
#include <sstream>

namespace hachi
{
struct NativeUtauSelectionReference
{
    std::map<juce::String,native_utau_independent::Result> byNote;
    std::set<juce::String> declaredPronunciationRecovery;
    juce::File oto;juce::String sha;
};
// Read-only adapter. Original OTO row order, suffix pitch/declared milliseconds,
// duplicate alias resolution and context remain the audited DLL's authority.
// Native clock/material proofs are a separate downstream representability gate.
inline bool nativeUtauIndependentReference(const ProjectData& project,const TrackData& target,
    const juce::File& originalOto,NativeUtauSelectionReference& output,juce::String& error)
{
    namespace U=native_utau_independent;
    if(!originalOto.existsAsFile()||originalOto.getSize()>16*1024*1024)
    {error="Independent UTAU selection requires the original oto.ini (choose UTAU reference OTO).";return false;}
    if(originalOto.getSiblingFile("character.yaml").existsAsFile()||originalOto.getSiblingFile("prefix.map").existsAsFile())
    {error="Exact independent selector currently requires the verified default-subbank OTO inventory; color/prefix maps need a host-qualified descriptor";return false;}
    try
    {
        NativeUtauSelectionReference result;result.oto=originalOto;result.sha=juce::SHA256(originalOto).toHexString();
        std::istringstream stream(originalOto.loadFileAsString().toStdString());
        auto rows=U::readOriginalOto(stream,originalOto.getParentDirectory().getFullPathName().toStdString());
        if(rows.empty()){error="Original UTAU OTO contains no rows";return false;}
        const TrackData* score=&target;
        if(target.referenceTrackId.isNotEmpty())for(const auto& t:project.tracks)
            if(t.id==target.referenceTrackId&&t.scoreReferenceOnly)score=&t;
        struct Positioned{const NoteData* note;double start;juce::String id;};std::vector<Positioned> ordered;
        for(const auto& clip:score->clips)for(const auto& note:clip.notes)
            if(note.pronunciationKind!=PronunciationKind::transition)
                ordered.push_back({&note,clip.startSeconds+note.startSeconds,
                    score==&target?note.id:ProjectModel::scoreReferenceTargetId(target,note)});
        std::stable_sort(ordered.begin(),ordered.end(),[](const auto& a,const auto& b){return a.start<b.start;});
        const auto toTick=[&](double seconds){return U::roundTiesEven(project.quarterPositionForSeconds(seconds)*480.);};
        std::vector<U::Query> query;query.reserve(ordered.size());
        for(const auto& item:ordered)
        {
            // Audited subset is monophonic romaji, integer MIDI and default
            // subbank. Never silently approximate unsupported host features.
            if(std::abs(item.note->midiNote-std::round(item.note->midiNote))>1.e-6)
            {error="Exact UTAU independent selection requires integer score MIDI";return false;}
            U::Query q;q.label=item.note->label.toStdString();q.tone=int(std::lround(item.note->midiNote));
            q.positionTicks=toTick(item.start);q.durationTicks=toTick(item.start+item.note->durationSeconds)-q.positionTicks;
            query.push_back(std::move(q));
        }
        U::Selector selector(std::move(rows),[&](double milliseconds){return toTick(milliseconds/1000.);});
        auto selected=selector.selectSequence(std::move(query));
        for(std::size_t i=0;i<ordered.size();++i)result.byNote.emplace(ordered[i].id,std::move(selected[i]));
        if(juce::SHA256(originalOto).toHexString()!=result.sha)
        {error="Original UTAU OTO changed during selection";return false;}
        output=std::move(result);return true;
    }
    catch(const std::exception& e){error="Exact UTAU selection cannot represent this input: "+juce::String(e.what());return false;}
}
}
