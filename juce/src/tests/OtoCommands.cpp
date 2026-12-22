#include "SmokeCommand.h"
#include "../MainComponent.h"
#include "../Pinyin.h"
#include "../backend/UtauRenderer.h"
#include "../AudioEngine.h"
#include "../OtoWaveformEditorComponent.h"
#include "../VoicebankSettingsComponent.h"
#include "../PianoRollComponent.h"
#include "../TimelineComponent.h"
#include "../SampleSettings.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <algorithm>
#include <cmath>
#include <atomic>
#include <iostream>
#include <thread>
#include <set>
#include <limits>

namespace hachi::cli
{
static void commandOtoPlayback(const juce::StringArray&, Session&)
{
    // 播放原音: the OTO window's play button plays the whole recording
    // the entry is cut from -- not only 偏移 to 终止 -- exactly as
    // recorded, at the device's rate, and stops at the end of it or
    // when pressed again.  Pulled here block by block, the way a device
    // pulls it, since no device can be listened to from a check.
    const auto passed = [&]
    {
        const auto work = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-oto-playback-" + juce::Uuid().toDashedString());
        work.createDirectory();
        constexpr auto rate = 44100.0;
        // High, low, high, half a second each: the tones that come out,
        // and their order, say how much of the recording was played.
        const auto wav = work.getChildFile("tone.wav");
        {
            juce::AudioBuffer<float> buffer(1, static_cast<int>(rate * 1.5));
            for (int index = 0; index < buffer.getNumSamples(); ++index)
            {
                const auto time = static_cast<double>(index) / rate;
                const auto hertz = time >= 0.5 && time < 1.0 ? 220.0 : 880.0;
                buffer.setSample(0, index, 0.5f * static_cast<float>(std::sin(
                    2.0 * juce::MathConstants<double>::pi * hertz * time)));
            }
            juce::WavAudioFormat format;
            std::unique_ptr<juce::FileOutputStream> stream(wav.createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> writer(
                format.createWriterFor(stream.get(), rate, 1, 16, {}, 0));
            if (writer != nullptr)
            {
                stream.release();
                writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
            }
        }
        // The recording as a reader sees it, to hold what came out against.
        juce::AudioBuffer<float> recorded;
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(wav));
            if (reader != nullptr)
            {
                recorded.setSize(1, static_cast<int>(reader->lengthInSamples));
                reader->read(&recorded, 0, recorded.getNumSamples(), 0, true, false);
            }
        }
        VoicebankOtoEntry entry;
        entry.audioFile = wav;
        entry.sourceName = "tone";
        entry.alias = "tone";
        entry.offsetMs = 500.0;
        entry.consonantMs = 100.0;
        entry.cutoffMs = -500.0;          // half a second from the offset
        entry.preutteranceMs = 80.0;
        entry.overlapMs = 40.0;

        // The pitch of one part of what came out, from its upward zero
        // crossings.
        const auto hertzOf = [](const juce::AudioBuffer<float>& audio,
                                double sampleRate, int from, int to)
        {
            to = std::min(to, audio.getNumSamples());
            auto crossings = 0;
            for (int index = std::max(1, from); index < to; ++index)
                if (audio.getSample(0, index - 1) < 0.0f && audio.getSample(0, index) >= 0.0f)
                    ++crossings;
            return to > from ? crossings * sampleRate / (to - from) : 0.0;
        };
        // Back to silence before each case, so one that failed to stop
        // cannot turn the next press into a stop.
        const auto idle = [](OtoWaveformEditorComponent& editor)
        {
            if (editor.diagnosticPreviewPlaying()) editor.diagnosticPressPlay();
        };

        // Every editor here is held on the heap: this lambda's frame
        // still sits on top of initialise()'s, and three editors by
        // value overflowed the stack.
        const auto editorOwner = std::make_unique<OtoWaveformEditorComponent>(
            entry, false, false, [] {});
        auto& editor = *editorOwner;
        editor.setBounds(0, 0, 1460, 800);
        editor.resized();
        const auto idleCaption = editor.diagnosticPlayCaption();

        // Pressed: the whole recording, at its own rate, so what comes
        // out can be held against the file sample for sample.
        editor.diagnosticPressPlay();
        const auto started = editor.diagnosticPreviewPlaying();
        const auto playingCaption = editor.diagnosticPlayCaption();
        const auto playheadAtStart = editor.diagnosticPlayheadMs().value_or(-1.0);
        juce::AudioBuffer<float> heard;
        auto pulled = editor.diagnosticPullPreview(heard, rate, 0.25);
        const auto playheadHalfway = editor.diagnosticPlayheadMs().value_or(-1.0);
        pulled += editor.diagnosticPullPreview(heard, rate, 2.0);
        const auto stoppedAtEnd = !editor.diagnosticPreviewPlaying()
            && editor.diagnosticPlayCaption() == idleCaption
            && !editor.diagnosticPlayheadMs().has_value();
        auto exact = pulled == static_cast<int>(rate * 1.5)
            && recorded.getNumSamples() == pulled;
        auto bothChannels = heard.getNumChannels() == 2 && pulled > 0;
        for (int index = 0; exact && index < pulled; ++index)
            exact = std::abs(heard.getSample(0, index)
                             - recorded.getSample(0, index)) < 1.0e-6f;
        for (int index = 0; bothChannels && index < pulled; ++index)
            bothChannels = heard.getSample(1, index) == heard.getSample(0, index);
        idle(editor);

        // Moving the entry does not move what plays: with the offset
        // typed on to the last half second the whole file still comes
        // out, high, low, high, here at a device's 48 kHz.
        editor.diagnosticTypeParameter(0, "1000");
        editor.diagnosticPressPlay();
        juce::AudioBuffer<float> movedHeard;
        const auto movedPulled = editor.diagnosticPullPreview(movedHeard, 48000.0, 3.0);
        const auto firstHz = hertzOf(movedHeard, 48000.0, 0, 24000);
        const auto middleHz = hertzOf(movedHeard, 48000.0, 24000, 48000);
        const auto lastHz = hertzOf(movedHeard, 48000.0, 48000, 72000);
        idle(editor);

        // Pressed again part way through: stops, and nothing more comes.
        editor.diagnosticPressPlay();
        juce::AudioBuffer<float> partial;
        editor.diagnosticPullPreview(partial, rate, 0.1);
        editor.diagnosticPressPlay();
        const auto stoppedByPress = !editor.diagnosticPreviewPlaying()
            && editor.diagnosticPlayCaption() == idleCaption
            && !editor.diagnosticPlayheadMs().has_value()
            && editor.diagnosticPullPreview(partial, rate, 0.1) == 0;
        idle(editor);

        // A host decides: nothing plays when it says no, or when it has
        // no device left to give; with one, the player is handed to it
        // and taken back when stopped.
        const auto devicesOwner = std::make_unique<juce::AudioDeviceManager>();
        auto& devices = *devicesOwner;
        auto asked = 0;
        const auto refusedOwner = std::make_unique<OtoWaveformEditorComponent>(
            entry, false, false, [] {});
        auto& refused = *refusedOwner;
        refused.setPlaybackHost({ [&devices] { return &devices; },
                                  [&asked] { ++asked; return false; } });
        refused.diagnosticPressPlay();
        const auto refusedByHost = !refused.diagnosticPreviewPlaying() && asked == 1;
        const auto orphanedOwner = std::make_unique<OtoWaveformEditorComponent>(
            entry, false, false, [] {});
        auto& orphaned = *orphanedOwner;
        orphaned.setPlaybackHost(
            { [] { return static_cast<juce::AudioDeviceManager*>(nullptr); },
              [] { return true; } });
        orphaned.diagnosticPressPlay();
        const auto refusedWithoutDevice = !orphaned.diagnosticPreviewPlaying();
        auto hosted = std::make_unique<OtoWaveformEditorComponent>(
            entry, false, false, [] {});
        hosted->setPlaybackHost({ [&devices] { return &devices; }, [] { return true; } });
        hosted->diagnosticPressPlay();
        const auto attached = hosted->diagnosticPreviewPlaying()
            && hosted->diagnosticPreviewAttached();
        hosted->diagnosticPressPlay();
        const auto detached = !hosted->diagnosticPreviewPlaying()
            && !hosted->diagnosticPreviewAttached();
        // Closed while playing: the window goes, the device stays.
        hosted->diagnosticPressPlay();
        hosted.reset();

        work.deleteRecursively();
        std::cout << "caption_idle=" << idleCaption
                  << "|started=" << (started ? 1 : 0)
                  << "|caption_playing=" << playingCaption
                  << "|playhead_start=" << playheadAtStart
                  << "|playhead_halfway=" << playheadHalfway
                  << "|pulled=" << pulled
                  << "|exact=" << (exact ? 1 : 0)
                  << "|both_channels=" << (bothChannels ? 1 : 0)
                  << "|stopped_at_end=" << (stoppedAtEnd ? 1 : 0)
                  << "|moved_offset_pulled=" << movedPulled
                  << "|thirds_hz=" << firstHz << "/" << middleHz << "/" << lastHz
                  << "|stopped_by_press=" << (stoppedByPress ? 1 : 0)
                  << "|refused_by_host=" << (refusedByHost ? 1 : 0)
                  << "|refused_without_device=" << (refusedWithoutDevice ? 1 : 0)
                  << "|attached=" << (attached ? 1 : 0)
                  << "|detached=" << (detached ? 1 : 0) << std::endl;
        return idleCaption == juce::String::fromUTF8("播放原音")
            && started
            && playingCaption == juce::String::fromUTF8("停止播放")
            && std::abs(playheadAtStart) < 1.0e-6
            && std::abs(playheadHalfway - 250.0) < 1.0
            && exact && bothChannels && stoppedAtEnd
            && std::abs(movedPulled - 72000) <= 2
            && std::abs(firstHz - 880.0) < 880.0 * 0.03
            && std::abs(middleHz - 220.0) < 220.0 * 0.03
            && std::abs(lastHz - 880.0) < 880.0 * 0.03
            && stoppedByPress && refusedByHost && refusedWithoutDevice
            && attached && detached;
    }();
    completeCommand(passed ? 0 : 4);
}

