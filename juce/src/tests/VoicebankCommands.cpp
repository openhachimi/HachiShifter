#include "SmokeCommand.h"
#include "../MainComponent.h"
#include "../Pinyin.h"
#include "../backend/UtauRenderer.h"
#include "../AudioEngine.h"
#include "../PianoRollComponent.h"
#include "../SampleSettings.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <algorithm>
#include <cmath>
#include <atomic>
#include <iostream>
#include <thread>
#include <set>
#include <limits>
#include "PrefixVelocitySmoke.h"
#include "ModelSelfCheckSmoke.h"

namespace hachi::cli
{
static void commandModelSelfCheck(const juce::StringArray&, Session&)
{
    completeCommand(SettingsComponent::diagnosticModelSelfCheck() ? 0 : 4);
}

static void commandRestPlayback(const juce::StringArray& arguments, Session&)
{
    // Typing RR over a note that has already been played has to
    // silence it.  Playback falls back to the last render that was
    // ready whenever the current one is not, and a render with nothing
    // to sound in it never becomes ready -- so the note went on
    // playing what it used to be.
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
    const juce::File resampler(arguments[3].unquoted());
    const auto trackId = project.snapshot().tracks.front().id;
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
    project.setTrackVoicebankDirectory(trackId, bank);
    project.setTrackCompose(trackId, true);
    const auto notesOf = [&project]
    {
        return project.snapshot().tracks.front().clips.front().notes;
    };
    constexpr std::size_t probe = 2;
    const auto noteId = notesOf()[probe].id;
    const auto from = notesOf()[probe].startSeconds;
    const auto to = from + notesOf()[probe].durationSeconds;
    project.setNoteLabel(noteId, arguments.size() >= 5
                                     ? arguments[4].unquoted() : "a");

    AudioEngine engine;
    engine.setUtauResamplerFile(resampler);
    // One note at a time, which is how auditioning a note works -- and
    // the case the fallback was standing in for.
    engine.setUtauRenderNoteSelection({ noteId });
    constexpr auto rate = 48'000.0;
    constexpr auto block = 512;
    engine.prepareToPlay(block, rate);
    juce::AudioBuffer<float> scratch(2, block);

    // Play the note and report the loudest sample heard over it.
    const auto peakOver = [&]
    {
        engine.setPosition(std::max(0.0, from - 0.05));
        engine.setPlayUntil(to);
        engine.play();
        auto peak = 0.0f;
        for (int index = 0; index < 900 && engine.isPlaying(); ++index)
        {
            scratch.clear();
            juce::AudioSourceChannelInfo info(&scratch, 0, block);
            engine.getNextAudioBlock(info);
            peak = std::max(peak, scratch.getMagnitude(0, block));
        }
        engine.stop();
        return peak;
    };
    // Renders run on a pool, so wait for the one just asked for.
    const auto settle = [&]
    {
        for (int spin = 0; spin < 600; ++spin)
        {
            if (engine.hasCurrentRenderedAudio()) return true;
            if (!engine.renderProgress().has_value() && spin > 20) return false;
            juce::Thread::sleep(50);
        }
        return false;
    };

    engine.syncProject(project.snapshot());
    const auto sungReady = settle();
    const auto sung = peakOver();

    project.setNoteLabel(noteId, "RR");
    engine.syncProject(project.snapshot());
    // Nothing sounds now, so waiting for "current rendered audio" would
    // wait forever; give the render the same chance and move on.
    for (int spin = 0; spin < 40 && engine.renderProgress().has_value(); ++spin)
        juce::Thread::sleep(50);
    juce::Thread::sleep(300);
    const auto rest = peakOver();

    const auto sangFirst = sungReady && sung > 0.005f;
    const auto restIsSilent = rest < sung * 0.02f + 1.0e-5f;
    std::cout << "it_sang_first=" << (sangFirst ? 1 : 0)
              << "|then_the_rest_is_silent=" << (restIsSilent ? 1 : 0)
              << "|sung=" << juce::String(sung, 5)
              << " rest=" << juce::String(rest, 5) << std::endl;
    completeCommand(sangFirst && restIsSilent ? 0 : 4);
}

static void commandRestLyric(const juce::StringArray& arguments, Session&)
{
    // A lyric of RR is a rest: the note holds its stretch of the phrase
    // open and sounds nothing.  Not an empty lyric, which renders the
    // piano preview tone, and not an alias the voicebank happens not to
    // have, which plays the piano too and is reported as missing.
    using backend::isRestLyric;
    auto readsTheWord = isRestLyric("RR") && isRestLyric("rr")
        && isRestLyric("  Rr  ")
        // "R" on its own is a real alias in the Chinese CVVC banks --
        // every vowel's release is recorded as "a R" -- so it has to
        // go on reaching the voicebank.
        && !isRestLyric("R") && !isRestLyric("RRR")
        && !isRestLyric("a R") && !isRestLyric("");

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
    const auto trackId = project.snapshot().tracks.front().id;
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
    project.setTrackVoicebankDirectory(trackId, bank);
    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1600, 900);
    roll.resized();

    const auto notesOf = [&project]
    {
        return project.snapshot().tracks.front().clips.front().notes;
    };
    // Three in a row: a sung note, the rest, and a sung note after it.
    constexpr std::size_t before = 2, rest = 3, after = 4;
    const auto sung = juce::String("a");
    project.setNoteLabel(notesOf()[before].id, sung);
    project.setNoteLabel(notesOf()[rest].id, sung);
    project.setNoteLabel(notesOf()[after].id, sung);
    roll.diagnosticRefresh();
    const auto sungSpans = roll.diagnosticNotes();
    const auto beforeEndSung = sungSpans[before].soundingEnd;

    project.setNoteLabel(notesOf()[rest].id, "RR");
    roll.diagnosticRefresh();
    const auto spans = roll.diagnosticNotes();
    // The rest sounds nothing at all, so the roll gives it no
    // sounding stretch -- and with none, every UTAU decoration that
    // hangs off one (the lead-in block, the region bands, the handles)
    // has nothing to draw itself against.  The sung notes around it
    // still have theirs.
    const auto restIsSilent =
        !roll.diagnosticHasSoundingSpan(notesOf()[rest].id)
        && roll.diagnosticHasSoundingSpan(notesOf()[before].id)
        && roll.diagnosticHasSoundingSpan(notesOf()[after].id);
    // And it takes nothing from the note in front of it: a rest has no
    // lead-in to reach back with, so what came before runs to its own
    // end rather than being cut short the way a sung note cuts it.
    const auto beforeRunsOn = spans[before].soundingEnd
        >= beforeEndSung - 1.0e-9
        && spans[before].soundingEnd
            <= notesOf()[before].startSeconds
               + notesOf()[before].durationSeconds + 1.0e-9;
    // The note after it is unaffected: it still reaches back for its
    // own lead-in.
    const auto afterKeepsItsLeadIn =
        spans[after].start - spans[after].soundingStart > 1.0e-9;

    // And it is drawn: a rest looks different from the sung note it
    // replaced, so it can be seen and picked up rather than being a
    // hole in the phrase.  Compared as pixels, which also says the
    // roll painted anything at all.
    const auto shotOf = [&]
    {
        juce::Image image(juce::Image::ARGB, 1600, 900, true);
        juce::Graphics g(image);
        roll.paintEntireComponent(g, true);
        return image;
    };
    const auto asRest = shotOf();
    // Against a lyric this voicebank has no sample for.  That is silent
    // too and has no sounding span either, so it looks like whatever a
    // note with nothing behind it looks like -- a rest has to be told
    // apart from one of those, not merely from a note that sings.
    project.setNoteLabel(notesOf()[rest].id, "ZZZZ");
    roll.diagnosticRefresh();
    const auto asUnknown = shotOf();
    project.setNoteLabel(notesOf()[rest].id, "RR");
    roll.diagnosticRefresh();
    auto differing = 0;
    for (int y = 0; y < 900; ++y)
        for (int x = 0; x < 1600; ++x)
            if (asRest.getPixelAt(x, y) != asUnknown.getPixelAt(x, y))
                ++differing;
    const auto looksDifferent = differing > 200;

    if (arguments.size() >= 4)
    {
        const juce::File shot(arguments[3].unquoted());
        shot.deleteFile();
        juce::PNGImageFormat png;
        juce::FileOutputStream stream(shot);
        png.writeImageToStream(asRest, stream);
    }

    // A rest is silent on purpose.  A lyric the voicebank has no
    // sample for is a mistake and is reported as one -- it plays the
    // piano meanwhile -- and without that report "RR" was only ever a
    // typo that happened to be quiet.
    const auto warningFor = [&bank](const juce::String& second)
    {
        backend::UtauRenderRequest request;
        request.voicebankDirectory = bank;
        request.targetDurationSeconds = 2.5;
        for (const auto& pair : { std::make_pair(juce::String("a"), 0.5),
                                  std::make_pair(second, 1.5) })
        {
            backend::UtauNoteRenderSpec spec;
            spec.alias = pair.first;
            spec.startSeconds = pair.second;
            spec.durationSeconds = 0.5;
            spec.midiNote = 62.0f;
            request.notes.push_back(std::move(spec));
        }
        return backend::UtauRenderer::render(request).warning;
    };
    const auto missing = juce::String("were not found");
    const auto restWarning = warningFor("RR");
    const auto unknownWarning = warningFor("ZZZZ");
    const auto notReportedMissing = !restWarning.contains(missing)
        // and a real typo still is, or the check would pass on a
        // build that had stopped reporting anything at all
        && unknownWarning.contains(missing);

    std::cout << "reads_the_word=" << (readsTheWord ? 1 : 0)
              << "|a_rest_is_not_a_missing_alias="
              << (notReportedMissing ? 1 : 0)
              << "|warning_rr=[" << restWarning
              << "] warning_zzzz=[" << unknownWarning << "]"
              << "|the_rest_is_silent=" << (restIsSilent ? 1 : 0)
              << "|it_takes_nothing_from_the_note_before="
              << (beforeRunsOn ? 1 : 0)
              << "|the_note_after_keeps_its_lead_in="
              << (afterKeepsItsLeadIn ? 1 : 0)
              << "|it_is_drawn_as_a_rest=" << (looksDifferent ? 1 : 0)
              << "|pixels=" << differing
              << "|before " << juce::String(beforeEndSung, 4) << "->"
              << juce::String(spans[before].soundingEnd, 4)
              << " own_end " << juce::String(notesOf()[before].startSeconds
                  + notesOf()[before].durationSeconds, 4)
              << " rest " << juce::String(spans[rest].soundingStart, 4)
              << ".." << juce::String(spans[rest].soundingEnd, 4)
              << std::endl;
    completeCommand(readsTheWord && restIsSilent && beforeRunsOn
                              && afterKeepsItsLeadIn && looksDifferent
                              && notReportedMissing ? 0 : 4);
}

