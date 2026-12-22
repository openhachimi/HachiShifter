#include "CommandLine.h"
#include "../Hamood.h"
#include <juce_cryptography/juce_cryptography.h>
#include "../tests/AssetContextSmoke.h"
#include "../tests/AiSidebarSmoke.h"
#include "../MainComponent.h"
#include "../OttoMaterialMigration.h"
#include "../Pinyin.h"
#include "../backend/McpServer.h"
#include "../backend/LiveMcpBridge.h"
#include "../backend/AnalysisService.h"
#include "../backend/FcpeAnalyzer.h"
#include "../AudioEngine.h"
#include "../PianoRollComponent.h"
#include "../AssetManagerComponent.h"
#include "../SampleSettings.h"
#include "../NativeSeamDiagnostics.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <algorithm>
#include <cmath>
#include <atomic>
#include <iostream>
#include <thread>
#include <set>
#include <limits>
#include "../tests/ProjectMaterialRegistrationEvidenceAudit.h"
#include "../tests/NoteDancePreview.h"

namespace hachi::cli
{
static void commandMigrateOttoFolder(const juce::StringArray& arguments, Session&)
{
    OttoMaterialMigration::Report report;
    juce::String error;
    const juce::File root(arguments[1].unquoted());
    bool ok = false;
    if (arguments[0] == "--migrate-otto-folder")
    {
        const auto mode = arguments.size() >= 3 ? parseUtauMode(arguments[2]) : UtauMode::classic;
        ok = OttoMaterialMigration::migrateFolder(root, mode,
            arguments.contains("--include-bare"), report, error);
    }
    else if (arguments.size() >= 3)
        ok = OttoMaterialMigration::exportFolder(root, juce::File(arguments[2].unquoted()),
            arguments.contains("--replace"), report, error);
    else error = "An output oto.ini path is required";
    std::cout << "success=" << (ok ? 1 : 0) << "|audio=" << report.audioFiles
              << "|pronunciations=" << report.pronunciations << "|aliases=" << report.aliases
              << "|warnings=" << report.warnings.joinIntoString("; ")
              << "|error=" << error << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandInspectPianoProject(const juce::StringArray& arguments, Session&)
{
    completeCommand(pianoProjectInspection(juce::File(arguments[1].unquoted()), juce::File(arguments[2].unquoted())) ? 0 : 4);
}

static void commandAuditProjectMaterialRegistration(const juce::StringArray& arguments, Session&)
{
    juce::File report;juce::String error;
    const auto ok=runProjectMaterialRegistrationEvidenceAudit(juce::File(arguments[1].unquoted()),
        juce::File(arguments[2].unquoted()),report,error);
    std::cout << "success=" << ok << "|report=" << report.getFullPathName() << "|error=" << error << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandAuditHamoodKeys(const juce::StringArray& arguments, Session&)
{
    ProjectModel model;juce::String error;
    if(!model.load(juce::File(arguments[1].unquoted()),error)){std::cerr<<error<<std::endl;setCommandExitCode(4);}
    else
    {
        const auto data=model.snapshot();juce::Array<juce::var> tracks;
        for(const auto& track:data.tracks)
        {
            auto* row=new juce::DynamicObject();row->setProperty("track_id",track.id);row->setProperty("track_name",track.name);
            hamood::Options options;options.trackId=track.id;options.wholeTrack=true;
            row->setProperty("auto",hamood::analyse(data,options).json());options.keyMode="sections";
            row->setProperty("sections",hamood::analyse(data,options).json());tracks.add(row);
        }
        const juce::File output(arguments[2].unquoted());output.getParentDirectory().createDirectory();
        if(!output.replaceWithText(juce::JSON::toString(juce::var(tracks))))setCommandExitCode(4);
    }
    scheduleCommandQuit();
}

static void commandPreviewNoteDance(const juce::StringArray& arguments, Session&)
{
    const auto ok = renderNoteDancePreview(juce::File(arguments[1].unquoted()));
    std::cout << "note_dance_preview=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandMcpLive(const juce::StringArray& arguments, Session&)
{
    juce::String session;
    for (const auto& arg : arguments) if (arg.startsWith("--session="))
        session = arg.fromFirstOccurrenceOf("=", false, false).unquoted();
    completeCommand(backend::LiveMcpBridge::runProxy(session, arguments[0] == "--mcp-list-sessions",
                                                      arguments[0] == "--mcp-live-background"));
}

static void commandMcp(const juce::StringArray& arguments, Session&)
{
    // --roots=A;B names folders read_file and list_directory may
    // see; without any, they see only where the session's own work is.
    juce::StringArray roots;
    for (int index = 1; index < arguments.size(); ++index)
        if (arguments[index].startsWith("--roots="))
            roots.addTokens(arguments[index].fromFirstOccurrenceOf("=", false, false),
                            ";", "\"");
    backend::McpServer server(roots);
    completeCommand(server.run());
}

static void commandRepairMouOto(const juce::StringArray& arguments, Session&)
{
    // The same conversion as 生成谋•OTO, including migration of
    // old region annotations to the original OTO's individual entries.
    const juce::File bank(arguments[1].unquoted());
    auto written = 0, kept = 0, merged = 0;
    juce::String error;
    const auto ok = SampleSettings::createMouOto(bank, written, kept,
                                                 merged, error);
    std::cout << "written=" << written << "|kept=" << kept
              << "|merged=" << merged
              << "|error=" << (error.isEmpty() ? juce::String("-") : error)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandInspectMelodyneTracks(const juce::StringArray& arguments, Session&)
{
    juce::String error;
    const auto tracks = backend::MelodyneImporter::inspectTracks(
        juce::File(arguments[1]), error);
    std::cout << juce::JSON::toString(tracks) << std::endl;
    if (error.isNotEmpty()) std::cerr << error << std::endl;
    completeCommand(error.isEmpty() ? 0 : 2);
}

static void commandProbeMelodyneVst3Instance(const juce::StringArray&, Session&)
{
    backend::MelodyneProvider::createVst3InstanceAsync(44100.0, 512,
        [](std::unique_ptr<juce::AudioPluginInstance> instance, juce::String error)
        {
            std::cout << "instance_created=" << (instance ? 1 : 0)
                      << "|error=" << error << std::endl;
            completeCommand(instance ? 0 : 4);
        });
}

static void commandRenderNativeSeam(const juce::StringArray& arguments, Session&)
{
    completeCommand(runNativeSeamDiagnostic(arguments));
}

static void commandRenderProject(const juce::StringArray& arguments, Session& session)
{
    // Headless render of a UTAU project through the same AudioEngine +
    // RenderService the GUI uses, so a consistency check renders exactly
    // what the app would.  Args: project.hjpx  out.wav  [voicebankDir]
    //   [resamplerExe]  [hifiganModelDir]
    ProjectModel project;
    juce::String loadError;
    if (!project.load(juce::File(arguments[1].unquoted()), loadError))
    {
        std::cout << "loaded=0|error=" << loadError << std::endl;
        completeCommand(2);
        return;
    }
    auto data = project.snapshot();
    if(arguments[0]!="--render-project")
        for(auto& track:data.tracks)if(trackShowsAllNativeRegions(track))
        {
            track.pitchAlgorithm=arguments[0]=="--render-project-world"?PitchAlgorithm::world:arguments[0].endsWith("-smooth")?PitchAlgorithm::mld3Smooth:
                arguments[0].startsWith("--render-project-mld3")?PitchAlgorithm::mld3:
                arguments[0].startsWith("--render-project-psola")?PitchAlgorithm::psola:PitchAlgorithm::mld5;
            track.renderOrder=arguments[0].endsWith("-splice")?RenderOrder::stretchSpliceThenPitch:RenderOrder::processThenSplice;
            track.mergeContiguousSource=false;
        }
    if (arguments.size() >= 4 && arguments[3].unquoted().isNotEmpty())
    {
        const juce::File vb(arguments[3].unquoted());
        for (auto& track : data.tracks)
            if (track.pitchAlgorithm == PitchAlgorithm::utau)
                track.voicebankDirectory = vb;
    }
    // Optional 7th arg: solo one track by 0-based index (mute the rest),
    // so a single-track reference bounce can be matched exactly.
    if (arguments.size() >= 7 && arguments[6].unquoted().isNotEmpty())
    {
        const auto soloIndex = arguments[6].unquoted().getIntValue();
        if (soloIndex < 0 || soloIndex >= static_cast<int>(data.tracks.size()))
        {
            std::cout << "rendered=0|error=invalid solo track" << std::endl;
            completeCommand(2); return;
        }
        for (std::size_t t = 0; t < data.tracks.size(); ++t)
        {
            data.tracks[t].muted = (static_cast<int>(t) != soloIndex);
            data.tracks[t].solo = (static_cast<int>(t) == soloIndex);
        }
    }
    // Optional 8th arg: render order override -- "splice" =
    // stretchSpliceThenPitch (先拼接后合成), "process" = processThenSplice
    // (先合成后拼接).  Lets a consistency check exercise either NSF order.
    if (arguments.size() >= 8 && arguments[7].unquoted().isNotEmpty())
    {
        const auto order = arguments[7].unquoted().toLowerCase();
        const auto ro = order.startsWith("splice")
            ? RenderOrder::stretchSpliceThenPitch
            : RenderOrder::processThenSplice;
        for (auto& track : data.tracks)
        {
            track.renderOrder = ro;
            track.mergeContiguousSource = order.contains("merge");
        }
    }
    // Explicit diagnostic ablations, never written into the source
    // project and never counted as acceptance at different settings.
    const auto nsfDiagnostic = arguments.size() > 8 ? arguments[8].unquoted().toLowerCase() : juce::String();
    const bool hostPitSharedNominal = nsfDiagnostic == "host-pit-shared-nominal-bridge";
    const bool hostPitNominalBridge = hostPitSharedNominal || nsfDiagnostic == "host-pit-own-nominal-bridge";
    const bool hostPitOwn = nsfDiagnostic == "host-pit-own-nominal-bridge" || nsfDiagnostic == "host-pit-own";
    const bool hostPitSampled = hostPitOwn || hostPitSharedNominal || nsfDiagnostic == "host-pit-sampled";
    const bool nsfOverride = nsfDiagnostic.isNotEmpty() && !hostPitSampled;
    const bool nativeReference = nsfDiagnostic == "legacy-native-reference";
    const bool skipSharedPitch = nativeReference || nsfDiagnostic == "legacy-nsf-no-chunks-uv-carrier-no-shared";
    const bool legacyUvCarrier = skipSharedPitch || nsfDiagnostic == "legacy-nsf-no-chunks-uv-carrier";
    const bool noChunks = legacyUvCarrier || nsfDiagnostic == "legacy-nsf-no-chunks";
    for (auto& track : data.tracks)
    {
        if (nsfDiagnostic == "no-uv" || nsfDiagnostic == "legacy-nsf" || noChunks) track.nsfNoiseProtection = false;
        if (nsfDiagnostic == "no-smoothing" || nsfDiagnostic == "legacy-nsf" || (noChunks && !nativeReference))
            track.nsfSmoothPitchTransitions = false;
        // The old renderer already applied this exact conditioner.
        // Reference ablation retains it while isolating newer inputs.
        if (nativeReference) track.nsfSmoothPitchTransitions = true;
    }
    session.audio = std::make_unique<AudioEngine>(false);
    if (nsfOverride)
        session.audio->setDiagnosticNsfRendering(!noChunks, legacyUvCarrier, skipSharedPitch);
    if (hostPitSampled) session.audio->setDiagnosticUtauTimelinePitch(false);
    if (hostPitOwn) session.audio->setDiagnosticUtauOwnPitch(true);
    if (hostPitNominalBridge) session.audio->setDiagnosticUtauNominalBridge(true);
    if (arguments.size() >= 5 && arguments[4].unquoted().isNotEmpty())
        session.audio->setUtauResamplerFile(juce::File(arguments[4].unquoted()));
    if (arguments.size() >= 6 && arguments[5].unquoted().isNotEmpty())
        session.audio->setHifiganModelDirectory(juce::File(arguments[5].unquoted()));
    // UTAU rendering is selection-driven; a headless full render selects
    // every note so the whole song is synthesised, not just a marquee.
    for (std::size_t index = 0; index < data.tracks.size(); ++index)
    {
        const auto& track = data.tracks[index];
        std::cout << "render_track|index=" << index << "|name=" << track.name
                  << "|muted=" << track.muted << "|solo=" << track.solo
                  << "|flags=" << track.utauGlobalFlags << std::endl;
    }
    session.audio->selectEveryUtauNote(data);
    session.audio->syncProject(data, true);
    const auto deadline = juce::Time::getMillisecondCounter() + 1'800'000;
    for (;;)
    {
        const auto progress = session.audio->renderProgress();
        if (!progress.has_value()) break;
        if (juce::Time::getMillisecondCounter() > deadline)
        {
            std::cout << "rendered=0|error=timeout|progress=" << *progress << std::endl;
            completeCommand(4);
            return;
        }
        juce::Thread::sleep(200);
    }
    juce::String exportError;
    NativeSeamTrace handover;
    if(arguments[0]=="--render-project-mld5"&&juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_HANDOVER_SUPPORT",{})=="1")
    {
        handover.fullSupport=true;
        session.audio->setDiagnosticNativeSeamTrace(&handover);
    }
    const auto ok = session.audio->exportWav(juce::File(arguments[2].unquoted()),
        exportError);
    if(handover.fullSupport)session.audio->setDiagnosticNativeSeamTrace(nullptr);
    std::cout << "rendered=" << (ok ? 1 : 0)
              << "|output=" << arguments[2]
              << "|nsf_diagnostic=" << nsfDiagnostic
              << "|nsf_incremental=" << (!nsfOverride ? "project" : noChunks ? "0" : "1")
              << "|nsf_legacy_uv_carrier=" << (!nsfOverride ? "project" : legacyUvCarrier ? "1" : "0")
              << "|nsf_skip_shared_pitch=" << (skipSharedPitch ? 1 : 0)
              << "|utau_timeline_pitch=" << (hostPitSampled ? 0 : 1)
              << "|utau_own_protocol_pitch=" << (hostPitOwn ? 1 : 0)
              << "|utau_nominal_bridge=" << (hostPitNominalBridge ? 1 : 0)
              << "|backend=" << session.audio->activeRenderBackends()
              << "|warning=" << session.audio->activeRenderWarnings()
              << (ok ? juce::String() : "|error=" + exportError) << std::endl;
    completeCommand(ok ? 0 : 3);
}

static void commandInspectProject(const juce::StringArray& arguments, Session&)
{
    ProjectModel project;
    juce::String error;
    if (!project.load(juce::File(arguments[1].unquoted()), error))
    {
        std::cout << "loaded=0|error=" << error << std::endl;
        completeCommand(2);
        return;
    }
    const auto data = project.snapshot();
    std::cout << "loaded=1|bpm=" << data.bpm
              << "|duration=" << data.durationSeconds()
              << "|tracks=" << data.tracks.size() << std::endl;
    for (const auto& track : data.tracks)
    {
        std::size_t notes = 0;
        for (const auto& clip : track.clips) notes += clip.notes.size();
        const auto algo = track.pitchAlgorithm == PitchAlgorithm::utau ? "utau"
            : track.pitchAlgorithm == PitchAlgorithm::nsfHifigan ? "nsf-hifigan"
            : track.pitchAlgorithm == PitchAlgorithm::world ? "world"
            : track.pitchAlgorithm == PitchAlgorithm::llsm2 ? "llsm2"
            : track.pitchAlgorithm == PitchAlgorithm::mld5 ? "mld5"
            : track.pitchAlgorithm == PitchAlgorithm::psola ? "psola"
            : track.pitchAlgorithm == PitchAlgorithm::mld3 ? "mld3" : track.pitchAlgorithm == PitchAlgorithm::mld3Smooth ? "mld3-smooth" : "other";
        std::cout << "track|name=" << track.name
                  << "|pitchAlgo=" << algo
                  << "|voicebank=" << track.voicebankDirectory.getFullPathName()
                  << "|vbExists=" << (track.voicebankDirectory.isDirectory() ? 1 : 0)
                  << "|clips=" << track.clips.size()
                  << "|notes=" << notes
                  << "|flags=" << track.utauGlobalFlags << std::endl;
    }
    scheduleCommandQuit();
}

static void commandInspectSettings(const juce::StringArray&, Session&)
{
    I18n diagnosticStrings;
    juce::AudioDeviceManager diagnosticDevices;
    juce::PropertiesFile::Options options;
    options.applicationName = "HachiShifterSettingsSmoke";
    options.filenameSuffix = "settings";
    options.folderName = "HachiShifterNextSmoke";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    juce::PropertiesFile diagnosticProperties(options);
    SettingsComponent settings(diagnosticStrings, diagnosticDevices,
                               diagnosticProperties, [] {});
    settings.setBounds(0, 0, 720, 570);
    settings.resized();
    const auto tabs = settings.diagnosticTabCount();
    const auto pageChildren = settings.diagnosticCurrentPageChildCount();
    const auto inferenceDevices = settings.diagnosticInferenceDeviceCount();
    std::cout << "tabs=" << tabs << '\n'
              << "page_children=" << pageChildren << '\n'
              << "inference_devices=" << inferenceDevices << '\n'
              << "width=" << settings.getWidth() << '\n'
              << "height=" << settings.getHeight() << std::endl;
    completeCommand((tabs != 6 || pageChildren <= 0 || inferenceDevices != 9) ? 5 : 0);
}

static void commandInspectAnalysis(const juce::StringArray& arguments, Session&)
{
    auto config = backend::AnalysisService::configFromEnvironment();
    if (arguments.size() >= 2) config.gameModelDirectory = juce::File(arguments[1]);
    if (arguments.size() >= 3) config.fcpeModelPath = juce::File(arguments[2]);
    if (arguments.size() >= 4)
        config.gameModel = arguments[3].toLowerCase();
    const auto status = backend::AnalysisService::status(config);
    std::cout << "requested=" << status.requestedBackend << '\n'
              << "active=" << backend::AnalysisService::backendText(status) << '\n'
              << "game_variant=" << status.gameModel << '\n'
              << "game_ready=" << (status.gameModelReady ? 1 : 0) << '\n'
              << "game_path=" << status.gameModelDirectory.getFullPathName() << '\n'
              << "fcpe_ready=" << (status.fcpeModelReady ? 1 : 0) << '\n'
              << "fcpe_path=" << status.fcpeModelPath.getFullPathName() << '\n'
              << "onnx_runtime=" << (status.onnxRuntimeReady ? 1 : 0) << '\n'
              << "inference_requested=" << status.requestedInference << '\n'
              << "inference_active=" << status.activeInference << '\n'
              << "message=" << status.message << std::endl;
    scheduleCommandQuit();
}

static void commandInspectFcpe(const juce::StringArray& arguments, Session&)
{
    juce::String error;
    auto frames = backend::FcpeAnalyzer::analyse(
        juce::File(arguments[1]), juce::File(arguments[2]),
        { backend::InferenceBackend::cpu, -1,
          std::max(1, juce::SystemStats::getNumCpus()) }, error);
    std::vector<float> voiced;
    for (const auto& frame : frames)
        if (frame.voiced) voiced.push_back(frame.midi);
    auto medianMidi = 0.0f;
    if (!voiced.empty())
    {
        const auto middle = voiced.begin()
            + static_cast<std::ptrdiff_t>(voiced.size() / 2);
        std::nth_element(voiced.begin(), middle, voiced.end());
        medianMidi = *middle;
    }
    std::cout << "frames=" << frames.size() << '\n'
              << "voiced_frames=" << voiced.size() << '\n'
              << "median_midi=" << medianMidi << '\n'
              << "error=" << error << std::endl;
    completeCommand((frames.empty()) ? 6 : 0);
}

static void commandInspectMidi(const juce::StringArray& arguments, Session&)
{
    ProjectModel model;
    juce::String error;
    if (!model.addMidiFile(juce::File(arguments[1]), error))
    {
        std::cerr << "error=" << error << std::endl;
        setCommandExitCode(2);
    }
    else
    {
        const auto project = model.snapshot();
        std::size_t notes = 0;
        for (const auto& track : project.tracks)
            for (const auto& clip : track.clips) notes += clip.notes.size();
        std::cout << "project=" << project.name << '\n'
                  << "bpm=" << project.bpm << '\n'
                  << "tracks=" << project.tracks.size() << '\n'
                  << "notes=" << notes << std::endl;
    }
    scheduleCommandQuit();
}

static void commandInspectAudio(const juce::StringArray& arguments, Session&)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto file = juce::File(arguments[1]);
    auto reader = std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(file));
    if (reader == nullptr || reader->sampleRate <= 0.0)
    {
        std::cerr << "error=audio_read" << std::endl;
        setCommandExitCode(2);
    }
    else
    {
        ProjectModel model;
        const auto clipId = model.addAudioFile(file,
            static_cast<double>(reader->lengthInSamples) / reader->sampleRate);
        juce::String analysisError;
        const auto analysisConfig = backend::AnalysisService::configFromEnvironment();
        backend::AnalysisService::Progress reportProgress;
        if (arguments.contains("--progress"))
            reportProgress = [lastPercent = -1](double value) mutable
            {
                const auto percent = juce::roundToInt(value * 100.0);
                if (percent != lastPercent)
                {
                    lastPercent = percent;
                    std::cout << "progress=" << percent << std::endl;
                }
            };
        auto analysis = backend::AnalysisService::analyse(
            file, analysisConfig, analysisError, reportProgress);
        if (reportProgress && analysis.sourcePitch)
            std::cout << "source_frames=" << analysis.sourcePitch->size()
                      << "\nvoiced_frames=" << std::count_if(analysis.sourcePitch->begin(), analysis.sourcePitch->end(),
                            [](const auto& frame) { return frame.voiced; }) << std::endl;
        const auto analysisBackend = backend::AnalysisService::backendText(analysis.status);
        (void) model.setClipAudioAnalysis(clipId, std::move(analysis.notes), {}, analysis.sourcePitch);
        const auto data = model.snapshot();
        std::size_t notes = 0;
        for (const auto& track : data.tracks)
            for (const auto& clip : track.clips) notes += clip.notes.size();
        std::cout << "tracks=" << data.tracks.size() << '\n'
                  << "notes=" << notes << '\n'
                  << "analysis=" << (analysisError.isEmpty() ? analysisBackend : "skipped")
                  << '\n' << "analysis_warning=" << analysis.warning
                  << std::endl;
    }
    scheduleCommandQuit();
}

static void commandInspectMpdJoins(const juce::StringArray& arguments, Session&)
{
    juce::String error;const auto facts=backend::MelodyneImporter::inspectJoinGraph(juce::File(arguments[1].unquoted()),error);
    const bool written=juce::File(arguments[1].unquoted())!=juce::File(arguments[2].unquoted())&&error.isEmpty()&&facts.isObject()&&juce::File(arguments[2].unquoted()).replaceWithText(juce::JSON::toString(facts,true));
    std::cout<<"join_diagnostic_written="<<written<<" error="<<error<<std::endl;completeCommand(written?0:4);
}

static void commandInspectMpd(const juce::StringArray& arguments, Session&)
{
    juce::String error;
    const auto imported = backend::MelodyneImporter::importProject(juce::File(arguments[1].unquoted()), error);
    if (!imported)
    {
        std::cerr << "error=" << error << std::endl;
        setCommandExitCode(2);
    }
    else
    {
        std::size_t clips = 0;
        std::size_t notes = 0;
        std::size_t mappedClips = 0;
        std::size_t sourceTimePoints = 0;
        std::size_t pitchPoints = 0;
        std::size_t unvoicedPitchPoints = 0;
        std::size_t flatNotes = 0, neutralOwners = 0, editedClips = 0;
        auto flatTargetMaximumDeviation = 0.0f;
        auto minModulation = 2.0f;
        auto maxModulation = 0.0f;
        auto minAttackSpeed = std::numeric_limits<float>::max();
        auto maxAttackSpeed = 0.0f;
        for (const auto& track : imported->project.tracks)
        {
            clips += track.clips.size();
            for (const auto& clip : track.clips)
            {
                if (!clip.sourceTimeMap.empty()) ++mappedClips;
                if (clip.fadeInSeconds>0 || clip.fadeOutSeconds>0 || clip.gain!=1.f)++editedClips;
                sourceTimePoints += clip.sourceTimeMap.size();
                for (const auto& note : clip.notes)
                {
                    ++notes;
                    if(note.gain==1.f && note.amplitudeEnvelope.size()==2 &&
                        note.amplitudeEnvelope.front().gainDb==0.f && note.amplitudeEnvelope.back().gainDb==0.f &&
                        std::abs(note.amplitudeEnvelope.back().timeSeconds-note.durationSeconds)<1.e-6)++neutralOwners;
                    minModulation = std::min(minModulation, note.modulation);
                    maxModulation = std::max(maxModulation, note.modulation);
                    minAttackSpeed = std::min(minAttackSpeed, note.attackSpeed);
                    maxAttackSpeed = std::max(maxAttackSpeed, note.attackSpeed);
                    pitchPoints += note.contour.size();
                    unvoicedPitchPoints += static_cast<std::size_t>(std::count_if(
                        note.contour.begin(), note.contour.end(),
                        [](const auto& point) { return !point.voiced; }));
                    if (note.modulation <= 1.0e-4f)
                    {
                        ++flatNotes;
                        for (const auto& point : note.contour)
                            if (point.voiced)
                                flatTargetMaximumDeviation = std::max(
                                    flatTargetMaximumDeviation,
                                    std::abs(renderedPitchCents(note, point)));
                    }
                }
            }
        }
        std::cout << "project=" << imported->project.name << '\n'
                  << "bpm=" << imported->project.bpm << '\n'
                  << "beat_origin=" << imported->project.beatOriginSeconds << '\n'
                  << "tracks=" << imported->project.tracks.size() << '\n'
                  << "clips=" << clips << '\n'
                  << "notes=" << notes << '\n'
                  << "neutral_note_envelopes=" << neutralOwners << '\n'
                  << "clips_with_gain_or_fades=" << editedClips << '\n'
                  << "mapped_clips=" << mappedClips << '\n'
                  << "source_time_points=" << sourceTimePoints << '\n'
                  << "pitch_points=" << pitchPoints << '\n'
                  << "unvoiced_pitch_points=" << unvoicedPitchPoints << '\n'
                  << "flat_notes=" << flatNotes << '\n'
                  << "flat_target_max_deviation_cents="
                  << flatTargetMaximumDeviation << '\n'
                  << "modulation_min=" << (notes > 0 ? minModulation : 0.0f) << '\n'
                  << "modulation_max=" << (notes > 0 ? maxModulation : 0.0f) << '\n'
                  << "attack_speed_min=" << (notes > 0 ? minAttackSpeed : 0.0f) << '\n'
                  << "attack_speed_max=" << (notes > 0 ? maxAttackSpeed : 0.0f) << '\n'
                  << "missing=" << imported->missingFiles.size() << std::endl;
    }
    scheduleCommandQuit();
}

std::span<const Command> applicationCommands()
{
    static constexpr Command cases[] {
        { "--migrate-otto-folder", 1, commandMigrateOttoFolder },
        { "--export-otto-folder", 1, commandMigrateOttoFolder },
        { "--inspect-piano-project", 2, commandInspectPianoProject },
        { "--audit-project-material-registration", 2, commandAuditProjectMaterialRegistration },
        { "--audit-hamood-keys", 2, commandAuditHamoodKeys },
        { "--preview-note-dance", 1, commandPreviewNoteDance },
        { "--smoke-ai-sidebar", 0, AiSidebarSmoke::run },
        { "--mcp-live", 0, commandMcpLive },
        { "--mcp-live-background", 0, commandMcpLive },
        { "--mcp-list-sessions", 0, commandMcpLive },
        { "--mcp", 0, commandMcp },
        { "--repair-mou-oto", 1, commandRepairMouOto },
        { "--inspect-melodyne-tracks", 1, commandInspectMelodyneTracks },
        { "--probe-melodyne-vst3-instance", 0, commandProbeMelodyneVst3Instance },
        { "--render-native-seam", 0, commandRenderNativeSeam },
        { "--render-project", 2, commandRenderProject },
        { "--render-project-world", 2, commandRenderProject },
        { "--render-project-mld3", 2, commandRenderProject },
        { "--render-project-mld3-smooth", 2, commandRenderProject },
        { "--render-project-mld5", 2, commandRenderProject },
        { "--render-project-mld3-splice", 2, commandRenderProject },
        { "--render-project-mld5-splice", 2, commandRenderProject },
        { "--render-project-psola", 2, commandRenderProject },
        { "--render-project-psola-splice", 2, commandRenderProject },
        { "--inspect-project", 1, commandInspectProject },
        { "--inspect-settings", 0, commandInspectSettings },
        { "--inspect-analysis", 0, commandInspectAnalysis },
        { "--inspect-fcpe", 2, commandInspectFcpe },
        { "--inspect-midi", 1, commandInspectMidi },
        { "--inspect-audio", 1, commandInspectAudio },
        { "--inspect-mpd-joins", 2, commandInspectMpdJoins },
        { "--inspect-mpd", 1, commandInspectMpd },
    };
    return cases;
}
}