static void commandOtoEditor(const juce::StringArray& arguments, Session&)
{
    // Builds the editor off screen for one sample and reports what it
    // laid out.  Dialogs are otherwise unreachable without a mouse,
    // which left their behaviour unverifiable.
    const juce::File bank(arguments[1].unquoted());
    const auto wanted = arguments[2].unquoted();
    const auto jieMode = arguments.size() >= 4
        && (arguments[3] == "jie" || arguments[3] == "mou");
    const auto mouMode = arguments.size() >= 4 && arguments[3] == "mou";
    juce::StringArray otoWarnings;
    const auto rows = SampleSettings::loadVoicebankOto(bank, otoWarnings, jieMode,
                                                      mouMode);
    const VoicebankOtoEntry* found = nullptr;
    for (const auto& row : rows)
        if (row.alias == wanted || row.sourceName == wanted
            || row.audioFile.getFileNameWithoutExtension() == wanted)
        { found = &row; break; }
    if (found == nullptr)
    {
        std::cout << "found=0" << std::endl;
        completeCommand(3);
        return;
    }
    OtoWaveformEditorComponent editor(*found, jieMode, mouMode, [] {});
    editor.setBounds(0, 0, 1460, 800);
    editor.resized();
    // What the entry actually opened with, before anything is forced.
    std::cout << "opened_alias=" << editor.diagnosticClasses()
              << "|entry_classes=" << found->mouClasses
              << "|offset=" << found->offsetMs
              << "|alias=" << found->alias << std::endl;
    // The zoom captions have to fit the buttons they are drawn in.
    juce::String zoomReport;
    const auto zoomFits = editor.diagnosticZoomCaptionsFit(&zoomReport);
    if (mouMode)
    {
        // Two, three and four regions each draw their own number of
        // bands and offer their own number of boundary editors --
        // a two-region entry used to be shown with three lines, two
        // of which pointed past the end of it.
        auto countsHold = true;
        juce::String shot;
        for (const auto count : { 4, 3, 2 })
        {
            editor.diagnosticSetRegionCount(count);
            editor.resized();
            countsHold = countsHold
                && editor.diagnosticRegionCount() == count
                && editor.diagnosticClasses().length() == count;
            // One boundary editor fewer per region fewer.
            for (int index = 0; index < 3; ++index)
                countsHold = countsHold
                    && editor.diagnosticParameterShown(5 + index)
                           == (index + 1 < count);
            shot += " " + juce::String(count) + ":"
                + editor.diagnosticClasses();
            const auto picture = editor.createComponentSnapshot(
                editor.getLocalBounds(), true, 1.0f);
            juce::File file(juce::File(arguments[2].unquoted() + ".png")
                .getSiblingFile("oto-" + juce::String(count) + ".png"));
            if (arguments.size() >= 5)
            {
                file = juce::File(arguments[4].unquoted())
                    .getSiblingFile(juce::File(arguments[4].unquoted())
                        .getFileNameWithoutExtension()
                        + "-" + juce::String(count) + ".png");
                file.deleteFile();
                juce::PNGImageFormat png;
                std::unique_ptr<juce::FileOutputStream> out(
                    file.createOutputStream());
                if (out != nullptr) png.writeImageToStream(picture, *out);
            }
        }
        std::cout << "zoom_captions_fit=" << (zoomFits ? 1 : 0)
              << "|zoom" << zoomReport << "|"
              << "counts_hold=" << (countsHold ? 1 : 0)
                  << "|classes" << shot << std::endl;
        completeCommand(countsHold && zoomFits ? 0 : 4);
        return;
    }
    static const char* names[] { "offset", "consonant", "cutoff",
                                  "preutterance", "overlap",
                                  "jie_onset", "jie_glide", "jie_nucleus" };
    std::cout << "found=1\n"
              << "in_oto=" << (found->lineIndex >= 0 ? 1 : 0) << '\n';
    for (int index = 0; index < 8; ++index)
        std::cout << names[index] << "="
                  << (editor.diagnosticParameterShown(index)
                      ? editor.diagnosticParameterText(index)
                      : juce::String("hidden"))
                  << '\n';
    // Optional: move the offset handle and print the entry again, so
    // the effect of a drag on every other boundary is measurable.
    // A negative offset means "do not drag", so the zoom argument
    // after it can be used on its own.
    if (arguments.size() >= 5 && arguments[4].getDoubleValue() >= 0.0)
    {
        editor.diagnosticDragOffsetTo(arguments[4].getDoubleValue());
        for (int index = 0; index < 8; ++index)
            std::cout << "after_" << names[index] << "="
                      << (editor.diagnosticParameterShown(index)
                          ? editor.diagnosticParameterText(index)
                          : juce::String("hidden"))
                      << '\n';
    }
    // Optional: click the zoom-out button this many times first, to
    // measure how far past the file the view can be opened.
    if (arguments.size() >= 6)
        for (auto click = arguments[5].getIntValue(); click > 0; --click)
            editor.diagnosticZoomOut();
    const auto scroll = editor.diagnosticScrollBounds();
    std::cout << "total_ms=" << editor.diagnosticTotalMs() << '\n'
              << "visible_ms=" << editor.diagnosticVisibleMs() << '\n';
    std::cout << "scrollbar=" << scroll.getX() << ',' << scroll.getY() << ','
              << scroll.getWidth() << ',' << scroll.getHeight() << '\n'
              << "scroll_enabled=" << (editor.diagnosticScrollEnabled() ? 1 : 0)
              << std::endl;
    scheduleCommandQuit();
}

static void commandSourceEditView(const juce::StringArray& arguments, Session&)
{
    // The loudness lane and the point tool both ask to leave
    // source-edit mode on every click, whether or not it was on.  That
    // request must not move the view unless it really is leaving; and
    // when it is, it moves to a moment, not to a pixel column the
    // other view happens to be at.
    const auto staysPut = !MainComponent::viewSecondsLeavingSourceEdit(
                               false, false, 12.5).has_value();
    const auto stillNothingWhenEntering =
        !MainComponent::viewSecondsLeavingSourceEdit(false, true, 12.5).has_value()
        && !MainComponent::viewSecondsLeavingSourceEdit(true, true, 12.5).has_value();
    const auto leaving = MainComponent::viewSecondsLeavingSourceEdit(
        true, false, 12.5);
    const auto goesBack = leaving && std::abs(*leaving - 12.5) < 1.0e-9;
    const auto neverNegative = [&]
    {
        const auto below = MainComponent::viewSecondsLeavingSourceEdit(
            true, false, -4.0);
        return below && *below == 0.0;
    }();

    // And the conversion itself: a raw pixel copy is wrong whenever
    // the two views are at different scales.  Same arithmetic the
    // scroll sync uses, stated here so the two cannot drift apart.
    I18n viewStrings;
    ProjectModel viewProject;
    juce::String viewError;
    if (!viewProject.load(juce::File(arguments[1].unquoted()), viewError))
    {
        std::cout << "loaded=0|error=" << viewError << std::endl;
        completeCommand(3);
        return;
    }
    PianoRollComponent viewRoll(viewProject, viewStrings);
    viewRoll.setBounds(0, 0, 1600, 900);
    viewRoll.setPixelsPerSecond(120.0f);
    TimelineComponent viewTimeline(viewProject);
    viewTimeline.setBounds(0, 0, 1600, 120);
    viewTimeline.setPixelsPerSecond(30.0f);
    constexpr auto timelineColumn = 600;
    const auto atSeconds = viewTimeline.secondsForPixel(timelineColumn);
    const auto converted = viewRoll.pixelForSeconds(atSeconds);
    const auto rawCopyWrong = std::abs(converted - timelineColumn) > 40;

    std::cout << "timeline_px=" << timelineColumn
              << "|seconds=" << juce::String(atSeconds, 3)
              << "|roll_px=" << converted
              << "|no_move_when_already_off=" << (staysPut ? 1 : 0)
              << "|no_move_when_entering=" << (stillNothingWhenEntering ? 1 : 0)
              << "|goes_back_when_leaving=" << (goesBack ? 1 : 0)
              << "|never_negative=" << (neverNegative ? 1 : 0)
              << "|raw_pixel_copy_would_be_wrong=" << (rawCopyWrong ? 1 : 0)
              << std::endl;
    completeCommand(
        staysPut && stillNothingWhenEntering && goesBack && neverNegative
            && rawCopyWrong ? 0 : 4);
}

static void commandConsonantHold(const juce::StringArray&, Session&)
{
    // A region marked a consonant does not stretch with the note.  It
    // is treated the way the onset always has been: no share of the
    // note's length, its own natural rate, answering to the consonant
    // velocity and to nothing else.  Chinese codas -n / -ng are the
    // reason -- they sit in region 3 and used to stretch like vowels.
    using backend::UtauRenderer;
    const std::array<double, 4> source { 0.06, 0.09, 0.17, 0.12 };
    const auto leadIn = 0.06;
    const juce::String vowelCoda("CVVV");
    const juce::String consonantCoda("CVVC");

    const auto lengths = [&](double seconds, const juce::String* classes,
                             int velocity = 100)
    {
        return UtauRenderer::regionSplit(source, seconds, velocity, leadIn,
                                         nullptr, classes);
    };

    // Writing the default down changes nothing at all.
    auto defaultIsInert = true;
    for (const auto seconds : { 0.4, 0.8, 1.6, 3.0 })
    {
        const auto bare = lengths(seconds, nullptr);
        const auto spelt = lengths(seconds, &vowelCoda);
        defaultIsInert = defaultIsInert && bare.valid && spelt.valid;
        for (std::size_t k = 0; k < 4; ++k)
            defaultIsInert = defaultIsInert
                && std::abs(bare.seconds[k] - spelt.seconds[k]) < 1.0e-12;
    }

    // A coda marked a consonant holds its length while the note grows;
    // an unmarked one grows with it.
    auto codaHolds = true;
    auto vowelStillStretches = true;
    juce::String report;
    const auto shortest = lengths(0.4, &consonantCoda);
    for (const auto seconds : { 0.4, 0.8, 1.6, 3.0 })
    {
        const auto held = lengths(seconds, &consonantCoda);
        const auto loose = lengths(seconds, &vowelCoda);
        codaHolds = codaHolds && held.valid
            && std::abs(held.seconds[3] - shortest.seconds[3]) < 1.0e-9
            // and the onset is still the lead-in, as it always was
            && std::abs(held.seconds[0] - leadIn) < 1.0e-9;
        // the vowels still absorb everything
        {
            auto total = 0.0;
            for (const auto value : held.seconds) total += value;
            codaHolds = codaHolds && std::abs(total - seconds) < 1.0e-9;
        }
        vowelStillStretches = vowelStillStretches
            && loose.seconds[3] > shortest.seconds[3] * (seconds > 0.5 ? 1.5 : 0.5);
        report += " " + juce::String(seconds, 1) + "s:"
            + juce::String(held.seconds[3] * 1000.0, 1) + "/"
            + juce::String(loose.seconds[3] * 1000.0, 1);
    }

    // Consonant velocity still reaches it -- that is the one thing
    // that is meant to move it.
    const auto slow = lengths(1.6, &consonantCoda, 50);
    const auto fast = lengths(1.6, &consonantCoda, 200);
    const auto velocityReaches = slow.seconds[3] > fast.seconds[3] * 1.5;

    // And it reaches nothing else.  With every region called a vowel
    // the velocity has no consonant to act on, so the split does not
    // move at all; it used to scale region 1 whatever the entry said,
    // which is a 界 rule -- the onset and the glide -- that 谋 does not
    // inherit now the entry names its consonants itself.
    const juce::String allVowel("VVVV");
    const auto slowVowels = lengths(1.6, &allVowel, 50);
    const auto fastVowels = lengths(1.6, &allVowel, 200);
    auto velocityIsTheConsonants = slowVowels.valid && fastVowels.valid;
    for (std::size_t k = 0; k < 4; ++k)
        velocityIsTheConsonants = velocityIsTheConsonants
            && std::abs(slowVowels.seconds[k] - fastVowels.seconds[k]) < 1.0e-9;
    // Name region 1 a consonant and it answers again.
    const juce::String glideConsonant("CCVV");
    const auto slowGlide = lengths(1.6, &glideConsonant, 50);
    const auto fastGlide = lengths(1.6, &glideConsonant, 200);
    velocityIsTheConsonants = velocityIsTheConsonants
        && slowGlide.seconds[1] > fastGlide.seconds[1] * 1.5;

    // Two and three regions, with the user saying which is the vowel.
    // The rule is the same at every count: region 0 ends where the
    // note starts, whatever it is -- the lead-in and the first
    // boundary are one instant seen from two sides.  After it, what is
    // marked V carries the note and what is marked C keeps its own
    // length; when nothing after region 0 may stretch, those regions
    // fill the note between them, because the note still has to be its
    // own length.
    auto everyCountHolds = true;
    juce::String countReport;
    for (const auto* spelling : { "VC", "CVC", "CVV" })
    {
        const juce::String classes(spelling);
        const auto count = classes.length();
        const auto shortNote = lengths(0.5, &classes);
        const auto longNote = lengths(2.5, &classes);
        everyCountHolds = everyCountHolds && shortNote.valid && longNote.valid
            // The first boundary is the note start in both, and a
            // first region called a vowel does not change that.
            && std::abs(shortNote.seconds[0] - leadIn) < 1.0e-9
            && std::abs(longNote.seconds[0] - leadIn) < 1.0e-9;
        auto anythingStretches = false;
        for (int k = 1; k < count; ++k)
            anythingStretches = anythingStretches || classes[k] == 'V';
        auto total = 0.0, stretched = 0.0;
        for (int k = 0; k < count; ++k)
        {
            const auto index = static_cast<std::size_t>(k);
            total += longNote.seconds[index];
            if (k == 0) continue;              // checked above
            if (classes[k] == 'V' || !anythingStretches)
                stretched += longNote.seconds[index] - shortNote.seconds[index];
            else
                // A consonant is the same length in both notes.
                everyCountHolds = everyCountHolds
                    && std::abs(longNote.seconds[index]
                                - shortNote.seconds[index]) < 1.0e-9;
        }
        // Nothing spills into the regions this entry does not have.
        for (int k = count; k < 4; ++k)
            everyCountHolds = everyCountHolds
                && longNote.seconds[static_cast<std::size_t>(k)] < 1.0e-12;
        everyCountHolds = everyCountHolds
            && std::abs(total - 2.5) < 1.0e-9
            && stretched > 1.9;
        countReport += " " + classes + ":"
            + juce::String(stretched * 1000.0, 0) + "ms[";
        for (int k = 0; k < 4; ++k)
            countReport += (k ? "/" : "")
                + juce::String(longNote.seconds[
                    static_cast<std::size_t>(k)] * 1000.0, 0);
        countReport += "]";
    }

    // Hand-placed boundaries divide only the regions the entry has.
    // A note whose entry is split three ways used to hand the fourth
    // region a share of the note as soon as anyone dragged a boundary.
    auto handRespectsTheCount = true;
    juce::String handReport;
    for (const auto* spelling : { "CV", "CVC", "CVVC" })
    {
        const juce::String classes(spelling);
        const auto count = classes.length();
        const std::array<double, 3> byHand { 0.1, 0.45, 0.7 };
        const auto split = UtauRenderer::regionSplit(source, 2.0, 100,
                                                     leadIn, &byHand, &classes);
        auto total = 0.0;
        for (const auto value : split.seconds) total += value;
        handRespectsTheCount = handRespectsTheCount && split.valid
            && std::abs(total - 2.0) < 1.0e-9;
        // Nothing at all in the regions past the count.
        for (int k = count; k < 4; ++k)
            handRespectsTheCount = handRespectsTheCount
                && split.seconds[static_cast<std::size_t>(k)] < 1.0e-12;
        handReport += " " + classes + ":[";
        for (int k = 0; k < 4; ++k)
            handReport += (k ? "/" : "")
                + juce::String(split.seconds[
                    static_cast<std::size_t>(k)] * 1000.0, 0);
        handReport += "]";
    }

    // Both extremes the tick boxes reach: nothing marked, and
    // everything marked.  With no vowel there is nothing that may
    // stretch, so the regions keep their proportions -- but the note
    // still has to come out the length it was asked for.
    auto extremesHold = true;
    juce::String extremeReport;
    for (const auto* spelling : { "VVVV", "CCCC" })
    {
        const juce::String classes(spelling);
        for (const auto seconds : { 0.4, 1.6, 3.0 })
        {
            const auto split = lengths(seconds, &classes);
            auto total = 0.0;
            for (const auto value : split.seconds) total += value;
            extremesHold = extremesHold && split.valid
                && std::abs(total - seconds) < 1.0e-9
                // Even with nothing that may stretch, the first
                // boundary stays on the note start.
                && std::abs(split.seconds[0] - leadIn) < 1.0e-9;
        }
        const auto shown = lengths(1.6, &classes);
        extremeReport += " " + classes + ":[";
        for (int k = 0; k < 4; ++k)
            extremeReport += (k ? "/" : "")
                + juce::String(shown.seconds[
                    static_cast<std::size_t>(k)] * 1000.0, 0);
        extremeReport += "]";
    }

    std::cout << "default_is_inert=" << (defaultIsInert ? 1 : 0)
              << "|by_hand_respects_the_count="
              << (handRespectsTheCount ? 1 : 0) << "|by_hand" << handReport
              << "|all_vowel_and_all_consonant_hold=" << (extremesHold ? 1 : 0)
              << "|extremes" << extremeReport
              << "|every_count_holds=" << (everyCountHolds ? 1 : 0)
              << "|vowel_took" << countReport
              << "|coda_holds=" << (codaHolds ? 1 : 0)
              << "|vowel_still_stretches=" << (vowelStillStretches ? 1 : 0)
              << "|velocity_still_reaches_it=" << (velocityReaches ? 1 : 0)
              << "|velocity_is_the_consonants_only="
              << (velocityIsTheConsonants ? 1 : 0)
              << "|vowels_50_vs_200=" << juce::String(slowVowels.seconds[1] * 1000.0, 1)
              << "/" << juce::String(fastVowels.seconds[1] * 1000.0, 1)
              << "|coda_ms_held/loose" << report
              << "|velocity_50_vs_200=" << juce::String(slow.seconds[3] * 1000.0, 1)
              << "/" << juce::String(fast.seconds[3] * 1000.0, 1)
              << std::endl;
    completeCommand(defaultIsInert && extremesHold
                              && handRespectsTheCount && velocityIsTheConsonants
                              && codaHolds && everyCountHolds
                              && vowelStillStretches && velocityReaches ? 0 : 4);
}

