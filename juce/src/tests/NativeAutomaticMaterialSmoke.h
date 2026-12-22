#pragma once
#include "../NativeAutomaticMaterial.h"
#include "../OttoMaterialIO.h"
#include "../backend/AnalysisService.h"
#include "../backend/UtauRenderer.h"
#include <iostream>
#include <juce_audio_formats/juce_audio_formats.h>
namespace hachi
{
inline bool runNativeAutomaticMaterialSmoke(const juce::File& folder, const juce::File& voicebank = {})
{
    using Auto = NativeAutomaticMaterial;
    const auto base = folder.getChildFile("auto-" + juce::Uuid().toString());
    if (base.createDirectory().failed()) return false;
    juce::String error;
    bool ok=true;
    const auto check=[&](const char* name,bool value){std::cout<<name<<"="<<value<<" "<<error<<std::endl;ok &= value; return value;};
    const auto wav=base.getChildFile("voiced.wav");
    constexpr int rate=16000;
    juce::AudioBuffer<float> pcm(1,rate);
    for(int i=0;i<rate;++i)pcm.setSample(0,i,float(.2*std::sin(i*.075)));
    {
        juce::WavAudioFormat format; auto stream=wav.createOutputStream();
        if(!stream)return false;
        std::unique_ptr<juce::AudioFormatWriter> w(format.createWriterFor(stream.release(),rate,1,16,{},0));
        if(!w||!w->writeFromAudioSampleBuffer(pcm,0,rate))return false;
    }
    const auto region=[](juce::String id,juce::String name,double a,double b) {
        SampleRegionSetting r; r.name=name;r.materialAudioId="voice";r.materialRegionId=id;
        r.regionStartSeconds=r.alignmentSeconds=a;r.regionEndSeconds=b;return r;
    };
    auto a=region("cv1","guang",0,.4),vc=region("vc","ang l",.4,.48),b=region("cv2","liang",.48,1);
    a.connectedNextRegionId="vc";vc.connectedNextRegionId="cv2";vc.pronunciationKind=PronunciationKind::transition;
    OttoMaterialIO::Document doc;doc.audio.push_back({"voice",wav.getFileName(),{a,vc,b}});
    if(!check("material_manifest",OttoMaterialIO::saveDocument(base.getChildFile("otto.ini"),doc,error)))return false;
    NoteData first;first.id="one";first.label=juce::String::fromUTF8("光");first.durationSeconds=.5;
    first.midiNote=64;first.contour={{0,0,0,true},{.5,0,0,true}};
    auto other=first;other.id="two";other.label="liang";other.startSeconds=.5;other.midiNote=67;
    ClipData clip;clip.id="score";clip.durationSeconds=1;clip.notes={first,other};
    TrackData track;track.id="voice-track";track.compose=true;track.clips={clip};
    ProjectData score;score.tracks={track};ProjectModel model;model.resetDocument(score);
    const std::vector<Auto::Catalog::Root> roots{{base,UtauMode::classic}};
    const auto prepare=[&](Auto::Plan& p,Auto::Options o){return Auto::preview(model.snapshot(),model.revisionNumber(),track.id,{},roots,o,p,error);};
    const auto revision=model.revisionNumber();
    Auto::Plan p;
    if(!check("continuous_preview",prepare(p,{true,true})&&p.choices.size()==2&&p.choices[1].bridgeAlias=="ang l"&&p.choices[1].continuesPrevious))return false;
    check("preview_read_only",revision==model.revisionNumber());
    // Exercise >524288 real CV-VC-CV alternatives without storing a project-wide edge list.
    {
        constexpr int layers=128, pairs=4097;
        const auto bank=base.getSiblingFile("long-"+juce::Uuid().toString());
        if(!bank.createDirectory().wasOk())return false;
        OttoMaterialIO::Document many;
        for(int i=0;i<layers;++i)
        {
            const auto id="voice"+juce::String(i);
            auto left=a,middle=vc,right=b;
            for(auto* region:{&left,&middle,&right})region->materialAudioId=id;
            const auto file=bank.getChildFile(id+".wav");
            if(!wav.copyFileTo(file))return false;
            many.audio.push_back({id,file.getFileName(),{left,middle,right}});
        }
        if(!OttoMaterialIO::saveDocument(bank.getChildFile("otto.ini"),many,error))return false;
        auto song=score;
        auto& line=song.tracks.front().clips.front();
        line.notes.clear();line.durationSeconds=pairs;
        for(int i=0;i<pairs;++i)
        {
            auto left=first,right=other;
            left.id+=juce::String(i);right.id+=juce::String(i);
            left.startSeconds=i;right.startSeconds=i+.5;
            line.notes.push_back(std::move(left));line.notes.push_back(std::move(right));
        }
        Auto::Plan manyPlan;
        const bool built=Auto::preview(song,revision,track.id,{},{{bank,UtauMode::classic}},{true,true},manyPlan,error);
        std::cout<<"bridgeAlternatives="<<manyPlan.bridgeAlternatives<<std::endl;
        check("whole_track_bridge_capacity",built&&manyPlan.bridgeAlternatives==layers*pairs
            &&manyPlan.choices.size()==2*pairs&&manyPlan.choices.back().bridge.has_value());
    }
    Auto::Plan single;
    check("independent_choices",prepare(single,{false,false})&&single.choices.size()==2&&!single.choices[1].continuesPrevious&&!single.choices[1].bridge);
    Auto::Plan selection;
    check("one_note_scope",Auto::preview(model.snapshot(),revision,track.id,{"two"},roots,{},selection,error)&&selection.choices.size()==1&&selection.choices.front().noteId=="two");
    {
        const auto bank = base.getChildFile("alias-priority");
        const auto self = bank.getChildFile("ni.wav"), donor = bank.getChildFile("zzz.wav");
        if (!bank.createDirectory().wasOk() || !wav.copyFileTo(self) || !wav.copyFileTo(donor)) return false;
        const auto oto = bank.getChildFile("oto.ini");
        const juce::String selfRows = "ni.wav=,0,0,-500,0,0\nni.wav=ni,120,0,-120,0,0\n";
        auto niScore = score;
        niScore.tracks.front().clips.front().notes.front().label = "ni";
        const auto picks = [&](UtauMode mode, const juce::File& source, double start) {
            Auto::Plan choice;
            return Auto::preview(niScore, revision, track.id, {"one"}, {{bank,mode}}, {}, choice,error)
                && choice.choices.size() == 1 && choice.choices.front().entry.audio == source
                && std::abs(choice.choices.front().entry.row.regionStartSeconds - start) < .0001;
        };
        if (!oto.replaceWithText(selfRows)) return false;
        check("self_named_row_precedes_implicit_filename", picks(UtauMode::classic, self, .12));
        if (!oto.replaceWithText(selfRows + "zzz.wav=ni,0,10,-80,0,0\n")) return false;
        int written = 0, kept = 0, merged = 0;
        if (!SampleSettings::createJieOto(bank,written,kept,error)
            || !SampleSettings::createMouOto(bank,written,kept,merged,error)) return false;
        check("recording_alias_wins_across_oto_modes", picks(UtauMode::classic, donor, 0)
            && picks(UtauMode::jie, donor, 0) && picks(UtauMode::mou, donor, 0));
        OttoMaterialIO::Document otto;
        auto primary = region("pSelf","ni",0,.5), secondary = region("pAlias","other",0,.08);
        primary.materialAudioId = "aSelf"; secondary.materialAudioId = "aAlias";
        secondary.additionalAliases.add("ni");
        otto.audio = {{"aSelf",self.getFileName(),{primary}},{"aAlias",donor.getFileName(),{secondary}}};
        check("otto_secondary_alias_wins_over_same_named_recording",
              OttoMaterialIO::saveDocument(bank.getChildFile("otto.ini"),otto,error) && picks(UtauMode::classic, donor, 0));
    }
    std::vector<ProjectModel::MaterialSourceBindingTicket> tickets;
    if(!check("two_bindings_one_transaction",Auto::apply(model,p,tickets,error)&&tickets.size()==2&&model.revisionNumber()==revision+1))return false;
    auto after=model.snapshot().tracks.front().clips.front();
    check("preserve_score",after.notes.size()==2&&after.notes[0].label==first.label&&after.notes[0].durationSeconds==.5&&after.notes[1].midiNote==67);
    check("actual_recorded_vc_span",std::any_of(after.parts.begin(),after.parts.end(),[](const auto& part){return std::abs(part.sourceOffsetSeconds)<1.e-7&&std::abs(part.sourceDurationSeconds-.48)<1.e-7&&part.sourceTimeMap.size()>=3;}));
    const auto stored=base.getChildFile("pending.hjpx");
    ProjectModel reopened;
    if(!check("save_and_reopen_pending",model.save(stored,error)&&reopened.load(stored,error)&&reopened.snapshot().tracks.front().clips.front().notes[0].materialUseSourceContourOnAnalysis))return false;
    auto reference=std::make_shared<std::vector<NativeSourcePitchPoint>>();
    for(int i=0;i<=200;++i) reference->push_back({i*.005,60.f+2.f*float(std::sin(i*.13)),60.f+float(std::sin(i*.13)),true});
    for(const auto& t:tickets) reopened.completeMaterialSourceAnalysis(t,{},error,reference);
    after=reopened.snapshot().tracks.front().clips.front();
    check("adopt_source_motion_keep_score_centre",after.notes[0].midiNote==64&&after.notes[0].sourcePitchMeasured
        &&std::any_of(after.notes[0].contour.begin(),after.notes[0].contour.end(),[](const auto& f){return f.voiced&&!f.hasManualTarget&&std::abs(f.relativeCents)>40;}));
    check("stale_plan_refused",!Auto::apply(model,p,tickets,error));
    check("single_undo",model.undo()&&model.snapshot().tracks.front().clips.front().parts.empty());
    Auto::Plan frozen;
    if(!check("score_pitch_apply",prepare(frozen,{false,false})&&Auto::apply(model,frozen,tickets,error)&&!tickets.empty()))return false;
    model.completeMaterialSourceAnalysis(tickets.front(),{},error,reference);
    after=model.snapshot().tracks.front().clips.front();
    check("preserve_score_target", std::any_of(after.notes.front().contour.begin(),after.notes.front().contour.end(),[](const auto& f){return f.voiced&&f.hasManualTarget&&std::abs(f.manualTargetCents)<.1f;}));
    if(voicebank.isDirectory())
    {
        const std::vector<Auto::Catalog::Root> realRoots{{voicebank,UtauMode::classic}};
        const auto catalog=Auto::Catalog::index(realRoots,{},true);
        error=catalog.errors.joinIntoString("\n");
        if(!check("existing_bank_catalogue",catalog.ok()&&!catalog.entries.empty()))
        { std::cout<<"catalog_warnings="<<catalog.warnings.joinIntoString(" | ").substring(0,700)<<std::endl;return false; }
        auto realScore=score;
        auto& testNotes=realScore.tracks.front().clips.front().notes;
        for(size_t i=0;i<testNotes.size();++i)testNotes[i].label=catalog.entries[std::min(i,catalog.entries.size()-1)].alias;
        juce::StringArray expectedLayers;
        if(voicebank.getChildFile("prefix.map").existsAsFile())
        {
            const auto low=backend::UtauRenderer::mappedAliasTiming(voicebank,"a",60.f);
            const auto high=backend::UtauRenderer::mappedAliasTiming(voicebank,"a",72.f);
            if(low&&high&&low->resolvedAlias!=high->resolvedAlias)
            {
                testNotes[0].label=testNotes[1].label="a";
                testNotes[0].midiNote=60;testNotes[1].midiNote=72;
                expectedLayers.add(low->resolvedAlias);expectedLayers.add(high->resolvedAlias);
            }
        }
        realScore.tracks.front().pitchAlgorithm=PitchAlgorithm::world;
        ProjectModel bankModel;bankModel.resetDocument(realScore);
        Auto::Plan use;
        if(!check("existing_bank_preview",Auto::preview(bankModel.snapshot(),bankModel.revisionNumber(),track.id,{},realRoots,{},use,error)&&!use.choices.empty()))return false;
        if(!expectedLayers.isEmpty())
        {
            if(!check("two_notes_resolve_to_actual_prefix_map_layers",use.choices.size()==2
                &&use.choices[0].entry.alias==expectedLayers[0]&&use.choices[1].entry.alias==expectedLayers[1]))return false;
            std::cout<<"prefix_map_C4="<<expectedLayers[0]<<"|C5="<<expectedLayers[1]<<std::endl;
        }
        if(!check("existing_bank_actual_bindings",Auto::apply(bankModel,use,tickets,error)&&!tickets.empty()))return false;
        std::set<juce::String> analysed;
        for (const auto& ticket : tickets)
        {
            if (!analysed.insert(ticket.sourceFingerprint).second) continue;
            const auto acoustic=backend::AnalysisService::analyse(ticket.sourceFile,backend::AnalysisService::configFromEnvironment(),error);
            if(!check("existing_bank_acoustic_analysis",error.isEmpty()&&bankModel.completeMaterialSourceAnalysis(ticket,acoustic.notes,error,acoustic.sourcePitch)))return false;
        }
        if(!check("existing_bank_bindings_ready",bankModel.pendingMaterialSourceAnalyses().empty()
            &&bankModel.save(folder.getChildFile("selected-voicebank.hjpx"),error))) return false;
        std::cout<<"voicebank="<<voicebank.getFullPathName()<<" entries="<<catalog.entries.size()<<" selected="<<use.choices.size()<<std::endl;
    }
    return ok;
}
}

