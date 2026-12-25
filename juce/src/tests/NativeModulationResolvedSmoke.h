#pragma once
#include "../AudioEngine.h"
#include <iostream>
#include <cmath>
#include <algorithm>
namespace hachi
{
inline bool runNativeModulationResolvedSmoke(const juce::File& output)
{
    const auto root=output.getChildFile("modulation-resolved-"+juce::Uuid().toString());if(root.createDirectory().failed())return false;
    bool ok=true;juce::String log,error;const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+name+" | "+error+"\n";error.clear();};
    // One owned physical F0 truth supplies PCM, note contour and the complete
    // immutable full-file reference. No detector/model or target inference is
    // used to manufacture a second, inconsistent source-pitch oracle.
    constexpr double rate=48000.,grid=.005;
    std::vector<float> rawCents,slowCents;
    auto fullSource=std::make_shared<std::vector<NativeSourcePitchPoint>>();
    for(int i=0;i<=200;++i){const auto t=i*grid;const auto slow=float(15*std::sin(t*2));
        const auto raw=slow+float(65*std::sin(t*juce::MathConstants<double>::twoPi*6));
        rawCents.push_back(raw);slowCents.push_back(slow);fullSource->push_back({t,60+raw/100.f,60+slow/100.f,true});}
    const auto trueSourceMidi=[&](double t){const auto position=juce::jlimit(0.,200.,t/grid);
        const auto left=int(position),right=std::min(200,left+1);const auto x=position-left;
        return 60.+(rawCents[std::size_t(left)]+(rawCents[std::size_t(right)]-rawCents[std::size_t(left)])*x)/100.;};
    auto file=root.getChildFile("own-source.wav");juce::AudioBuffer<float> pcm(1,int(rate));
    double phase=0.;
    for(int i=0;i<pcm.getNumSamples();++i){
        // Harmonic-rich voiced input, all harmonics share this same phase/F0.
        // A pure sine is not a reliable voiced-speech input for WORLD Harvest.
        pcm.setSample(0,i,float(.06*std::sin(phase)+.025*std::sin(2*phase)+.012*std::sin(3*phase)+.006*std::sin(4*phase)));
        const auto hz=440.*std::exp2((trueSourceMidi((i+.5)/rate)-69.)/12.);
        phase+=juce::MathConstants<double>::twoPi*hz/rate;
    }
    auto stream=file.createOutputStream();juce::WavAudioFormat format;std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
    check("own_wave_fixture",writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples()));writer.reset();
    ProjectData seed;TrackData track;track.id="native-mod";track.trackType=TrackType::hachi;track.compose=true;track.nativeNsfAudio=true;track.pitchAlgorithm=PitchAlgorithm::world;
    for(int k=0;k<2;++k){ClipData c;c.id="owner-"+juce::String(k);c.sourceFile=file;c.startSeconds=k;c.durationSeconds=c.sourceDurationSeconds=.8;c.sourceTimeMap={{0,0},{.8,.8}};
        c.nativeSourcePitch=fullSource;c.nativeSourcePitchComplete=true;
        NoteData n;n.id="note-"+juce::String(k);n.label="a";n.durationSeconds=.8;n.midiNote=n.sourceMidiCenter=60;n.sourcePitchMeasured=true;n.nativeSourceTrendTranspose=true;n.materialTargetPitchLocked=true;
        for(int i=0;i<=160;++i)n.contour.push_back({i*grid,rawCents[std::size_t(i)],slowCents[std::size_t(i)],true});
        c.notes={n};track.clips.push_back(c);}
    seed.tracks={track};ProjectModel model;model.resetDocument(seed);const auto before=model.contentFingerprint();const auto rev=model.revisionNumber();
    check("derived_native_selection_editable",model.canSetNotesModulation({"note-0","note-1"},error));
    const auto targets=[&]{return AudioEngine::diagnosticNativeTargetMidi(model.snapshot(),0,0);};
    const auto one=targets();check("save_owned_mod100_audio_project",model.save(root.getChildFile("mod100.hjpx"),error));
    check("batch_zero_one_transaction",model.setNotesModulation({"note-0","note-1"},0,rev,error));const auto zero=targets();check("save_owned_mod0_audio_project",model.save(root.getChildFile("mod0.hjpx"),error));
    check("same_value_no_revision_or_undo",model.setNotesModulation({"note-0","note-1"},0,model.revisionNumber(),error)&&model.revisionNumber()==rev+1);
    check("undo_exact_both_notes",model.undo()&&model.contentFingerprint()==before);check("redo_zero",model.redo());
    check("batch_half",model.setNotesModulation({"note-0","note-1"},.5f,model.revisionNumber(),error));const auto half=targets();check("save_owned_mod50_audio_project",model.save(root.getChildFile("mod50.hjpx"),error));
    check("batch_double",model.setNotesModulation({"note-0","note-1"},2,model.revisionNumber(),error));const auto twice=targets();
    double delta=0,linearity=0,flat=0;bool same=zero.size()==one.size()&&one.size()==twice.size()&&one.size()==half.size()&&!one.empty();if(same)for(std::size_t i=0;i<one.size();++i){delta=std::max(delta,double(std::abs(one[i]-half[i])));linearity=std::max(linearity,double(std::abs((twice[i]-half[i])-3*(one[i]-half[i]))));if(zero[i]>0)flat=std::max(flat,double(std::abs(zero[i]-60)));}
    check("audio_engine_final_target_really_scales_source_modulation",same&&delta>.2&&linearity<.002);
    check("legacy_explicit_zero_is_flat_note_not_changed_to_drift_only",same&&flat<.002);
    const auto after=model.snapshot();const auto& original=seed.tracks[0].clips[0].notes[0];const auto& current=after.tracks[0].clips[0].notes[0];bool untouched=original.contour.size()==current.contour.size();
    if(untouched)for(std::size_t i=0;i<original.contour.size();++i){const auto&a=original.contour[i];const auto&b=current.contour[i];untouched&=a.timeSeconds==b.timeSeconds&&a.relativeCents==b.relativeCents&&a.withoutVibratoCents==b.withoutVibratoCents&&a.voiced==b.voiced&&a.hasManualTarget==b.hasManualTarget;}
    check("immutable_source_and_slow_drift_not_rewritten",untouched&&current.drift==original.drift&&current.sourceMidiCenter==original.sourceMidiCenter);
    const auto stable=model.contentFingerprint();check("stale_batch_rejected_atomically",!model.setNotesModulation({"note-0","note-1"},.5f,rev,error)&&model.contentFingerprint()==stable);
    check("missing_or_duplicate_selection_not_partially_applied",!model.setNotesModulation({"note-0","absent"},.5f,model.revisionNumber(),error)&&!model.setNotesModulation({"note-0","note-0"},.5f,model.revisionNumber(),error)&&model.contentFingerprint()==stable);
    auto authored=model.snapshot();authored.tracks[0].clips[0].notes[0].pitchControlPoints={{0,61,PitchCurveShape::linear},{.8,62,PitchCurveShape::linear}};model.resetDocument(authored);const auto authoredHash=model.contentFingerprint();
    check("absolute_author_curve_preserved_not_falsely_modulated",!model.canSetNotesModulation({"note-0"},error)&&!model.setNotesModulation({"note-0"},.5f,model.revisionNumber(),error)&&model.contentFingerprint()==authoredHash);
    std::cout<<log;return root.getChildFile("verification.txt").replaceWithText(log)&&ok;
}
}