static void commandMouPanelCounts(const juce::StringArray& arguments, Session&)
{
    // The same 2/3/4 choice the waveform editor offers, in the panel
    // beside the entry list.  There is no save button here, so each
    // click has to reach otomou.ini by itself, and the buttons have to
    // show what the selected entry actually is.
    const juce::File bank(arguments[1].unquoted());
    const auto mouFile = bank.getChildFile("otomou.ini");
    const auto jieFile = bank.getChildFile("oto4.ini");
    mouFile.deleteFile();
    auto written = 0, kept = 0;
    juce::String error;
    auto merged = 0;
    SampleSettings::createMouOto(bank, written, kept, merged, error);
    const auto jieBefore = jieFile.loadFileAsString();

    VoicebankSettingsComponent panel(bank, true, true);
    panel.setBounds(0, 0, 1040, 560);
    panel.resized();
    panel.diagnosticSelectRow(0);
    const auto hasRow = panel.diagnosticRowCount() > 0;

    // A seeded entry starts at the four regions an oto4 row has, and
    // each click lands on disk rather than waiting for a save.
    const auto readBack = [&bank]
    {
        juce::StringArray warnings;
        const auto rows = SampleSettings::loadVoicebankOto(bank, warnings,
                                                           true, true);
        return rows.empty() ? VoicebankOtoEntry() : rows.front();
    };
    const auto startsAtFour = panel.diagnosticToggledCount() == 4;
    const auto four = readBack();
    auto followsClicks = true;
    juce::String trace;
    for (const auto count : { 2, 3, 4, 2 })
    {
        panel.diagnosticSetRegionCount(count);
        const auto onDisk = readBack();
        followsClicks = followsClicks
            && panel.diagnosticToggledCount() == count
            && panel.diagnosticClasses().length() == count
            && onDisk.mouClasses.length() == count;
        trace += " " + juce::String(count) + ":btn"
            + juce::String(panel.diagnosticToggledCount())
            + ",mem" + panel.diagnosticClasses()
            + ",disk" + onDisk.mouClasses;
    }
    // Down to two regions and back up to four: the boundaries the
    // smaller count does not reach have to come back, or an entry
    // loses them the moment anyone tries a different split.
    panel.diagnosticSetRegionCount(4);
    const auto again = readBack();
    const auto boundariesSurvive =
        std::abs(again.jieOnsetMs - four.jieOnsetMs) < 0.001
        && std::abs(again.jieGlideMs - four.jieGlideMs) < 0.001
        && std::abs(again.jieNucleusMs - four.jieNucleusMs) < 0.001;
    const auto jieUntouched = jieFile.loadFileAsString() == jieBefore;

    if (arguments.size() >= 3)
    {
        const juce::File shot(arguments[2].unquoted());
        shot.deleteFile();
        juce::PNGImageFormat png;
        juce::FileOutputStream stream(shot);
        png.writeImageToStream(panel.createComponentSnapshot(
            panel.getLocalBounds(), true, 1.0f), stream);
    }

    // 界 has no such choice: the buttons are not built at all there.
    VoicebankSettingsComponent jiePanel(bank, true, false);
    jiePanel.setBounds(0, 0, 1040, 560);
    jiePanel.resized();
    jiePanel.diagnosticSelectRow(0);
    const auto jieHasNoCounts = jiePanel.diagnosticToggledCount() == 0;

    mouFile.deleteFile();
    std::cout << "row=" << (hasRow ? 1 : 0)
              << "|starts_at_four=" << (startsAtFour ? 1 : 0)
              << "|follows_clicks=" << (followsClicks ? 1 : 0)
              << "|trace" << trace
              << "|boundaries_survive=" << (boundariesSurvive ? 1 : 0)
              << "|jie_file_untouched=" << (jieUntouched ? 1 : 0)
              << "|jie_has_no_counts=" << (jieHasNoCounts ? 1 : 0)
              << std::endl;
    completeCommand(hasRow && startsAtFour && followsClicks
                              && boundariesSurvive && jieUntouched
                              && jieHasNoCounts ? 0 : 4);
}

static void commandMouConsonantTicks(const juce::StringArray& arguments, Session&)
{
    // Four tick boxes, one per region, any number of them ticked.  A
    // ticked region is a consonant; the rest are vowels, except a
    // silence, which the boxes cannot say and so must not destroy.
    const juce::File bank(arguments[1].unquoted());
    const auto wanted = arguments[2].unquoted();
    juce::StringArray warnings;
    const auto rows = SampleSettings::loadVoicebankOto(bank, warnings, true, true);
    const VoicebankOtoEntry* found = nullptr;
    for (const auto& row : rows)
        if (row.alias == wanted || row.sourceName == wanted
            || row.audioFile.getFileNameWithoutExtension() == wanted)
        { found = &row; break; }
    if (found == nullptr)
    {
        std::cout << "found=0" << std::endl;
        completeCommand(3);
        return;
    }
    const auto build = [&found](const juce::String& classes)
    {
        auto entry = *found;
        entry.mouClasses = classes;
        return entry;
    };

    juce::String report;
    // Seeded CVVV: the onset ticked, nothing else.
    OtoWaveformEditorComponent editor(build("CVVV"), true, true, [] {});
    editor.setBounds(0, 0, 1460, 800);
    editor.resized();
    auto opensTicked = editor.diagnosticConsonantTicked(0)
        && !editor.diagnosticConsonantTicked(1)
        && !editor.diagnosticConsonantTicked(2)
        && !editor.diagnosticConsonantTicked(3);

    // Any number, none included.
    editor.diagnosticTickConsonant(3, true);
    const auto coda = editor.diagnosticClasses();
    editor.diagnosticTickConsonant(2, true);
    const auto three = editor.diagnosticClasses();
    editor.diagnosticTickConsonant(0, false);
    editor.diagnosticTickConsonant(2, false);
    editor.diagnosticTickConsonant(3, false);
    const auto none = editor.diagnosticClasses();
    const auto marksAny = coda == "CVVC" && three == "CVCC" && none == "VVVV";
    report += " coda=" + coda + " three=" + three + " none=" + none;

    // 谋 numbers its regions.  Any of them may be a consonant here, so
    // 声母/介音/韵腹/韵尾 would be asserting a structure the entry is
    // free to contradict -- and the number is what the tick boxes are
    // labelled with, so the wave and the boxes can be read together.
    OtoWaveformEditorComponent named(build("CVVC"), true, true, [] {});
    named.setBounds(0, 0, 1460, 800);
    named.resized();
    auto namesFollow = true;
    for (int index = 0; index < 4; ++index)
        namesFollow = namesFollow
            && named.diagnosticRegionName(index)
                == juce::String::fromUTF8("第") + juce::String(index + 1)
                   + juce::String::fromUTF8("区")
            && named.diagnosticParameterLabel(5 + index >= 8 ? 7 : 5 + index)
                .isNotEmpty();
    for (int index = 0; index < 3; ++index)
        namesFollow = namesFollow
            && named.diagnosticParameterLabel(5 + index)
                == juce::String::fromUTF8("第") + juce::String(index + 1)
                   + juce::String::fromUTF8("区末");
    report += " names=" + named.diagnosticRegionName(0) + ","
        + named.diagnosticRegionName(3) + ","
        + named.diagnosticParameterLabel(7);

    // 界 keeps the names it always had.  Its four regions really are
    // the four parts of a Chinese syllable, always in that order, and
    // it has no annotation that could say otherwise.
    OtoWaveformEditorComponent jieView(build({}), true, false, [] {});
    jieView.setBounds(0, 0, 1460, 800);
    jieView.resized();
    const std::array<const char*, 4> classicNames {
        "声母", "介音", "韵腹", "韵尾" };
    for (int index = 0; index < 4; ++index)
        namesFollow = namesFollow
            && jieView.diagnosticRegionName(index)
                == juce::String::fromUTF8(classicNames[
                    static_cast<std::size_t>(index)]);
    namesFollow = namesFollow
        && jieView.diagnosticParameterLabel(5)
            == juce::String::fromUTF8("声母末");
    report += " jie=" + jieView.diagnosticRegionName(3) + ","
        + jieView.diagnosticParameterLabel(5);

    // An entry that opens at two regions and is then grown: the boxes
    // it did not open with have to arrive named and filled in, not as
    // blanks or as nothing at all.
    OtoWaveformEditorComponent grown(build("CV"), true, true, [] {});
    grown.setBounds(0, 0, 1460, 800);
    grown.resized();
    grown.diagnosticSetRegionCount(4);
    grown.resized();
    auto grewComplete = true;
    for (int index = 5; index < 8; ++index)
        grewComplete = grewComplete
            && grown.diagnosticParameterAttached(index)
            && grown.diagnosticParameterShown(index)
            && grown.diagnosticParameterLabel(index).isNotEmpty()
            && grown.diagnosticParameterText(index).isNotEmpty();
    namesFollow = namesFollow && grewComplete;
    report += " grown=" + grown.diagnosticParameterLabel(7) + ":"
        + grown.diagnosticParameterText(7);

    // A region the count does not reach cannot be marked anything.
    OtoWaveformEditorComponent small(build("CV"), true, true, [] {});
    small.setBounds(0, 0, 1460, 800);
    small.resized();
    auto pastTheCount = small.diagnosticConsonantEnabled(0)
        && small.diagnosticConsonantEnabled(1)
        && !small.diagnosticConsonantEnabled(2)
        && !small.diagnosticConsonantEnabled(3);
    small.diagnosticTickConsonant(3, true);
    pastTheCount = pastTheCount && small.diagnosticClasses() == "CV";
    // Growing the entry re-opens the ones it now has.
    small.diagnosticSetRegionCount(3);
    pastTheCount = pastTheCount && small.diagnosticConsonantEnabled(2)
        && !small.diagnosticConsonantEnabled(3);
    report += " small=" + small.diagnosticClasses();

    // Unticking never turns a silence into a vowel.
    OtoWaveformEditorComponent silent(build("CVSV"), true, true, [] {});
    silent.setBounds(0, 0, 1460, 800);
    silent.resized();
    auto silenceHeld = !silent.diagnosticConsonantTicked(2);
    silent.diagnosticTickConsonant(3, true);
    silenceHeld = silenceHeld && silent.diagnosticClasses() == "CVSC";
    silent.diagnosticTickConsonant(2, true);
    silent.diagnosticTickConsonant(2, false);
    // Ticked and unticked again it becomes a vowel: the box said
    // consonant, and there is nothing left saying it was a silence.
    silenceHeld = silenceHeld && silent.diagnosticClasses() == "CVVC";
    report += " silence=" + silent.diagnosticClasses();

    std::cout << "opens_from_the_classes=" << (opensTicked ? 1 : 0)
              << "|marks_any_number=" << (marksAny ? 1 : 0)
              << "|regions_are_numbered=" << (namesFollow ? 1 : 0)
              << "|nothing_past_the_count=" << (pastTheCount ? 1 : 0)
              << "|silence_survives_a_mark=" << (silenceHeld ? 1 : 0)
              << "|" << report.trim() << std::endl;
    completeCommand(opensTicked && marksAny && namesFollow
                              && pastTheCount && silenceHeld ? 0 : 4);
}

