#pragma once
#include "../AudioEngine.h"
#include "../ProjectModel.h"
#include <iostream>
namespace hachi
{
// Locks what the render cache key considers an edit.
//
// Why this exists: `writeNoteRenderFields` decides whether a note change
// invalidates cached audio. If an AUDIBLE field is missing from it, editing that
// field serves the previous audio from the cache -- the user changes something
// and hears no difference. If a field that does NOT change the audio is included,
// every harmless edit re-renders the whole lane. Both directions are defects, so
// this suite asserts both, field by field.
//
// The audible set below was added in 2026-11 (key generation 2026112401); before
// that these mutations produced an identical hash, i.e. stale audio.
inline bool runRenderKeySmoke(const juce::File& output)
{
    if(output.createDirectory().failed())return false;bool ok=true;juce::String log;
    const auto check=[&](const char* name,bool pass)
    {ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    const NoteData baseline;
    const auto hashOf=[](const NoteData& note){return AudioEngine::utauNoteRenderHash(note);};
    const auto base=hashOf(baseline);
    check("baseline_is_stable",hashOf(baseline)==base);

    // Every one of these changes what is sung, so it must change the key.
    const auto changesKey=[&](const char* name,const std::function<void(NoteData&)>& mutate)
    {
        NoteData note;mutate(note);
        const auto pass=hashOf(note)!=base;
        check(name,pass);
        return pass;
    };
    // `normal` is the default, so the two other kinds are the real cases: each
    // must differ from the baseline and from each other.
    {
        NoteData transition;transition.pronunciationKind=PronunciationKind::transition;
        NoteData breath;breath.pronunciationKind=PronunciationKind::breath;
        check("key_changes_with_transition_pronunciation",hashOf(transition)!=base);
        check("key_changes_with_breath_pronunciation",hashOf(breath)!=base);
        check("transition_and_breath_differ_from_each_other",hashOf(transition)!=hashOf(breath));
    }
    changesKey("key_changes_with_simplified_consonant",[](NoteData& n){n.simplifiedConsonant=true;});
    changesKey("key_changes_with_explicit_vowel_splits",[](NoteData& n){n.vowelSplitsExplicit=true;});
    changesKey("key_changes_with_source_trend_transpose",[](NoteData& n){n.nativeSourceTrendTranspose=true;});
    changesKey("key_changes_with_material_target_pitch_lock",[](NoteData& n){n.materialTargetPitchLocked=true;});
    changesKey("key_changes_with_source_region_start",[](NoteData& n){n.nativeSourceStartSeconds=0.5;});
    changesKey("key_changes_with_source_region_end",[](NoteData& n){n.nativeSourceEndSeconds=0.5;});
    changesKey("key_changes_with_melodyne_consonant_candidate",[](NoteData& n){n.melodyneConsonantCandidate=true;});
    changesKey("key_changes_with_melodyne_vowel_note",[](NoteData& n){n.melodyneVowelNoteId="other";});
    changesKey("key_changes_with_melodyne_attack",[](NoteData& n){n.melodyneAttackSeconds=0.05;});
    changesKey("key_changes_with_consonant_merge_id",[](NoteData& n){n.consonantMergeId="merge";});
    changesKey("key_changes_with_present_pronunciation_edges",
        [](NoteData& n){n.nativePronunciationEdges=NativePronunciationEdges{};});
    changesKey("key_changes_with_present_native_transition",
        [](NoteData& n){n.nativeTransition=NativeTransitionShape{};});

    // Identity, provenance and analysis bookkeeping must NOT invalidate audio:
    // keying on them would re-render a lane every time something cosmetic moved.
    const auto keepsKey=[&](const char* name,const std::function<void(NoteData&)>& mutate)
    {
        NoteData note;mutate(note);
        check(name,hashOf(note)==base);
    };
    keepsKey("key_ignores_note_id",[](NoteData& n){n.id="renamed-note";});
    keepsKey("key_ignores_clip_part_id",[](NoteData& n){n.clipPartId="part-9";});
    keepsKey("key_ignores_score_baseline",[](NoteData& n)
    {
        n.scoreBaseline.valid=true;
        n.scoreBaseline.midi=61.5f;
        n.scoreBaseline.label="ba";
    });
    keepsKey("key_ignores_native_role_provenance_confidence",[](NoteData& n)
    {
        n.nativeRole=NativeSegmentRole::vowel;
        n.nativeProvenance="imported";
        n.nativeConfidence=0.9f;
    });
    keepsKey("key_ignores_material_bookkeeping",[](NoteData& n)
    {
        n.materialAudioId="audio-9";
        n.materialRegionId="region-9";
        n.materialBoundAlias="a";
    });

    // A single scalar edit must also survive a full key round trip: same note,
    // same hash, so the cache can hit at all.
    {
        NoteData a,b;a.label="a";b.label="a";
        a.modulation=0.5f;a.drift=0.5f;b.modulation=0.5f;b.drift=0.5f;
        check("equal_notes_share_the_key",hashOf(a)==hashOf(b));
    }
    output.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