static void commandMissingAliasPiano(const juce::StringArray&, Session&)
{
    // A lyric the voicebank has no sample for plays the piano at the
    // note's own pitch, instead of leaving a hole in the melody.  It is
    // still reported as missing, a rest still sounds nothing, and the
    // notes that do have a sample sound exactly as they did.
    const auto passed = [&]
    {
        const auto work = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-missing-piano-" + juce::Uuid().toDashedString());
        const auto folder = work.getChildFile("bank");
        folder.createDirectory();
        constexpr auto rate = 44100.0;
        {
            auto buffer = std::make_unique<juce::AudioBuffer<float>>(1, static_cast<int>(rate * 2.0));
            for (int index = 0; index < buffer->getNumSamples(); ++index)
                buffer->setSample(0, index, 0.5f * static_cast<float>(std::sin(
                    2.0 * juce::MathConstants<double>::pi * 220.0
                        * static_cast<double>(index) / rate)));
            juce::WavAudioFormat format;
            std::unique_ptr<juce::FileOutputStream> stream(
                folder.getChildFile("tone.wav").createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> writer(
                format.createWriterFor(stream.get(), rate, 1, 16, {}, 0));
            if (writer != nullptr)
            {
                stream.release();
                writer->writeFromAudioSampleBuffer(*buffer, 0, buffer->getNumSamples());
            }
        }
        // Two entries: a bank of one sample sings every lyric with it,
        // on purpose, so nothing would be missing.
        folder.getChildFile("oto.ini").replaceWithText(
            juce::String("tone.wav=aa,0,100,1500,80,40") + juce::newLine
            + "tone.wav=ii,500,100,1000,80,40" + juce::newLine);
        backend::UtauRenderer::invalidateVoicebankCache();

        struct Sung { const char* alias; double start; float midi; };
        const auto render = [&folder](const std::vector<Sung>& notes)
        {
            backend::UtauRenderRequest request;
            request.voicebankDirectory = folder;
            request.targetDurationSeconds = 4.0;
            for (const auto& sung : notes)
            {
                backend::UtauNoteRenderSpec spec;
                spec.alias = sung.alias;
                spec.startSeconds = sung.start;
                spec.durationSeconds = 0.5;
                spec.midiNote = sung.midi;
                request.notes.push_back(std::move(spec));
            }
            return std::make_unique<backend::UtauRenderResult>(
                backend::UtauRenderer::render(request));
        };
        const auto rms = [](const backend::UtauRenderResult& result, double from, double to)
        {
            const auto first = juce::jlimit(0, result.buffer.getNumSamples(),
                                            static_cast<int>(from * result.sampleRate));
            const auto last = juce::jlimit(first, result.buffer.getNumSamples(),
                                           static_cast<int>(to * result.sampleRate));
            return last > first ? result.buffer.getRMSLevel(0, first, last - first) : 0.0f;
        };
        // The pitch a stretch sounds at, from where its autocorrelation
        // peaks between 60 and 1200 Hz.
        const auto pitchOf = [](const backend::UtauRenderResult& result, double from, double to)
        {
            const auto rate = result.sampleRate;
            const auto first = static_cast<int>(from * rate);
            const auto count = std::min(static_cast<int>((to - from) * rate),
                                        result.buffer.getNumSamples() - first);
            const auto* data = result.buffer.getReadPointer(0) + first;
            auto bestLag = 0;
            auto best = 0.0;
            for (auto lag = static_cast<int>(rate / 1200.0); lag <= static_cast<int>(rate / 60.0); ++lag)
            {
                auto sum = 0.0;
                for (auto index = 0; index + lag < count; ++index)
                    sum += static_cast<double>(data[index]) * data[index + lag];
                if (sum > best) { best = sum; bestLag = lag; }
            }
            return bestLag > 0 ? 69.0 + 12.0 * std::log2(rate / bestLag / 440.0) : 0.0;
        };

        const auto song = render({ { "aa", 0.5, 57.0f }, { "ZZZZ", 1.5, 62.0f },
                                   { "RR", 2.5, 60.0f }, { "QQQQ", 3.2, 69.0f } });
        const auto alone = render({ { "aa", 0.5, 57.0f }, { "RR", 2.5, 60.0f } });
        const auto missingSounds = rms(*song, 1.55, 1.95);
        const auto secondSounds = rms(*song, 3.25, 3.65);
        const auto restSounds = rms(*song, 2.55, 2.95);
        const auto missingPitch = pitchOf(*song, 1.6, 1.9);
        const auto secondPitch = pitchOf(*song, 3.3, 3.6);
        // The note with a sample, sung the same with the piano beside
        // it as without.
        auto unchanged = song->buffer.getNumSamples() == alone->buffer.getNumSamples();
        auto worst = 0.0f;
        for (auto index = static_cast<int>(0.3 * rate); unchanged && index < static_cast<int>(1.45 * rate); ++index)
            worst = std::max(worst, std::abs(song->buffer.getSample(0, index)
                                             - alone->buffer.getSample(0, index)));
        unchanged = unchanged && worst < 1.0e-6f && rms(*alone, 0.55, 0.95) > 0.01f;
        const auto reported = song->warning.contains("2 alias(es) were not found");

        std::cout << "missing_rms=" << missingSounds << " second_rms=" << secondSounds
                  << " rest_rms=" << restSounds
                  << "|pitches=" << juce::String(missingPitch, 2) << "," << juce::String(secondPitch, 2)
                  << "|neighbour_worst=" << worst
                  << "|backend=" << song->backend << "|warning=[" << song->warning << "]";
        const auto sounds = missingSounds > 0.01f && secondSounds > 0.01f;
        const auto atItsPitch = std::abs(missingPitch - 62.0) < 0.3
            && std::abs(secondPitch - 69.0) < 0.3;
        const auto restSilent = restSounds < 1.0e-4f;
        std::cout << "|a_missing_lyric_sounds=" << (sounds ? 1 : 0)
                  << "|at_the_notes_pitch=" << (atItsPitch ? 1 : 0)
                  << "|as_the_piano=" << (song->backend.contains("piano") ? 1 : 0)
                  << "|still_reported_missing=" << (reported ? 1 : 0)
                  << "|a_rest_stays_silent=" << (restSilent ? 1 : 0)
                  << "|the_sung_note_is_unchanged=" << (unchanged ? 1 : 0);
        work.deleteRecursively();
        backend::UtauRenderer::invalidateVoicebankCache();
        return sounds && atItsPitch && song->backend.contains("piano") && reported
            && restSilent && unchanged;
    }();
    std::cout << "|ok=" << (passed ? 1 : 0) << std::endl;
    completeCommand(passed ? 0 : 4);
}

static void commandVoicebankIndex(const juce::StringArray& arguments, Session&)
{
    // Opening a project and editing it stopped the window, because the
    // roll read its voicebank on the message thread.  Measured on a
    // 1022-row bank: 0.8 s to open, 3.7 s sorting the oto under a long
    // path, 0.3 s for every edit looking notes up by scanning, and 6.9 s
    // for the edit after the engine wrote a cache file into the folder,
    // which the index was keyed on.
    //
    // A bank is built here to reach every rule at once -- duplicate
    // aliases that differ only in case, a pair (sigma and final sigma)
    // that equalsIgnoreCase calls equal and toLowerCase does not, empty
    // aliases, identical rows, a sub-bank behind a prefix.map, and a
    // sample with no row -- and put under a long path.  Real banks named
    // on the command line are compared as well.
    //
    // In two halves: the background reading answers through the message
    // loop, so the second half runs after it has had the chance.
    [&arguments]
    {
        using Renderer = backend::UtauRenderer;
        struct Fixture
        {
            juce::File folder;
            std::unique_ptr<ProjectModel> project;
            std::unique_ptr<I18n> strings;
            std::unique_ptr<PianoRollComponent> roll;
            juce::String noteId;
            double noteStart = 0.0;
            std::atomic<int> readyCallbacks { 0 };
            bool asyncReadyCalledOnMessageThread = true;
            juce::StringArray report;
            bool ok = true;
        };
        auto fixture = std::make_shared<Fixture>();
        const auto expect = [raw = fixture.get()](const char* name, bool value)
        {
            raw->report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            raw->ok = raw->ok && value;
        };

        fixture->folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-index-" + juce::Uuid().toDashedString())
            .getChildFile("a rather long folder name to put the bank under")
            .getChildFile("and another one below it for good measure")
            .getChildFile("voicebanks");
        constexpr auto preutterMs = 120.0;
        // A character equalsIgnoreCase folds differently from
        // toLowerCase, if this JUCE has one: the pair a table folded the
        // wrong way would answer wrongly for.
        juce::String foldOdd, foldPlain;
        for (juce::juce_wchar code = 0x80; code < 0x10000 && foldOdd.isEmpty(); ++code)
        {
            if (code >= 0xd800 && code < 0xe000) continue;
            const auto odd = juce::String::charToString(code);
            const auto upper = odd.toUpperCase();
            const auto lower = odd.toLowerCase();
            if (upper != odd && odd.equalsIgnoreCase(upper) && lower != upper.toLowerCase())
            { foldOdd = odd; foldPlain = upper; }
            else if (lower != odd && !odd.equalsIgnoreCase(lower))
            { foldOdd = odd; foldPlain = lower; }
        }
        fixture->report.add("fold_pair=" + (foldOdd.isEmpty() ? juce::String("none")
            : juce::String::toHexString(static_cast<int>(foldOdd[0])) + "/"
              + juce::String::toHexString(static_cast<int>(foldPlain[0]))));
        const auto makeBank = [foldOdd, foldPlain](const juce::File& root)
        {
            root.createDirectory();
            const auto first = root.getChildFile("s000.wav");
            {
                juce::AudioBuffer<float> buffer(1, 13230);
                for (int index = 0; index < buffer.getNumSamples(); ++index)
                    buffer.setSample(0, index, 0.2f * static_cast<float>(
                        std::sin(0.05 * static_cast<double>(index))));
                juce::WavAudioFormat format;
                std::unique_ptr<juce::FileOutputStream> stream(first.createOutputStream());
                std::unique_ptr<juce::AudioFormatWriter> writer(
                    format.createWriterFor(stream.get(), 44100.0, 1, 16, {}, 0));
                if (writer != nullptr)
                {
                    stream.release();
                    writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
                }
            }
            juce::StringArray rows;
            const auto row = [&rows](const juce::String& wav, const juce::String& alias)
            {
                rows.add(wav + "=" + alias + ",0,80,-200,120,30");
            };
            for (int index = 0; index < 600; ++index)
            {
                const auto name = "s" + juce::String(index).paddedLeft('0', 3) + ".wav";
                if (index > 0) first.copyFileTo(root.getChildFile(name));
                juce::String alias = "a" + juce::String(index);
                if (index % 50 == 1) alias = "Ka";
                else if (index % 50 == 2) alias = "KA";
                else if (index == 3) alias = juce::String::fromUTF8(u8"\u017f");   // long s
                else if (index == 4) alias = "S";
                else if (index == 11) alias = juce::String::fromUTF8(u8"\u0131");  // dotless i
                else if (index == 12) alias = "I";
                else if (index == 13) alias = juce::String::fromUTF8(u8"\u212a");  // Kelvin sign
                else if (index == 16) alias = "k";
                else if (index == 17 && foldOdd.isNotEmpty()) alias = foldOdd;
                else if (index == 18 && foldPlain.isNotEmpty()) alias = foldPlain;
                else if (index % 7 == 0) alias = {};
                else if (index == 5) alias = "a";
                row(name, alias);
                if (index == 10) row(name, alias);           // an identical row
            }
            for (const auto* name : { "t2.wav", "t10.wav", "T1.wav" })
            {
                first.copyFileTo(root.getChildFile(name));
                row(name, juce::String("t-") + name);
            }
            first.copyFileTo(root.getChildFile("unlisted.wav"));
            root.getChildFile("oto.ini").replaceWithText(rows.joinIntoString("\r\n") + "\r\n");
            const auto sub = root.getChildFile("sub");
            sub.createDirectory();
            juce::StringArray subRows;
            for (int index = 0; index < 10; ++index)
            {
                const auto name = "c" + juce::String(index) + ".wav";
                first.copyFileTo(sub.getChildFile(name));
                subRows.add(name + "=" + juce::StringArray { "- a C5", "a C5", "i C5", "Ka C5" }[index % 4]
                            + ",0,80,-200,90,20");
            }
            sub.getChildFile("oto.ini").replaceWithText(subRows.joinIntoString("\r\n") + "\r\n");
            root.getChildFile("prefix.map").replaceWithText("C5\t\t C5\r\nC4\t\t\r\n");
        };
        const auto bankA = fixture->folder.getChildFile("A");
        makeBank(bankA);

        // ---- 1. the same sample through the tables as through the scan
        // Every variant at five pitches for the built bank, which is
        // where the rules are; the real banks, at two pitches (one of
        // them C5, which their prefix maps name) and four variants, are
        // there for the variety real aliases have -- all five and all
        // modes took them past two minutes on a busy machine.
        const auto compareBank = [foldOdd, foldPlain](const juce::File& root, bool fourRegion, bool mou,
                                    int& compared, juce::String& firstMismatch, bool thorough)
        {
            juce::StringArray warnings;
            const auto entries = SampleSettings::loadVoicebankOto(root, warnings, fourRegion, mou);
            juce::StringArray lyrics { "", " ", "nothing-like-this", "a", "ka", "KA", "kA",
                                       "s", "S", "i", "I", "k", "K", "- a",
                                       juce::String::fromUTF8(u8"\u017f"),
                                       juce::String::fromUTF8(u8"\u0131"),
                                       juce::String::fromUTF8(u8"\u212a"),
                                       foldOdd, foldPlain };
            for (const auto& entry : entries)
            {
                const auto file = juce::File(entry.audioFile).getFileNameWithoutExtension();
                for (const auto& text : { entry.alias, file })
                {
                    lyrics.addIfNotAlreadyThere(text);
                    lyrics.addIfNotAlreadyThere(text.toUpperCase());
                    lyrics.addIfNotAlreadyThere(text.upToFirstOccurrenceOf(" ", false, false));
                    if (thorough)
                    {
                        lyrics.addIfNotAlreadyThere(text.toLowerCase());
                        lyrics.addIfNotAlreadyThere(" " + text + " ");
                    }
                }
            }
            const auto pitches = thorough ? std::vector<float> { 48.0f, 60.0f, 64.0f, 72.0f, 84.0f }
                                          : std::vector<float> { 60.0f, 72.0f };
            for (const auto& lyric : lyrics)
                for (const auto midi : pitches)
                {
                    const auto viaTables = Renderer::diagnosticResolve(root, lyric, midi, fourRegion, mou, false);
                    const auto viaScan = Renderer::diagnosticResolve(root, lyric, midi, fourRegion, mou, true);
                    ++compared;
                    if (viaTables != viaScan && firstMismatch.isEmpty())
                        firstMismatch = "'" + lyric + "'@" + juce::String(midi, 0)
                            + " tables=" + viaTables + " scan=" + viaScan;
                }
        };
        auto compared = 0;
        juce::String mismatch;
        for (const auto mode : { 0, 1, 2 })
            compareBank(bankA, mode >= 1, mode == 2, compared, mismatch, true);
        auto realBanks = 0;
        for (int index = 1; index < arguments.size(); ++index)
        {
            const juce::File real(arguments[index].unquoted());
            if (!real.isDirectory()) continue;
            ++realBanks;
            compareBank(real, false, false, compared, mismatch, false);
        }
        if (mismatch.isNotEmpty()) std::cout << "MISMATCH " << mismatch << std::endl;
        // The premise: this build has characters whose upper-case and
        // lower-case folds disagree, so a table folded the wrong way
        // would answer differently from the scan somewhere above.
        const auto longS = juce::String::fromUTF8(u8"\u017f");
        const auto kelvin = juce::String::fromUTF8(u8"\u212a");
        const auto dotless = juce::String::fromUTF8(u8"\u0131");
        const auto disagree = [](const juce::String& odd, const juce::String& plain)
        {
            return odd.equalsIgnoreCase(plain)
                != (odd.toLowerCase() == plain.toLowerCase());
        };
        // Only a premise where this JUCE has such a pair at all; with
        // none, the two folds cannot give different answers.
        if (foldOdd.isNotEmpty())
            expect("fold_pair_resolves_as_the_scan",
                   Renderer::diagnosticResolve(bankA, foldOdd, 60.0f, false, false, false)
                   == Renderer::diagnosticResolve(bankA, foldOdd, 60.0f, false, false, true));
        juce::ignoreUnused(disagree, longS, kelvin, dotless);
        expect("duplicate_alias_first_row_wins",
               Renderer::diagnosticResolve(bankA, "ka", 60.0f, false, false, false).contains("s001.wav"));
        expect("prefix_map_reaches_the_sub_bank",
               Renderer::diagnosticResolve(bankA, "a", 72.0f, false, false, false).contains("c1.wav"));
        expect("tables_match_scan", mismatch.isEmpty() && compared > 1000);
        fixture->report.add("compared=" + juce::String(compared)
                                  + "|real_banks=" + juce::String(realBanks));

        // ---- 2. the oto order the old comparison gave
        {
            juce::StringArray warnings;
            const auto started = juce::Time::getMillisecondCounterHiRes();
            const auto entries = SampleSettings::loadVoicebankOto(bankA, warnings);
            const auto loadMs = juce::Time::getMillisecondCounterHiRes() - started;
            std::vector<VoicebankOtoEntry> listed;
            for (const auto& entry : entries)
                if (entry.lineIndex >= 0) listed.push_back(entry);
            const auto before = [&bankA](const VoicebankOtoEntry& left, const VoicebankOtoEntry& right)
            {
                const auto otoOrder = left.otoFile.getRelativePathFrom(bankA)
                    .compareNatural(right.otoFile.getRelativePathFrom(bankA));
                if (otoOrder != 0) return otoOrder < 0;
                const auto fileOrder = left.sourceName.compareNatural(right.sourceName);
                return fileOrder != 0 ? fileOrder < 0 : left.alias.compareNatural(right.alias) < 0;
            };
            auto sorted = true;
            auto tiesInFileOrder = true;
            for (std::size_t index = 1; index < listed.size(); ++index)
            {
                if (before(listed[index], listed[index - 1])) sorted = false;
                if (!before(listed[index - 1], listed[index])
                    && listed[index - 1].otoFile == listed[index].otoFile
                    && listed[index - 1].lineIndex > listed[index].lineIndex)
                    tiesInFileOrder = false;
            }
            expect("oto_sorted_as_before", sorted && listed.size() > 600);
            expect("identical_rows_keep_file_order", tiesInFileOrder);
            const auto unlistedListed = std::any_of(entries.begin(), entries.end(), [](const auto& entry)
            {
                return entry.lineIndex < 0 && juce::File(entry.audioFile).getFileName() == "unlisted.wav";
            });
            expect("unlisted_sample_still_offered", unlistedListed);
            fixture->report.add("oto_load_ms=" + juce::String(loadMs, 1));
        }

        // ---- 3. what reads the bank again, and what does not
        {
            const auto timingOf = [&bankA](const juce::String& alias)
            {
                return Renderer::sampleTiming(bankA, alias, 60.0f);
            };
            Renderer::invalidateVoicebankCache();
            const auto builds = Renderer::diagnosticIndexBuilds();
            const auto first = timingOf("a6");
            expect("first_look_reads_once", Renderer::diagnosticIndexBuilds() == builds + 1
                                            && first.has_value());
            const auto lookStart = juce::Time::getMillisecondCounterHiRes();
            for (int index = 0; index < 600; ++index) (void) timingOf("a" + juce::String(index));
            fixture->report.add("600_lookups_ms=" + juce::String(
                juce::Time::getMillisecondCounterHiRes() - lookStart, 1));
            expect("lookups_do_not_read_again", Renderer::diagnosticIndexBuilds() == builds + 1);

            bankA.getChildFile("s006.wav.llsm2").replaceWithText("engine cache");
            bankA.getChildFile("s006.wav.l1f0").replaceWithText("engine cache");
            Renderer::diagnosticRecheckVoicebankFiles();
            (void) timingOf("a6");
            expect("engine_cache_files_do_not_read_again", Renderer::diagnosticIndexBuilds() == builds + 1);

            // Written from outside, as another program would.
            const auto oto = bankA.getChildFile("oto.ini");
            const auto stampBefore = oto.getLastModificationTime();
            oto.replaceWithText(oto.loadFileAsString().replace("s006.wav=a6,0,80,-200,120,30",
                                                               "s006.wav=a6,0,80,-200,150,30"));
            oto.setLastModificationTime(stampBefore + juce::RelativeTime::seconds(2.0));
            Renderer::diagnosticRecheckVoicebankFiles();
            const auto afterExternal = timingOf("a6");
            fixture->report.add("after_outside_edit=builds+" + juce::String(Renderer::diagnosticIndexBuilds() - builds)
                + ",pre=" + juce::String(afterExternal ? afterExternal->preutteranceSeconds : -1.0, 4));
            expect("outside_oto_edit_reads_again", Renderer::diagnosticIndexBuilds() == builds + 2
                && afterExternal && std::abs(afterExternal->preutteranceSeconds - 0.150) < 1.0e-6);

            // Written through the application: seen at once, no recheck.
            juce::StringArray warnings;
            const auto entries = SampleSettings::loadVoicebankOto(bankA, warnings);
            const auto original = std::find_if(entries.begin(), entries.end(),
                [](const auto& entry) { return entry.alias == "a6"; });
            auto inApp = false;
            if (original != entries.end())
            {
                auto updated = *original;
                // Under the 200 ms the entry spans, which a lead-in
                // is held within.
                updated.preutteranceMs = 175.0;
                juce::String error;
                inApp = SampleSettings::updateVoicebankOtoEntry(*original, updated, error);
                if(!inApp)fixture->report.add("in_app_edit_error="+error);
            }
            const auto afterInApp = timingOf("a6");
            fixture->report.add("after_in_app_edit=ok" + juce::String(inApp ? 1 : 0) + ",builds+"
                + juce::String(Renderer::diagnosticIndexBuilds() - builds)
                + ",pre=" + juce::String(afterInApp ? afterInApp->preutteranceSeconds : -1.0, 4));
            expect("in_app_oto_edit_seen_at_once", inApp
                && Renderer::diagnosticIndexBuilds() == builds + 3
                && afterInApp && std::abs(afterInApp->preutteranceSeconds - 0.175) < 1.0e-6);

            const auto map = bankA.getChildFile("prefix.map");
            const auto mapStamp = map.getLastModificationTime();
            map.replaceWithText("C5\t\t C5\r\nC4\t\t C5\r\n");
            map.setLastModificationTime(mapStamp + juce::RelativeTime::seconds(2.0));
            Renderer::diagnosticRecheckVoicebankFiles();
            expect("prefix_map_edit_reads_again",
                   Renderer::diagnosticResolve(bankA, "a", 60.0f, false, false, false).contains("c1.wav"));

            const auto jieBuilds = Renderer::diagnosticIndexBuilds();
            (void) Renderer::sampleTiming(bankA, "a6", 60.0f, 100, true, false);
            bankA.getChildFile("oto4.ini").replaceWithText("s006.wav=a6,10,20,30\r\n");
            Renderer::diagnosticRecheckVoicebankFiles();
            (void) Renderer::sampleTiming(bankA, "a6", 60.0f, 100, true, false);
            expect("new_oto4_reads_again_in_jie", Renderer::diagnosticIndexBuilds() == jieBuilds + 2);
        }

        // ---- 4. four renders of one fresh bank read it once
        {
            const auto bankB = fixture->folder.getChildFile("B");
            makeBank(bankB);
            const auto builds = Renderer::diagnosticIndexBuilds();
            std::vector<std::thread> threads;
            std::vector<double> answers(4, -1.0);
            for (int index = 0; index < 4; ++index)
                threads.emplace_back([&answers, index, bankB]
                {
                    const auto timing = Renderer::sampleTiming(bankB, "a8", 60.0f);
                    answers[static_cast<std::size_t>(index)] = timing ? timing->preutteranceSeconds : -2.0;
                });
            for (auto& thread : threads) thread.join();
            expect("concurrent_looks_read_once", Renderer::diagnosticIndexBuilds() == builds + 1);
            expect("concurrent_looks_agree", std::all_of(answers.begin(), answers.end(),
                [](double value) { return std::abs(value - preutterMs / 1000.0) < 1.0e-9; }));
        }

        // ---- 5 and 6, first half: a background reading, and a roll that waits for one
        const auto bankC = fixture->folder.getChildFile("C");
        makeBank(bankC);
        const auto buildsBeforeAsync = Renderer::diagnosticIndexBuilds();
        auto askedWhileReading = true;
        for (int index = 0; index < 20; ++index)
        {
            std::function<void()> whenReady;
            if (index == 0)
                whenReady = [raw = fixture.get()]
                {
                    raw->asyncReadyCalledOnMessageThread = raw->asyncReadyCalledOnMessageThread
                        && juce::MessageManager::getInstance()->isThisTheMessageThread();
                    ++raw->readyCallbacks;
                };
            const auto ready = Renderer::voicebankIndexReady(bankC, false, false,
                                                             std::move(whenReady));
            askedWhileReading = askedWhileReading && !ready;
        }
        expect("not_ready_while_reading", askedWhileReading);

        const auto bankD = fixture->folder.getChildFile("D");
        makeBank(bankD);
        fixture->strings = std::make_unique<I18n>();
        fixture->project = std::make_unique<ProjectModel>();
        const auto ust = fixture->folder.getChildFile("song.ust");
        ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\nTempo=120.00\r\n"
                            "Tracks=1\r\nProjectName=index\r\n"
                            "[#0000]\r\nLength=960\r\nLyric=R\r\nNoteNum=60\r\n"
                            "[#0001]\r\nLength=480\r\nLyric=a6\r\nNoteNum=60\r\n"
                            "[#TRACKEND]\r\n");
        juce::String ustError;
        juce::StringArray ustWarnings;
        fixture->project->addUstFile(ust, ustError, ustWarnings);
        const auto data = fixture->project->snapshot();
        const auto trackId = data.tracks.front().id;
        // Built before the track has a bank: the constructor lays out
        // at once, before background reading can be asked for.
        fixture->roll = std::make_unique<PianoRollComponent>(*fixture->project, *fixture->strings);
        fixture->roll->setBounds(0, 0, 1200, 600);
        fixture->roll->setReadsVoicebankInBackground(true);
        // 界, whose notes draw region lines from their entries on every
        // paint -- the paint that waited 1.7 s for a bank being read.
        // It waited when switching banks: the notes still had the lead-ins
        // of the bank before, so painting went on to the region lines and
        // asked the new bank for them.  So a read bank first -- A, whose
        // a6 was given a 175 ms lead-in above -- and then a fresh one.
        fixture->project->setTrackUtauMode(trackId, UtauMode::jie);
        fixture->project->setTrackVoicebankDirectory(trackId, bankA);
        const auto withBank = fixture->project->snapshot();
        for (const auto& clip : withBank.tracks.front().clips)
            for (const auto& note : clip.notes)
                if (note.label == "a6")
                {
                    fixture->noteId = note.id;
                    fixture->noteStart = clip.startSeconds + note.startSeconds;
                }
        fixture->roll->setFocusedTrack(trackId);
        fixture->roll->diagnosticRefresh();
        const auto leadInOf = [raw = fixture.get()]
        {
            return raw->noteStart - raw->roll->diagnosticSoundingSpan(raw->noteId).first;
        };
        expect("read_bank_lead_in_at_once", fixture->noteId.isNotEmpty()
            && fixture->roll->diagnosticHasSoundingSpan(fixture->noteId)
            && std::abs(leadInOf() - 0.175) < 1.0e-6);

        fixture->project->setTrackVoicebankDirectory(trackId, bankD);
        const auto waitsBefore = Renderer::diagnosticMessageThreadWaits();
        const auto layoutStart = juce::Time::getMillisecondCounterHiRes();
        fixture->roll->diagnosticRefresh();
        {
            // All of it, so the note is certainly among what is painted.
            juce::Image canvas(juce::Image::ARGB, std::max(1, fixture->roll->getWidth()),
                               std::max(1, fixture->roll->getHeight()), true);
            juce::Graphics graphics(canvas);
            fixture->roll->paint(graphics);
        }
        const auto layoutMs = juce::Time::getMillisecondCounterHiRes() - layoutStart;
        expect("layout_and_paint_never_wait_for_the_bank",
               Renderer::diagnosticMessageThreadWaits() == waitsBefore);
        // Until the new bank is in, the note keeps what it had.
        expect("roll_keeps_the_last_lead_in_while_reading",
               fixture->roll->diagnosticHasSoundingSpan(fixture->noteId)
               && std::abs(leadInOf() - 0.175) < 1.0e-6);
        fixture->report.add("layout_without_bank_ms=" + juce::String(layoutMs, 1));

        juce::Timer::callAfterDelay(1500, [fixture, expect, bankC, bankD, buildsBeforeAsync]
        {
            expect("reading_answered_once", fixture->readyCallbacks.load() == 1);
            expect("answer_on_the_message_thread", fixture->asyncReadyCalledOnMessageThread);
            expect("ready_afterwards", Renderer::voicebankIndexReady(bankC, false, false, {}));
            // Bank C once and bank D once, however often each was asked
            // (A's 界 reading was already in hand).
            expect("each_bank_read_once", Renderer::diagnosticIndexBuilds() == buildsBeforeAsync + 2);
            const auto span = fixture->roll->diagnosticSoundingSpan(fixture->noteId);
            expect("roll_lead_in_arrives", fixture->roll->diagnosticHasSoundingSpan(fixture->noteId)
                && std::abs(span.first - (fixture->noteStart - preutterMs / 1000.0)) < 1.0e-6);

            // A roll that is not asked to wait still gets it at once.
            PianoRollComponent* sync = nullptr;
            auto syncRoll = std::make_unique<PianoRollComponent>(*fixture->project, *fixture->strings);
            sync = syncRoll.get();
            sync->setFocusedTrack(fixture->project->snapshot().tracks.front().id);
            sync->diagnosticRefresh();
            expect("roll_without_background_reading_has_it_at_once",
                   sync->diagnosticHasSoundingSpan(fixture->noteId));
            syncRoll.reset();
            fixture->roll.reset();

            std::cout << fixture->report.joinIntoString("|") << "|ok=" << (fixture->ok ? 1 : 0) << std::endl;
            fixture->folder.getParentDirectory().getParentDirectory().getParentDirectory().deleteRecursively();
            completeCommand(fixture->ok ? 0 : 4);
        });
    }();
}