static void commandMouBoundaryDrag(const juce::StringArray& arguments, Session&)
{
    // Two and three regions leave the boundaries past the count sitting
    // where they were -- switching the count from the voicebank panel
    // only rewrites the class string, so those values are real times in
    // the middle of the wave.  They are not drawn, and they must not act
    // on the drag either: the last boundary a count has runs to the end
    // of the entry, and a press must never take hold of a line that is
    // not there.
    const juce::File bank(arguments[1].unquoted());
    const auto wanted = arguments[2].unquoted();
    juce::StringArray warnings;
    const auto rows = SampleSettings::loadVoicebankOto(bank, warnings, true, true);
    const VoicebankOtoEntry* found = nullptr;
    for (const auto& row : rows)
        if (row.alias == wanted || row.sourceName == wanted
            || row.audioFile.getFileNameWithoutExtension() == wanted)
        { found = &row; break; }
    if (found == nullptr)
    {
        std::cout << "found=0" << std::endl;
        completeCommand(3);
        return;
    }

    juce::String report;
    auto reaches = true, ghostFree = true;
    for (const auto count : { 2, 3, 4 })
    {
        // Built fresh each time, with the boundaries the file holds:
        // diagnosticSetRegionCount collapses the ones it drops, which
        // is exactly the state that hides the bug.
        auto entry = *found;
        entry.mouClasses = SampleSettings::mouClassesForCount("CVVV", count);
        OtoWaveformEditorComponent editor(entry, true, true, [] {});
        editor.setBounds(0, 0, 1460, 800);
        editor.resized();
        const auto span = editor.diagnosticEntrySpanMs();

        // The last boundary this count has must reach the end of the
        // entry.  Dragged well past it, it should land on the end.
        const auto last = count - 2;
        editor.diagnosticDragBoundary(last, span * 4.0);
        const auto landed = editor.diagnosticBoundaryMs(last);
        const auto reached = std::abs(landed - span) < 0.5;
        reaches = reaches && reached;
        report += " " + juce::String(count) + ":b"
            + juce::String(last + 1) + "->"
            + juce::String(landed, 1) + "/" + juce::String(span, 1);

        // Typing the same value into the box has to reach the same
        // place: a hidden box still holds its text, and reading it
        // walled the boundary the entry does have.
        auto typedEntry = *found;
        typedEntry.mouClasses = SampleSettings::mouClassesForCount("CVVV", count);
        OtoWaveformEditorComponent typed(typedEntry, true, true, [] {});
        typed.setBounds(0, 0, 1460, 800);
        typed.resized();
        typed.diagnosticTypeParameter(5 + last, juce::String(span * 4.0, 3));
        const auto typedLanded = typed.diagnosticBoundaryMs(last);
        reaches = reaches && std::abs(typedLanded - span) < 0.5;
        report += "/typed" + juce::String(typedLanded, 1);

        // And nothing beyond the count may answer a press.  Put the
        // dropped boundaries back where the file had them first.
        auto probe = *found;
        probe.mouClasses = SampleSettings::mouClassesForCount("CVVV", count);
        OtoWaveformEditorComponent fresh(probe, true, true, [] {});
        fresh.setBounds(0, 0, 1460, 800);
        fresh.resized();
        for (int index = count - 1; index < 3; ++index)
        {
            const auto grabbed =
                fresh.diagnosticHandleAtX(fresh.diagnosticXForBoundary(index));
            const auto ghost = grabbed == "b" + juce::String(index + 1);
            ghostFree = ghostFree && !ghost;
            report += " " + juce::String(count) + ":x(b"
                + juce::String(index + 1) + ")=" + grabbed;
        }
    }

    std::cout << "last_boundary_reaches_the_end=" << (reaches ? 1 : 0)
              << "|no_ghost_handles=" << (ghostFree ? 1 : 0)
              << "|" << report.trim() << std::endl;
    completeCommand(reaches && ghostFree ? 0 : 4);
}

static void commandPrefixMap(const juce::StringArray& arguments, Session&)
{
    // A voicebank recorded at several pitches keeps each one in its own
    // folder and names the pitch in the alias; prefix.map says which
    // pitch takes which.  Its two columns are literal -- a Chinese CVVC
    // bank writes the suffix as " H", with the space that separates it
    // from the lyric -- so reading them trimmed asked for "aH" and
    // resolved nothing at any pitch.
    const juce::File bank(arguments[1].unquoted());
    const auto lyric = arguments[2].unquoted();
    juce::String report;
    auto resolved = true, followsThePitch = true;
    juce::StringArray seen;
    // One pitch from each band the map names, low to high.
    for (const auto note : { 36.0f, 48.0f, 60.0f, 69.0f, 71.0f, 84.0f })
    {
        const auto timing = backend::UtauRenderer::sampleTiming(
            bank, lyric, note, 100, false, false);
        const auto alias = timing ? timing->resolvedAlias : juce::String();
        resolved = resolved && alias.isNotEmpty();
        // Whatever it resolved to has to start with the lyric: the map
        // wraps it, it does not replace it.
        followsThePitch = followsThePitch
            && (alias.isEmpty() || alias.startsWith(lyric));
        seen.addIfNotAlreadyThere(alias);
        report += " " + juce::String(juce::roundToInt(note)) + ":"
            + (alias.isEmpty() ? juce::String("-") : alias);
    }
    // And the pitch really chooses: a map that reaches more than one
    // band must not answer with the same sample everywhere.
    const auto picksByPitch = seen.size() > 1;

    std::cout << "every_pitch_resolves=" << (resolved ? 1 : 0)
              << "|alias_keeps_the_lyric=" << (followsThePitch ? 1 : 0)
              << "|the_pitch_picks_the_bank=" << (picksByPitch ? 1 : 0)
              << "|" << report.trim() << std::endl;
    completeCommand(resolved && followsThePitch && picksByPitch
                              ? 0 : 4);
}

static void commandMouOtoFile(const juce::StringArray& arguments, Session&)
{
    // 谋 keeps its own oto.  Seeding it copies what 界 already has and
    // marks every entry CVVV, which is what an oto4 row has always
    // meant, so a freshly seeded voicebank renders exactly as it did.
    // Saving an entry from the editor writes otomou.ini and never
    // oto4.ini -- annotating a bank cannot disturb what 界 renders --
    // and moving a boundary must not throw the annotation away.
    const juce::File bank(arguments[1].unquoted());
    juce::StringArray warnings;
    const auto jieFile = bank.getChildFile("oto4.ini");
    const auto mouFile = bank.getChildFile("otomou.ini");
    mouFile.deleteFile();
    const auto jieBefore = jieFile.loadFileAsString();
    const auto otoBefore = bank.getChildFile("oto.ini").loadFileAsString();

    auto written = 0, kept = 0, merged = 0;
    juce::String error;
    const auto seeded = SampleSettings::createMouOto(bank, written, kept,
                                                     merged, error);
    // Seeding again keeps what is there rather than doubling it.
    auto again = 0, keptAgain = 0, mergedAgain = 0;
    const auto seededTwice = SampleSettings::createMouOto(
        bank, again, keptAgain, mergedAgain, error);
    // On the second pass each original OTO entry has a matching row.
    const auto seedingIsIdempotent = seeded && seededTwice
        && written > 0 && again == 0 && keptAgain == written + kept;

    // Every seeded row reads back as CVVV.
    auto entries = SampleSettings::loadVoicebankOto(bank, warnings, true, true);
    auto allDefault = !entries.empty();
    for (const auto& entry : entries)
        allDefault = allDefault && entry.mouClasses == "CVVV";

    // Mark one entry's coda a consonant and move a boundary at once.
    auto marked = false, keptClasses = false, jieUntouched = false;
    if (!entries.empty())
    {
        auto edited = entries.front();
        const auto original = edited;
        edited.mouClasses = "CVVC";
        edited.jieGlideMs = edited.jieGlideMs + 7.0;
        // The order the editor saves in: the independent classic
        // timing first, which is what makes oto.jie.ini exist, then
        // the region file.  oto.ini itself is never written.
        marked = SampleSettings::updateJieVoicebankOtoEntry(original, edited,
                                                            error)
            && SampleSettings::updateMouOtoEntry(original, edited, error);
        // Now move a boundary again without saying anything about the
        // classes: the annotation has to survive.
        auto reread = SampleSettings::loadVoicebankOto(bank, warnings, true, true);
        auto second = reread.front();
        const auto before = second;
        second.mouClasses = {};
        second.jieGlideMs = second.jieGlideMs + 3.0;
        marked = marked
            && SampleSettings::updateJieVoicebankOtoEntry(before, second, error)
            && SampleSettings::updateMouOtoEntry(before, second, error);
        const auto after = SampleSettings::loadVoicebankOto(bank, warnings,
                                                           true, true);
        keptClasses = !after.empty() && after.front().mouClasses == "CVVC";
        jieUntouched = jieFile.loadFileAsString() == jieBefore
            && bank.getChildFile("oto.ini").loadFileAsString() == otoBefore;
    }

    // Every listed alias has its own extension row. Verify that seeding
    // a legacy (untagged) file promotes its authored annotation to the
    // corresponding aliases without retaining its excess physical rows.
    auto oneRowPerOtoEntry = false, readsWhatItWrote = false, repairs = false;
    juce::String report;
    if (!entries.empty())
    {
        const auto first = entries.front();
        const auto target = SampleSettings::mouOtoFileFor(first.otoFile);
        const auto classic = SampleSettings::loadVoicebankOto(
            bank, warnings, false, false, first.otoFile);
        const auto expected = std::count_if(classic.begin(), classic.end(), [&](const auto& e)
            { return e.sourceName.equalsIgnoreCase(first.sourceName); });
        const auto countSourceRows = [&]
        {
            auto count = 0;
            for (const auto& line : juce::StringArray::fromLines(target.loadFileAsString()))
                if (line.startsWithIgnoreCase(first.sourceName + "=")) ++count;
            return count;
        };
        oneRowPerOtoEntry = expected > 0 && countSourceRows() == expected;

        auto edited = first;
        edited.mouClasses = "CVV";
        readsWhatItWrote = SampleSettings::updateMouOtoEntry(first, edited, error);
        const auto back = SampleSettings::loadVoicebankOto(bank, warnings, true, true);
        readsWhatItWrote = readsWhatItWrote && !back.empty() && back.front().mouClasses == "CVV";

        const auto tail = "," + juce::String(first.offsetMs, 6) + ",20,40,60\n";
        const auto plain = first.sourceName + "=CVVV" + tail;
        const auto annotated = first.sourceName + "=CVC" + tail;
        int more = 0, held = 0, joined = 0;
        repairs = target.replaceWithText(plain + annotated + plain, false, false, "\n")
            && SampleSettings::createMouOto(bank, more, held, joined, error);
        const auto healed = SampleSettings::loadVoicebankOto(bank, warnings, true, true);
        repairs = repairs && countSourceRows() == expected && !healed.empty()
            && healed.front().mouClasses == "CVC";
        report += " repair[joined=" + juce::String(joined)
            + " rows=" + juce::String(countSourceRows()) + "]";
    }

    // And 界 still reads what it always did: no classes, its own file.
    const auto jieView = SampleSettings::loadVoicebankOto(bank, warnings, true);
    auto jieSeesNothing = !jieView.empty();
    for (const auto& entry : jieView)
        jieSeesNothing = jieSeesNothing && entry.mouClasses.isEmpty();

    mouFile.deleteFile();
    std::cout << "seeded=" << written << "+" << kept
              << "|seeding_is_idempotent=" << (seedingIsIdempotent ? 1 : 0)
              << "|seeds_as_cvvv=" << (allDefault ? 1 : 0)
              << "|entry_saved=" << (marked ? 1 : 0)
              << "|classes_survive_a_boundary_edit=" << (keptClasses ? 1 : 0)
              << "|jie_file_untouched=" << (jieUntouched ? 1 : 0)
              << "|one_row_per_oto_entry=" << (oneRowPerOtoEntry ? 1 : 0)
              << "|reads_the_row_it_wrote=" << (readsWhatItWrote ? 1 : 0)
              << "|seeding_repairs_duplicates=" << (repairs ? 1 : 0)
              << report
              << "|jie_never_sees_classes=" << (jieSeesNothing ? 1 : 0)
              << "|error=" << (error.isEmpty() ? juce::String("-") : error)
              << std::endl;
    completeCommand(seedingIsIdempotent && allDefault && marked
                              && keptClasses && jieUntouched
                              && oneRowPerOtoEntry && readsWhatItWrote && repairs
                              && jieSeesNothing ? 0 : 4);
}

