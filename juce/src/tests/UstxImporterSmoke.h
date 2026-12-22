#pragma once
#include "../backend/UstxImporter.h"
#include "../NativeSourceTimeMap.h"
#include <cmath>
#include <iostream>
#include <sstream>
#include <string>

namespace hachi
{
// Small actual upstream dataset, not a copyrighted song/voicebank:
// OpenUtau.Test/Core/USTx/UstxYamlTest.cs, UNoteSerializationTest expected YAML
// at commit 33302b3d7cecf9ae830d4229639e06788f717b3c. The note below is verbatim;
// only its surrounding project is synthetic.
// https://github.com/openutau/OpenUtau/blob/33302b3d7cecf9ae830d4229639e06788f717b3c/OpenUtau.Test/Core/USTx/UstxYamlTest.cs
// https://github.com/openutau/OpenUtau/blob/33302b3d7cecf9ae830d4229639e06788f717b3c/LICENSE.txt
//
// The MIT License (MIT)
// Copyright (c) 2014 StAkira
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
inline bool ustxImporterSmoke(const juce::File& folder)
{
    bool ok = true; int checks = 0;
    juce::Array<juce::var> failures;
    const auto check = [&](const juce::String& name, bool pass)
    {
        ++checks; ok &= pass;
        if (!pass) failures.add(name);
        std::cout << "ustx_" << name << "=" << pass << std::endl;
    };
    using backend::UstxImporter;
    juce::String error; juce::StringArray warnings;
    const std::string upstreamNote = R"USTX(position: 120
duration: 60
tone: 42
lyric: あ
pitch:
  data:
  - {x: -5, y: 0, shape: io}
  - {x: 5, y: 0, shape: io}
  snap_first: true
vibrato: {length: 0, period: 175, depth: 25, in: 10, out: 10, shift: 0, drift: 0, vol_link: 0}
tuning: 0
phoneme_expressions:
- {index: 0, abbr: vel, value: 123}
phoneme_overrides: []
)USTX";
    std::string actualSample = "ustx_version: '0.6'\nresolution: 480\ntracks: [{track_name: Test}]\nvoice_parts:\n- track_no: 0\n  position: 0\n  duration: 480\n  notes:\n";
    std::istringstream lines(upstreamNote); std::string line; bool firstLine = true;
    while (std::getline(lines, line))
    {
        actualSample += firstLine ? "  - " : "    ";
        actualSample += line + "\n"; firstLine = false;
    }
    const auto upstream = UstxImporter::parse(actualSample, error, warnings);
    check("actual_upstream_note_parsed", upstream && upstream->notes.size() == 1);
    if (upstream && upstream->notes.size() == 1)
    {
        const auto& n = upstream->notes[0];
        check("upstream_utf8_lyric", n.lyric == juce::String::fromUTF8("あ"));
        check("upstream_score_units", n.noteNum == 42 && n.lengthTicks == 60
            && n.positionQuarterNotes == 0.25 && n.durationQuarterNotes == 0.125);
        check("upstream_control_units", n.hasPitchBend && n.pitchStartMs == -5
            && n.widthsMs.size() == 1 && n.widthsMs[0] == 10 && n.shapes[0].isEmpty());
        check("upstream_expression_velocity", upstream->sourceText.contains("abbr: vel, value: 123")
            && n.ustxVelocity == 123 && !n.ambiguousUstxVelocity);
    }
    const std::string synthetic = R"USTX(# Synthetic UTF-8/multipart/control test, not an external composition.
ustx_version: '0.10'
resolution: 480
name: '测试 🎵'
expressions:
  vel: {name: velocity, abbr: vel, type: Numerical, min: 0, max: 200, default_value: 100}
time_signatures:
- {bar_position: 0, beat_per_bar: 3, beat_unit: 4}
- {bar_position: 2, beat_per_bar: 5, beat_unit: 8}
tempos:
- {position: 960, bpm: 90.5}
- {position: 0, bpm: 120}
tracks:
- {track_name: '主旋律 あ', singer: '../../not-a-bank', phonemizer: Some.Plugin, volume: -3}
- {track_name: '和声', singer: absent}
voice_parts:
- name: first
  track_no: 0
  position: 480
  duration: 1920
  notes:
  - position: 120
    duration: 240
    tone: 60
    lyric: 'on'
    pitch:
      data:
      - {x: -20, y: -10, shape: l}
      - {x: 0, y: 2, shape: i}
      - {x: 20, y: 4, shape: o}
      - {x: 40, y: 0, shape: io}
      snap_first: false
    vibrato: {length: 50, period: 180, depth: 40, in: 15, out: 20, shift: 25, drift: -10, vol_link: 30}
    phoneme_expressions:
    - {index: 0, abbr: vel, value: 123.5}
    - {index: 1, abbr: vel, value: 90}
    phoneme_overrides: [{index: 0, phoneme: 'a', offset: 10}]
  - {position: 960, duration: 120, tone: 62, lyric: R}
  curves:
  - {abbr: pitd, xs: [-5, 0, 100], ys: [0, 50, 0]}
- {name: later, track_no: 0, position: 3840, duration: 960, notes: [{position: 240, duration: 480, tone: 64, lyric: '+あ'}]}
- track_no: 1
  position: -240
  duration: 1920
  notes:
  - {position: 0, duration: 480, tone: 48, lyric: 'null'}
  - position: 480
    duration: 480
    tone: 52
    lyric: 'true'
    pitch: {data: [{x: -10, y: 999, shape: io}, {x: 20, y: 0, shape: io}], snap_first: true}
wave_parts:
- {track_no: 1, position: 0, relative_path: '../../../../not-read.wav', file_duration_ms: 1000}
vendor_extension: {opaque: 'kept exactly'}
)USTX";
    warnings.clear();
    const auto song = UstxImporter::parse(synthetic, error, warnings);
    check("multitrack_multipart_parse", song && song->notes.size() == 3 && song->additionalTracks.size() == 1);
    if (song && song->notes.size() == 3 && song->additionalTracks.size() == 1)
    {
        const auto& notes = song->notes; const auto& harmony = song->additionalTracks[0].notes;
        check("gaps_and_offsets_not_sequentialized", notes[0].positionQuarterNotes == 1.25
            && notes[1].positionQuarterNotes == 3.0 && notes[2].positionQuarterNotes == 8.5);
        check("rest_keeps_its_actual_position", notes[1].isRest() && notes[1].durationQuarterNotes == 0.25);
        check("tempo_map_sorted_and_exact", song->tempoChanges.size() == 2 && song->tempo == 120
            && song->tempoChanges[0].quarterPosition == 0 && song->tempoChanges[1].quarterPosition == 2
            && song->tempoChanges[1].bpm == 90.5);
        check("meter_at_origin", song->numerator == 3 && song->denominator == 4);
        check("pitch_shapes_exact_mapping", notes[0].hasPitchBend && notes[0].shapes.size() == 3
            && notes[0].shapes[0] == "s" && notes[0].shapes[1] == "j" && notes[0].shapes[2] == "r"
            && notes[0].pitchStartTenths == -10 && notes[0].pitchTenths[0] == 2);
        check("vibrato_units", notes[0].hasVibrato && notes[0].vibratoLengthPercent == 50
            && notes[0].vibratoCycleMs == 180 && notes[0].vibratoDepthCents == 40
            && notes[0].vibratoPhasePercent == 25 && notes[0].vibratoOffsetPercent == -10);
        check("pickup_and_snap_first", harmony.size() == 2 && harmony[0].positionQuarterNotes == -0.5
            && harmony[1].pitchStartTenths == -40);
        check("singer_path_never_bound", song->voiceDirectory.isEmpty() && song->additionalTracks[0].voiceDirectory.isEmpty());
        const auto messages = warnings.joinIntoString("\n");
        check("unsupported_explicit_warning", messages.contains("time_signatures") && messages.contains("curves")
            && messages.contains("phoneme_expressions") && messages.contains("vol_link")
            && messages.contains("wave_parts") && messages.contains("vendor_extension"));
        check("raw_complete_utf8_roundtrip", std::string(song->sourceText.toRawUTF8(), song->sourceText.getNumBytesAsUTF8()) == synthetic);
        juce::String e; juce::StringArray w;
        const auto again = UstxImporter::parse(std::string(song->sourceText.toRawUTF8()), e, w);
        check("expression_and_curve_source_reparse", again && again->sourceText == song->sourceText
            && again->sourceText.contains("value: 123.5") && again->sourceText.contains("xs: [-5, 0, 100]")
            && again->notes[2].positionQuarterNotes == notes[2].positionQuarterNotes);
    }
    const std::string minimal = "{\"ustx_version\":\"0.6\",\"tracks\":[{\"track_name\":\"JSON\"}],\"voice_parts\":[{\"track_no\":0,\"position\":960,\"notes\":[{\"position\":120,\"duration\":60,\"tone\":42,\"lyric\":\"あ\"}]}]}";
    auto json = UstxImporter::parse(minimal, error, warnings);
    check("json_valid_yaml_same_semantics", json && json->notes.size() == 1 && json->notes[0].positionQuarterNotes == 2.25);
    const auto reject = [&](const juce::String& name, const std::string& input)
    {
        juce::String e; juce::StringArray w;
        check(name, !UstxImporter::parse(input, e, w) && e.isNotEmpty());
    };
    reject("malformed_yaml", "ustx_version: '0.6'\ntracks: [");
    reject("duplicate_mapping_keys", "ustx_version: '0.6'\ntracks: []\ntracks: [{}]");
    reject("alias_cycle", "ustx_version: '0.6'\ntracks: &a [*a]");
    reject("multiple_documents", actualSample + "\n---\n" + actualSample);
    reject("custom_tag", "ustx_version: '0.6'\ntracks: !object []");
    reject("invalid_utf8", actualSample + std::string("\xc0\xaf", 2));
    reject("embedded_nul", actualSample + std::string(1, '\0'));
    reject("escaped_unicode_surrogate", "ustx_version: '0.6'\ntracks: [{track_name: \"\\uD800\"}]");
    reject("no_format_version", "tracks: [{}]\nvoice_parts: []");
    reject("descending_pitch_x", "ustx_version: '0.6'\ntracks: [{}]\nvoice_parts: [{track_no: 0, notes: [{position: 0, duration: 480, tone: 60, pitch: {data: [{x: 10, y: 0}, {x: 9, y: 0}]}}]}]");
    reject("invalid_resolution", "ustx_version: '0.6'\nresolution: 960\ntracks: [{}]");
    reject("nonfinite_tempo", "ustx_version: '0.6'\ntracks: [{}]\ntempos: [{position: 0, bpm: .nan}]");
    reject("infinite_expression", "ustx_version: '0.6'\ntracks: [{}]\nexpressions: {x: {default_value: .inf}}");
    reject("invalid_track_reference", "ustx_version: '0.6'\ntracks: [{}]\nvoice_parts: [{track_no: 1}]");
    reject("negative_duration", "ustx_version: '0.6'\ntracks: [{}]\nvoice_parts: [{track_no: 0, notes: [{position: 0, duration: -1, tone: 60}]}]");
    reject("overflow_note_endpoint", "ustx_version: '0.6'\ntracks: [{}]\nvoice_parts: [{track_no: 0, position: 999999999, notes: [{position: 0, duration: 480, tone: 60}]}]");
    reject("mismatched_curve_points", "ustx_version: '0.6'\ntracks: [{}]\nvoice_parts: [{track_no: 0, curves: [{abbr: pitd, xs: [0,5], ys: [0]}]}]");
    reject("ambiguous_tempo_duplicate", "ustx_version: '0.6'\ntracks: [{}]\ntempos: [{position: 0, bpm: 120},{position: 0, bpm: 130}]");
    reject("byte_limit", std::string(16u * 1024u * 1024u + 1, ' '));
    reject("depth_limit", std::string(70, '[') + "0" + std::string(70, ']'));
    auto spline = actualSample;
    const auto shapePos = spline.find("shape: io");
    spline.replace(shapePos, std::string("shape: io").size(), "shape: sp");
    warnings.clear(); const auto sp = UstxImporter::parse(spline, error, warnings);
    check("spline_not_silently_replaced", sp && !sp->notes[0].hasPitchBend
        && warnings.joinIntoString("\n").contains("spline/unknown"));

    check("create_output_folder", folder.createDirectory().wasOk());
    const auto fixture = folder.getChildFile("upstream-note-wrapper.ustx");
    const auto bomSource = std::string("\xef\xbb\xbf") + actualSample;
    check("write_bom_fixture", fixture.replaceWithData(bomSource.data(), bomSource.size()));
    juce::MemoryBlock before, after; fixture.loadFileAsData(before);
    warnings.clear(); const auto disk = UstxImporter::read(fixture, error, warnings); fixture.loadFileAsData(after);
    check("read_bom_and_source_unchanged", disk && disk->sourceBom && before == after
        && std::string(disk->sourceText.toRawUTF8(), disk->sourceText.getNumBytesAsUTF8()) == bomSource);
    const juce::String score = R"USTX(ustx_version: '0.6'
