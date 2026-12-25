#pragma once
#include "../ProjectModel.h"
#include "../PianoRollComponent.h"
#include "../I18n.h"
namespace hachi
{
inline bool runReferenceLayeredRealProjectSmoke(const juce::File& projectFile, const juce::File& output,
                                                const juce::File& scoreFile)
{
    if (output.createDirectory().failed()) return false;
    juce::String error;
    const auto log = output.getChildFile("verification.txt");
    const auto fail = [&](const juce::String& message) { log.replaceWithText("FAIL: " + message); return false; };
    const auto inputHash = juce::SHA256(projectFile).toHexString();
    const auto scoreHash = juce::SHA256(scoreFile).toHexString();
    ProjectModel model, score;
    juce::StringArray warnings;
    if (!model.load(projectFile, error) || !score.addUstFile(scoreFile, error, warnings,
            ProjectModel::UstImportMode::replaceProject, nullptr, 65001, TrackType::hachi)) return fail(error);
    const auto original = model.snapshot();
    const auto imported = score.snapshot();
    const auto main = [](const auto& data) {
        return std::find_if(data.tracks.begin(), data.tracks.end(), [](const auto& track) {
            return track.name == "Main1" && !track.scoreReferenceOnly && !track.clips.empty();
        });
    };
    const auto track = main(original), scoreTrack = main(imported);
    if (track == original.tracks.end() || scoreTrack == imported.tracks.end()) return fail("Missing Main1");
    const auto id = track->id;
    const auto ref = model.appendScoreReferenceCopy(*scoreTrack, id, "Main1 — Score reference", error);
    if (ref.isEmpty()) return fail(error);
    const auto layered = model.snapshot();
    const auto* reference = model.scoreReferenceFor(layered, id);
    if (!reference || reference->id != ref) return fail("Unpaired reference");
    const auto refFingerprint = [&](const ProjectData& data) {
        ProjectData isolated;
        if (const auto* lane = model.scoreReferenceFor(data, id)) isolated.tracks.push_back(*lane);
        return ProjectModel::canonicalStateFingerprint(isolated);
    };
    const auto frozenReference = refFingerprint(layered);
    I18n strings; strings.setLanguage(I18n::Language::enUS);
    PianoRollComponent roll(model, strings);
    roll.setSize(1200, 900); roll.setPixelsPerSecond(250); roll.setRowHeight(26);
    roll.setFocusedTrack(id); roll.setShowIntendedNotes(false); roll.diagnosticRefresh();
    juce::String movedId;
    float pitch = 0;
    juce::Rectangle<int> area;
    const auto snapshotArea = [&](juce::Point<int> at) {
        return juce::Rectangle<int>(std::max(0, at.x - 380), std::max(0, at.y - 200), 1080, 420)
            .getIntersection(roll.getLocalBounds());
    };
    const auto prefix = "reference-linked:" + id + ":";
    std::set<juce::String> boundNotes;
    for (const auto& c : track->clips) for (const auto& n : c.notes)
        if (n.pronunciationKind == PronunciationKind::normal && !n.nativeUnpitched
            && n.materialAudioId.isNotEmpty() && n.materialRegionId.isNotEmpty()) boundNotes.insert(n.id);
    int neighbours = 0;
    juce::String movedLyric;
    for (const auto& clip : reference->clips) for (const auto& note : clip.notes)
    {
        if (!note.id.startsWith(prefix) || note.nativeUnpitched || note.durationSeconds < .12) continue;
        const auto candidate = note.id.substring(prefix.length());
        if (!boundNotes.contains(candidate)) continue;
        for (std::size_t i = 0; i < roll.diagnosticHitCount(); ++i)
        {
            if (roll.diagnosticHitNoteId(i) != candidate) continue;
            const auto bounds = roll.diagnosticHitNominalBounds(i).getSmallestIntegerContainer();
            if (bounds.isEmpty()) continue;
            const auto frame = snapshotArea(bounds.getCentre());
            if (frame.getWidth() < 400 || frame.getHeight() < 250) continue;
            int visible = 0;
            for (std::size_t j = 0; j < roll.diagnosticHitCount(); ++j)
                if (boundNotes.contains(roll.diagnosticHitNoteId(j))
                    && frame.contains(roll.diagnosticHitNominalBounds(j).getCentre().roundToInt())) ++visible;
            if (visible <= neighbours) continue;
            area = frame; neighbours = visible;
            movedId = candidate; movedLyric = note.label; pitch = note.midiNote;
            break;
        }
    }
    if (movedId.isEmpty()) return fail("No visible linked Main1 note");
    const auto grab = [&] { return roll.createComponentSnapshot(area, true, 1.f, juce::SoftwareImageType{}); };
    roll.setShowWaveforms(false);
    roll.setShowNativeWaveforms(true);
    roll.setShowNativeRenderedWaveforms(false);
    const auto pendingAtStart = roll.diagnosticPendingNativeWaveforms(area);
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 30000.0;
    while (roll.diagnosticPendingNativeWaveforms(area) && juce::Time::getMillisecondCounterHiRes() < deadline)
        juce::Thread::sleep(20);
    if (roll.diagnosticPendingNativeWaveforms(area)) return fail("Visible source thumbnails did not finish loading");
    const auto before = grab();
    roll.setShowNativeWaveforms(false);
    const auto waveformOff = grab();
    roll.setShowNativeWaveforms(true);
    int waveformAffectedNotes = 0;
    for (std::size_t j = 0; j < roll.diagnosticHitCount(); ++j)
    {
        if (!boundNotes.contains(roll.diagnosticHitNoteId(j))) continue;
        const auto nominal = roll.diagnosticHitNominalBounds(j).getSmallestIntegerContainer();
        if (!area.contains(nominal.getCentre())) continue;
        const auto pixels = nominal.expanded(0, 12).getIntersection(area).translated(-area.getX(), -area.getY());
        bool changed = false;
        for (int y = pixels.getY(); y < pixels.getBottom() && !changed; ++y)
            for (int x = pixels.getX(); x < pixels.getRight(); ++x)
                if (before.getPixelAt(x,y) != waveformOff.getPixelAt(x,y)) { changed = true; break; }
        if (changed) ++waveformAffectedNotes;
    }
    if (!waveformAffectedNotes) return fail("Source waveform switch produced no visible change near Main1 notes");
    model.updateNotePitchCentres({movedId}, [pitch](const auto&, const auto&) { return std::optional<float>(pitch + 3.f); });
    const auto afterMove = model.snapshot();
    bool moved = false;
    for (const auto& t : afterMove.tracks) if (t.id == id) for (const auto& c : t.clips) for (const auto& n : c.notes)
        if (n.id == movedId) moved = std::abs(n.midiNote - (pitch + 3.f)) < .001f;
    if (!moved || refFingerprint(afterMove) != frozenReference) return fail("Move did not preserve the score reference");
    roll.diagnosticRefresh();
    const auto after = grab();
    roll.setShowScoreReferenceGhosts(false);
    const auto hidden = grab();
    const auto different = [](const juce::Image& a, const juce::Image& b) {
        if (!a.isValid() || !b.isValid() || a.getBounds() != b.getBounds()) return false;
        for (int y = 0; y < a.getHeight(); ++y) for (int x = 0; x < a.getWidth(); ++x)
            if (a.getPixelAt(x,y) != b.getPixelAt(x,y)) return true;
        return false;
    };
    if (!different(before, after) || !different(after, hidden)) return fail("Capture states are not visually distinct");
    if (juce::SHA256(projectFile).toHexString() != inputHash || juce::SHA256(scoreFile).toHexString() != scoreHash)
        return fail("Input changed");
    const auto save = [&](const juce::String& name, const juce::Image& image) {
        auto out = output.getChildFile(name + ".png").createOutputStream();
        return out && juce::PNGImageFormat().writeImageToStream(image, *out);
    };
    if (!save("01-open-reference-over-tuning", before) || !save("02-tuning-note-moved", after)
        || !save("03-reference-closed", hidden)) return fail("PNG write failed");
    return log.replaceWithText("project=" + projectFile.getFullPathName() + "\nscore=" + scoreFile.getFullPathName()
        + "\ntrack=Main1\nmoved_note=" + movedId + "\nmoved_lyric=" + movedLyric
        + "\nvisible_bound_note_centres=" + juce::String(neighbours)
        + "\nsources_loading_at_start=" + juce::String(static_cast<int>(pendingAtStart))
        + "\nvisible_note_areas_affected_by_waveform_switch=" + juce::String(waveformAffectedNotes)
        + "\ninputs_and_reference_unchanged=PASS\nthree_distinct_captures=PASS\n");
}
}