static void commandUtauMode(const juce::StringArray& arguments, Session&)
{
    // The UTAU mode used to be a bool, which cannot hold three states.
    // It is a word now, and it has to survive a save, come back right
    // from a project written before the third mode existed, and still
    // leave that older build something it understands.
    ProjectModel modeProject;
    juce::String modeError;
    if (!modeProject.load(juce::File(arguments[1].unquoted()), modeError))
    {
        std::cout << "loaded=0|error=" << modeError << std::endl;
        completeCommand(3);
        return;
    }
    const auto trackId = modeProject.snapshot().tracks.front().id;
    juce::TemporaryFile scratch(".hjpx");

    // The word each mode is written as, and back again.
    auto wordsRoundTrip = true;
    for (const auto mode : { UtauMode::classic, UtauMode::jie, UtauMode::mou })
        wordsRoundTrip = wordsRoundTrip
            && parseUtauMode(utauModeKey(mode)) == mode
            && utauModeLabel(mode).isNotEmpty();
    // Anything unknown is plain UTAU, never a guess at the new mode.
    wordsRoundTrip = wordsRoundTrip
        && parseUtauMode("") == UtauMode::classic
        && parseUtauMode("something else") == UtauMode::classic
        // and the word 界 has always been written as still reads
        && parseUtauMode("utau4") == UtauMode::jie;

    // Every mode is an item of the pitch-algorithm picker, and every
    // one of those items is a mode.  The whole UTAU toolbar hangs off
    // that answer, so a mode the picker does not own comes up wearing
    // the generic parameter set -- which is what 谋 did at first,
    // because the id was spelled out by hand in four places and one
    // of them was left behind.
    auto pickerRoundTrips = true;
    for (const auto mode : { UtauMode::classic, UtauMode::jie, UtauMode::mou })
    {
        const auto item = utauModePickerItem(mode);
        const auto back = utauModeForPickerItem(item);
        pickerRoundTrips = pickerRoundTrips && back.has_value()
            && *back == mode;
    }
    // The three ids are distinct, and nothing else is a UTAU item.
    {
        std::set<int> items;
        for (const auto mode : { UtauMode::classic, UtauMode::jie, UtauMode::mou })
            items.insert(utauModePickerItem(mode));
        pickerRoundTrips = pickerRoundTrips && items.size() == 3;
        for (int item = -2; item <= 20; ++item)
            if (items.find(item) == items.end())
                pickerRoundTrips = pickerRoundTrips
                    && !utauModeForPickerItem(item).has_value();
    }

    // Regions are in play for 界 and 谋 alike -- 谋 keeps the
    // four-region CV -- and for neither in plain UTAU.
    const auto regionsRule = !utauModeUsesRegions(UtauMode::classic)
        && utauModeUsesRegions(UtauMode::jie)
        && utauModeUsesRegions(UtauMode::mou);

    const auto modeOf = [&](ProjectModel& from)
    {
        const auto snapshot = from.snapshot();
        for (const auto& track : snapshot.tracks)
            if (track.id == trackId) return track.utauMode;
        return UtauMode::classic;
    };

    // Each mode survives a save and a load.
    auto survivesSave = true;
    juce::String saved;
    for (const auto mode : { UtauMode::mou, UtauMode::jie, UtauMode::classic })
    {
        modeProject.setTrackUtauMode(trackId, mode);
        juce::String writeError;
        survivesSave = survivesSave
            && modeProject.save(scratch.getFile(), writeError);
        ProjectModel reopened;
        juce::String readError;
        survivesSave = survivesSave
            && reopened.load(scratch.getFile(), readError)
            && modeOf(reopened) == mode;
        saved += " " + utauModeKey(mode);
    }

    // A project written before 谋 carries only the old flag.  Saved
    // in 界, then the new word stripped out of the file: it has to
    // come back as 界 rather than falling to plain UTAU.
    auto legacyReads = false;
    auto oldBuildCanRead = false;
    {
        modeProject.setTrackUtauMode(trackId, UtauMode::jie);
        juce::String writeError;
        modeProject.save(scratch.getFile(), writeError);
        juce::ValueTree tree;
        if (auto in = scratch.getFile().createInputStream())
            tree = juce::ValueTree::readFromStream(*in);
        std::function<void(juce::ValueTree&)> strip =
            [&](juce::ValueTree& node)
            {
                if (node.hasType("Track"))
                {
                    // What an older build would look for.
                    oldBuildCanRead = oldBuildCanRead
                        || static_cast<bool>(
                               node.getProperty("utauFourRegion", false));
                    node.removeProperty("utauMode", nullptr);
                }
                for (auto child : node) strip(child);
            };
        strip(tree);
        if (auto out = scratch.getFile().createOutputStream())
        {
            out->setPosition(0);
            out->truncate();
            tree.writeToStream(*out);
        }
        ProjectModel legacy;
        juce::String readError;
        legacyReads = legacy.load(scratch.getFile(), readError)
            && modeOf(legacy) == UtauMode::jie;
    }

    std::cout << "words_round_trip=" << (wordsRoundTrip ? 1 : 0)
              << "|picker_owns_every_mode=" << (pickerRoundTrips ? 1 : 0)
              << "|regions_for_jie_and_mou=" << (regionsRule ? 1 : 0)
              << "|survives_save=" << (survivesSave ? 1 : 0)
              << "|saved" << saved
              << "|old_flag_reads_as_jie=" << (legacyReads ? 1 : 0)
              << "|older_build_still_told=" << (oldBuildCanRead ? 1 : 0)
              << std::endl;
    completeCommand(wordsRoundTrip && pickerRoundTrips
                              && regionsRule && survivesSave
                              && legacyReads && oldBuildCanRead ? 0 : 4);
}

