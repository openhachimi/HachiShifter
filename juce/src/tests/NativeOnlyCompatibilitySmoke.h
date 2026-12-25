#pragma once
#include "../ProjectModel.h"
#include "../ProjectFileIO.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>

namespace hachi
{
// Legacy project compatibility for THIS (full) build: an old project that still
// carries a UTAU / DiffSinger track must load with that track's identity intact
// (never silently reinterpreted as native), a native track that merely points at
// a material folder must stay native, and an unknown explicit track kind must be
// rejected before the document is mutated. The native-only build has a separate
// drop-with-notice policy; that is not asserted here.
inline bool runNativeOnlyCompatibilitySmoke(const juce::File& output)
{
    const auto root=output.getChildFile("legacy-compat-"+juce::Uuid().toString());
    if(root.createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const char* key,bool pass){ok&=pass;log+=juce::String(key)+"="+(pass?"PASS":"FAIL")+" | "+error+"\n";error.clear();std::cout<<juce::String(key)<<"="<<(pass?"PASS":"FAIL")<<std::endl;};
    const auto bank=root.getChildFile("material-root");bank.createDirectory();
    bank.getChildFile("dsconfig.yaml").replaceWithText("legacy_marker: true\n");
    bank.getChildFile("oto.ini").replaceWithText("a.wav=a,0,100,-800,50,20\n");
    const auto wave=root.getChildFile("source.wav");
    juce::AudioBuffer<float> pcm(1,48000);pcm.clear();
    for(int i=0;i<pcm.getNumSamples();++i)pcm.setSample(0,i,.1f*float(std::sin(i*2*juce::MathConstants<double>::pi*220./48000)));
    juce::WavAudioFormat format;auto stream=wave.createOutputStream();
    std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,24,{},0):nullptr);
    check("own_recording_written",writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples()));writer.reset();
    const auto sourceSHA=juce::SHA256(wave).toHexString();
    TrackData track;track.id="native";track.name="Native recording";track.trackType=TrackType::hachi;
    track.pitchAlgorithm=PitchAlgorithm::world;track.voicebankDirectory=bank;track.utauGlobalFlags="g0";
    ClipData clip;clip.id="native-clip";clip.sourceFile=wave;clip.durationSeconds=clip.sourceDurationSeconds=1;
    clip.sourceTimeMap={{0,0},{1,1}};
    NoteData note;note.id="native-note";note.label="a";note.durationSeconds=1;
    note.midiNote=note.sourceMidiCenter=57;note.sourcePitchMeasured=true;
    note.pitchControlPoints={{0,57},{1,57}};note.contour={{0,0,0,true},{1,0,0,true}};clip.notes={note};track.clips={clip};
    ProjectData data;data.tracks={track};ProjectModel model;model.resetDocument(data);
    const auto nativeFile=root.getChildFile("native.hjpx");
    check("ordinary_native_saved",model.save(nativeFile,error));
    juce::MemoryBlock bytes;nativeFile.loadFileAsData(bytes);const auto nativeTree=projectio::validatedTree(bytes);
    check("canonical_project_codec_used",nativeTree.isValid());
    const auto writeTree=[&](juce::ValueTree tree,const juce::File& file){juce::MemoryOutputStream out;tree.writeToStream(out);return projectio::save(file,out.getMemoryBlock(),error,false);};
    ProjectModel fresh;
    check("material_directory_and_DS_marker_do_not_reclassify_native",
        fresh.load(nativeFile,error)&&fresh.snapshot().tracks.size()==1
        &&fresh.snapshot().tracks[0].trackType==TrackType::hachi
        &&!trackUsesVoicebankSynthesis(fresh.snapshot().tracks[0]));
    // A legacy UTAU track must survive as UTAU, not become native.
    {
        auto tree=nativeTree.createCopy();auto old=tree.getChildWithName("Track").createCopy();
        old.setProperty("id","legacy-utau",nullptr);old.setProperty("name","Legacy UTAU",nullptr);
        old.setProperty("trackType","utau",nullptr);old.setProperty("pitchAlgorithm","utau",nullptr);
        old.setProperty("voicebankDirectory",bank.getFullPathName(),nullptr);
        tree.appendChild(old,nullptr);const auto file=root.getChildFile("legacy-utau.hjpx");
        ProjectModel loaded;const bool read=writeTree(tree,file)&&loaded.load(file,error);
        const auto snapshot=loaded.snapshot();bool found=false;
        for(const auto& t:snapshot.tracks)if(t.id=="legacy-utau")
            found=t.trackType==TrackType::utau&&t.pitchAlgorithm==PitchAlgorithm::utau;
        check("legacy_utau_track_keeps_its_identity",read&&snapshot.tracks.size()==2&&found);
    }
    // Pre-trackType projects encoded the family in pitchAlgorithm; never silently
    // reinterpret that as a native recording.
    {
        auto tree=nativeTree.createCopy();auto old=tree.getChildWithName("Track").createCopy();
        old.removeProperty("trackType",nullptr);old.setProperty("id","pre-type-utau",nullptr);
        old.setProperty("pitchAlgorithm","utau",nullptr);
        tree.appendChild(old,nullptr);const auto file=root.getChildFile("pre-trackType.hjpx");
        ProjectModel loaded;const bool read=writeTree(tree,file)&&loaded.load(file,error);
        bool found=false;for(const auto& t:loaded.snapshot().tracks)if(t.id=="pre-type-utau")
            found=t.pitchAlgorithm==PitchAlgorithm::utau&&!trackShowsAllNativeRegions(t);
        check("pre_trackType_utau_is_not_silently_native",read&&found);
    }
    // DiffSinger family spelling variants must resolve, not fall back to native.
    for(const auto& kind:juce::StringArray{"diffsinger","diff-singer"})
    {
        auto tree=nativeTree.createCopy();auto old=tree.getChildWithName("Track").createCopy();
        old.setProperty("id","legacy-"+kind,nullptr);old.setProperty("trackType",kind,nullptr);
        old.setProperty("pitchAlgorithm","utau",nullptr);tree.appendChild(old,nullptr);
        const auto file=root.getChildFile("legacy-"+kind+".hjpx");
        ProjectModel loaded;const bool read=writeTree(tree,file)&&loaded.load(file,error);
        bool found=false;for(const auto& t:loaded.snapshot().tracks)if(t.id=="legacy-"+kind)
            found=t.trackType==TrackType::diffSinger;
        check(("legacy_"+kind+"_track_resolves_to_diffSinger").toRawUTF8(),read&&found);
    }
    // Unknown explicit kinds must be refused without touching the live document.
    {
        auto tree=nativeTree.createCopy();tree.getChildWithName("Track").setProperty("trackType","future-unknown",nullptr);
        const auto file=root.getChildFile("unknown.hjpx");ProjectModel loaded;loaded.resetDocument(data);const auto before=loaded.contentFingerprint();
        check("unknown_explicit_kind_rejected_without_model_mutation",writeTree(tree,file)&&!loaded.load(file,error)
            &&error.contains("Unsupported explicit track type")&&loaded.contentFingerprint()==before);
    }
    check("source_recording_full_SHA_unchanged",juce::SHA256(wave).toHexString()==sourceSHA);
    root.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