static void commandPrefixJie(const juce::StringArray& arguments, Session&)
{
    // 界: a 拼字 note reads the first two regions of its entry -- the
    // onset and the glide -- and nothing after them, like a
    // two-region note.  A four-region entry is cut where its second
    // region ends.
    I18n strings;
    const auto work = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-prefix-jie-" + juce::Uuid().toDashedString());
    // "bank" cannot be read as a note name; a uuid can.
    const auto folder = work.getChildFile("bank");
    folder.createDirectory();
    constexpr auto rate = 44100.0;
    // Sound for the first 200 ms, silence after: the onset and glide
    // are audible, the nucleus and coda are not.
    const auto writeRecording = [&](const juce::File& file, double seconds,
                                    double soundedSeconds)
    {
        juce::AudioBuffer<float> buffer(1, static_cast<int>(rate * seconds));
        buffer.clear();
        for (int index = 0; index < buffer.getNumSamples(); ++index)
        {
            const auto time = static_cast<double>(index) / rate;
            if (time >= soundedSeconds) break;
            buffer.setSample(0, index, 0.5f * std::sin(static_cast<float>(
                2.0 * juce::MathConstants<double>::pi * 220.0 * time)));
        }
        juce::WavAudioFormat format;
        std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            format.createWriterFor(stream.get(), rate, 1, 16, {}, 0));
        if (writer != nullptr)
        {
            stream.release();
            writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
        }
    };
    writeRecording(folder.getChildFile("spell.wav"), 2.0, 0.2);
    writeRecording(folder.getChildFile("quiet.wav"), 1.0, 0.0);
    // offset 0, consonant 80, cutoff 1500 (so 500 ms of entry),
    // preutterance 80, overlap 40.
    folder.getChildFile("oto.ini").replaceWithText(
        "spell.wav=sp,0,80,1500,80,40\n"
        "quiet.wav=bb,0,80,0,80,40\n");
    // Onset to 80, glide to 200, nucleus to 350, coda to 500.
    folder.getChildFile("oto4.ini").replaceWithText(
        "spell.wav=0,80,200,350\n"
        "quiet.wav=0,80,200,350\n");
    backend::UtauRenderer::invalidateVoicebankCache();
    constexpr auto beat = 1.0;

    ProjectModel project;
    // Two seconds of clip: a note that starts where its clip ends has
    // no room and is never made.
    const auto clipId = project.addAudioFile(
        folder.getChildFile("spell.wav"), 2.0, 0.0, {});
    const auto trackId = project.snapshot().tracks.front().id;
    project.setTrackCompose(trackId, true);
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
    project.setTrackUtauMode(trackId, UtauMode::jie);
    project.setTrackVoicebankDirectory(trackId, folder);
    const auto lead = project.addNote(clipId, 0.0, beat, 60.0f);
    const auto target = project.addNote(clipId, beat, 0.5, 60.0f);
    project.setNoteLabel(lead, "bb");
    project.setNoteLabel(target, "bb");

    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1400, 700);
    roll.setPixelsPerSecond(200.0f);
    roll.setFocusedTrack(trackId);
    roll.setFocusedClip(clipId);
    roll.diagnosticRefresh();
    roll.applyNoteMenuChoice(target, 20, 0.0, {});
    roll.diagnosticRefresh();
    juce::String prefix;
    // Held first: walking into snapshot() inside the range expression
    // reads the project after it has been destroyed.
    const auto afterInsert = project.snapshot();
    for (const auto& note : afterInsert.tracks.front().clips.front().notes)
        if (note.id != lead && note.id != target) prefix = note.id;
    const auto notesMade = lead.isNotEmpty() && target.isNotEmpty()
        && prefix.isNotEmpty();
    const auto spellTiming = backend::UtauRenderer::sampleTiming(
        folder, "sp", 60.0f, 100, true, false);
    const auto entryHasRegions = spellTiming && spellTiming->hasRegions;
    project.setNoteLabel(prefix, "sp");
    roll.diagnosticRefresh();
    // Drawn as two regions, and the note behind it still as four.  In
    // the clip the 拼字 note sits between the two others.
    const auto drawnAsTwo = roll.diagnosticRegionCount(1) == 2;
    const auto othersStillFour = roll.diagnosticRegionCount(2) == 4;

    AudioEngine engine;
    if (arguments.size() >= 2)
        engine.setUtauResamplerFile(juce::File(arguments[1].unquoted()));
    engine.setUtauRenderNoteSelection({ lead, target, prefix });
    engine.syncProject(project.snapshot());
    for (int spin = 0; spin < 600 && !engine.renderProgress(); ++spin)
        juce::Thread::sleep(5);
    for (int spin = 0; spin < 1200 && engine.renderProgress(); ++spin)
        juce::Thread::sleep(50);
    juce::Thread::sleep(200);
    auto output = work.getChildFile("out.wav");
    juce::String error;
    auto firstAudible = -1.0;
    auto lastAudible = -1.0;
    if (engine.exportWav(output, error))
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        if (auto reader = std::unique_ptr<juce::AudioFormatReader>(
                formats.createReaderFor(output)))
        {
            juce::AudioBuffer<float> buffer(
                static_cast<int>(reader->numChannels),
                static_cast<int>(reader->lengthInSamples));
            reader->read(&buffer, 0, buffer.getNumSamples(), 0, true, true);
            for (int index = 0; index < buffer.getNumSamples(); ++index)
                if (std::abs(buffer.getSample(0, index)) > 1.0e-4f)
                {
                    const auto at = index / reader->sampleRate;
                    if (firstAudible < 0.0) firstAudible = at;
                    lastAudible = at;
                }
        }
    }
    work.deleteRecursively();

    const auto itSounds = notesMade && entryHasRegions && firstAudible >= 0.0;
    // Heard right through the hand-over: the note behind sings from
    // its own beat, and the 拼字 note crosses into it over its 40 ms
    // overlap.  Squeezing the silent nucleus and coda into that
    // stretch makes it go quiet before then.
    const auto soundsThroughTheHandOver = itSounds
        && std::abs(lastAudible - (beat + 0.04)) < 0.005;
    const auto ok = itSounds && soundsThroughTheHandOver && drawnAsTwo
        && othersStillFour;
    std::cout << "notes_made=" << (notesMade ? 1 : 0)
              << "|made=" << (lead.isNotEmpty() ? 1 : 0)
              << (target.isNotEmpty() ? 1 : 0) << (prefix.isNotEmpty() ? 1 : 0)
              << "|entry_has_regions=" << (entryHasRegions ? 1 : 0)
              << "|it_sounds=" << (itSounds ? 1 : 0)
              << "|sounds_through_the_hand_over="
              << (soundsThroughTheHandOver ? 1 : 0)
              << "|heard=" << juce::String(firstAudible, 4)
              << ".." << juce::String(lastAudible, 4)
              << "|drawn_as_two=" << (drawnAsTwo ? 1 : 0)
              << "|others_still_four=" << (othersStillFour ? 1 : 0)
              << "|resampler=" << (arguments.size() >= 2 ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandPrefixNote(const juce::StringArray& arguments, Session&)
{
    // 添加拼字音符: a note of no length in front of another one.  With
    // no body of its own all it can sound is its lead-in, and the
    // lead-in is the consonant -- the first region.  So the whole of
    // it lies before its own beat, which is what the fixture measures.
    I18n strings;
    const auto keepFixture = arguments.size() >= 2;
    const auto parent = keepFixture ? juce::File(arguments[1].unquoted())
        : juce::File::getSpecialLocation(juce::File::tempDirectory);
    const auto work = parent.getChildFile("hachi-prefix-" + juce::Uuid().toDashedString());
    // "bank" cannot be read as a note name; a uuid can.
    const auto folder = work.getChildFile("bank");
    folder.createDirectory();
    constexpr auto rate = 44100.0;
    const auto writeTone = [&](const juce::File& file, double seconds,
                               float amplitude)
    {
        juce::AudioBuffer<float> buffer(1, static_cast<int>(rate * seconds));
        for (int index = 0; index < buffer.getNumSamples(); ++index)
        {
            const auto phase = 2.0 * juce::MathConstants<double>::pi * 220.0
                * static_cast<double>(index) / rate;
            buffer.setSample(0, index, amplitude
                * std::sin(static_cast<float>(phase)));
        }
        juce::WavAudioFormat format;
        std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            format.createWriterFor(stream.get(), rate, 1, 16, {}, 0));
        if (writer != nullptr)
        {
            stream.release();
            writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
        }
    };
    writeTone(folder.getChildFile("tone.wav"), 2.0, 0.5f);
    writeTone(folder.getChildFile("quiet.wav"), 1.0, 0.0f);
    // 80 ms of lead-in on the audible entry, which is what a note with
    // no length has to sound.
    folder.getChildFile("oto.ini").replaceWithText(
        "tone.wav=aa,0,100,1000,80,40\n"
        "quiet.wav=bb,0,100,0,80,40\n"
        "quiet.wav=bb2,0,100,0,80,40\n");
    backend::UtauRenderer::invalidateVoicebankCache();
    constexpr auto beat = 1.0;

    ProjectModel project;
    const auto clipId = project.addAudioFile(
        folder.getChildFile("tone.wav"), 2.0, 0.0, {});
    const auto trackId = project.snapshot().tracks.front().id;
    project.setTrackCompose(trackId, true);
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
    project.setTrackVoicebankDirectory(trackId, folder);
    // Both notes are the silent entry, so anything heard at all comes
    // from the note this menu item makes.
    const auto lead = project.addNote(clipId, 0.0, beat, 60.0f);
    const auto target = project.addNote(clipId, beat, 0.5, 62.0f);
    project.setNoteLabel(lead, "bb");
    project.setNoteLabel(target, "bb");

    const auto velocitiesMatch = prefixVelocitySmoke(project.snapshot(), work, strings);
    const auto mergeMatches = prefixMergeSmoke(project.snapshot(), work, strings)
        && (arguments.size() < 3 || prefixMergeProjectSmoke(juce::File(arguments[2].unquoted()), work));
    const auto consonantMenus = consonantNoteMenuSmoke(project.snapshot(), strings);

    const auto notesOf = [&project]
    {
        return project.snapshot().tracks.front().clips.front().notes;
    };

    // On the UTAU menu and nowhere else.
    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1400, 700);
    roll.setPixelsPerSecond(200.0f);
    roll.setFocusedTrack(trackId);
    roll.setFocusedClip(clipId);
    roll.diagnosticRefresh();
    const auto has = [](const std::vector<int>& items, int id)
    {
        return std::find(items.begin(), items.end(), id) != items.end();
    };
    const auto onTheUtauMenu = has(roll.diagnosticNoteMenuIds(target), 20);
    const auto plainIds = PianoRollComponent::noteMenuItemsFor(false);
    const auto notOnThePlainMenu = !has(plainIds, 20);
    // A note that begins where the clip does has nowhere to reach back
    // into, so it is offered greyed rather than doing nothing.
    const auto greyAtTheVeryStart =
        has(roll.diagnosticNoteMenuIds(lead), 20)
        && !has(roll.diagnosticEnabledNoteMenuIds(lead), 20)
        && has(roll.diagnosticEnabledNoteMenuIds(target), 20);
    const auto refusedAtTheVeryStart =
        project.insertPrefixNote(lead, 0.0).isEmpty();

    // Chosen from the menu, not asked of the model behind it: an
    // item that is listed and does nothing is the failure this is
    // guarding against.
    const auto before = notesOf().size();
    roll.applyNoteMenuChoice(target, 20, 0.0, {});
    roll.diagnosticRefresh();
    const auto after = notesOf();
    juce::String prefix;
    for (const auto& note : after)
        if (note.id != lead && note.id != target) prefix = note.id;
    NoteData made;
    auto madeIndex = std::size_t{};
    auto targetIndex = std::size_t{};
    auto found = false;
    for (std::size_t index = 0; index < after.size(); ++index)
    {
        if (after[index].id == prefix) { made = after[index]; madeIndex = index; found = true; }
        if (after[index].id == target) targetIndex = index;
    }
    const auto oneMoreNote = prefix.isNotEmpty() && after.size() == before + 1
        && found;
    // No length, on the same beat, with the target's pitch and lyric.
    const auto hasNoLength = oneMoreNote
        && std::abs(made.durationSeconds) < 1.0e-12;
    const auto sitsOnTheBeat = oneMoreNote
        && std::abs(made.startSeconds - beat) < 1.0e-12;
    const auto takesPitchAndLyric = oneMoreNote
        && std::abs(made.midiNote - 62.0f) < 1.0e-6f && made.label == "bb";
    // The note it leads into sings from its own beat now, keeping the
    // overlap its entry gives it -- 40 ms here.
    NoteData targetNow;
    for (const auto& note : after)
        if (note.id == target) targetNow = note;
    const auto targetPinnedToItsBeat = targetNow.utauPreutteranceOverrideEnabled
        && std::abs(targetNow.utauPreutteranceSeconds) < 1.0e-12
        && targetNow.utauOverlapOverrideEnabled
        && std::abs(targetNow.utauOverlapSeconds - 0.04) < 1.0e-9;
    // In front of it in the list, which at the same instant is the only
    // thing that says which of the two leads into the other.
    const auto inFrontOfIt = oneMoreNote && madeIndex < targetIndex;

    // The roll can be got at it: something to click, and a stretch to
    // draw.  Without that a lyric could never be typed into it.
    roll.diagnosticRefresh();
    auto width = 0.0;
    for (const auto& drawn : roll.diagnosticNotes())
        if (drawn.id == prefix) width = drawn.soundingEnd - drawn.soundingStart;
    const auto reachableInTheRoll = roll.diagnosticHasSoundingSpan(prefix)
        && width > 0.01;

    // What it sounds.  Its own lyric, since the point of it is a
    // syllable of its own in front of the next one.
    project.setNoteLabel(prefix, "aa");
    // Each note's lead-in handle belongs to that note.  Zoomed out far
    // enough that the two handles overlap, a press on each takes hold
    // of the one it is nearest -- the note behind never could be had.
    roll.setPixelsPerSecond(50.0f);
    roll.diagnosticRefresh();
    const auto handleX = [&roll](const juce::String& id)
    {
        return 58.0f + static_cast<float>(
            roll.diagnosticSoundingSpan(id).first) * 50.0f;
    };
    const auto handleY = roll.diagnosticYForMidi(62.0f);
    const auto handlesOverlapHere =
        std::abs(handleX(target) - handleX(prefix)) < 14.0f;
    const auto targetHandleIsItsOwn = roll.diagnosticConsonantHandleAt(
        { handleX(target), handleY }) == target;
    const auto prefixHandleIsItsOwn = roll.diagnosticConsonantHandleAt(
        { handleX(prefix), handleY }) == prefix;

    // A press at the seam that never moves is a click, not a drag, and
    // must leave the note behind exactly as it was.  The handle there
    // is that note's lead-in, and letting go of it committed whatever
    // the drag had got to -- releasing the pin, since a pinned lead-in
    // outranks the velocity -- which put the note back to its entry's
    // own timing.
    const auto pointerSource = juce::Desktop::getInstance().getMainMouseSource();
    const auto pointerEvent = [&](juce::Point<float> at, juce::Point<float> from,
                                  bool dragged)
    {
        return juce::MouseEvent(pointerSource, at,
            juce::ModifierKeys::leftButtonModifier,
            juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
            &roll, &roll, juce::Time::getCurrentTime(), from,
            juce::Time::getCurrentTime(), 1, dragged);
    };
    const auto targetStillPinned = [&]
    {
        for (const auto& note : notesOf())
            if (note.id == target)
                return note.utauPreutteranceOverrideEnabled
                    && std::abs(note.utauPreutteranceSeconds) < 1.0e-12;
        return false;
    };
    const juce::Point<float> seam { handleX(target), handleY };
    roll.mouseDown(pointerEvent(seam, seam, false));
    roll.mouseUp(pointerEvent(seam, seam, false));
    roll.diagnosticRefresh();
    const auto clickLeavesItAlone = targetStillPinned();
    // A hand that shakes a pixel or two on the way is still a click.
    const auto shaken = seam + juce::Point<float>(2.0f, 1.0f);
    roll.mouseDown(pointerEvent(seam, seam, false));
    roll.mouseDrag(pointerEvent(shaken, seam, true));
    roll.mouseUp(pointerEvent(shaken, seam, true));
    roll.diagnosticRefresh();
    const auto wobbleLeavesItAlone = targetStillPinned();
    const auto heard = [&](bool withPrefix)
    {
        AudioEngine engine;
        std::vector<juce::String> selection { lead, target };
        if (withPrefix) selection.push_back(prefix);
        engine.setUtauRenderNoteSelection(selection);
        engine.syncProject(project.snapshot());
        for (int spin = 0; spin < 600 && !engine.renderProgress(); ++spin)
            juce::Thread::sleep(5);
        for (int spin = 0; spin < 1200 && engine.renderProgress(); ++spin)
            juce::Thread::sleep(50);
        juce::Thread::sleep(200);
        auto output = work.getChildFile("out.wav");
        output.deleteFile();
        juce::String error;
        std::pair<double, double> span { -99.0, -99.0 };
        if (!engine.exportWav(output, error)) return span;
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        auto reader = std::unique_ptr<juce::AudioFormatReader>(
            formats.createReaderFor(output));
        if (reader == nullptr) return span;
        juce::AudioBuffer<float> buffer(
            static_cast<int>(reader->numChannels),
            static_cast<int>(reader->lengthInSamples));
        reader->read(&buffer, 0, buffer.getNumSamples(), 0, true, true);
        const auto outputRate = reader->sampleRate;
        reader.reset();
        output.deleteFile();
        auto firstAudible = -1;
        auto lastAudible = -1;
        for (int index = 0; index < buffer.getNumSamples(); ++index)
            if (std::abs(buffer.getSample(0, index)) > 1.0e-4f)
            {
                if (firstAudible < 0) firstAudible = index;
                lastAudible = index;
            }
        if (firstAudible < 0) return span;
        return std::pair<double, double> {
            firstAudible / outputRate, lastAudible / outputRate };
    };
    const auto withoutIt = heard(false);
    const auto withIt = heard(true);
    // The control: both ordinary notes are the silent entry, so
    // without this note the mix has nothing in it at all.
    const auto silentWithoutIt = withoutIt.first < -1.0;
    const auto itSounds = withIt.first > -1.0;
    // All of it is its lead-in, and it is heard right up to the beat
    // of the note it leads into: that note sings from its own beat
    // now, so the hand-over is there, crossed over its 40 ms overlap.
    const auto startsBeforeItsBeat = itSounds
        && withIt.first < beat - 0.01 && withIt.first > beat - 0.12;
    const auto heardUpToTheBeat = itSounds
        && std::abs(withIt.second - (beat + 0.04)) < 0.005;

    // Saved and reopened, and undone in one step.
    const auto saved = work.getChildFile("prefix.hjpx");
    juce::String saveError, loadError;
    const auto wrote = project.save(saved, saveError);
    ProjectModel reopened;
    auto survivesSaving = false;
    if (wrote && reopened.load(saved, loadError))
    {
        const auto reloaded = reopened.snapshot();
        for (const auto& track : reloaded.tracks)
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    if (note.id == prefix
                        && std::abs(note.durationSeconds) < 1.0e-12)
                        survivesSaving = true;
    }
    // Retyped, as it will be: the note behind becomes the vowel.
    // Still heard right up to the beat afterwards, or the first thing
    // anyone does after inserting one undoes it.
    project.setNoteLabel(target, "bb2");
    const auto afterRetyping = heard(true);
    NoteData retyped;
    for (const auto& note : notesOf())
        if (note.id == target) retyped = note;
    const auto survivesRetyping = afterRetyping.first > -1.0
        && std::abs(afterRetyping.second - (beat + 0.04)) < 0.005
        && retyped.utauPreutteranceOverrideEnabled
        && std::abs(retyped.utauPreutteranceSeconds) < 1.0e-12;

    // Dragged back out over the consonant by hand, the note behind
    // crosses it from there: 50 ms of lead-in against its 40 ms of
    // overlap ends the consonant 10 ms before the beat.
    project.setNoteUtauTimingOverrides(target, true, 0.05, 0.04);
    const auto draggedOut = heard(true);
    const auto crossesOnlyWhenDragged = draggedOut.first > -1.0
        && std::abs(draggedOut.second - (beat - 0.05 + 0.04)) < 0.005;

    project.undo();   // the drag
    project.undo();   // the retyped lyric
    project.undo();   // the lyric
    project.undo();   // the note, and the pin with it
    NoteData targetAfterUndo;
    for (const auto& note : notesOf())
        if (note.id == target) targetAfterUndo = note;
    const auto undoneInOneStep = notesOf().size() == before
        && !targetAfterUndo.utauPreutteranceOverrideEnabled;

    // And a real drag of that handle still moves the lead-in: a gate
    // for clicks is not a licence to make the handle do nothing.
    roll.applyNoteMenuChoice(target, 20, 0.0, {});
    roll.diagnosticRefresh();
    const juce::Point<float> seamAgain { handleX(target), handleY };
    const auto startBeforeDrag = roll.diagnosticSoundingSpan(target).first;
    const auto draggedTo = seamAgain + juce::Point<float>(-25.0f, 0.0f);
    roll.mouseDown(pointerEvent(seamAgain, seamAgain, false));
    roll.mouseDrag(pointerEvent(draggedTo, seamAgain, true));
    roll.mouseUp(pointerEvent(draggedTo, seamAgain, true));
    roll.diagnosticRefresh();
    const auto startAfterDrag = roll.diagnosticSoundingSpan(target).first;
    const auto realDragStillMoves = startAfterDrag < startBeforeDrag - 0.01;

    if (!keepFixture) work.deleteRecursively();
    const auto ok = mergeMatches && consonantMenus && velocitiesMatch && onTheUtauMenu && notOnThePlainMenu && greyAtTheVeryStart
        && refusedAtTheVeryStart && oneMoreNote && hasNoLength
        && sitsOnTheBeat && takesPitchAndLyric && targetPinnedToItsBeat
        && inFrontOfIt && reachableInTheRoll && handlesOverlapHere
        && targetHandleIsItsOwn && prefixHandleIsItsOwn && silentWithoutIt
        && itSounds && startsBeforeItsBeat && heardUpToTheBeat
        && crossesOnlyWhenDragged && survivesRetyping && survivesSaving
        && undoneInOneStep && clickLeavesItAlone && wobbleLeavesItAlone
        && realDragStillMoves;
    std::cout << "on_the_utau_menu=" << (onTheUtauMenu ? 1 : 0)
              << "|not_on_the_plain_menu=" << (notOnThePlainMenu ? 1 : 0)
              << "|grey_at_the_very_start=" << (greyAtTheVeryStart ? 1 : 0)
              << "|refused_at_the_very_start=" << (refusedAtTheVeryStart ? 1 : 0)
              << "|one_more_note=" << (oneMoreNote ? 1 : 0)
              << "|has_no_length=" << (hasNoLength ? 1 : 0)
              << "|sits_on_the_beat=" << (sitsOnTheBeat ? 1 : 0)
              << "|takes_pitch_and_lyric=" << (takesPitchAndLyric ? 1 : 0)
              << "|target_pinned_to_its_beat=" << (targetPinnedToItsBeat ? 1 : 0)
              << "|in_front_of_it=" << (inFrontOfIt ? 1 : 0)
              << "|reachable_in_the_roll=" << (reachableInTheRoll ? 1 : 0)
              << "|handles_overlap_here=" << (handlesOverlapHere ? 1 : 0)
              << "|target_handle_is_its_own=" << (targetHandleIsItsOwn ? 1 : 0)
              << "|prefix_handle_is_its_own=" << (prefixHandleIsItsOwn ? 1 : 0)
              << "|silent_without_it=" << (silentWithoutIt ? 1 : 0)
              << "|it_sounds=" << (itSounds ? 1 : 0)
              << "|starts_before_its_beat=" << (startsBeforeItsBeat ? 1 : 0)
              << "|heard_up_to_the_beat=" << (heardUpToTheBeat ? 1 : 0)
              << "|crosses_only_when_dragged=" << (crossesOnlyWhenDragged ? 1 : 0)
              << "|survives_retyping=" << (survivesRetyping ? 1 : 0)
              << "|click_leaves_it_alone=" << (clickLeavesItAlone ? 1 : 0)
              << "|wobble_leaves_it_alone=" << (wobbleLeavesItAlone ? 1 : 0)
              << "|real_drag_still_moves=" << (realDragStillMoves ? 1 : 0)
              << "|drag_moved_start=" << juce::String(startBeforeDrag, 4)
              << "->" << juce::String(startAfterDrag, 4)
              << "|survives_saving=" << (survivesSaving ? 1 : 0)
              << "|undone_in_one_step=" << (undoneInOneStep ? 1 : 0)
              << "|heard=" << juce::String(withIt.first, 4)
              << ".." << juce::String(withIt.second, 4)
              << "|dragged_out=" << juce::String(draggedOut.second, 4)
              << "|after_retyping=" << juce::String(afterRetyping.second, 4)
              << "|drawn_width=" << juce::String(width, 4)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandUtauOverlap(const juce::StringArray& arguments, Session&)
{
    // Overlap is the stretch the two notes sound through together.
    // The next note starts sounding a preutterance before its beat and
    // fades in over its overlap, so the note before it goes on
    // sounding until preutterance-minus-overlap after that beat --
    // past its own end whenever the overlap is the longer of the two.
    //
    // The fixture makes that measurable: the second note's sample is
    // all but silent, so anything still heard after its beat is the
    // first note's tail and nothing else.
    I18n strings;
    const auto work = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-ovl-" + juce::Uuid().toDashedString());
    // "bank" cannot be read as a note name; a uuid can, and the folder
    // a sample sits in is taken for its pitch.
    const auto folder = work.getChildFile("bank");
    folder.createDirectory();
    constexpr auto rate = 44100.0;
    const auto writeTone = [&](const juce::File& file, double seconds,
                               double hertz, float amplitude)
    {
        juce::AudioBuffer<float> buffer(1, static_cast<int>(rate * seconds));
        for (int index = 0; index < buffer.getNumSamples(); ++index)
        {
            const auto phase = 2.0 * juce::MathConstants<double>::pi * hertz
                * static_cast<double>(index) / rate;
            buffer.setSample(0, index, amplitude * std::sin(
                static_cast<float>(phase)));
        }
        juce::WavAudioFormat format;
        std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            format.createWriterFor(stream.get(), rate, 1, 16, {}, 0));
        if (writer != nullptr)
        {
            stream.release();
            writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
        }
    };
    writeTone(folder.getChildFile("tone.wav"), 2.0, 220.0, 0.5f);
    // Silent, so anything at all after its beat is the first note
    // and the fade can be read where it truly ends rather than where
    // it crosses a threshold chosen to clear this note's own level.
    writeTone(folder.getChildFile("quiet.wav"), 1.0, 220.0, 0.0f);
    folder.getChildFile("oto.ini").replaceWithText(
        "tone.wav=aa,0,100,1000,80,40\n"
        "quiet.wav=bb,0,100,0,80,40\n");
    backend::UtauRenderer::invalidateVoicebankCache();

    // Where the first note is last heard, as a time after the second
    // note's beat.  Negative means it stopped before that beat.  The
    // first note always runs 0..1.
    const auto tailEndsAt = [&](double secondBeat, double secondLength,
                                double preutterance, double overlap,
                                bool shaped = false, bool spliced = false,
                                bool fromOwnOto = false, int velocity = 100)
    {
        ProjectModel project;
        const auto clipId = project.addAudioFile(
            folder.getChildFile("tone.wav"), 2.0, 0.0, {});
        const auto trackId = project.snapshot().tracks.front().id;
        project.setTrackCompose(trackId, true);
        project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
        project.setTrackVoicebankDirectory(trackId, folder);
        const auto first = project.addNote(clipId, 0.0, 1.0, 60.0f);
        const auto second = project.addNote(clipId, secondBeat,
                                            secondLength, 60.0f);
        project.setNoteLabel(first, "aa");
        project.setNoteLabel(second, "bb");
        project.setNotesUtauConsonantVelocity({ second }, velocity);
        if (fromOwnOto)
        {
            // The same two numbers from the note's own oto instead of
            // its timing fields: quiet.wav's row with them changed.
            backend::UtauOtoOverride own;
            own.enabled = true;
            own.consonantMs = 100.0;
            own.preutteranceMs = preutterance * 1000.0;
            own.overlapMs = overlap * 1000.0;
            project.setNoteUtauOto(second, own);
        }
        else
        {
            project.setNoteUtauTimingOverrides(second, true, preutterance, overlap);
        }
        if (spliced) project.setNotesUtauSplice({ second }, true);
        if (shaped)
        {
            // The shape a note gets the moment a lyric is typed into
            // it, written through the same call the window makes.
            PianoRollComponent seeding(project, strings);
            seeding.setBounds(0, 0, 1400, 700);
            seeding.setPixelsPerSecond(200.0f);
            seeding.setFocusedTrack(trackId);
            seeding.setFocusedClip(clipId);
            seeding.diagnosticRefresh();
            seeding.ensureDefaultEnvelope(first);
            seeding.ensureDefaultEnvelope(second);
        }
        AudioEngine engine;
        if (arguments.size() >= 2)
            engine.setUtauResamplerFile(juce::File(arguments[1].unquoted()));
        engine.setUtauRenderNoteSelection({ first, second });
        engine.syncProject(project.snapshot());
        for (int spin = 0; spin < 600 && !engine.renderProgress(); ++spin)
            juce::Thread::sleep(5);
        for (int spin = 0; spin < 1200 && engine.renderProgress(); ++spin)
            juce::Thread::sleep(50);
        juce::Thread::sleep(200);
        auto output = work.getChildFile("out.wav");
        output.deleteFile();
        juce::String error;
        if (!engine.exportWav(output, error)) return -99.0;
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        auto reader = std::unique_ptr<juce::AudioFormatReader>(
            formats.createReaderFor(output));
        if (reader == nullptr) return -99.0;
        juce::AudioBuffer<float> buffer(
            static_cast<int>(reader->numChannels),
            static_cast<int>(reader->lengthInSamples));
        reader->read(&buffer, 0, buffer.getNumSamples(), 0, true, true);
        const auto outputRate = reader->sampleRate;
        reader.reset();
        output.deleteFile();
        // Three least-significant bits of the sixteen written, so
        // silence reads as silence and the fade is measured where the
        // mixer actually stops it.
        auto last = -1;
        for (int index = 0; index < buffer.getNumSamples(); ++index)
            if (std::abs(buffer.getSample(0, index)) > 1.0e-4f) last = index;
        if (last < 0) return -99.0;
        return static_cast<double>(last) / outputRate - secondBeat;
    };

    // Within half a cycle of the tone throughout: the last sample
    // over the floor is the last peak, not the last instant.
    constexpr auto slack = 0.01;

    // Overlap longer than the preutterance: the tail reaches past the
    // beat by the difference.
    const auto reachIn = tailEndsAt(1.0, 0.5, 0.03, 0.20);
    const auto wantedReachIn = 0.20 - 0.03;
    const auto reachesIntoTheNextNote =
        std::abs(reachIn - wantedReachIn) < slack;
    // Overlap shorter than the preutterance: it stops before the beat.
    const auto stopShort = tailEndsAt(1.0, 0.5, 0.20, 0.03);
    const auto wantedStopShort = 0.03 - 0.20;
    const auto stopsShortWhenOverlapIsSmall =
        std::abs(stopShort - wantedStopShort) < slack;
    // And the number does something: a larger overlap has to move the
    // tail, which is the whole of the complaint.
    const auto movesWithTheNumber = reachIn > stopShort + 0.1;

    // A preutterance of zero, which is ordinary: the next note starts
    // sounding exactly on its beat, which is exactly where this one
    // ends.  The two are still contiguous and the overlap still says
    // they cross -- "starts before this one ends" is not the question.
    const auto noLeadIn = tailEndsAt(1.0, 0.5, 0.0, 0.09);
    const auto wantedNoLeadIn = 0.09;
    const auto crossesWithNoLeadIn =
        std::abs(noLeadIn - wantedNoLeadIn) < slack;

    // And with the shape a note carries the moment a lyric is typed
    // into it.  An envelope holds its last gain past its last point,
    // and that gain is silence, so an envelope pinned to the note's
    // own end silences the tail however long the note was rendered --
    // which is every note anyone has actually sung.
    const auto shapedTail = tailEndsAt(1.0, 0.5, 0.0, 0.09, true);
    const auto shapedTailSurvives =
        std::abs(shapedTail - wantedNoLeadIn) < slack;

    // Spliced.  A splice changes the shape of the crossfade -- a
    // quarter-sine pair, so the join holds its loudness where two
    // straight ramps sag -- and nothing else about it.  It is the same
    // seam, in the same place, for the same length: an overlap longer
    // than the lead-in carries the tail past the beat here too.
    // Bare, the seam is the overlap exactly, as it is unspliced.
    const auto splicedBare = tailEndsAt(1.0, 0.5, 0.03, 0.20, false, true);
    // And with the shape a lyric writes.  This one dies away a little
    // sooner than the fade's own zero: a quarter-sine falls away
    // faster near the end than a straight ramp, and the note's closing
    // ramp is falling at the same time, so the last sample still large
    // enough to write into a 16-bit file comes a few milliseconds
    // early.  It has to be most of the way there, not to the sample.
    const auto splicedTail = tailEndsAt(1.0, 0.5, 0.03, 0.20, true, true);
    const auto spliceCarriesTheTail =
        std::abs(splicedBare - wantedReachIn) < slack
        && splicedTail > wantedReachIn * 0.85
        && splicedTail < wantedReachIn + slack;

    // The next note's lead-in and overlap from its own oto, which is
    // where 单独OTO编辑 puts them rather than in its timing fields.  The
    // tail rendered under the seam has to reach just as far.
    const auto ownOtoTail = tailEndsAt(1.0, 0.5, 0.03, 0.20, false, false, true);
    const auto ownOtoCarriesTheTail =
        std::abs(ownOtoTail - wantedReachIn) < slack;

    // A rest between them: the next note starts sounding after this
    // one has finished, nothing crosses, and the note must not go on
    // ringing into the gap.  It ends at its own end, bar the short
    // fade every unjoined note closes with.
    const auto acrossAGap = tailEndsAt(1.3, 0.5, 0.05, 0.20);
    // Every note is rendered 20 ms past its end and closes with a
    // short fade inside that, so its last sound is at 1.020.
    const auto wantedAcrossAGap = 1.0 + 0.020 - 1.3;
    const auto silentAcrossAGap =
        std::abs(acrossAGap - wantedAcrossAGap) < slack;

    // An overlap typed longer than the note it belongs to stops at
    // that note's end; past there the note after it owns the seam.
    const auto outsized = tailEndsAt(1.0, 0.1, 0.03, 2.0);
    const auto wantedOutsized = 0.1;
    const auto heldToTheNextNote =
        std::abs(outsized - wantedOutsized) < slack;

    // And the roll draws it there.  What is heard and what is drawn
    // have to agree about where a note stops: the same clamp was in
    // both, so the line on screen ended at the bar line too.
    // The drawn envelope's last point, so the shape on screen and the
    // shape the mixer applies end in the same place.  Asked for by the
    // caller that wants it, rather than left over from whichever
    // measurement ran last.
    const auto drawnEndFor = [&](double preutterance, double overlap,
                                 bool spliced = false,
                                 std::vector<AmplitudeEnvelopePoint>* shape
                                     = nullptr)
    {
        ProjectModel shown;
        const auto shownClip = shown.addAudioFile(
            folder.getChildFile("tone.wav"), 2.0, 0.0, {});
        const auto shownTrack = shown.snapshot().tracks.front().id;
        shown.setTrackCompose(shownTrack, true);
        shown.setTrackPitchAlgorithm(shownTrack, PitchAlgorithm::utau);
        shown.setTrackVoicebankDirectory(shownTrack, folder);
        const auto shownFirst = shown.addNote(shownClip, 0.0, 1.0, 60.0f);
        const auto shownSecond = shown.addNote(shownClip, 1.0, 0.5, 60.0f);
        shown.setNoteLabel(shownFirst, "aa");
        shown.setNoteLabel(shownSecond, "bb");
        shown.setNoteUtauTimingOverrides(shownSecond, true,
                                         preutterance, overlap);
        if (spliced) shown.setNotesUtauSplice({ shownSecond }, true);
        PianoRollComponent roll(shown, strings);
        roll.setBounds(0, 0, 1400, 700);
        roll.setPixelsPerSecond(200.0f);
        roll.setFocusedTrack(shownTrack);
        roll.setFocusedClip(shownClip);
        roll.ensureDefaultEnvelope(shownFirst);
        roll.ensureDefaultEnvelope(shownSecond);
        roll.diagnosticRefresh();
        if (shape != nullptr)
            *shape = roll.diagnosticDrawnEnvelope(shownFirst);
        return roll.diagnosticSoundingSpan(shownFirst).second;
    };
    const auto drawnEnd = drawnEndFor(0.03, 0.20);
    // The case with no lead-in as well: it is the one the drawing and
    // the mixer both used to leave out.
    std::vector<AmplitudeEnvelopePoint> drawnEnvelope;
    const auto drawnBare = drawnEndFor(0.0, 0.09, false, &drawnEnvelope);
    // And a spliced seam is drawn in the same place as any other,
    // since that is now where it is mixed.
    const auto drawnSpliced = drawnEndFor(0.03, 0.20, true);
    const auto drawnFollowsTheOverlap =
        std::abs(drawnEnd - (1.0 + wantedReachIn)) < 0.001
        && std::abs(drawnBare - (1.0 + wantedNoLeadIn)) < 0.001
        && std::abs(drawnSpliced - (1.0 + wantedReachIn)) < 0.001;
    // The bare seam's own envelope, asked for above.
    const auto envelopeEnd = drawnEnvelope.empty()
        ? -99.0 : drawnEnvelope.back().timeSeconds;
    // Envelope times run from the note's own start, and the note is
    // a second long, so its sounding end is 1 + the tail.
    const auto shapeEndsWhereTheSoundDoes =
        std::abs(envelopeEnd - (1.0 + wantedNoLeadIn)) < 0.001;

    constexpr int fast = 263;
    const auto scale = backend::consonantVelocityScale(fast);
    const auto fastTail = tailEndsAt(1.0, 0.5, .08, .04, false, false, true, fast);
    const auto fastGap = tailEndsAt(1.0, 0.5, .08, -.04, false, false, true, fast);
    const auto pinnedTail = tailEndsAt(1.0, 0.5, .08, .04, false, false, false, fast);
    const auto display = backend::UtauRenderer::sampleTiming(folder, "bb", 60, fast, false, false);
    const bool velocityJoins = display && std::abs(display->overlapSeconds - .04 * scale) < 1.e-6
        && std::abs(fastTail + .04 * scale) < slack
        && std::abs(fastGap + .12 * scale) < slack
        && std::abs(pinnedTail + .04) < slack;
    work.deleteRecursively();
    const auto ok = reachesIntoTheNextNote && stopsShortWhenOverlapIsSmall
        && movesWithTheNumber && crossesWithNoLeadIn && shapedTailSurvives
        && spliceCarriesTheTail && silentAcrossAGap && heldToTheNextNote
        && drawnFollowsTheOverlap && shapeEndsWhereTheSoundDoes
        && ownOtoCarriesTheTail && velocityJoins;
    const auto report = [](double got, double want)
    {
        return juce::String(got, 4) + " (want " + juce::String(want, 4) + ")";
    };
    std::cout << "reaches_into_the_next_note=" << (reachesIntoTheNextNote ? 1 : 0)
              << "|stops_short_when_overlap_is_small="
              << (stopsShortWhenOverlapIsSmall ? 1 : 0)
              << "|moves_with_the_number=" << (movesWithTheNumber ? 1 : 0)
              << "|crosses_with_no_lead_in=" << (crossesWithNoLeadIn ? 1 : 0)
              << "|shaped_tail_survives=" << (shapedTailSurvives ? 1 : 0)
              << "|splice_carries_the_tail=" << (spliceCarriesTheTail ? 1 : 0)
              << "|own_oto_carries_the_tail=" << (ownOtoCarriesTheTail ? 1 : 0)
              << "|own_oto_tail=" << juce::String(ownOtoTail, 4)
              << "|velocity_joins=" << (velocityJoins ? 1 : 0)
              << "|fast_tail=" << report(fastTail, -.04 * scale)
              << "|fast_gap=" << report(fastGap, -.12 * scale)
              << "|pinned_tail=" << report(pinnedTail, -.04)
              << "|silent_across_a_gap=" << (silentAcrossAGap ? 1 : 0)
              << "|held_to_the_next_note=" << (heldToTheNextNote ? 1 : 0)
              << "|drawn_follows_the_overlap=" << (drawnFollowsTheOverlap ? 1 : 0)
              << "|drawn_end=" << report(drawnEnd, 1.0 + wantedReachIn)
              << "|drawn_bare=" << report(drawnBare, 1.0 + wantedNoLeadIn)
              << "|drawn_spliced=" << report(drawnSpliced, 1.0 + wantedReachIn)
              << "|shape_ends_where_the_sound_does="
              << (shapeEndsWhereTheSoundDoes ? 1 : 0)
              << "|envelope_end=" << report(envelopeEnd, 1.0 + wantedNoLeadIn)
              << "|reach_in=" << report(reachIn, wantedReachIn)
              << "|stop_short=" << report(stopShort, wantedStopShort)
              << "|no_lead_in=" << report(noLeadIn, wantedNoLeadIn)
              << "|shaped=" << report(shapedTail, wantedNoLeadIn)
              << "|spliced_bare=" << report(splicedBare, wantedReachIn)
              << "|spliced=" << report(splicedTail, wantedReachIn)
              << "|gap=" << report(acrossAGap, wantedAcrossAGap)
              << "|outsized=" << report(outsized, wantedOutsized)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandNoteStp(const juce::StringArray&, Session&)
{
    // STP moves the whole oto entry along the recording before a note
    // of it is read: the same lengths, a different piece of audio.
    // The only way to see that is to listen to what came out, so the
    // fixture is a recording whose two halves do not sound alike.
    I18n strings;
    const auto work = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-stp-" + juce::Uuid().toDashedString());
    // The folder a sample sits in is read as its pitch when the name
    // looks like one, and a uuid is full of letter-digit pairs that
    // do: the source pitch, and with it the whole render, changed from
    // run to run.  "bank" cannot be read as a note.
    const auto folder = work.getChildFile("bank");
    folder.createDirectory();
    const auto wav = folder.getChildFile("tone.wav");
    constexpr auto rate = 44100.0;
    constexpr auto lowHz = 220.0;
    constexpr auto highHz = 880.0;
    {
        juce::AudioBuffer<float> buffer(1, static_cast<int>(rate * 2.0));
        for (int index = 0; index < buffer.getNumSamples(); ++index)
        {
            const auto time = static_cast<double>(index) / rate;
            // Two seconds: a low tone, then a high one.  Which of them
            // comes out says which part of the file was read.
            const auto hertz = time < 1.0 ? lowHz : highHz;
            const auto phase = 2.0 * juce::MathConstants<double>::pi * hertz
                * (time < 1.0 ? time : time - 1.0);
            buffer.setSample(0, index, 0.5f * std::sin(static_cast<float>(phase)));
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
    // The entry describes the first half second, which is all inside
    // the low tone.  cutoff counts back from the end of the file.
    folder.getChildFile("oto.ini").replaceWithText(
        "tone.wav=aa,0,100,1500,80,40\n");
    backend::UtauRenderer::invalidateVoicebankCache();

    ProjectModel project;
    const auto clipId = project.addAudioFile(wav, 2.0, 0.0, {});
    const auto trackId = project.snapshot().tracks.front().id;
    project.setTrackCompose(trackId, true);
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
    project.setTrackVoicebankDirectory(trackId, folder);
    const auto noteId = project.addNote(clipId, 0.5, 0.5, 60.0f);
    project.setNoteLabel(noteId, "aa");

    // The menu is where this is reached from, and only on a UTAU
    // track: off one there is no oto entry to move.
    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1200, 600);
    roll.setFocusedTrack(trackId);
    roll.setFocusedClip(clipId);
    roll.diagnosticRefresh();
    const auto utauIds = roll.diagnosticNoteMenuIds(noteId);
    const auto inTheUtauMenu = std::find(utauIds.begin(), utauIds.end(), 19)
        != utauIds.end();
    const auto plainIds = PianoRollComponent::noteMenuItemsFor(false);
    const auto notInThePlainMenu =
        std::find(plainIds.begin(), plainIds.end(), 19) == plainIds.end();

    // What came out, rendered through the engine so the whole chain is
    // walked: the note's field, the spec the engine builds, the entry
    // the renderer shifts, the audio.
    // One engine for all four, as the running application has: an
    // engine that has already rendered this clip will hand back what
    // it rendered unless the note's key says the note has changed, so
    // a fresh engine each time would never put that to the test.
    AudioEngine engine;
    // UTAU rendering is selection-driven: with nothing selected no
    // note is scheduled and the mix comes out silent.
    engine.setUtauRenderNoteSelection({ noteId });
    // Whether each change actually put the engine to work.  A clip
    // already rendered is handed back untouched unless the note's key
    // says the note has changed, so this is the difference between a
    // new STP being heard and being quietly ignored.
    auto everyChangeRerendered = true;
    const auto renderedHz = [&](double stpMilliseconds)
    {
        project.setNotesUtauStp({ noteId }, stpMilliseconds / 1000.0);
        engine.syncProject(project.snapshot());
        // Polled tightly, because a short render can be over before a
        // lazy poll notices it started.
        auto started = false;
        for (int spin = 0; spin < 600 && !started; ++spin)
        {
            started = engine.renderProgress().has_value();
            if (!started) juce::Thread::sleep(5);
        }
        if (!started) everyChangeRerendered = false;
        for (int spin = 0; spin < 1200 && engine.renderProgress(); ++spin)
            juce::Thread::sleep(50);
        juce::Thread::sleep(200);
        auto output = folder.getChildFile("out.wav");
        output.deleteFile();
        juce::String error;
        if (!engine.exportWav(output, error)) return -1.0;
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        auto reader = std::unique_ptr<juce::AudioFormatReader>(
            formats.createReaderFor(output));
        if (reader == nullptr) return -1.0;
        juce::AudioBuffer<float> buffer(
            static_cast<int>(reader->numChannels),
            static_cast<int>(reader->lengthInSamples));
        reader->read(&buffer, 0, buffer.getNumSamples(), 0, true, true);
        const auto outputRate = reader->sampleRate;
        reader.reset();
        output.deleteFile();
        // The loudest tenth of a second, and how often it crosses
        // zero: a tone crosses twice a cycle, so that is its pitch.
        const auto window = static_cast<int>(outputRate * 0.1);
        if (buffer.getNumSamples() <= window) return -1.0;
        auto bestStart = 0;
        auto bestEnergy = -1.0;
        for (int start = 0; start + window < buffer.getNumSamples();
             start += window / 4)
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
        // The period of that window, by autocorrelation: a zero-crossing
        // count reads whatever the render leaves on top of the tone,
        // and read 70 Hz off a 220 Hz one.
        std::vector<double> block(static_cast<std::size_t>(window));
        auto mean = 0.0;
        for (int index = 0; index < window; ++index)
            mean += buffer.getSample(0, bestStart + index);
        mean /= static_cast<double>(window);
        for (int index = 0; index < window; ++index)
            block[static_cast<std::size_t>(index)] =
                buffer.getSample(0, bestStart + index) - mean;
        const auto shortest = static_cast<int>(outputRate / 1200.0);
        const auto longest = std::min(window / 2,
            static_cast<int>(outputRate / 100.0));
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
        // The shortest lag that correlates about as well as the best
        // one.  Every multiple of a period correlates just as highly,
        // so taking the largest reads the tone an octave or two low.
        if (bestScore <= 0.0) return 0.0;
        for (std::size_t index = 0; index < scores.size(); ++index)
            if (scores[index] >= bestScore * 0.9)
                return outputRate / static_cast<double>(shortest
                    + static_cast<int>(index));
        return 0.0;
    };

    const auto near = [](double value, double wanted)
    {
        return value > wanted * 0.85 && value < wanted * 1.15;
    };
    const auto plainHz = renderedHz(0.0);
    const auto readsTheLowTone = near(plainHz, lowHz);
    // Far enough along to land in the high half.
    const auto shiftedHz = renderedHz(1200.0);
    const auto stpMovesTheAudio = near(shiftedHz, highHz);
    // Backwards from there, to the start of the file again.
    const auto backHz = renderedHz(-5000.0);
    const auto negativeGoesBack = near(backHz, lowHz);
    // And it cannot be pushed off the end: the furthest it goes is the
    // last half second the entry still fits in, which is high.
    const auto farHz = renderedHz(1'000'000.0);
    const auto heldInsideTheFile = near(farHz, highHz);

    // Saved and reopened, or it would be gone next session.
    project.setNotesUtauStp({ noteId }, 0.0375);
    const auto saved = folder.getChildFile("stp.hjpx");
    juce::String saveError;
    const auto wrote = project.save(saved, saveError);
    ProjectModel reopened;
    juce::String loadError;
    const auto read = wrote && reopened.load(saved, loadError);
    auto survivesSaving = false;
    if (read)
        for (const auto& track : reopened.snapshot().tracks)
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    if (std::abs(note.utauStpSeconds - 0.0375) < 1.0e-9)
                        survivesSaving = true;

    // One undoable step, and it goes back to what it was.
    project.setNotesUtauStp({ noteId }, 0.2);
    project.undo();
    auto undoneInOneStep = false;
    for (const auto& track : project.snapshot().tracks)
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
                if (note.id == noteId)
                    undoneInOneStep =
                        std::abs(note.utauStpSeconds - 0.0375) < 1.0e-9;

    work.deleteRecursively();
    const auto ok = inTheUtauMenu && notInThePlainMenu && readsTheLowTone
        && stpMovesTheAudio && negativeGoesBack && heldInsideTheFile
        && everyChangeRerendered && survivesSaving && undoneInOneStep;
    std::cout << "in_the_utau_menu=" << (inTheUtauMenu ? 1 : 0)
              << "|not_in_the_plain_menu=" << (notInThePlainMenu ? 1 : 0)
              << "|reads_the_low_tone=" << (readsTheLowTone ? 1 : 0)
              << "|stp_moves_the_audio=" << (stpMovesTheAudio ? 1 : 0)
              << "|negative_goes_back=" << (negativeGoesBack ? 1 : 0)
              << "|held_inside_the_file=" << (heldInsideTheFile ? 1 : 0)
              << "|every_change_rerendered=" << (everyChangeRerendered ? 1 : 0)
              << "|survives_saving=" << (survivesSaving ? 1 : 0)
              << "|undone_in_one_step=" << (undoneInOneStep ? 1 : 0)
              << "|hz=" << juce::String(plainHz, 1)
              << "/" << juce::String(shiftedHz, 1)
              << "/" << juce::String(backHz, 1)
              << "/" << juce::String(farHz, 1)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandConsonantEdge(const juce::StringArray& arguments, Session&)
{
    // The consonant ends where the note starts, whatever the consonant
    // velocity: velocity decides where it begins, never where it ends.
    // Measured on the boundary the roll actually draws.
    I18n edgeStrings;
    ProjectModel edgeProject;
    juce::String edgeError;
    if (!edgeProject.load(juce::File(arguments[1].unquoted()), edgeError))
    {
        std::cout << "loaded=0|error=" << edgeError << std::endl;
        completeCommand(3);
        return;
    }
    const auto trackId = edgeProject.snapshot().tracks.front().id;
    edgeProject.setTrackUtauMode(trackId, UtauMode::jie);
    PianoRollComponent edgeRoll(edgeProject, edgeStrings);
    edgeRoll.setBounds(0, 0, 1600, 900);
    edgeRoll.resized();
    constexpr std::size_t probe = 2;
    const auto noteId = edgeProject.snapshot()
        .tracks.front().clips.front().notes[probe].id;
    const auto noteStart = edgeProject.snapshot()
        .tracks.front().clips.front().notes[probe].startSeconds;
    auto worst = 0.0;
    auto measured = 0;
    for (const auto velocity : { 20, 50, 100, 150, 200, 300 })
    {
        edgeProject.setNotesUtauConsonantVelocity({ noteId }, velocity);
        edgeRoll.diagnosticRefresh();
        const auto edges = edgeRoll.diagnosticRegionEdges(probe);
        if (edges[0] < 0.0) continue;
        const auto& note = edgeRoll.diagnosticNotes()[probe];
        ++measured;
        worst = std::max(worst, std::abs(edges[0] - note.start));
        std::cout << "  v" << velocity
                  << " sounding=" << juce::String(note.soundingStart, 4)
                  << " consonant_ends=" << juce::String(edges[0], 4)
                  << " note_starts=" << juce::String(note.start, 4)
                  << " off_by=" << juce::String(edges[0] - note.start, 4)
                  << std::endl;
    }
    edgeProject.setNotesUtauConsonantVelocity(
        { noteId }, inheritedUtauConsonantVelocity);
    edgeRoll.diagnosticRefresh();

    // And while the handle is being dragged, which is where it went
    // wrong: the block follows the drag at once, so the boundaries
    // inside it have to as well.  Lengthening is the worse direction,
    // so both are tried.
    auto worstDragging = 0.0;
    auto dragged = 0;
    const auto settled = edgeRoll.diagnosticNotes()[probe];
    const auto settledLeadIn = settled.start - settled.soundingStart;
    for (const auto factor : { 0.4, 0.7, 1.0, 1.6, 2.5 })
    {
        edgeRoll.diagnosticBeginConsonantDrag(noteId, settledLeadIn * factor);
        const auto edges = edgeRoll.diagnosticRegionEdges(probe);
        if (edges[0] < 0.0) continue;
        ++dragged;
        worstDragging = std::max(worstDragging,
                                 std::abs(edges[0] - settled.start));
        std::cout << "  dragging to " << juce::String(settledLeadIn * factor, 4)
                  << " consonant_ends=" << juce::String(edges[0], 4)
                  << " off_by=" << juce::String(edges[0] - settled.start, 4)
                  << std::endl;
    }

    // And when the note is made longer or shorter: the consonant
    // takes no part in that, so neither its length nor where it ends
    // may move.
    const auto noteDuration = edgeProject.snapshot()
        .tracks.front().clips.front().notes[probe].durationSeconds;
    auto worstLength = 0.0;
    auto worstEndByLength = 0.0;
    auto lengths = 0;
    auto firstOnset = -1.0;
    for (const auto factor : { 0.5, 1.0, 2.0, 4.0 })
    {
        edgeProject.resizeNote(noteId, edgeProject.snapshot()
            .tracks.front().clips.front().notes[probe].startSeconds,
            noteDuration * factor);
        edgeRoll.diagnosticRefresh();
        const auto edges = edgeRoll.diagnosticRegionEdges(probe);
        if (edges[0] < 0.0) continue;
        const auto& note = edgeRoll.diagnosticNotes()[probe];
        const auto onset = edges[0] - note.soundingStart;
        if (firstOnset < 0.0) firstOnset = onset;
        ++lengths;
        worstLength = std::max(worstLength, std::abs(onset - firstOnset));
        worstEndByLength = std::max(worstEndByLength,
                                    std::abs(edges[0] - note.start));
        std::cout << "  note x" << factor
                  << " onset=" << juce::String(onset, 4)
                  << " ends=" << juce::String(edges[0], 4)
                  << " note_starts=" << juce::String(note.start, 4)
                  << " off_by=" << juce::String(edges[0] - note.start, 4)
                  << std::endl;
    }
    edgeProject.resizeNote(noteId, edgeProject.snapshot()
        .tracks.front().clips.front().notes[probe].startSeconds, noteDuration);

    // And while the note is being resized, before anything is
    // settled: the block follows the drag, so the consonant inside it
    // has to stay the length it was and keep ending on the note start.
    const auto noteStartLocal = edgeProject.snapshot()
        .tracks.front().clips.front().notes[probe].startSeconds;
    auto worstResizing = 0.0;
    auto resizes = 0;
    auto firstResizeOnset = -1.0;
    for (const auto factor : { 0.5, 1.0, 2.0, 4.0 })
    {
        edgeRoll.diagnosticBeginResizeDrag(noteId, noteStartLocal,
                                           noteDuration * factor);
        const auto edges = edgeRoll.diagnosticRegionEdges(probe);
        if (edges[0] < 0.0) continue;
        const auto& note = edgeRoll.diagnosticNotes()[probe];
        const auto onset = edges[0] - (note.start - settledLeadIn);
        if (firstResizeOnset < 0.0) firstResizeOnset = onset;
        ++resizes;
        worstResizing = std::max(worstResizing,
                                 std::abs(onset - firstResizeOnset));
        worstResizing = std::max(worstResizing,
                                 std::abs(edges[0] - note.start));
        std::cout << "  resizing x" << factor
                  << " onset=" << juce::String(onset, 4)
                  << " ends=" << juce::String(edges[0], 4)
                  << " off_by=" << juce::String(edges[0] - note.start, 4)
                  << std::endl;
    }

    const auto ends = measured >= 5 && worst < 1.0e-6;
    const auto holdsWhileDragging = dragged >= 4 && worstDragging < 1.0e-6;
    const auto holdsWhileResizeDrag = resizes >= 3 && worstResizing < 1.0e-6;
    const auto holdsWhileResizing = lengths >= 3 && worstLength < 1.0e-6
        && worstEndByLength < 1.0e-6;
    std::cout << "note_start=" << juce::String(noteStart, 4)
              << "|velocities_measured=" << measured
              << "|worst_off_by=" << juce::String(worst, 5)
              << "|drags_measured=" << dragged
              << "|worst_off_by_dragging=" << juce::String(worstDragging, 5)
              << "|ends_at_the_note=" << (ends ? 1 : 0)
              << "|holds_while_dragging=" << (holdsWhileDragging ? 1 : 0)
              << "|lengths_measured=" << lengths
              << "|worst_onset_change=" << juce::String(worstLength, 5)
              << "|holds_while_resizing=" << (holdsWhileResizing ? 1 : 0)
              << "|resize_drags_measured=" << resizes
              << "|holds_during_resize_drag=" << (holdsWhileResizeDrag ? 1 : 0)
              << std::endl;
    completeCommand(
        ends && holdsWhileDragging && holdsWhileResizing
            && holdsWhileResizeDrag ? 0 : 4);
}

static void commandConsonantReset(const juce::StringArray& arguments, Session&)
{
    // The reset brings a stranded consonant back to the front of the
    // note.  That is all it may do: the velocity is a setting, and the
    // two movable lines are somebody's work on the vowel.  It used to
    // throw the split away with the pin, which lost that work.
    I18n resetStrings;
    ProjectModel resetProject;
    juce::String resetError;
    if (!resetProject.load(juce::File(arguments[1].unquoted()), resetError))
    {
        std::cout << "loaded=0|error=" << resetError << std::endl;
        completeCommand(3);
        return;
    }
    // The four regions have to be on, or there are no boundaries to
    // watch and this would pass without measuring anything.
    resetProject.setTrackUtauMode(
        resetProject.snapshot().tracks.front().id, UtauMode::jie);
    PianoRollComponent resetRoll(resetProject, resetStrings);
    resetRoll.setBounds(0, 0, 1600, 900);
    resetRoll.resized();
    constexpr std::size_t probe = 2;
    const auto noteId = resetProject.snapshot()
        .tracks.front().clips.front().notes[probe].id;
    const auto stateOf = [&]
    {
        const auto note = resetProject.snapshot()
            .tracks.front().clips.front().notes[probe];
        return std::make_tuple(note.utauPreutteranceOverrideEnabled,
                               note.utauConsonantVelocity,
                               note.utauJieSplitSet);
    };
    const auto leadIn = [&]
    {
        resetRoll.diagnosticRefresh();
        const auto& note = resetRoll.diagnosticNotes()[probe];
        return note.start - note.soundingStart;
    };

    const auto voicebankLeadIn = leadIn();
    // What the voicebank gives at the velocity used below.  The reset
    // does not touch the velocity -- that is a setting, chosen on
    // purpose -- so this, not the velocity-100 lead-in, is where the
    // consonant belongs afterwards.
    constexpr auto chosenVelocity = 30;
    const auto trackData = resetProject.snapshot().tracks.front();
    const auto noteLabel = trackData.clips.front().notes[probe].label;
    const auto noteMidi = trackData.clips.front().notes[probe].midiNote;
    const auto atChosen = backend::UtauRenderer::sampleTiming(
        trackData.voicebankDirectory, noteLabel, noteMidi, chosenVelocity,
        utauModeUsesRegions(trackData.utauMode));
    const auto expected = atChosen ? atChosen->preutteranceSeconds : -1.0;
    // Put the consonant somewhere unusable, the way a stray drag does.
    resetProject.setNoteUtauTimingOverrides(noteId, true, 0.40, 0.05);
    resetProject.setNotesUtauConsonantVelocity({ noteId }, chosenVelocity);
    resetProject.setNotesUtauJieSplit({ noteId }, 0.4, 0.6, 0.8);
    const auto [pinnedBefore, velocityBefore, splitBefore] = stateOf();
    const auto strandedLeadIn = leadIn();
    const auto edgesBefore = resetRoll.diagnosticRegionEdges(probe);

    resetRoll.resetConsonant(noteId);
    const auto [pinnedAfter, velocityAfter, splitAfter] = stateOf();
    const auto restoredLeadIn = leadIn();
    const auto edgesAfter = resetRoll.diagnosticRegionEdges(probe);
    const auto noteStart = resetRoll.diagnosticNotes()[probe].start;

    const auto wasStranded = pinnedBefore && splitBefore
        && velocityBefore == chosenVelocity
        && std::abs(strandedLeadIn - voicebankLeadIn) > 0.01;
    const auto pinUndone = !pinnedAfter;
    // The velocity is a setting and survives, and so does the split.
    const auto keptTheVelocity = velocityAfter == chosenVelocity;
    const auto keptTheSplit = splitAfter;
    // The two movable lines have to be where they were, to the
    // millisecond -- the span they are measured against moved under
    // them when the lead-in came back.
    const auto movedSecond = std::abs(edgesAfter[1] - edgesBefore[1]);
    const auto movedThird = std::abs(edgesAfter[2] - edgesBefore[2]);
    const auto linesHeld = edgesBefore[1] > 0.0 && edgesBefore[2] > 0.0
        && movedSecond < 1.0e-6 && movedThird < 1.0e-6;
    // And the consonant now ends on the note's own start.
    const auto atTheNoteFront = std::abs(edgesAfter[0] - noteStart) < 1.0e-6;
    const auto backWhereItBelongs = expected > 0.0
        && std::abs(restoredLeadIn - expected) < 1.0e-9;
    std::cout << "voicebank_lead_in=" << juce::String(voicebankLeadIn, 4)
              << "|at_chosen_velocity=" << juce::String(expected, 4)
              << "|stranded_lead_in=" << juce::String(strandedLeadIn, 4)
              << "|restored_lead_in=" << juce::String(restoredLeadIn, 4)
              << "|velocity=" << velocityBefore << "->" << velocityAfter
              << "|vowel_lines_moved_by=" << juce::String(movedSecond, 6)
              << "," << juce::String(movedThird, 6)
              << "|was_stranded=" << (wasStranded ? 1 : 0)
              << "|pin_undone=" << (pinUndone ? 1 : 0)
              << "|velocity_kept=" << (keptTheVelocity ? 1 : 0)
              << "|split_kept=" << (keptTheSplit ? 1 : 0)
              << "|vowel_lines_held=" << (linesHeld ? 1 : 0)
              << "|consonant_at_the_note_front=" << (atTheNoteFront ? 1 : 0)
              << "|back_where_it_belongs=" << (backWhereItBelongs ? 1 : 0)
              << std::endl;
    completeCommand(
        wasStranded && pinUndone && keptTheVelocity && keptTheSplit
            && linesHeld && atTheNoteFront && backWhereItBelongs ? 0 : 4);
}

static void commandUtauVoicebank(const juce::StringArray& arguments, Session&)
{
    backend::UtauRenderRequest request;
    request.voicebankDirectory = juce::File(arguments[1].unquoted());
    if (arguments.size() >= 3)
        request.resamplerExecutable = juce::File(arguments[2].unquoted());
    const auto alias = arguments.size() >= 4 ? arguments[3].unquoted() : juce::String("a");
    request.targetDurationSeconds = 1.0;
    request.bpm = 120.0;
    request.notes = { { alias, {}, 0.08, 0.75, 60.0f, 1.0f } };
    if (arguments.size() >= 5)
    {
        request.notes.front().durationSeconds = 0.36;
        request.notes.push_back({ arguments[4].unquoted(), {},
            0.44, 0.42, 62.0f, 1.0f });
    }
    const auto consonantVelocity = arguments.size() >= 6
        ? arguments[5].getIntValue() : 100;
    const auto globalFlags = arguments.size() >= 7
        ? arguments[6].unquoted() : juce::String{};
    const auto preutteranceMs = arguments.size() >= 8
        ? std::optional<double>(arguments[7].getDoubleValue()) : std::nullopt;
    const auto overlapMs = arguments.size() >= 9
        ? std::optional<double>(arguments[8].getDoubleValue()) : std::nullopt;
    for (auto& note : request.notes)
    {
        note.consonantVelocity = consonantVelocity;
        note.flags = globalFlags;
        if (preutteranceMs)
        {
            note.preutteranceOverrideEnabled = true;
            note.preutteranceSeconds = std::max(0.0, *preutteranceMs / 1000.0);
        }
        if (overlapMs)
        {
            note.overlapOverrideEnabled = true;
            note.overlapSeconds = *overlapMs / 1000.0;
        }
    }
    const auto firstStart = juce::Time::getMillisecondCounterHiRes();
    const auto result = backend::UtauRenderer::render(request);
    const auto firstMilliseconds = juce::Time::getMillisecondCounterHiRes() - firstStart;
    const auto cachedStart = juce::Time::getMillisecondCounterHiRes();
    const auto cachedResult = backend::UtauRenderer::render(request);
    const auto cachedMilliseconds = juce::Time::getMillisecondCounterHiRes() - cachedStart;
    auto squareSum = 0.0;
    for (int channel = 0; channel < result.buffer.getNumChannels(); ++channel)
        for (int sample = 0; sample < result.buffer.getNumSamples(); ++sample)
        {
            const auto value = result.buffer.getSample(channel, sample);
            squareSum += static_cast<double>(value) * value;
        }
    const auto count = std::max(1, result.buffer.getNumChannels()
                                  * result.buffer.getNumSamples());
    const auto rms = std::sqrt(squareSum / static_cast<double>(count));
    const auto timing = backend::UtauRenderer::sampleTiming(
        request.voicebankDirectory, alias, request.notes.front().midiNote,
        consonantVelocity);
    std::cout << "voicebank=" << request.voicebankDirectory.getFullPathName() << '\n'
              << "alias=" << alias << '\n'
              << "notes=" << request.notes.size() << '\n'
              << "velocity=" << consonantVelocity << '\n'
              << "flags=" << globalFlags << '\n'
              << "preutterance_override_ms="
              << (preutteranceMs ? *preutteranceMs : -1.0) << '\n'
              << "overlap_override_ms="
              << (overlapMs ? *overlapMs : 0.0) << '\n'
              << "display_preutterance="
              << (timing ? timing->preutteranceSeconds : -1.0) << '\n'
              << "display_consonant="
              << (timing ? timing->consonantSeconds : -1.0) << '\n'
              << "backend=" << result.backend << '\n'
              << "samples=" << result.buffer.getNumSamples() << '\n'
              << "rms=" << rms << '\n'
              << "first_ms=" << firstMilliseconds << '\n'
              << "cached_ms=" << cachedMilliseconds << '\n'
              << "warning=" << result.warning << std::endl;
    completeCommand((rms <= 1.0e-5 || result.buffer.getNumSamples() <= 0
        || cachedResult.buffer.getNumSamples() <= 0) ? 4 : 0);
}

static void commandUtau(const juce::StringArray& arguments, Session&)
{
    auto voicebank = juce::File::createTempFile("hachi-utau-smoke");
    voicebank.deleteFile();
    if (!voicebank.createDirectory())
    {
        std::cerr << "error=temp_directory" << std::endl;
        completeCommand(2);
        return;
    }
    const auto sampleFile = voicebank.getChildFile("a.wav");
    constexpr auto rate = 44'100.0;
    juce::AudioBuffer<float> source(1, static_cast<int>(rate * 0.8));
    for (int index = 0; index < source.getNumSamples(); ++index)
    {
        const auto time = static_cast<double>(index) / rate;
        const auto edge = std::min({ 1.0, time / 0.02, (0.8 - time) / 0.02 });
        source.setSample(0, index, static_cast<float>(
            0.28 * std::max(0.0, edge) * std::sin(
                juce::MathConstants<double>::twoPi * 261.625565 * time)));
    }
    auto stream = sampleFile.createOutputStream();
    juce::WavAudioFormat wav;
    auto writer = std::unique_ptr<juce::AudioFormatWriter>(wav.createWriterFor(
        stream.release(), rate, 1, 24, {}, 0));
    if (writer == nullptr
        || !writer->writeFromAudioSampleBuffer(source, 0, source.getNumSamples()))
    {
        std::cerr << "error=sample_write" << std::endl;
        completeCommand(3);
        return;
    }
    writer.reset();
    SampleRegionSetting row;
    row.name = "a";
    row.regionEndSeconds = 0.8;
    row.alignmentSeconds = 0.08;
    row.fixedDurationSeconds = 0.15;
    row.overlapSeconds = 0.03;
    row.melodyneOriginalPitchCenterCents = 6000.0;
    juce::String sidecarError;
    SampleSettings::save(sampleFile, { row }, sidecarError);
    backend::UtauRenderRequest request;
    request.voicebankDirectory = voicebank;
    request.targetDurationSeconds = 1.2;
    request.notes = {
        { "a", "", 0.10, 0.38, 60.0f, 1.0f },
        { "a", "g-5Y0", 0.55, 0.50, 67.0f, 1.0f }
    };
    auto result = backend::UtauRenderer::render(request);
    auto squareSum = 0.0;
    for (int channel = 0; channel < result.buffer.getNumChannels(); ++channel)
        for (int sample = 0; sample < result.buffer.getNumSamples(); ++sample)
        {
            const auto value = result.buffer.getSample(channel, sample);
            squareSum += static_cast<double>(value) * value;
        }
    const auto count = std::max(1, result.buffer.getNumChannels()
                                  * result.buffer.getNumSamples());
    const auto rms = std::sqrt(squareSum / static_cast<double>(count));
    std::cout << "backend=" << result.backend << '\n'
              << "sample_rate=" << result.sampleRate << '\n'
              << "samples=" << result.buffer.getNumSamples() << '\n'
              << "rms=" << rms << '\n'
              << "warning=" << result.warning << std::endl;
    if (rms <= 1.0e-5 || result.buffer.getNumSamples() <= 0)
        setCommandExitCode(4);
    if (arguments.size() >= 2)
    {
        const auto output = juce::File(arguments[1]);
        output.deleteFile();
        auto outputStream = output.createOutputStream();
        auto outputWriter = std::unique_ptr<juce::AudioFormatWriter>(wav.createWriterFor(
            outputStream.release(), result.sampleRate, 2, 24, {}, 0));
        if (outputWriter != nullptr)
            outputWriter->writeFromAudioSampleBuffer(result.buffer, 0,
                                                      result.buffer.getNumSamples());
    }
    sampleFile.deleteFile();
    SampleSettings::sidecarFor(sampleFile).deleteFile();
    voicebank.deleteRecursively();
    scheduleCommandQuit();
}

std::span<const Command> voicebankCommands()
{
    static constexpr Command cases[] {
        { "--smoke-model-self-check", 0, commandModelSelfCheck },
        { "--smoke-rest-playback", 3, commandRestPlayback },
        { "--smoke-rest-lyric", 2, commandRestLyric },
        { "--smoke-missing-alias-piano", 0, commandMissingAliasPiano },
        { "--smoke-voicebank-index", 0, commandVoicebankIndex },
        { "--smoke-prefix-jie", 0, commandPrefixJie },
        { "--smoke-prefix-note", 0, commandPrefixNote },
        { "--smoke-utau-overlap", 0, commandUtauOverlap },
        { "--smoke-note-stp", 0, commandNoteStp },
        { "--smoke-consonant-edge", 1, commandConsonantEdge },
        { "--smoke-consonant-reset", 1, commandConsonantReset },
        { "--smoke-utau-voicebank", 1, commandUtauVoicebank },
        { "--smoke-utau", 0, commandUtau },
    };
    return cases;
}
}