static void commandMouNoteRegions(const juce::StringArray& arguments, Session&)
{
    // A note is split the way its own oto entry says.  Annotate the
    // entry two, three or four ways and the roll has to draw that many
    // bands, offer that many boundaries to the mouse, and hand the
    // renderer lengths for that many regions -- it used to draw four
    // whatever the entry said, because it read the voicebank without
    // asking for the annotation at all.
    I18n strings;
    ProjectModel project;
    juce::String loadError;
    if (!project.load(juce::File(arguments[1].unquoted()), loadError))
    {
        std::cout << "loaded=0|error=" << loadError << std::endl;
        completeCommand(3);
        return;
    }
    const juce::File bank(arguments[2].unquoted());
    const auto alias = arguments[3].unquoted();
    const auto trackId = project.snapshot().tracks.front().id;
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
    project.setTrackVoicebankDirectory(trackId, bank);
    project.setTrackUtauMode(trackId, UtauMode::mou);
    // Not the first note: a lead-in cannot reach back past the start
    // of the piece, so the first note has none to speak of.
    constexpr std::size_t probe = 2;
    const auto noteId = project.snapshot()
        .tracks.front().clips.front().notes[probe].id;
    project.setNoteLabel(noteId, alias);

    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1600, 900);
    roll.resized();

    // Annotate the entry, then ask the roll what it is drawing.
    const auto annotate = [&](const juce::String& classes)
    {
        juce::StringArray warnings;
        auto rows = SampleSettings::loadVoicebankOto(bank, warnings, true, true);
        for (const auto& row : rows)
            if (row.alias == alias || row.sourceName == alias
                || row.audioFile.getFileNameWithoutExtension() == alias)
            {
                auto edited = row;
                edited.mouClasses = classes;
                juce::String error;
                SampleSettings::updateMouOtoEntry(row, edited, error);
                break;
            }
        backend::UtauRenderer::invalidateVoicebankCache();
        roll.diagnosticRefresh();
    };

    auto follows = true, grabbable = true;
    juce::String report;
    for (const auto* spelling : { "CVVV", "CVV", "CV", "CVVC" })
    {
        const juce::String classes(spelling);
        annotate(classes);
        const auto drawn = roll.diagnosticRegionCount(probe);
        follows = follows && drawn == classes.length();

        // One boundary fewer than there are regions, and the first is
        // not among them: it is where the oto says the consonant ends,
        // as it is in 界, and it lives in the lead-in before the note.
        const auto edges = roll.diagnosticRegionEdges(probe);
        const auto y = roll.diagnosticNoteY(probe);
        auto offered = 0;
        // Only the boundaries this entry really has.  Three are always
        // handed back, whatever the class string says -- the ones past
        // the count repeat the last one, and asking at the same place
        // twice counted one handle twice.
        for (int boundary = 0; boundary < drawn - 1; ++boundary)
        {
            const auto x = roll.diagnosticEdgeX(
                edges[static_cast<std::size_t>(boundary)]);
            if (roll.diagnosticJieHandleAt({ x, y })) ++offered;
        }
        grabbable = grabbable && offered == juce::jmax(0, drawn - 2);
        report += " " + classes + ":" + juce::String(drawn)
            + "/grab" + juce::String(offered) + "@";
        for (int boundary = 0; boundary < drawn - 1; ++boundary)
            report += juce::String(edges[static_cast<std::size_t>(boundary)], 3)
                + (boundary + 2 < drawn ? "," : "");
    }

    // A two-region entry whose last region is a consonant does not
    // answer to the consonant velocity.  That velocity is the front
    // consonant's, and a join between two syllables has none -- so the
    // lead-in stays put, and with it the note's sounding start.
    const auto leadInAt = [&](const juce::String& classes, int velocity)
    {
        annotate(classes);
        const auto timing = backend::UtauRenderer::sampleTiming(
            bank, alias, 62.0f, velocity, true, true);
        return timing ? timing->preutteranceSeconds : -1.0;
    };
    const auto moves = [&](const juce::String& classes)
    {
        const auto slow = leadInAt(classes, 50);
        const auto fast = leadInAt(classes, 200);
        report += " " + classes + ":" + juce::String(slow * 1000.0, 1)
            + "/" + juce::String(fast * 1000.0, 1);
        return std::abs(slow - fast) > 1.0e-9;
    };
    report += " lead-in";
    // The lead-in is region 0's length, so it follows region 0's
    // class: the velocity stretches a consonant, and a first region
    // the entry calls a vowel is not one.  It used to move whatever
    // the annotation said, which is what made an unmarked first
    // segment answer to a consonant velocity.
    const auto joinIgnoresVelocity =
        !moves("VC") && !moves("VVVV") && !moves("VCVV")  // a vowel head
        && moves("CV") && moves("CVVC") && moves("CVVV")  // a consonant one
        // Every region a consonant is still a consonant at the front:
        // the velocity is that one's, and it reaches it.
        && moves("CC") && moves("CCCC");

    // The note-front handle.  With a first region the entry calls a
    // vowel the consonant velocity does not reach the lead-in, so
    // dragging it as a velocity moved nothing at all -- and quietly
    // rewrote a setting the note carries.  谋 pins the lead-in the
    // drag asked for instead, and a vowel first region is free between
    // the note in front of it and its own start.
    const auto noteOf = [&](std::size_t index)
    {
        return project.snapshot().tracks.front().clips.front().notes[index];
    };
    const auto previousStart = noteOf(probe - 1).startSeconds
        + project.snapshot().tracks.front().clips.front().startSeconds;
    const auto ownStart = noteOf(probe).startSeconds
        + project.snapshot().tracks.front().clips.front().startSeconds;
    const auto grab = [&](const juce::String& classes)
    {
        annotate(classes);
        project.setNoteUtauTimingOverrides(noteId, false, 0.0, 0.0);
        project.setNotesUtauConsonantVelocity({ noteId }, 100);
        roll.diagnosticRefresh();
        return roll.diagnosticGrabConsonantHandle(probe);
    };
    const auto pinned = [&]
    {
        const auto note = noteOf(probe);
        return note.utauPreutteranceOverrideEnabled
            ? note.utauPreutteranceSeconds : -1.0;
    };
    const auto velocityOf = [&] { return noteOf(probe).utauConsonantVelocity; };

    // A vowel first region: offered, free back to the note in front.
    auto freeDrag = grab("VVVV");
    const auto freeMax = roll.diagnosticConsonantRangeMax();
    const auto freeMin = roll.diagnosticConsonantRangeMin();
    freeDrag = freeDrag && roll.diagnosticConsonantSetsPin()
        && freeMin <= 1.0e-9
        && freeMax >= std::min(ownStart - previousStart, 0.2) - 1.0e-6;
    roll.diagnosticDragConsonantTo(0.12);
    roll.diagnosticReleaseDrag();
    const auto vowelPin = pinned();
    const auto vowelVelocity = velocityOf();
    freeDrag = freeDrag && std::abs(vowelPin - 0.12) < 1.0e-6
        && vowelVelocity == 100;

    // A consonant first region is a consonant: the velocity reaches it,
    // so the handle goes on speaking through the velocity there, and
    // pins nothing.
    auto consonantDrag = grab("CVVV");
    consonantDrag = consonantDrag && !roll.diagnosticConsonantSetsPin();
    roll.diagnosticDragConsonantTo(0.09);
    roll.diagnosticReleaseDrag();
    const auto consonantPin = pinned();
    const auto consonantVelocity = velocityOf();
    consonantDrag = consonantDrag && consonantPin < 0.0
        && consonantVelocity != 100;

    // Two regions both consonants: a consonant at the front, so the
    // handle speaks through the velocity and the lead-in follows it.
    const auto pairOffered = grab("CC");
    roll.diagnosticDragConsonantTo(0.09);
    roll.diagnosticReleaseDrag();
    const auto pairPin = pinned();
    const auto pairVelocity = velocityOf();

    // 界 is untouched: the same handle still speaks through the
    // velocity there, as it always has.
    project.setNoteUtauTimingOverrides(noteId, false, 0.0, 0.0);
    project.setNotesUtauConsonantVelocity({ noteId }, 100);
    project.setTrackUtauMode(trackId, UtauMode::jie);
    roll.diagnosticRefresh();
    auto jieUnchanged = roll.diagnosticGrabConsonantHandle(probe)
        && !roll.diagnosticConsonantSetsPin();
    roll.diagnosticDragConsonantTo(0.09);
    roll.diagnosticReleaseDrag();
    jieUnchanged = jieUnchanged && pinned() < 0.0 && velocityOf() != 100;
    const auto jieVelocity = velocityOf();
    project.setTrackUtauMode(trackId, UtauMode::mou);
    project.setNotesUtauConsonantVelocity({ noteId }, 100);
    roll.diagnosticRefresh();

    report += " lead-in free[" + juce::String(freeMin, 3) + ".."
        + juce::String(freeMax, 3) + "] gap="
        + juce::String(ownStart - previousStart, 3)
        + " V:pin " + juce::String(vowelPin, 3) + " vel "
        + juce::String(vowelVelocity)
        + " C:pin " + juce::String(consonantPin, 3) + " vel "
        + juce::String(consonantVelocity)
        + " CC:offered " + juce::String(pairOffered ? 1 : 0)
        + " pin " + juce::String(pairPin, 3)
        + " vel " + juce::String(pairVelocity)
        + " jie:vel " + juce::String(jieVelocity);

    // The per-region flag boxes follow the entry too: one per region it
    // really has, named by position in 谋.  They used to be four,
    // always, labelled with 界's parts of a syllable -- so a
    // three-region entry was offered a 韵尾 box for a region that does
    // not exist, and whatever was typed in it went to the engine to be
    // dropped there instead.
    juce::String flagReport;
    auto flagBoxesFollow = true;
    for (const auto* spelling : { "CVVV", "CVV", "CV" })
    {
        const juce::String classes(spelling);
        annotate(classes);
        const auto shown = roll.diagnosticRegionFlagFields(noteId);
        flagBoxesFollow = flagBoxesFollow && shown.size() == classes.length();
        for (int index = 0; index < shown.size(); ++index)
            flagBoxesFollow = flagBoxesFollow
                && shown[index].startsWith(juce::String::fromUTF8("第")
                    + juce::String(index + 1) + juce::String::fromUTF8("区"));
        flagReport += " " + classes + ":" + juce::String(shown.size());
    }
    // 界 keeps the four it has always had, under their own names.
    project.setTrackUtauMode(trackId, UtauMode::jie);
    roll.diagnosticRefresh();
    const auto jieBoxes = roll.diagnosticRegionFlagFields(noteId);
    flagBoxesFollow = flagBoxesFollow && jieBoxes.size() == 4
        && jieBoxes[0].startsWith(juce::String::fromUTF8("声母"))
        && jieBoxes[3].startsWith(juce::String::fromUTF8("韵尾"));
    project.setTrackUtauMode(trackId, UtauMode::mou);
    roll.diagnosticRefresh();
    report += " flagboxes" + flagReport + " jie:"
        + juce::String(jieBoxes.size());

    // After a pin the first line still has to land on the note start:
    // the block is drawn against the pinned lead-in, so the boundary
    // inside it has to be measured against the same one.
    grab("VVVV");
    roll.diagnosticDragConsonantTo(0.12);
    roll.diagnosticReleaseDrag();
    roll.diagnosticRefresh();
    const auto pinnedEdges = roll.diagnosticRegionEdges(probe);
    const auto pinnedOnsetHolds = std::abs(pinnedEdges[0] - ownStart) < 1.0e-6;
    report += " pinned_edge0=" + juce::String(pinnedEdges[0], 4);

    // And the first line really is in the lead-in, before the note.
    annotate("CVV");
    const auto edges = roll.diagnosticRegionEdges(probe);
    const auto noteStart = project.snapshot()
        .tracks.front().clips.front().notes[probe].startSeconds
        + project.snapshot().tracks.front().clips.front().startSeconds;
    const auto onsetBeforeNote = edges[0] <= noteStart + 1.0e-6;
    report += " onset=" + juce::String(edges[0], 4)
        + " note=" + juce::String(noteStart, 4);

    std::cout << "count_follows_the_oto=" << (follows ? 1 : 0)
              << "|flag_boxes_follow_the_entry="
              << (flagBoxesFollow ? 1 : 0)
              << "|a_vowel_head_drags_free=" << (freeDrag ? 1 : 0)
              << "|a_pinned_onset_stays_on_the_note="
              << (pinnedOnsetHolds ? 1 : 0)
              << "|a_consonant_head_still_writes_velocity="
              << (consonantDrag ? 1 : 0)
              << "|jie_still_speaks_through_velocity=" << (jieUnchanged ? 1 : 0)
              << "|velocity_only_where_a_consonant_is="
              << (joinIgnoresVelocity ? 1 : 0)
              << "|only_real_boundaries_grab=" << (grabbable ? 1 : 0)
              << "|onset_is_in_the_lead_in=" << (onsetBeforeNote ? 1 : 0)
              << "|" << report.trim() << std::endl;
    completeCommand(follows && grabbable && onsetBeforeNote
                              && joinIgnoresVelocity && freeDrag
                              && consonantDrag && jieUnchanged
                              && pinnedOnsetHolds
                              && flagBoxesFollow ? 0 : 4);
}

