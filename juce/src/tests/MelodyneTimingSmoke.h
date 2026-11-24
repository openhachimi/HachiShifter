#pragma once
#include "../backend/MelodyneImporter.h"
#include "../NativeNoteTiming.h"

namespace hachi
{
inline bool runMelodyneTimingSmoke(const juce::File& input, const juce::File& folder)
{
    folder.createDirectory();
    bool ok = true; int checks = 0;
    const auto check = [&](const char* name, bool pass) {
        ok &= pass; ++checks; std::cout << name << '=' << pass << std::endl;
    };
    const auto near = [](double a, double b) { return std::abs(a-b) < 2.0e-6; };
    juce::String error;
    auto imported = backend::MelodyneImporter::importProject(input, error, {}, { false, true });
    check("fixture_imported", imported && imported->missingFiles.isEmpty()
        && imported->project.tracks.size() == 1 && imported->project.tracks[0].clips.size() == 9);
    if (!ok) { std::cout << error << std::endl; return false; }
    auto& track = imported->project.tracks[0];
    track.trackType = TrackType::hachi; track.pitchAlgorithm = PitchAlgorithm::mld5;
    track.compose = true;
    const auto original = imported->project;
    const auto audio = track.clips[0].sourceFile;
    const auto audioHash = juce::SHA256(audio).toHexString();
    const auto projectHash = juce::SHA256(input).toHexString();
    const auto sidecar = SampleSettings::annotationFor(audio);
    // Owned fixture, never user material: retain a pre-existing annotation.
    sidecar.replaceWithText("Existing annotation must not be replaced by importing an MPD.");
    const auto sidecarBefore = sidecar.existsAsFile() ? sidecar.loadFileAsString() : juce::String{};
    const double targetP[] { 0, .5, 1, 0, 0, 0, 0, .25, .25 };
    const double sourceP[] { 0, .2, 1, 0, 0, 0, 0, .25, .25 };
    check("only_valid_anchors_are_used", imported->alignmentEvidence.size() == 5);
    for (size_t i=0;i<track.clips.size();++i)
    {
        const auto& c=track.clips[i]; const auto& n=c.notes[0];
        check("anchor_is_target_time_and_P_is_source_time", near(n.consonantSeconds,targetP[i])
            && near(n.utauPreutteranceSeconds,sourceP[i]));
        check("source_cut_is_preserved", near(c.sourceOffsetSeconds,i<7?.5:.3)
            && near(c.sourceDurationSeconds,1) && near(c.durationSeconds,1));
    }
    juce::StringArray warnings;
    check("project_only_conversion", SampleSettings::convertMelodyneProject(imported->project,warnings,false)
        && warnings.isEmpty());
    const auto compare = [&](const ProjectData& before,const ProjectData& after) {
        bool same=true;
        for(size_t i=0;i<before.tracks[0].clips.size();++i)
        {
            const auto& a=before.tracks[0].clips[i]; const auto& b=after.tracks[0].clips[i];
            const auto ac=nativeClipClock(a),bc=nativeClipClock(b);
            for(int k=0;k<=1000;++k) same &= near(nativeSourceTimeAt(ac,k*.001),nativeSourceTimeAt(bc,k*.001));
            same &= near(a.startSeconds,b.startSeconds)&&near(a.durationSeconds,b.durationSeconds)
                &&near(a.sourceOffsetSeconds,b.sourceOffsetSeconds)&&near(a.sourceDurationSeconds,b.sourceDurationSeconds)
                &&near(a.fadeInSeconds,b.fadeInSeconds)&&near(a.fadeOutSeconds,b.fadeOutSeconds)&&a.gain==b.gain;
            const auto ra=AudioEngine::diagnosticNativeRequest(a,before.tracks[0]);
            const auto rb=AudioEngine::diagnosticNativeRequest(b,after.tracks[0]);
            same &= ra.sourceMidi==rb.sourceMidi&&ra.targetMidi==rb.targetMidi&&ra.noteGain==rb.noteGain
                &&ra.formantSemitones==rb.formantSemitones&&ra.breath==rb.breath;
        }
        return same;
    };
    check("cut_clock_pitch_and_render_controls_unchanged", compare(original,imported->project));
    for(size_t i=0;i<track.clips.size();++i)
    {
        const auto& c=track.clips[i];const auto& n=c.notes[0];
        const auto timing=nativeNoteSourceTiming(n,c,nativeClipClock(c));
        check("native_C_and_P_are_one_physical_source_point",near(n.consonantSeconds,targetP[i])
            &&near(timing.alignmentSeconds,c.sourceOffsetSeconds+sourceP[i])
            &&near(timing.regionStartSeconds+timing.fixedDurationSeconds,timing.alignmentSeconds));
    }
    ProjectModel model,reopened;model.resetDocument(imported->project);
    const auto saved=folder.getChildFile("roundtrip.hjpx");
    check("save_reopen_keeps_imported_clock",model.save(saved,error)&&reopened.load(saved,error)
        &&compare(imported->project,reopened.snapshot()));
    // A nonzero carried SOURCE P must win over stale target C, including a
    // material interval whose original base differs from the current clip cut.
    auto carried=original;carried.tracks[0].clips.resize(1);
    auto& cc=carried.tracks[0].clips[0]; auto& cn=cc.notes[0];
    cn.materialSourceStartSeconds=.3;cn.utauPreutteranceOverrideEnabled=true;
    cn.utauPreutteranceSeconds=.4;cn.consonantSeconds=.8;
    check("carried_P_conversion",SampleSettings::convertMelodyneProject(carried,warnings,false)
        &&near(cn.consonantSeconds,.5)&&near(cn.utauPreutteranceSeconds,.4));
    const auto render=[&](const ProjectData& d,const char* name) {
        AudioEngine engine(false);engine.prepareToPlay(256,48000);engine.syncProject(d);
        for(int i=0;i<3000&&engine.renderProgress();++i)juce::Thread::sleep(10);
        WavExportOptions options;options.sampleRate=48000;options.channels=1;options.bitDepth=32;
        auto file=folder.getChildFile(name);
        check(name,engine.hasCurrentRenderedAudio()&&engine.exportWav(file,error,d.tracks[0].id,0,9,options));
        if(error.isNotEmpty())std::cout<<error<<std::endl;
        juce::AudioFormatManager formats;formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        juce::AudioBuffer<float> samples(1,9*48000);samples.clear();
        if(reader)reader->read(&samples,0,samples.getNumSamples(),0,true,false);
        return samples;
    };
    const auto before=render(original,"before.wav"),after=render(imported->project,"after.wav");
    double maximum=0;
    for(int i=0;i<before.getNumSamples();++i)maximum=std::max(maximum,double(std::abs(before.getSample(0,i)-after.getSample(0,i))));
    std::cout<<"pcm_max_difference="<<maximum<<std::endl;
    check("conversion_preserves_actual_audio",maximum<1.e-6&&after.getRMSLevel(0,0,after.getNumSamples())>.01);
    check("source_and_MPD_unchanged",audioHash==juce::SHA256(audio).toHexString()&&projectHash==juce::SHA256(input).toHexString());
    check("existing_source_annotation_unchanged",sidecar.loadFileAsString()==sidecarBefore);
    folder.getChildFile("result.json").replaceWithText("{\"checks\":"+juce::String(checks)+",\"ok\":"+(ok?"true":"false")+"}");
    return ok;
}
}
