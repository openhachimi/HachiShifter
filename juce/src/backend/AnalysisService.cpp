#include "AnalysisService.h"
#include "AnalysisModelIdentity.h"
#include <juce_cryptography/juce_cryptography.h>
#include "GameAnalyzer.h"
#include "../NativeSourceTimeMap.h"
#include "../NativeTrimSource.h"
#include "../ClipParts.h"
#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <optional>

namespace hachi::backend
{
namespace
{
constexpr std::array<const char*, 5> gameFiles {
    "encoder.onnx", "segmenter.onnx", "estimator.onnx", "bd2dur.onnx", "config.json"
};

bool isGameDirectory(const juce::File& directory)
{
    if (!directory.isDirectory()) return false;
    return std::all_of(gameFiles.begin(), gameFiles.end(), [&directory](const char* name)
    {
        return directory.getChildFile(name).existsAsFile();
    });
}

juce::File executableDirectory()
{
    return juce::File::getSpecialLocation(juce::File::currentExecutableFile)
        .getParentDirectory();
}

juce::File environmentFile(const char* name)
{
    const auto value = juce::SystemStats::getEnvironmentVariable(name, {}).trim()
        .unquoted();
    return value.isEmpty() ? juce::File{} : juce::File(value);
}

InferenceBackend inferenceFromId(int id)
{
    if (id == 2) return InferenceBackend::cpu;
    if (id == 3) return InferenceBackend::directML;
    if (id == 4) return InferenceBackend::cuda;
    if (id == 5) return InferenceBackend::coreML;
    return InferenceBackend::automatic;
}

juce::String normalizedGameModel(const juce::String& value)
{
    const auto variant = value.trim().toLowerCase();
    return variant == "small" || variant == "large" ? variant : juce::String("medium");
}

std::optional<std::pair<float, float>> absolutePitchAt(
    const std::vector<NoteData>& notes, double sourceSeconds)
{
    const auto nextNote = std::upper_bound(notes.begin(), notes.end(), sourceSeconds + 1.0e-6,
        [](double t, const NoteData& note) { return t < note.startSeconds; });
    if (nextNote == notes.begin()) return std::nullopt;
    const auto& note = *(nextNote - 1);
    const auto local = sourceSeconds - note.startSeconds;
    if (local < -1.0e-6 || local > note.durationSeconds + 1.0e-6
        || note.contour.empty())
        return std::nullopt;
    const auto right = std::lower_bound(note.contour.begin(), note.contour.end(), local,
        [](const PitchPoint& point, double time) { return point.timeSeconds < time; });
    const auto rightIndex = right == note.contour.end() ? note.contour.size() - 1
        : static_cast<std::size_t>(std::distance(note.contour.begin(), right));
    const auto leftIndex = rightIndex > 0 && note.contour[rightIndex].timeSeconds > local
        ? rightIndex - 1 : rightIndex;
    const auto& left = note.contour[leftIndex];
    const auto& next = note.contour[rightIndex];
    if (!left.voiced || !next.voiced) return std::nullopt;
    const auto amount = next.timeSeconds > left.timeSeconds
        ? static_cast<float>(juce::jlimit(0.0, 1.0,
            (local - left.timeSeconds) / (next.timeSeconds - left.timeSeconds))) : 0.0f;
    const auto interpolate = [amount](float first, float second)
    {
        return first + (second - first) * amount;
    };
    const auto centre = note.sourceMidiCenter * 100.0f;
    return std::pair { centre + interpolate(left.relativeCents, next.relativeCents),
                       centre + interpolate(left.withoutVibratoCents,
                                            next.withoutVibratoCents) };
}

NativePitchDetector detectorFor(const AnalysisStatus& active)
{
    if(!active.fcpeModelReady)return NativePitchDetector::unknown;
    return active.fcpeModelPath.getFileName().equalsIgnoreCase("astraf0.onnx")
        ? NativePitchDetector::astraF0 : NativePitchDetector::fcpe;
}

float median(std::vector<float> values)
{
    if (values.empty()) return 6'000.0f;
    const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::nth_element(values.begin(), middle, values.end());
    return *middle;
}
}

AnalysisConfig AnalysisService::configFromProperties(const juce::PropertiesFile* properties)
{
    if (properties == nullptr) return configFromEnvironment();
    AnalysisConfig config;
    config.useAstra=properties->getValue("algorithm.f0","astraf0")=="astraf0";
    const auto game = properties->getValue("algorithm.gamePath").trim();
    const auto fcpe = properties->getValue("algorithm.fcpePath").trim();
    if (game.isNotEmpty()) config.gameModelDirectory = juce::File(game);
    if (fcpe.isNotEmpty()) config.fcpeModelPath = juce::File(fcpe);
    config.gameModel = normalizedGameModel(properties->getValue("algorithm.gameModel", "medium"));
    // Older settings wrote "large" even when no model was installed. Adopt
    // the bundled default only in that case; keep working/custom selections.
    if (game.isEmpty() && config.gameModel == "large"
        && resolveGameDirectory(config) == juce::File{})
    {
        auto bundled = config;
        bundled.gameModel = "medium";
        if (resolveGameDirectory(bundled) != juce::File{}) config = bundled;
    }
    config.inference = inferenceFromId(properties->getIntValue("algorithm.inference", 1));
    const auto device = properties->getIntValue("algorithm.device", 1);
    config.deviceIndex = device <= 1 ? -1 : device - 2;
    return config;
}

AnalysisConfig AnalysisService::configFromEnvironment()
{
    AnalysisConfig config;
    config.gameModel = normalizedGameModel(juce::SystemStats::getEnvironmentVariable(
        "HACHISHIFTER_GAME_MODEL", "medium"));
    config.gameModelDirectory = environmentFile(config.gameModel == "small"
        ? "HACHISHIFTER_GAME_SMALL_MODEL_DIR" : "HACHISHIFTER_GAME_MODEL_DIR");
    auto fcpe = environmentFile("HACHISHIFTER_FCPE_ONNX");
    if (fcpe == juce::File{})
    {
        const auto directory = environmentFile("HACHISHIFTER_FCPE_MODEL_DIR");
        if (directory != juce::File{}) fcpe = directory.getChildFile("fcpe.onnx");
    }
    config.fcpeModelPath = fcpe;
    config.useAstra=juce::SystemStats::getEnvironmentVariable("HACHI_F0",fcpe==juce::File{}?"astraf0":"fcpe").equalsIgnoreCase("astraf0");
    const auto inference = juce::SystemStats::getEnvironmentVariable(
        "HACHISHIFTER_INFERENCE", "auto").toLowerCase();
    config.inference = inference == "cpu" ? InferenceBackend::cpu
        : inference == "directml" ? InferenceBackend::directML
        : inference == "cuda" ? InferenceBackend::cuda
        : inference == "coreml" ? InferenceBackend::coreML
        : InferenceBackend::automatic;
    config.deviceIndex = juce::SystemStats::getEnvironmentVariable(
        "HACHISHIFTER_DEVICE", "-1").getIntValue();
    return config;
}

juce::File AnalysisService::resolveGameDirectory(const AnalysisConfig& config)
{
    const auto variant = normalizedGameModel(config.gameModel);
    const auto resolveRoot = [&](const juce::File& root) -> juce::File
    {
        if (root == juce::File{}) return {};
        // Upgraded installs can contain both the old flat weights and named
        // variants. Never identify an unlabelled flat pack as a missing variant.
        for (const auto& base : {root, root.getChildFile("game")})
        {
            const auto candidate=base.getChildFile(variant);
            if(isGameDirectory(candidate))return candidate;
            if(!isGameDirectory(base))continue;
            if(!isGameDirectory(base.getChildFile("medium"))
                &&!isGameDirectory(base.getChildFile("small"))
                &&!isGameDirectory(base.getChildFile("large")))return base;
        }
        return {};
    };

    if (auto selected = resolveRoot(config.gameModelDirectory); selected != juce::File{})
        return selected;
    const auto portable = executableDirectory().getChildFile("models").getChildFile("game");
    if (auto selected = resolveRoot(portable); selected != juce::File{}) return selected;
    return {};
}

juce::File AnalysisService::resolveFcpePath(const AnalysisConfig& config,
                                             const juce::File& gameDirectory)
{
    const auto normalize = [](juce::File value)
    {
        if (value.isDirectory()) value = value.getChildFile("fcpe.onnx");
        return value.existsAsFile() ? value : juce::File{};
    };
    if (auto selected = normalize(config.fcpeModelPath); selected != juce::File{})
        return selected;
    if (gameDirectory != juce::File{})
    {
        auto parent = gameDirectory.getParentDirectory();
        if (parent.getFileName().equalsIgnoreCase("game")) parent = parent.getParentDirectory();
        if (auto selected = normalize(parent.getChildFile("fcpe")); selected != juce::File{})
            return selected;
    }
    return normalize(executableDirectory().getChildFile("models").getChildFile("fcpe"));
}

AnalysisStatus AnalysisService::status(const AnalysisConfig& config)
{
    AnalysisStatus result;
    result.gameModel = normalizedGameModel(config.gameModel);
    result.requestedInference = inferenceBackendName(config.inference);
    result.activeInference = inferenceBackendName(resolvedInferenceBackend(config.inference));
    result.gameModelDirectory = resolveGameDirectory(config);
    if (result.gameModelDirectory != juce::File{})
    {
        const auto metadata = juce::JSON::parse(result.gameModelDirectory
            .getChildFile("model-info.json").loadFileAsString());
        auto actualVariant = metadata.getProperty("variant", {}).toString().toLowerCase();
        if (actualVariant.isEmpty()) actualVariant = result.gameModelDirectory.getFileName().toLowerCase();
        if (actualVariant == "small" || actualVariant == "medium" || actualVariant == "large")
            result.gameModel = actualVariant;
    }
    result.fcpeModelPath = resolveFcpePath(config, result.gameModelDirectory);
    if(config.useAstra){
        result.requestedBackend="GAME+AstraF0";
        auto model=executableDirectory().getChildFile("models/astraf0/astraf0.onnx");
        if(!model.existsAsFile()&&result.gameModelDirectory!=juce::File{})
            model=result.gameModelDirectory.getParentDirectory().getParentDirectory().getChildFile("astraf0/astraf0.onnx");
        if(model.existsAsFile())result.fcpeModelPath=model;
    }
    const bool astra=result.fcpeModelPath.getFileName().equalsIgnoreCase("astraf0.onnx");
    result.gameModelReady = result.gameModelDirectory != juce::File{};
    result.fcpeModelReady = result.fcpeModelPath != juce::File{};
    result.onnxRuntimeReady = GameAnalyzer::runtimeAvailable();
    if (result.gameModelReady && result.onnxRuntimeReady)
    {
        result.activeBackend = result.fcpeModelReady ? (astra?"GAME+AstraF0":"GAME+FCPE") : "GAME+native-hq";
        result.message = "GAME " + result.gameModel
            + (result.fcpeModelReady ? (astra?" ready; AstraF0 model ready":" ready; FCPE model ready")
                                     : " ready; FCPE model missing")
            + "; inference=" + result.activeInference;
    }
    else
    {
        juce::StringArray missing;
        if (!result.gameModelReady) missing.add("GAME " + result.gameModel + " model pack");
        if (!result.fcpeModelReady) missing.add("FCPE model");
        if (!result.onnxRuntimeReady) missing.add("ONNX analysis runtime");
        result.message = "native-hq fallback; missing: " + missing.joinIntoString(", ");
        if (config.inference != resolvedInferenceBackend(config.inference))
            result.message << "; requested " << result.requestedInference
                           << " is not packaged, using CPU";
    }
    return result;
}

juce::String AnalysisService::materialConfigSignature(const AnalysisConfig& config)
{
    const auto resolved=status(config);
    if(!resolved.onnxRuntimeReady||!resolved.gameModelReady||!resolved.fcpeModelReady)return {};
    const auto game=AnalysisModelIdentity::gameHash(resolved.gameModelDirectory);
    const auto fcpe=AnalysisModelIdentity::fileHash(resolved.fcpeModelPath);
    if(game.isEmpty()||fcpe.isEmpty())return {};
    // Different segmentation implementation: never mislabel dev facts as 0.31.
    juce::String signature="game-fcpe/dev276-voice-adapter-v1|";
    signature<<game<<"|"<<fcpe<<"|"<<resolved.gameModel<<"|"<<resolved.requestedInference<<"|"<<resolved.activeInference<<"|"<<config.deviceIndex;
   #if defined(HACHI_HAS_ONNX_ANALYSIS) && HACHI_HAS_ONNX_ANALYSIS
    signature<<"|"<<OrtGetApiBase()->GetVersionString();
   #endif
    return juce::SHA256(signature.toUTF8()).toHexString();
}

AnalysisResult AnalysisService::analyse(const juce::File& file,
                                        const AnalysisConfig& config,
                                        juce::String& error,
                                        Progress progress)
{
    AnalysisResult result;
    result.status = status(config);
    if(config.useAstra&&result.status.activeBackend!="GAME+AstraF0")result.warning="AstraF0 unavailable; "+result.status.activeBackend;
    if (result.status.gameModelReady && result.status.onnxRuntimeReady)
    {
        GameAnalyzer::Options options;
        options.performanceMode = result.status.gameModel == "small";
        // GAME keeps four sessions and FCPE a fifth. Giving every session all
        // logical CPUs oversubscribes interactive imports and leaves no room
        // for the editor/audio callback. More threads also slow these small ops.
        options.intraOpThreads = juce::jlimit(1, 4, juce::SystemStats::getNumCpus() / 2);
        options.inference = config.inference;
        options.deviceIndex = config.deviceIndex;
        options.preserveFullSourcePitch = config.preserveFullSourcePitch;
        juce::String gameError;
        auto game = GameAnalyzer::analyse(file, result.status.gameModelDirectory,
                                          result.status.fcpeModelPath,
                                          options, gameError, progress);
        if(game.fcpeUsed)
        {
            const auto detector=detectorFor(result.status);
            for(auto& note:game.notes)note.pitchDetector=detector;
            for(auto& note:game.sourcePitchNotes)note.pitchDetector=detector;
        }
        result.notes = std::move(game.notes);
        if(config.preserveFullSourcePitch)
        {
            result.sourcePitchNotes=std::move(game.sourcePitchNotes);
            result.sourcePitchVoicedPoints=game.sourcePitchVoicedPoints;
        }
        if (!result.notes.empty())
        {
            if(!game.fcpeUsed)result.status.activeBackend="GAME+native-hq";
            result.status.activeInference = game.activeInference;
            if(game.warning.isNotEmpty())result.warning = game.warning;
            if (!game.fcpeUsed && !result.status.fcpeModelReady)
                result.warning = "FCPE model missing; GAME uses native-hq source F0";
            error.clear();
            return result;
        }
        result.warning = gameError;
    }
    result.notes = NativeAnalyzer::analyse(file, error, std::move(progress));
    result.status.activeBackend = "native-hq";
    if(config.preserveFullSourcePitch&&result.sourcePitchNotes.empty())
    {
        result.sourcePitchNotes=result.notes;
        for(const auto& note:result.sourcePitchNotes)for(const auto& point:note.contour)
            if(point.voiced)++result.sourcePitchVoicedPoints;
    }
    if (result.warning.isEmpty() && result.status.gameModelReady
        && !result.status.onnxRuntimeReady)
        result.warning = result.status.message;
    return result;
}

std::size_t AnalysisService::applySourcePitch(ClipData& clip,
                                               const std::vector<NoteData>& sourceNotes)
{
    if (sourceNotes.empty()) return 0;
    clip.nativeSourcePitch=nativeSourcePitchReference(sourceNotes,[](double t){return t;});
    clip.nativeSourcePitchComplete=true;
    const auto audio = nativeAudioPreviewClip(clip);
    const auto map = nativeSourceTimeMap(audio);
    auto updated = std::size_t(0);
    for (auto& note : clip.notes)
    {
        note.pitchDetector=sourceNotes.front().pitchDetector;
        if (note.nativeUnpitched)
        {
            note.sourceMidiCenter = note.midiNote;
            note.sourcePitchMeasured = true;
            note.contour = {{0, 0, 0, false}, {note.durationSeconds, 0, 0, false}};
            note.pitchControlPoints.clear();
            ++updated;
            continue;
        }
        const auto oldContour = note.contour;
        std::vector<PitchPoint> contour;
        std::vector<std::optional<std::pair<float, float>>> samples;
        std::vector<float> voicedPitch;
        const auto sample = [&](double local)
        {
            PitchPoint point;
            point.timeSeconds = local;
            const auto target = note.startSeconds + local - clip.audioStartSeconds;
            auto pitch = target >= -1.0e-9 && target <= audio.durationSeconds + 1.0e-9
                ? absolutePitchAt(sourceNotes, audio.sourceOffsetSeconds
                    + nativeSourceTimeAt(map, target)) : std::nullopt;
            if (pitch) voicedPitch.push_back(pitch->first);
            samples.push_back(pitch);
            // A source refresh replaces acoustic information, never an edit.
            if (!oldContour.empty())
            {
                auto right = std::lower_bound(oldContour.begin(), oldContour.end(), local,
                    [](const auto& p, double t) { return p.timeSeconds < t; });
                if (right == oldContour.end()) right = oldContour.end() - 1;
                const auto left = right != oldContour.begin() && right->timeSeconds > local
                    ? right - 1 : right;
                if (left->hasManualTarget && right->hasManualTarget)
                {
                    const auto span = right->timeSeconds - left->timeSeconds;
                    const auto u = span > 1.0e-9 ? juce::jlimit(0.0, 1.0,
                        (local - left->timeSeconds) / span) : 0.0;
                    point.hasManualTarget = true;
                    point.manualTargetCents = left->manualTargetCents
                        + static_cast<float>(u) * (right->manualTargetCents - left->manualTargetCents);
                }
            }
            contour.push_back(point);
        };
        for (double local = 0.0; local < note.durationSeconds - 1.0e-9; local += 0.005)
            sample(local);
        sample(note.durationSeconds);
        const auto hasMeasuredPitch = !voicedPitch.empty();
        const auto centreCents = !hasMeasuredPitch
            ? (note.sourceMidiCenter >= 0.0f ? note.sourceMidiCenter : note.midiNote) * 100.0f
            : median(std::move(voicedPitch));
        // Timing-only OTO/HJM rows have no pitch centre. Their old C4 value is
        // a placeholder; begin at the measured pitch, retaining transposition.
        if (hasMeasuredPitch && note.sourceMidiCenter < 0.0f && note.pitchControlPoints.empty()
            && std::none_of(oldContour.begin(), oldContour.end(),
                [](const auto& p) { return p.hasManualTarget; }))
            note.midiNote = juce::jlimit(0.0f, 127.0f, note.midiNote + centreCents / 100.0f - 60.0f);
        if (hasMeasuredPitch)
            note.sourceMidiCenter = juce::jlimit(0.0f, 127.0f, centreCents / 100.0f);
        for (std::size_t i = 0; i < contour.size(); ++i)
        {
            auto& point = contour[i];
            point.voiced = samples[i].has_value();
            if (!point.voiced) continue;
            point.relativeCents = samples[i]->first - centreCents;
            point.withoutVibratoCents = samples[i]->second - centreCents;
        }
        note.contour = std::move(contour);
        note.sourcePitchMeasured = true;
        ++updated;
    }
    return updated;
}

namespace
{
NativePitchDetector checkedDetector(const AnalysisStatus& active,const AnalysisConfig& config,juce::String& error)
{
    const auto detector=detectorFor(active);
    if(detector!=(config.useAstra?NativePitchDetector::astraF0:NativePitchDetector::fcpe))
    {
        error=config.useAstra?"AstraF0 model unavailable":"FCPE model unavailable";
        return NativePitchDetector::unknown;
    }
    return detector;
}

bool measureRecording(const juce::File& file,const juce::String& expectedHash,const AnalysisConfig& config,
                      AnalysisStatus& active,std::vector<NoteData>& facts,juce::String& error,AnalysisService::Progress progress)
{
    if(!file.existsAsFile()){error="Source recording unavailable: "+file.getFileName();return false;}
    const auto hash=juce::SHA256(file);
    if(expectedHash.isNotEmpty()&&!expectedHash.equalsIgnoreCase(hash.toHexString()))
    {error="Source recording changed: "+file.getFileName();return false;}
    GameAnalyzer::Options options;
    options.pitchOnly=options.preserveFullSourcePitch=true;
    options.inference=config.inference;options.deviceIndex=config.deviceIndex;options.intraOpThreads=4;
    auto result=GameAnalyzer::analyse(file,{},active.fcpeModelPath,options,error,std::move(progress));
    if(result.sourcePitchNotes.empty()||hash!=juce::SHA256(file)){error=file.getFileName()+": "+error;return false;}
    facts=std::move(result.sourcePitchNotes);
    active.activeInference=result.activeInference;
    return true;
}

void applyMeasuredContour(NoteData& n,const ClipData& owner,const std::vector<SourceTimePoint>& clock,
                          double offset,NativePitchDetector detector)
{
    const auto old=ownPitchPoints(n);
    std::vector<double> times{0.,n.durationSeconds};
    for(const auto& k:n.contour)times.push_back(k.timeSeconds);
    for(const auto& k:clock)if(const auto x=offset+k.targetSeconds-n.startSeconds;x>0&&x<n.durationSeconds)times.push_back(x);
    for(double x=.005;x<n.durationSeconds;x+=.005)times.push_back(x);
    std::sort(times.begin(),times.end());times.erase(std::unique(times.begin(),times.end(),[](double a,double b){return b-a<1.e-9;}),times.end());
    std::vector<float> voiced;std::vector<PitchPoint> contour;
    for(double x:times){
        const double local=n.startSeconds-offset+x;
        PitchPoint k;k.timeSeconds=x;k.hasManualTarget=true;k.manualTargetCents=(evaluatePitchCurve(old,x)-n.midiNote)*100.f;
        const auto ref=nativeReferencePitchAt(owner,owner.sourceOffsetSeconds+nativeSourceTimeAt(clock,local));
        k.voiced=local>=owner.audioStartSeconds-1.e-8&&local<=owner.audioStartSeconds+owner.audioLength()+1.e-8&&ref&&ref->voiced;
        if(k.voiced){voiced.push_back(ref->midi);k.relativeCents=ref->midi;k.withoutVibratoCents=ref->withoutVibratoMidi;}
        contour.push_back(k);
    }
    if(!voiced.empty())n.sourceMidiCenter=median(std::move(voiced));
    for(auto& k:contour)if(k.voiced){k.relativeCents=(k.relativeCents-n.sourceMidiCenter)*100.f;k.withoutVibratoCents=(k.withoutVibratoCents-n.sourceMidiCenter)*100.f;}
    n.contour=std::move(contour);n.sourcePitchMeasured=true;
    n.pitchDetector=detector;
}
}

bool AnalysisService::reanalyseSelectedSourcePitch(const ProjectData& project, const juce::String& trackId,
                                                    const std::vector<juce::String>& ids, const AnalysisConfig& config,
                                                    std::vector<NoteData>& changes, size_t& unvoiced, juce::String& error)
{
    changes.clear();
    unvoiced=0;
    error.clear();
    const auto requested=config.useAstra?NativePitchDetector::astraF0:NativePitchDetector::fcpe;
    struct Region { double offset{}; std::vector<const NoteData*> notes; };
    struct Recording { juce::String fingerprint; std::map<const ClipData*,Region> regions; };
    std::map<juce::String,Recording> recordings;
    std::set<juce::String> remaining(ids.begin(),ids.end());
    for (const auto& lane:project.tracks)
    {
        if (lane.id!=trackId || !trackShowsAllNativeRegions(lane) || trackUsesVoicebankSynthesis(lane)
            || lane.referenceOnly || lane.scoreReferenceOnly || lane.accompaniment) continue;
        for (const auto& parent:lane.clips)
        {
            if (isRawSpliceClip(lane,parent)) continue;
            for (const auto& n:parent.notes)
            {
                if (!remaining.contains(n.id)) continue;
                if (n.pitchDetector==requested && n.sourcePitchMeasured && !n.nativeUnpitched
                    && std::any_of(n.contour.begin(),n.contour.end(),[](const auto& p){return p.voiced;}))
                {
                    remaining.erase(n.id);
                    continue;
                }
                const auto* owner=&parent;
                if (!parent.parts.empty())
                {
                    const auto part=std::find_if(parent.parts.begin(),parent.parts.end(),
                        [&](const auto& p){return p.id==n.clipPartId;});
                    if (part==parent.parts.end()) continue;
                    owner=&*part;
                }
                if (owner->nativeSourcePitchPending || owner->materialSourceAnalysisPending)
                {
                    error=juce::String::fromUTF8("原录音仍在分析，请稍后再切换检测算法。");
                    return false;
                }
                auto& file=recordings[owner->sourceFile.getFullPathName()];
                const auto& hash=owner->materialSourceFingerprint;
                if (file.fingerprint.isEmpty()) file.fingerprint=hash;
                else if (hash.isNotEmpty() && !hash.equalsIgnoreCase(file.fingerprint))
                {
                    error=juce::String::fromUTF8("选区内的同名录音版本不一致，请核对原录音。");
                    return false;
                }
                auto& region=file.regions[owner];
                region.offset=owner==&parent?0.:owner->startSeconds;
                region.notes.push_back(&n);
                remaining.erase(n.id);
            }
        }
    }
    if (!remaining.empty())
    {
        error=juce::String::fromUTF8("选区中有音节找不到原录音，请重新选择。");
        return false;
    }
    if (recordings.empty()) return true;
    auto active=status(config);
    const auto detector=checkedDetector(active,config,error);
    if (detector==NativePitchDetector::unknown) return false;

    std::vector<NoteData> measured;
    for (const auto& [path,file]:recordings)
    {
        std::vector<NoteData> facts;
        if (!measureRecording(juce::File(path),file.fingerprint,config,active,facts,error,{})) return false;
        ClipData source;
        source.nativeSourcePitch=nativeSourcePitchReference(facts,[](double t){return t;});
        // The same recording may appear in several different trims or warps.
        for (const auto& [owner,region]:file.regions)
        {
            const auto clock=nativeClipClock(*owner);
            source.sourceOffsetSeconds=owner->sourceOffsetSeconds;
            source.sourceDurationSeconds=owner->sourceDurationSeconds;
            source.durationSeconds=owner->durationSeconds;
            source.audioStartSeconds=owner->audioStartSeconds;
            source.audioDurationSeconds=owner->audioDurationSeconds;
            for (const auto* n:region.notes)
            {
                if (clock.size()<2 || !(n->durationSeconds>0)) {error="No source audio clock";return false;}
                auto note=*n;
                applyMeasuredContour(note,source,clock,region.offset,detector);
                if (std::none_of(note.contour.begin(),note.contour.end(),[](const auto& p){return p.voiced;}))
                    ++unvoiced;
                else
                    measured.push_back(std::move(note));
            }
        }
    }
    changes=std::move(measured);
    return true;
}

bool AnalysisService::reanalyseProjectSourcePitch(ProjectData& project,
                                                   const AnalysisConfig& config,
                                                   juce::String& error,
                                                   Progress progress,
                                                   AnalysisStatus* usedStatus)
{
    if(config.preserveTarget)
    {
        // A detector switch measures the source, not the score. Keep the exact
        // authoring knots (including shared/overhanging handles) and vibrato.
        error.clear();auto active=status(config);
        const auto detector=checkedDetector(active,config,error);
        if(detector==NativePitchDetector::unknown)return false;
        auto eligible=[](const TrackData& t){return trackShowsAllNativeRegions(t)&&!t.accompaniment&&!t.referenceOnly&&!t.scoreReferenceOnly;};
        auto audio=[](const ClipData& c){return c.sourceFile!=juce::File{}&&!c.sourceFile.hasFileExtension("mid;midi;ust;ustx;mpd;hjpx;hspx");};
        std::map<juce::String,std::vector<NoteData>> measured;
        for(const auto& t:project.tracks)if(eligible(t))for(const auto& c:t.clips)if(!isRawSpliceClip(t,c))
            for(const auto* o:clipSourceRegions(c))if(audio(*o))measured.try_emplace(o->sourceFile.getFullPathName());
        if(measured.empty()){error="No source recordings";return false;}
        size_t index=0;
        for(auto& [path,facts]:measured){
            if(!measureRecording(juce::File(path),{},config,active,facts,error,
                [&](double f){if(progress)progress((index+f)/measured.size());}))return false;
            ++index;
        }
        size_t updated=0;
        for(auto& t:project.tracks)if(eligible(t))for(auto& parent:t.clips)if(!isRawSpliceClip(t,parent)){
            auto refresh=[&](ClipData& owner,double offset){
                if(!audio(owner))return;
                const auto& facts=measured.at(owner.sourceFile.getFullPathName());
                const auto clock=nativeClipClock(owner);
                owner.nativeSourcePitch=nativeSourcePitchReference(facts,[](double x){return x;});
                owner.nativeSourcePitchComplete=true;owner.nativeSourcePitchPending=false;
                for(auto& n:parent.notes)if(!n.nativeUnpitched&&(&owner==&parent||n.clipPartId==owner.id)){
                    applyMeasuredContour(n,owner,clock,offset,detector);
                    ++updated;
                }
            };
            if(parent.parts.empty())refresh(parent,0.);else for(auto& part:parent.parts)refresh(part,part.startSeconds);
        }
        active.activeBackend=config.useAstra?"AstraF0":"FCPE";if(usedStatus)*usedStatus=active;
        if(progress)progress(1.);if(!updated)error="No pitched source notes";return updated>0;
    }
    std::map<juce::String, juce::File> files;
    for (const auto& track : project.tracks)
        for (const auto& clip : track.clips)
            for (const auto* source : clipSourceRegions(clip))
                if (source->sourceFile.existsAsFile())
                    files.try_emplace(source->sourceFile.getFullPathName(), source->sourceFile);
    if (files.empty())
    {
        error = "Source-pitch reanalysis has no readable media";
        return false;
    }
    std::map<juce::String, std::vector<NoteData>> analyses;
    juce::StringArray failures;
    auto fileIndex = std::size_t(0);
    AnalysisStatus current = status(config);
    for (const auto& [path, file] : files)
    {
        juce::String localError;
        auto analysed = analyse(file, config, localError, [&](double value)
        {
            if (progress) progress((static_cast<double>(fileIndex) + value)
                                   / static_cast<double>(files.size()));
        });
        if (!analysed.notes.empty())
        {
            current = analysed.status;
            analyses.emplace(path, std::move(analysed.notes));
        }
        else failures.add(file.getFileName() + ": " + localError);
        ++fileIndex;
    }
    auto updatedNotes = std::size_t(0);
    for (auto& track : project.tracks)
        for (auto& clip : track.clips)
        {
            auto parts = expandedClipParts(clip);
            for (auto& part : parts)
            {
                const auto found = analyses.find(part.sourceFile.getFullPathName());
                if (found == analyses.end()) continue;
                updatedNotes += applySourcePitch(part, found->second);
                for (auto& measured : part.notes)
                    if (const auto note = std::find_if(clip.notes.begin(), clip.notes.end(),
                        [&](const auto& n) { return n.id == measured.id; }); note != clip.notes.end())
                    {
                        note->sourceMidiCenter = measured.sourceMidiCenter;
                        note->sourcePitchMeasured = measured.sourcePitchMeasured;
                        note->pitchDetector = measured.pitchDetector;
                        note->midiNote = measured.midiNote;
                        note->contour = std::move(measured.contour);
                    }
            }
        }
    if (usedStatus != nullptr) *usedStatus = current;
    if (progress) progress(1.0);
    if (!failures.isEmpty()) error = failures.joinIntoString("\n");
    if (updatedNotes == 0)
    {
        if (error.isEmpty()) error = "Source-pitch reanalysis produced no aligned contours";
        return false;
    }
    return true;
}

juce::String AnalysisService::backendText(const AnalysisStatus& value)
{
    auto text = value.activeBackend;
    if (value.activeBackend.startsWith("GAME+"))
        text << " (GAME " << value.gameModel
             << ", " << value.activeInference << ")";
    return text;
}
}