static void commandNoteOto(const juce::StringArray& arguments, Session&)
{
    // 单独OTO编辑: the OTO editor working on one note's own copy of its
    // entry.  What it saves has to reach that note's sound and nothing
    // else -- not the note beside it on the same lyric, and not the oto
    // file, which has to come out byte for byte as it went in.
    I18n strings;
    const auto work = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-note-oto-" + juce::Uuid().toDashedString());
    // "bank" cannot be read as a note name; a uuid can.
    const auto folder = work.getChildFile("bank");
    folder.createDirectory();
    constexpr auto rate = 44100.0;
    constexpr auto lowHz = 220.0;
    constexpr auto highHz = 880.0;
    // An engine sings whatever it reads at the note's own pitch, so
    // through one the pitch cannot say which part was read: there the
    // second half is silence instead, and heard or not heard is what
    // tells the two apart.
    const auto throughAnEngine = arguments.size() >= 2;
    {
        // A low second and a high second: which one comes out says
        // which part of the recording a note read.
        juce::AudioBuffer<float> buffer(1, static_cast<int>(rate * 2.0));
        for (int index = 0; index < buffer.getNumSamples(); ++index)
        {
            const auto time = static_cast<double>(index) / rate;
            const auto hertz = time < 1.0 ? lowHz : highHz;
            const auto phase = 2.0 * juce::MathConstants<double>::pi * hertz
                * (time < 1.0 ? time : time - 1.0);
            const auto level = time < 1.0 || !throughAnEngine ? 0.5f : 0.0f;
            buffer.setSample(0, index, level * std::sin(static_cast<float>(phase)));
        }
        juce::WavAudioFormat format;
        std::unique_ptr<juce::FileOutputStream> stream(
            folder.getChildFile("tone.wav").createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            format.createWriterFor(stream.get(), rate, 1, 16, {}, 0));
        if (writer != nullptr)
        {
            stream.release();
            writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
        }
    }
    // The entry is the first half second: the low tone.
    folder.getChildFile("oto.ini").replaceWithText("tone.wav=aa,0,100,1500,80,40\n");
    backend::UtauRenderer::invalidateVoicebankCache();
    // What is on disk, to compare against once everything is done.
    const auto listing = [&folder]
    {
        juce::StringArray lines;
        // Every oto file there is, by name and content.  Only those: an
        // engine is free to leave its analysis beside a recording.
        for (const auto& file : folder.findChildFiles(juce::File::findFiles,
                                                      false, "*.ini"))
            lines.add(file.getFileName() + ":" + file.loadFileAsString());
        lines.sort(false);
        return lines.joinIntoString("\n");
    };
    const auto onDiskBefore = listing();

    ProjectModel project;
    const auto clipId = project.addAudioFile(folder.getChildFile("tone.wav"), 2.0, 0.0, {});
    const auto trackId = project.snapshot().tracks.front().id;
    project.setTrackCompose(trackId, true);
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
    project.setTrackVoicebankDirectory(trackId, folder);
    // Two notes on the same lyric, so the same entry.
    const auto edited = project.addNote(clipId, 0.5, 0.5, 60.0f);
    const auto beside = project.addNote(clipId, 1.2, 0.5, 60.0f);
    project.setNoteLabel(edited, "aa");
    project.setNoteLabel(beside, "aa");

    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1400, 700);
    roll.setPixelsPerSecond(200.0f);
    roll.setFocusedTrack(trackId);
    roll.setFocusedClip(clipId);
    roll.diagnosticRefresh();

    // On the UTAU menu, not the plain one, and choosing it opens the
    // editor for that note.
    const auto has = [](const std::vector<int>& items, int id)
    {
        return std::find(items.begin(), items.end(), id) != items.end();
    };
    const auto onTheUtauMenu = has(roll.diagnosticNoteMenuIds(edited), 21);
    const auto notOnThePlainMenu = !has(PianoRollComponent::noteMenuItemsFor(false), 21);
    juce::String openedFor;
    roll.onOpenNoteOtoEditor = [&openedFor](const juce::String& id) { openedFor = id; };
    roll.applyNoteMenuChoice(edited, 21, 0.0, {});
    const auto choosingOpensIt = openedFor == edited;
    // 恢复为音源OTO beside it, on the UTAU menu only, and greyed out
    // while the note has no oto of its own to go back from.
    const auto restoreOnTheMenu = has(roll.diagnosticNoteMenuIds(edited), 22)
        && !has(PianoRollComponent::noteMenuItemsFor(false), 22);
    const auto restoreGreyedWithoutOne =
        !has(roll.diagnosticEnabledNoteMenuIds(edited), 22);

    // The note's own oto, as the model holds it.
    const auto ownOtoOf = [&project](const juce::String& id)
    {
        const auto current = project.snapshot();
        for (const auto& track : current.tracks)
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    if (note.id == id) return note.utauOto;
        return backend::UtauOtoOverride {};
    };
    // The editor exactly as the window opens it for this note, wired to
    // the note by the same call: the entry cut 500 ms after its offset,
    // the offset moved a second and a fifth along into the high tone,
    // and the lead-in lengthened.
    juce::String openError;
    juce::String saveCaption;
    if (auto editor = OtoWaveformEditorComponent::forNote(project, edited, openError))
    {
        editor->setBounds(0, 0, 1460, 800);
        saveCaption = editor->diagnosticSaveCaption();
        editor->diagnosticTypeParameter(2, "-500");   // 500 ms from the offset
        editor->diagnosticTypeParameter(0, "1200");   // offset
        editor->diagnosticTypeParameter(3, "200");    // preutterance
        editor->diagnosticSave();
    }
    const auto given = ownOtoOf(edited);
    const auto handedToTheNote = given.enabled
        && std::abs(given.offsetMs - 1200.0) < 1.0e-6
        && std::abs(given.cutoffMs + 500.0) < 1.0e-6
        && std::abs(given.preutteranceMs - 200.0) < 1.0e-6
        && !ownOtoOf(beside).enabled;
    const auto captionSaysSo = saveCaption == juce::String::fromUTF8("应用到此音符");
    // Saving wrote nothing: every oto file in the bank as it was.
    const auto filesUntouchedBySaving = listing() == onDiskBefore;
    // Opened again, it carries on from the note's own numbers rather
    // than starting over from the voicebank's.
    auto reopensOnItsOwn = false;
    if (auto again = OtoWaveformEditorComponent::forNote(project, edited, openError))
        reopensOnItsOwn = again->diagnosticParameterText(0) == "1200"
            && again->diagnosticParameterText(3) == "200";

    // Rendered, one note at a time.
    // The loudest sample of the last render.
    auto lastPeak = 0.0f;
    const auto renderedHz = [&](const juce::String& only)
    {
        lastPeak = 0.0f;
        AudioEngine engine;
        if (arguments.size() >= 2)
            engine.setUtauResamplerFile(juce::File(arguments[1].unquoted()));
        engine.setUtauRenderNoteSelection({ only });
        engine.syncProject(project.snapshot());
        for (int spin = 0; spin < 600 && !engine.renderProgress(); ++spin)
            juce::Thread::sleep(5);
        for (int spin = 0; spin < 1200 && engine.renderProgress(); ++spin)
            juce::Thread::sleep(50);
        juce::Thread::sleep(200);
        auto output = work.getChildFile("out.wav");
        output.deleteFile();
        juce::String error;
        if (!engine.exportWav(output, error)) return -1.0;
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        auto reader = std::unique_ptr<juce::AudioFormatReader>(
            formats.createReaderFor(output));
        if (reader == nullptr) return -1.0;
        juce::AudioBuffer<float> buffer(static_cast<int>(reader->numChannels),
                                        static_cast<int>(reader->lengthInSamples));
        reader->read(&buffer, 0, buffer.getNumSamples(), 0, true, true);
        const auto outputRate = reader->sampleRate;
        reader.reset();
        output.deleteFile();
        lastPeak = buffer.getMagnitude(0, 0, buffer.getNumSamples());
        const auto window = static_cast<int>(outputRate * 0.1);
        if (buffer.getNumSamples() <= window) return -1.0;
        auto bestStart = 0;
        auto bestEnergy = -1.0;
        for (int start = 0; start + window < buffer.getNumSamples(); start += window / 4)
        {
            auto energy = 0.0;
            for (int index = start; index < start + window; ++index)
            {
                const auto value = buffer.getSample(0, index);
                energy += static_cast<double>(value) * value;
            }
            if (energy > bestEnergy) { bestEnergy = energy; bestStart = start; }
        }
        if (bestEnergy <= 1.0e-6) return 0.0;
        std::vector<double> block(static_cast<std::size_t>(window));
        auto mean = 0.0;
        for (int index = 0; index < window; ++index)
            mean += buffer.getSample(0, bestStart + index);
        mean /= static_cast<double>(window);
        for (int index = 0; index < window; ++index)
            block[static_cast<std::size_t>(index)] =
                buffer.getSample(0, bestStart + index) - mean;
        const auto shortest = static_cast<int>(outputRate / 1200.0);
        const auto longest = std::min(window / 2, static_cast<int>(outputRate / 100.0));
        std::vector<double> scores;
        auto bestScore = -1.0;
        for (auto lag = shortest; lag <= longest; ++lag)
        {
            auto sum = 0.0;
            for (int index = 0; index + lag < window; ++index)
                sum += block[static_cast<std::size_t>(index)]
                    * block[static_cast<std::size_t>(index + lag)];
            const auto score = sum / static_cast<double>(window - lag);
            scores.push_back(score);
            bestScore = std::max(bestScore, score);
        }
        if (bestScore <= 0.0) return 0.0;
        for (std::size_t index = 0; index < scores.size(); ++index)
            if (scores[index] >= bestScore * 0.9)
                return outputRate / static_cast<double>(shortest + static_cast<int>(index));
        return 0.0;
    };
    const auto near = [](double value, double wanted)
    {
        return value > wanted * 0.85 && value < wanted * 1.15;
    };
    const auto editedHz = renderedHz(edited);
    const auto editedPeak = lastPeak;
    const auto besideHz = renderedHz(beside);
    const auto besidePeak = lastPeak;
    // The edited note reads the part of the recording its own oto
    // points at -- the high tone, or through an engine the silence...
    const auto editedFollowsItsOwnOto = throughAnEngine
        ? besidePeak > 0.05f && editedPeak < besidePeak * 0.01f
        : near(editedHz, highHz);
    // ...and the note beside it, on the same lyric, still reads the
    // low tone its entry does.
    const auto besideUntouched = throughAnEngine ? besidePeak > 0.05f
                                                 : near(besideHz, lowHz);
    const auto filesUntouchedByRendering = listing() == onDiskBefore;

    // Drawn from it too: its lead-in is the 200 ms it was given, the
    // note beside it keeps the entry's 80.
    roll.diagnosticRefresh();
    const auto editedLeadIn = 0.5 - roll.diagnosticSoundingSpan(edited).first;
    const auto besideLeadIn = 1.2 - roll.diagnosticSoundingSpan(beside).first;
    const auto drawnFromItsOwnOto = std::abs(editedLeadIn - 0.2) < 1.0e-6
        && std::abs(besideLeadIn - 0.08) < 1.0e-6;

    // Now it has one, the item can be chosen for it -- and not for the
    // note beside it.  Choosing it gives the note back its voicebank
    // entry, and undo takes exactly that step back.
    const auto restoreOfferedWithOne =
        has(roll.diagnosticEnabledNoteMenuIds(edited), 22)
        && !has(roll.diagnosticEnabledNoteMenuIds(beside), 22);
    roll.applyNoteMenuChoice(edited, 22, 0.0, {});
    roll.diagnosticRefresh();
    const auto restoredLeadIn = 0.5 - roll.diagnosticSoundingSpan(edited).first;
    const auto restoreGivesTheEntryBack = !ownOtoOf(edited).enabled
        && std::abs(restoredLeadIn - 0.08) < 1.0e-6;
    project.undo();
    roll.diagnosticRefresh();
    const auto restoreUndoesInOneStep = ownOtoOf(edited) == given;
    // With both notes selected the menu acts on the selection: offered
    // from the note that has none, because the other has one, and
    // choosing it there restores that other note.
    roll.setSelectedNoteIds({ edited, beside });
    const auto restoreOfferedForASelection =
        has(roll.diagnosticEnabledNoteMenuIds(beside), 22);
    roll.applyNoteMenuChoice(beside, 22, 0.0, {});
    const auto selectionRestored = !ownOtoOf(edited).enabled;
    project.undo();
    roll.clearNoteSelection();
    roll.diagnosticRefresh();
    const auto selectionUndone = ownOtoOf(edited) == given;

    // In 界 and 谋 the regions come from it as well.
    backend::UtauOtoOverride withRegions;
    withRegions.enabled = true;
    withRegions.consonantMs = 100.0;
    withRegions.cutoffMs = -500.0;
    withRegions.preutteranceMs = 80.0;
    withRegions.overlapMs = 40.0;
    withRegions.hasRegions = true;
    withRegions.onsetMs = 80.0;
    withRegions.glideMs = 200.0;
    withRegions.nucleusMs = 350.0;
    const auto regionTiming = backend::UtauRenderer::sampleTiming(
        folder, "aa", 60.0f, 100, true, false, &withRegions);
    const auto regionsFromItsOwnOto = regionTiming && regionTiming->hasRegions
        && std::abs(regionTiming->regionSeconds[0] - 0.08) < 1.0e-6
        && std::abs(regionTiming->regionSeconds[1] - 0.12) < 1.0e-6
        && std::abs(regionTiming->regionSeconds[2] - 0.15) < 1.0e-6
        && std::abs(regionTiming->regionSeconds[3] - 0.15) < 1.0e-6;

    // Read the way the track's mode reads a row, whatever mode it was
    // edited in: UTAU reads no regions, 界 reads them without classes,
    // and 谋 reads both -- three classes, so three regions.
    auto threeClasses = withRegions;
    threeClasses.classes = "CVV";
    const auto classicTiming = backend::UtauRenderer::sampleTiming(
        folder, "aa", 60.0f, 100, false, false, &threeClasses);
    const auto jieTiming = backend::UtauRenderer::sampleTiming(
        folder, "aa", 60.0f, 100, true, false, &threeClasses);
    const auto mouTiming = backend::UtauRenderer::sampleTiming(
        folder, "aa", 60.0f, 100, true, true, &threeClasses);
    const auto classicReadsNoRegions = classicTiming && !classicTiming->hasRegions
        && jieTiming && jieTiming->hasRegions;
    const auto onlyMouReadsClasses = jieTiming && jieTiming->mouClasses.isEmpty()
        && std::abs(jieTiming->regionSeconds[3] - 0.15) < 1.0e-6
        && mouTiming && mouTiming->hasRegions && mouTiming->mouClasses == "CVV"
        && std::abs(mouTiming->regionSeconds[2] - 0.30) < 1.0e-6
        && mouTiming->regionSeconds[3] == 0.0;

    // Saved with the project and opened again.
    const auto saved = work.getChildFile("note-oto.hjpx");
    juce::String saveError, loadError;
    auto survivesSaving = false;
    if (project.save(saved, saveError))
    {
        ProjectModel reopened;
        if (reopened.load(saved, loadError))
        {
            const auto reloaded = reopened.snapshot();
            for (const auto& track : reloaded.tracks)
                for (const auto& clip : track.clips)
                    for (const auto& note : clip.notes)
                    {
                        if (note.id == edited)
                            survivesSaving = note.utauOto.enabled
                                && std::abs(note.utauOto.offsetMs - 1200.0) < 1.0e-6;
                        if (note.id == beside && note.utauOto.enabled)
                            survivesSaving = false;
                    }
        }
    }
    // One step back takes it away, and only it: the lyric typed into
    // the note beside it, the step before, is still there.  Undo puts
    // back a whole earlier project, so an edit with no step of its own
    // vanishes just the same -- taking that lyric with it.
    project.undo();
    const auto labelOf = [&project](const juce::String& id)
    {
        const auto current = project.snapshot();
        for (const auto& track : current.tracks)
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    if (note.id == id) return note.label;
        return juce::String {};
    };
    const auto undoneInOneStep = !ownOtoOf(edited).enabled
        && labelOf(beside) == "aa";
    // And a new lyric takes it away: another lyric is another recording.
    project.setNoteUtauOto(edited, given);
    const auto reappliedForRelabel = ownOtoOf(edited).enabled;
    project.setNoteLabel(edited, "aa2");
    const auto aNewLyricClearsIt = reappliedForRelabel && !ownOtoOf(edited).enabled;
    // In 界 and 谋 as well: the item is on their menus, and 谋's classes
    // go to the note with the rest of its entry.
    project.setTrackUtauMode(trackId, UtauMode::jie);
    roll.diagnosticRefresh();
    const auto onTheJieMenu = has(roll.diagnosticNoteMenuIds(beside), 21);
    project.setTrackUtauMode(trackId, UtauMode::mou);
    roll.diagnosticRefresh();
    const auto onTheMouMenu = has(roll.diagnosticNoteMenuIds(beside), 21);
    if (auto editor = OtoWaveformEditorComponent::forNote(project, beside, openError))
    {
        editor->setBounds(0, 0, 1460, 800);
        editor->diagnosticSetRegionCount(3);
        editor->diagnosticSave();
    }
    const auto mouGiven = ownOtoOf(beside);
    const auto mouClassesGoToTheNote = mouGiven.enabled && mouGiven.hasRegions
        && mouGiven.classes.length() == 3;
    // Restoring a note with nothing to restore is no step at all: undo
    // then takes back the step before it, the oto just given.
    project.clearNotesUtauOto({ edited });
    project.undo();
    const auto nothingToRestoreIsNoStep = !ownOtoOf(beside).enabled;
    const auto filesUntouchedAtTheEnd = listing() == onDiskBefore;
    work.deleteRecursively();

    const auto ok = onTheUtauMenu && notOnThePlainMenu && choosingOpensIt
        && handedToTheNote && captionSaysSo && filesUntouchedBySaving
        && editedFollowsItsOwnOto && besideUntouched && filesUntouchedByRendering
        && drawnFromItsOwnOto && regionsFromItsOwnOto && survivesSaving
        && undoneInOneStep && aNewLyricClearsIt && filesUntouchedAtTheEnd
        && reopensOnItsOwn && onTheJieMenu && onTheMouMenu
        && mouClassesGoToTheNote && classicReadsNoRegions && onlyMouReadsClasses
        && restoreOnTheMenu && restoreGreyedWithoutOne && restoreOfferedWithOne
        && restoreGivesTheEntryBack && restoreUndoesInOneStep
        && restoreOfferedForASelection && selectionRestored && selectionUndone
        && nothingToRestoreIsNoStep;
    std::cout << "on_the_utau_menu=" << (onTheUtauMenu ? 1 : 0)
              << "|not_on_the_plain_menu=" << (notOnThePlainMenu ? 1 : 0)
              << "|choosing_opens_it=" << (choosingOpensIt ? 1 : 0)
              << "|handed_to_the_note=" << (handedToTheNote ? 1 : 0)
              << "|caption_says_so=" << (captionSaysSo ? 1 : 0)
              << "|files_untouched_by_saving=" << (filesUntouchedBySaving ? 1 : 0)
              << "|edited_follows_its_own_oto=" << (editedFollowsItsOwnOto ? 1 : 0)
              << "|beside_untouched=" << (besideUntouched ? 1 : 0)
              << "|files_untouched_by_rendering=" << (filesUntouchedByRendering ? 1 : 0)
              << "|drawn_from_its_own_oto=" << (drawnFromItsOwnOto ? 1 : 0)
              << "|regions_from_its_own_oto=" << (regionsFromItsOwnOto ? 1 : 0)
              << "|classic_reads_no_regions=" << (classicReadsNoRegions ? 1 : 0)
              << "|only_mou_reads_classes=" << (onlyMouReadsClasses ? 1 : 0)
              << "|survives_saving=" << (survivesSaving ? 1 : 0)
              << "|undone_in_one_step=" << (undoneInOneStep ? 1 : 0)
              << "|a_new_lyric_clears_it=" << (aNewLyricClearsIt ? 1 : 0)
              << "|files_untouched_at_the_end=" << (filesUntouchedAtTheEnd ? 1 : 0)
              << "|reopens_on_its_own=" << (reopensOnItsOwn ? 1 : 0)
              << "|on_the_jie_menu=" << (onTheJieMenu ? 1 : 0)
              << "|on_the_mou_menu=" << (onTheMouMenu ? 1 : 0)
              << "|mou_classes_go_to_the_note=" << (mouClassesGoToTheNote ? 1 : 0)
              << "|restore_on_the_menu=" << (restoreOnTheMenu ? 1 : 0)
              << "|restore_greyed_without_one=" << (restoreGreyedWithoutOne ? 1 : 0)
              << "|restore_offered_with_one=" << (restoreOfferedWithOne ? 1 : 0)
              << "|restore_gives_the_entry_back=" << (restoreGivesTheEntryBack ? 1 : 0)
              << "|restore_undoes_in_one_step=" << (restoreUndoesInOneStep ? 1 : 0)
              << "|restore_offered_for_a_selection=" << (restoreOfferedForASelection ? 1 : 0)
              << "|selection_restored=" << (selectionRestored ? 1 : 0)
              << "|selection_undone=" << (selectionUndone ? 1 : 0)
              << "|nothing_to_restore_is_no_step=" << (nothingToRestoreIsNoStep ? 1 : 0)
              << "|restored_lead_in=" << juce::String(restoredLeadIn, 4)
              << "|mou_classes=" << mouGiven.classes
              << "|open_error=" << openError
              << "|hz=" << juce::String(editedHz, 1) << "/" << juce::String(besideHz, 1)
              << "|peak=" << juce::String(editedPeak, 4)
              << "/" << juce::String(besidePeak, 4)
              << "|lead_in=" << juce::String(editedLeadIn, 4)
              << "/" << juce::String(besideLeadIn, 4)
              << "|resampler=" << (arguments.size() >= 2 ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandOtoHjmDiscipline(const juce::StringArray&, Session&)
{
    // OTO/HJM authority and write-back discipline (D01-D05):
    //   D02 registering a UTAU bank writes no HJM sidecar
    //   D04 HJM->OTO cutoff round-trips (exact region end)
    //   D05 exporting one sample into a shared oto.ini keeps other rows
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-oto-" + juce::Uuid().toDashedString());
    root.createDirectory();
    constexpr auto rate = 44100.0;
    const auto writeTone = [&](const juce::File& f, double seconds)
    {
        juce::AudioBuffer<float> tone(1, static_cast<int>(rate * seconds));
        for (int i = 0; i < tone.getNumSamples(); ++i)
            tone.setSample(0, i, static_cast<float>(0.2 * std::sin(
                2.0 * juce::MathConstants<double>::pi * 200.0 * i / rate)));
        f.deleteFile();
        juce::WavAudioFormat wav;
        if (auto s = f.createOutputStream())
            if (auto w = std::unique_ptr<juce::AudioFormatWriter>(
                    wav.createWriterFor(s.release(), rate, 1, 16, {}, 0)))
                w->writeFromAudioSampleBuffer(tone, 0, tone.getNumSamples());
    };
    const auto a = root.getChildFile("a.wav");
    const auto b = root.getChildFile("b.wav");
    writeTone(a, 1.0);
    writeTone(b, 1.0);
    const auto oto = root.getChildFile("oto.ini");
    oto.replaceWithText(juce::String("a.wav=a,100.000,80.000,200.000,50.000,20.000\n")
        + "b.wav=b,120.000,90.000,150.000,60.000,25.000\n", false, false, "\n");

    // D02: registering writes no HJM sidecar.
    juce::StringArray importedAudio;
    int sidecarsWritten = 0, regionsWritten = 0;
    juce::StringArray importWarnings;
    SampleSettings::importVoicebank(root, importedAudio,
        sidecarsWritten, regionsWritten, importWarnings);
    const auto noHjmAfterRegister = !SampleSettings::sidecarFor(a).existsAsFile()
        && !SampleSettings::sidecarFor(b).existsAsFile()
        && sidecarsWritten == 0;

    // D04/D05: import a's entry, export it back into the shared oto.ini,
    // and confirm b survives and a's region end round-trips.
    std::vector<SampleRegionSetting> aRows;
    juce::String impErr;
    SampleSettings::importOto(oto, a, 1.0, aRows, impErr);
    const auto beforeEnd = aRows.empty() ? -1.0 : aRows.front().regionEndSeconds;
    juce::String expErr;
    const auto exported = SampleSettings::exportOto(oto, a, aRows, 1.0, expErr);
    const auto otoText = oto.loadFileAsString();
    const auto keptA = otoText.contains("a.wav=");
    const auto keptB = otoText.contains("b.wav=");
    std::vector<SampleRegionSetting> aRows2;
    SampleSettings::importOto(oto, a, 1.0, aRows2, impErr);
    const auto afterEnd = aRows2.empty() ? -2.0 : aRows2.front().regionEndSeconds;
    const auto cutoffRoundTrips = beforeEnd > 0.0
        && std::abs(beforeEnd - afterEnd) < 1.0e-4;

    root.deleteRecursively();
    const auto ok = noHjmAfterRegister && exported && keptA && keptB
        && cutoffRoundTrips;
    std::cout << "register_writes_no_hjm=" << (noHjmAfterRegister ? 1 : 0)
              << "|export_kept_other_entry=" << ((keptA && keptB) ? 1 : 0)
              << "|cutoff_round_trips=" << (cutoffRoundTrips ? 1 : 0)
              << "|before_end=" << beforeEnd << "|after_end=" << afterEnd
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

std::span<const Command> otoCommands()
{
    static constexpr Command cases[] {
        { "--smoke-oto-playback", 0, commandOtoPlayback },
        { "--smoke-oto-editor", 2, commandOtoEditor },
        { "--smoke-source-edit-view", 1, commandSourceEditView },
        { "--smoke-consonant-hold", 0, commandConsonantHold },
        { "--smoke-mou-panel-counts", 1, commandMouPanelCounts },
        { "--smoke-mou-consonant-ticks", 2, commandMouConsonantTicks },
        { "--smoke-mou-boundary-drag", 2, commandMouBoundaryDrag },
        { "--smoke-prefix-map", 2, commandPrefixMap },
        { "--smoke-mou-oto-file", 1, commandMouOtoFile },
        { "--smoke-utau-mode", 1, commandUtauMode },
        { "--smoke-mou-note-regions", 3, commandMouNoteRegions },
        { "--smoke-note-oto", 0, commandNoteOto },
        { "--smoke-oto-hjm-discipline", 1, commandOtoHjmDiscipline },
    };
    return cases;
}
}