name: Mixer Test
tempos: [{position: 0, bpm: 120}, {position: 0, bpm: 120}]
expressions: {vel: {abbr: vel, type: Numerical, _custom_default_value: 121.5}}
tracks:
- {track_name: Empty, volume: -9, mute: true}
- {track_name: Lead, volume: -6, pan: 37.5, solo: true, mute: true, track_expressions: [{abbr: vel, _custom_default_value: 159.5}]}
- {track_name: Back}
voice_parts:
- track_no: 1
  notes:
  - {position: 0, duration: 480, tone: 60, lyric: a, phoneme_expressions: [{abbr: vel, value: 150.25}]}
  - {position: 480, duration: 480, tone: 62, lyric: b}
  - {position: 960, duration: 480, tone: 64, lyric: c, phoneme_expressions: [{index: -1, abbr: vel, value: 90}, {index: 0, abbr: vel, value: 110}]}
- track_no: 2
  notes:
  - position: 0
    duration: 480
    tone: 60
    lyric: a
    pitch: {snap_first: false, data: [{x: 0, y: 0, shape: l}, {x: 100, y: -10, shape: l}, {x: 100, y: 15, shape: l}, {x: 200, y: 15, shape: l}]}
  - {position: 480, duration: 480, tone: 60, lyric: a, phoneme_expressions: [{index: 1, abbr: vel, value: 130}]}
)USTX";
    const auto mixerFile = folder.getChildFile("mix-and-velocity.ustx");
    const auto savedFile = folder.getChildFile("mix-and-velocity.hjpx");
    const auto near = [](double a, double b){return std::abs(a-b)<1.e-5;};
    ProjectModel model, reopened;
    juce::String selected;
    const bool imported = mixerFile.replaceWithText(score)
        && model.addUstFile(mixerFile, error, warnings, ProjectModel::UstImportMode::replaceProject, &selected);
    const auto data = model.snapshot();
    const auto valid = [&](const ProjectData& p) {
        return p.tracks.size()==3 && p.tracks[0].clips.empty() && p.tracks[1].clips.size()==1
            && p.tracks[1].clips[0].notes.size()==3 && p.tracks[2].clips.size()==1 && p.tracks[2].clips[0].notes.size()==2;
    };
    check("preserve_track_order_and_first_sounding_selection", imported && valid(data) && data.tracks[1].id==selected
        && data.name=="Mixer Test" && data.tracks[0].name=="Empty" && data.tempoChanges.size()==1);
    const auto mixAndVel = [&](const ProjectData& p) {
        if (!valid(p)) return false;
        const auto& lead=p.tracks[1];
        const auto& n=lead.clips[0].notes;
        const auto& back=p.tracks[2].clips[0].notes;
        return p.tracks[0].muted && near(p.tracks[0].volume,std::pow(10.,-9./20.))
            && lead.solo && lead.muted && !lead.isEffectivelyMuted() && near(lead.volume,std::pow(10.,-6./20.)) && near(lead.pan,.375)
            && lead.utauConsonantVelocity==160 && n[0].ustxConsonantVelocity==150.25 && n[0].utauConsonantVelocity==150
            && n[1].utauConsonantVelocity==inheritedUtauConsonantVelocity && n[1].ustxConsonantVelocity==159.5
            && n[2].ambiguousUstxVelocity && !n[2].ustxConsonantVelocity && n[2].utauConsonantVelocity==100
            && back[0].ustxConsonantVelocity==121.5 && back[1].ambiguousUstxVelocity;
    };
    check("mixer_defaults_note_precedence_and_ambiguous_velocities", imported && mixAndVel(data));
    check("hjpx_roundtrip_mixer_defaults_and_fractional_velocity",
        imported && model.save(savedFile,error) && reopened.load(savedFile,error) && mixAndVel(reopened.snapshot()));
    const auto cornerIsFaithful = [&](const ProjectData& p) {
        if (!valid(p)) return false;
        const auto& pts=p.tracks[2].clips[0].notes[0].pitchControlPoints;
        return pts.size()==4 && pts[1].timeSeconds==pts[2].timeSeconds
            && near(evaluatePitchCurve(pts,.1-1.e-7),59.) && near(evaluatePitchCurve(pts,.1),61.5)
            && near(evaluatePitchCurve(pts,.1+1.e-7),61.5);
    };
    check("equal_timestamp_corner_left_and_right_limit_through_reopen",cornerIsFaithful(data) && cornerIsFaithful(reopened.snapshot()));
    if (imported && valid(data))
    {
        reopened.setTrackSolo(selected,false);
        check("previously_muted_track_is_silent_after_unsolo",reopened.snapshot().tracks[1].isEffectivelyMuted());
        reopened.setTrackSolo(selected,true);
        TrackData legacyTrack;legacyTrack.muted = legacyTrack.solo = true;
        check("legacy_track_mute_remains_dominant",legacyTrack.isEffectivelyMuted());
        const auto& notes = data.tracks[1].clips[0].notes;
        const auto audio = folder.getChildFile("velocity-source.wav");
        auto stream=audio.createOutputStream();
        bool written=false;
        if (stream && stream->setPosition(0) && stream->truncate().wasOk())
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(),8000,1,16,{},0));
            if (writer)
            {
                stream.release();
                juce::AudioBuffer<float> pcm(1,8000);
                for(int i=0;i<8000;++i) pcm.setSample(0,i,.2f*static_cast<float>(std::sin(juce::MathConstants<double>::twoPi*i*200./8000)));
                written=writer->writeFromAudioSampleBuffer(pcm,0,8000);
            }
        }
        SampleRegionSetting row;row.name="a";row.materialAudioId="rec";row.materialRegionId="a";
        row.regionEndSeconds=.75;row.fixedDurationSeconds=.2;row.alignmentSeconds=.1;
        row.role=NativeSegmentRole::vowel;row.provenance="user";
        const auto bind=[&](const juce::String& id){return reopened.replaceNoteMaterialSource(id,audio,{row},"rec","a","a",error,true);};
        check("ambiguous_note_requires_one_explicit_native_velocity",written && bind(notes[2].id).rejected);
        const auto bound=bind(notes[0].id);
        const auto hasClock = [&](double targetBoundary) {
            const auto p=reopened.snapshot();
            if(!valid(p))return false;
            const auto& clip=p.tracks[1].clips[0]; const auto& n=clip.notes[0];
            for(const auto& child:clip.parts) if(child.id==n.clipPartId)
                return near(n.consonantSeconds,targetBoundary) && near(nativeSourceTimeAt(child.sourceTimeMap,targetBoundary),.2);
            return false;
        };
        check("native_source_clock_uses_exact_imported_velocity", written && !bound.rejected && hasClock(.2*std::exp2(1.-150.25/100.)));
        reopened.setNotesUtauConsonantVelocity({notes[0].id},200);
        check("edited_velocity_updates_physical_source_clock", hasClock(.1));
        reopened.setNotesUtauConsonantVelocity({notes[0].id},inheritedUtauConsonantVelocity);
        check("reset_inherits_original_fractional_clock", hasClock(.2*std::exp2(1.-159.5/100.)));
        reopened.setTrackUtauConsonantVelocity(selected,180);
        check("edited_track_velocity_updates_inheriting_native_clock", hasClock(.2*std::exp2(1.-180./100.)));
        reopened.setNotesUtauConsonantVelocity({notes[2].id},100);
        const auto resolved=reopened.snapshot();
        check("manually_resolved_velocity_clears_ambiguity",valid(resolved) && !resolved.tracks[1].clips[0].notes[2].ambiguousUstxVelocity
            && resolved.tracks[1].clips[0].notes[2].ustxConsonantVelocity==100.);
    }
    auto* report = new juce::DynamicObject;
    report->setProperty("ok", ok); report->setProperty("checks", checks); report->setProperty("failures", failures);
    report->setProperty("scope", "USTX parser, mixer, HJPX roundtrip and native source timing");
    report->setProperty("upstreamCommit", "33302b3d7cecf9ae830d4229639e06788f717b3c");
    report->setProperty("upstreamLicense", "MIT, Copyright (c) 2014 StAkira; notice in UstxImporterSmoke.h");
    report->setProperty("upstreamSource", "https://github.com/openutau/OpenUtau/blob/33302b3d7cecf9ae830d4229639e06788f717b3c/OpenUtau.Test/Core/USTx/UstxYamlTest.cs");
    const bool reportWritten = folder.getChildFile("verification.json").replaceWithText(juce::JSON::toString(juce::var(report), true));
    return ok && reportWritten;
}
}
