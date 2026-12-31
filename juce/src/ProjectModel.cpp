#include <atomic>
#include <future>
#include <thread>
#include "backend/MixedEnvelopeIO.h"
#include "TtsMaterialMove.h"
#include "JoinedVibratoBake.h"
#include "UtauPointCurve.h"
#include "backend/WcsNativeFlags.h"
#include "backend/WcsK0Compatibility.h"
#include "backend/CvvcPhonemeCache.h"
#include "NativeAudioTrim.h"
#include "NativeTimeHandles.h"
#include "NativeNoteJoin.h"
#include "NativeFragmentJoin.h"
#include "NativeAudioOverlap.h"
#include "NativeAudioLink.h"
#include "SpliceTiming.h"
#include "NativeOverlapConnection.h"
#include "NativeVirtualConnectionPlan.h"
#include "NativeVirtualGroupPlan.h"
#include "NativeVirtualRenderPlan.h"
#include "NativeVirtualChainExtension.h"
#include "NativeConsonantMergePlan.h"
#include "NativeCoupledSelectionMove.h"
#include "LegacyNativeSourceUsage.h"
#include "NativeConsonantMergeIO.h"
#include "NativeVirtualGroupIO.h"
#include "NativeSourceReplacementPlan.h"
#include "NativeAudioDisconnect.h"
#include "NativeUnpitchedRegions.h"
#include "DiffSingerParameterCurves.h"
#include "DiffSingerPitchHandles.h"
#include "ProjectModel.h"
#include "ImportedScoreReference.h"
#include "NativeMld5PitchCache.h"
#include "Mld5OriginalAnalysis.h"
#include "AudioEngine.h"
#include "backend/UstExchange.h"
#include "ProjectFileIO.h"
#include "HamoodProject.h"
#include "TrackGainEnvelope.h"
#include "ClipParts.h"
#include "Pinyin.h"
#include "SampleSettings.h"
#include "OttoMaterialIO.h"
#include "NativeContextMaterialViews.h"
#include "NativeDatasetAnnotation.h"
#include "NativeCvvcSyllablePlan.h"
#include "NativeScoreLyric.h"
#include "MaterialPreparationTasks.h"
#include "NativeMaterialSelectionPlan.h"
#include "NativeManualMaterialBridge.h"
#include "NativeNoteTiming.h"
#include "NativeSourceReplacementPlan.h"
#include <juce_cryptography/juce_cryptography.h>
#include "backend/UstImporter.h"
#include "backend/UtauRenderer.h"
#include "backend/AmplitudeEnvelopeCurve.h"
#include "backend/UtauMixEnvelope.h"
#include "backend/NsfHifiganRenderer.h"
#include "backend/AnalysisService.h"
#include "NativeSourceTimeMap.h"
#include "NativeNoteTiming.h"
#include "NativePitchIdentity.h"
#include "NativeAudioClipboard.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <tuple>

namespace hachi
{
namespace
{
// HACHI_FP_TRACE=1 attributes the state-codec cost (canonicalStateFingerprint and
// the toValueTree serialisation it shares with save/recovery). Off by default: the
// gate is read once and every mark below is a branch on a static bool.
bool projectCodecTraceEnabled()
{
    static const bool enabled = juce::SystemStats::getEnvironmentVariable("HACHI_FP_TRACE",{}).trim()=="1";
    return enabled;
}
bool projectCodecViewEnabled()
{
    static const bool enabled = juce::SystemStats::getEnvironmentVariable("HACHI_FP_VIEW",{}).trim()!="0";
    return enabled;
}
// HACHI_FP_TRACK_ANCHOR=0 restores the historical per-track state key, which
// wrote every clip's ABSOLUTE startSeconds. The default writes the clip's
// distance from that track's anchor (its earliest clip start) and never writes
// the anchor itself, so a rigid horizontal translation of a track serialises to
// the same bytes: the per-track preparation key then survives the move instead
// of rebuilding the whole track. Everything that can change what is rendered -
// the relative layout of the clips, and every note/envelope/curve field - still
// changes the bytes. Read once per process; a static bool on the hot path.
bool projectCodecTrackAnchorEnabled()
{
    static const bool enabled = juce::SystemStats::getEnvironmentVariable("HACHI_FP_TRACK_ANCHOR",{}).trim()!="0";
    return enabled;
}
// Quantise to 1 us (1/21 of a sample at 48 kHz) exactly like the waveform,
// peer-context and virtual-pitch keys do. Subtracting two different absolute
// origins in binary64 can differ by a few ULP, and without the quantisation
// "the same layout from another origin" would be written as different bytes.
double projectCodecAnchorRelativeSeconds(double time,double anchor)
{
    if(!std::isfinite(time)||!std::isfinite(anchor))return time;
    const auto relative=std::round((time-anchor)*1000000.0)/1000000.0;
    return relative==0.0?0.0:relative; // normalise -0.0 so the bytes are stable
}
double projectCodecTrackClipAnchor(const TrackData& track)
{
    bool found=false;double anchor=0.0;
    for(const auto& clip:track.clips)
        if(std::isfinite(clip.startSeconds)&&(!found||clip.startSeconds<anchor))
        {
            anchor=clip.startSeconds;found=true;
        }
    return found?anchor:0.0;
}
int& projectCodecTraceDepth()
{
    static thread_local int depth = 0;
    return depth;
}
double projectCodecTraceNow()
{
    return juce::Time::getMillisecondCounterHiRes();
}
void projectCodecTraceLine(const juce::String& text)
{
    std::fprintf(stderr,"HACHI_FP_TRACE %s\n",text.toRawUTF8());
}
void projectCodecCountTree(const ClipData& clip,int& clips,int& notes,int& parts)
{
    ++clips;
    notes+=static_cast<int>(clip.notes.size());
    for(const auto& part:clip.parts)projectCodecCountTree(part,clips,notes,parts);
    parts+=static_cast<int>(clip.parts.size());
}
juce::String projectCodecShape(const ProjectData& data)
{
    int clips=0,notes=0,parts=0;
    for(const auto& track:data.tracks)for(const auto& clip:track.clips)projectCodecCountTree(clip,clips,notes,parts);
    return "tracks="+juce::String(static_cast<int>(data.tracks.size()))
        +" clips="+juce::String(clips)+" notes="+juce::String(notes)+" parts="+juce::String(parts);
}
// Per-clip codec workers are intentionally NOT implemented: see the measurement
// note in ProjectModel::toValueTree. The codec is bound by JUCE's global
// StringPool lock, so extra threads only add contention.
}

juce::String trackTypeName(TrackType type)
{
    switch(type){case TrackType::hachi:return "hachi";case TrackType::utau:return "utau";case TrackType::diffSinger:return "diffsinger";}return "hachi";
}
std::optional<TrackType> parseTrackType(const juce::String& name)
{
    const auto value=name.trim().toLowerCase();
    if(value=="hachi"||value=="hachishifter")return TrackType::hachi;
    if(value=="utau")return TrackType::utau;
    if(value=="diffsinger"||value=="diff-singer")return TrackType::diffSinger;
    return {};
}
TrackType effectiveTrackType(const TrackData& track)
{
    if(track.trackType)return *track.trackType;
    // Compatibility for raw legacy DTOs only. Model adoption/load freezes this
    // result, so later voicebank/filesystem changes cannot reinterpret a track.
    if(track.accompaniment)return TrackType::hachi;
    if(track.pitchAlgorithm==PitchAlgorithm::utau)
        return track.utauMode==UtauMode::mou&&track.voicebankDirectory.getChildFile("dsconfig.yaml").existsAsFile()?TrackType::diffSinger:TrackType::utau;
    const auto legacyBank=track.pitchAlgorithm==PitchAlgorithm::nsfHifigan&&!track.nativeNsfAudio
        &&(utauModeUsesRegions(track.utauMode)||track.voicebankDirectory.isDirectory())
        &&!track.voicebankDirectory.getChildFile("dsconfig.yaml").existsAsFile();
    return legacyBank&&(track.outputEngine==UtauOutputEngine::inherit||track.outputEngine==UtauOutputEngine::pcNsfHifigan)?TrackType::utau:TrackType::hachi;
}
namespace
{
// Defaults for newly authored tracks. Project loading keeps its own legacy mode rules.
void configureNewTrackType(TrackData& track, TrackType type, UtauMode utauMode = UtauMode::mou)
{
    track.trackType=type;
    if(type==TrackType::hachi){track.pitchAlgorithm=defaultPitchAlgorithm();track.nativeNsfAudio=true;track.renderOrder=defaultRenderOrder();}
    else
    {
        track.pitchAlgorithm = PitchAlgorithm::utau;
        track.nativeNsfAudio = false;
        track.utauMode = type == TrackType::diffSinger ? UtauMode::mou : utauMode;
    }
}
}
PitchAlgorithm defaultPitchAlgorithm(const juce::File& modelDirectory)
{
    // MLD5 needs no ONNX model download and starts far faster than the neural
    // vocoder, so it is the default for new tracks and for export. A missing
    // model is a configuration error, never an implicit engine switch.
    juce::ignoreUnused(modelDirectory);
    return PitchAlgorithm::mld5;
}
int pitchAlgorithmPickerItem(PitchAlgorithm algorithm)
{
    switch (algorithm)
    {
        case PitchAlgorithm::mld5: return 1;
        case PitchAlgorithm::nsfHifigan: return 2;
        case PitchAlgorithm::world: return 3;
        case PitchAlgorithm::vocalShifter: return 4;
        case PitchAlgorithm::mld3: return 5;
        case PitchAlgorithm::utau: return 7;
        case PitchAlgorithm::mld3Smooth: return 13;
        default: if(auto* c=wcsChoice(algorithm))return c->id;break;
    }
    return pitchAlgorithmPickerItem(defaultPitchAlgorithm());
}

PitchAlgorithm defaultImportedPitchAlgorithm(const juce::PropertySet* preferences)
{
    const auto item = preferences != nullptr
        ? preferences->getIntValue("import.algorithm", pitchAlgorithmPickerItem(defaultPitchAlgorithm()))
        : pitchAlgorithmPickerItem(defaultPitchAlgorithm());
    switch (item)
    {
        case 1: return PitchAlgorithm::mld5;
        case 2: return PitchAlgorithm::nsfHifigan;
        case 3: return PitchAlgorithm::world;
        case 4: return PitchAlgorithm::vocalShifter;
        case 5: return PitchAlgorithm::mld3;
        case 13: return PitchAlgorithm::mld3Smooth;
        default: if(auto* c=wcsPickerChoice(item))return c->algorithm;return defaultPitchAlgorithm();
    }
}

juce::String nativeSegmentRoleName(NativeSegmentRole role)
{
    switch (role)
    {
        case NativeSegmentRole::consonant: return "consonant";
        case NativeSegmentRole::vowel: return "vowel";
        case NativeSegmentRole::transition: return "transition";
        case NativeSegmentRole::silence: return "silence";
        case NativeSegmentRole::breath: return "breath";
        case NativeSegmentRole::noise: return "noise";
        case NativeSegmentRole::ending: return "ending";
        case NativeSegmentRole::unknown: break;
    }
    return "unknown";
}

NativeSegmentRole parseNativeSegmentRole(const juce::String& value)
{
    const auto role = value.trim().toLowerCase();
    if (role == "consonant") return NativeSegmentRole::consonant;
    if (role == "vowel") return NativeSegmentRole::vowel;
    if (role == "transition") return NativeSegmentRole::transition;
    if (role == "silence") return NativeSegmentRole::silence;
    if (role == "breath") return NativeSegmentRole::breath;
    if (role == "noise") return NativeSegmentRole::noise;
    if (role == "ending") return NativeSegmentRole::ending;
    return NativeSegmentRole::unknown;
}

namespace
{
// Diagnostic-only: forces every note's drift factor for one process so the
// character/tuning trade-off can be measured on the SAME saved project without
// rewriting it. Never changes saved data, source facts or the clock.
const float diagnosticDriftOverride = []
{
    const auto value = juce::SystemStats::getEnvironmentVariable("HACHI_DRIFT_OVERRIDE", {}).trim();
    return value.isEmpty() ? -1.0f : juce::jlimit(0.0f, 2.0f, value.getFloatValue());
}();
}
static float legacyContourCents(const NoteData& note, const PitchPoint& point)
{
    if (point.hasManualTarget) return point.manualTargetCents;

    // Melodyne stores an exact zero for notes flattened with the pitch
    // modulation tool.  Some analysed source points do not contain a separate
    // pitchWithoutVibrato curve (it is byte-for-byte equal to pitchCent), so
    // the generic drift/modulation decomposition would otherwise leave the
    // original contour untouched.  Treat the saved zero as the authoritative
    // flat-note edit for both display and rendering.
    if (note.modulation <= 1.0e-4f) return 0.0f;

    // MLD5_ALGORITHM §3.7 / 04-03 §3.7: the slow band is scaled by BOTH
    // factors. Melodyne's pitch cache applies the modulation factor to the
    // whole de-vibrato curve and then the drift factor to its smoothed part, so
    // the audible slow coefficient is modulation x drift, never "either one".
    // With modulation == 1 this is algebraically the previous expression, so a
    // note that stores the ordinary factors is untouched by this change.
    const auto drift = diagnosticDriftOverride >= 0.f ? diagnosticDriftOverride : note.drift;
    return note.modulation * (drift * point.withoutVibratoCents
        + (point.relativeCents - point.withoutVibratoCents));
}

static bool usesCleanMaterialPitch(const NoteData& n)
{
    return n.nativeMaterialPitchVersion == 1 && n.nativeSourceTrendTranspose && n.sourcePitchMeasured
        && n.sourceMidiCenter >= 0 && !n.nativeUnpitched && n.pronunciationKind == PronunciationKind::normal;
}

std::vector<float> renderedContourCents(const NoteData& note)
{
    std::vector<float> result;
    result.reserve(note.contour.size());
    for (const auto& p : note.contour) result.push_back(legacyContourCents(note, p));
    if (usesCleanMaterialPitch(note))
        nativeMld5Pitch::apply(note.contour, note.midiNote, note.modulation,
            diagnosticDriftOverride >= 0.f ? diagnosticDriftOverride : note.drift, result);
    return result;
}

float renderedPitchCents(const NoteData& note, const PitchPoint& point)
{
    if (!usesCleanMaterialPitch(note) || point.hasManualTarget || !point.voiced || note.contour.empty())
        return legacyContourCents(note, point);
    // Compatibility entry for isolated queries (including copies of knots).
    // Frame/point loops must use the immutable per-note batch once instead.
    const auto values = renderedContourCents(note);
    const auto it = std::lower_bound(note.contour.begin(), note.contour.end(), point.timeSeconds,
        [](const auto& p, double t){return p.timeSeconds < t;});
    if (it == note.contour.end()) return values.back();
    const auto k = static_cast<std::size_t>(it - note.contour.begin());
    if (it->timeSeconds == point.timeSeconds)
    {
        // Equal-time left/right corners are legal. A direct query must address
        // its own knot rather than both sides receiving lower_bound's first.
        auto match=k;
        for (auto i=k; i<note.contour.size() && note.contour[i].timeSeconds==point.timeSeconds; ++i)
        {
            const auto& p=note.contour[i];
            if (&p==&point) return values[i];
            if (p.relativeCents==point.relativeCents && p.voiced==point.voiced && !p.hasManualTarget) match=i;
        }
        return values[match];
    }
    if (k == 0) return values[k];
    const auto& previous = note.contour[k-1];
    if (!previous.voiced || !it->voiced) return legacyContourCents(note, point);
    const auto u = (point.timeSeconds - previous.timeSeconds) / (it->timeSeconds - previous.timeSeconds);
    return static_cast<float>(values[k-1] + (values[k]-values[k-1])*u);
}

float shapedSegmentProgress(PitchCurveShape shape, float u,
                            float bezierX1, float bezierY1,
                            float bezierX2, float bezierY2)
{
    u = juce::jlimit(0.0f, 1.0f, u);
    switch (shape)
    {
        case PitchCurveShape::smooth: return u * u * (3.0f - 2.0f * u);
        case PitchCurveShape::easeIn: return u * u;
        case PitchCurveShape::easeOut: return 1.0f - (1.0f - u) * (1.0f - u);
        case PitchCurveShape::customBezier: break;
        // A contour-wide shape has no per-segment answer: whoever owns a whole
        // contour handles that one, and everything else is a straight line.
        case PitchCurveShape::natural:
        case PitchCurveShape::linear:
        default: return u;
    }
    // Invert the Bezier X component to turn the normalised timeline U into the
    // curve parameter T, then evaluate Y.  Newton iteration is fast for
    // ordinary handles; bisection is the fallback around flat derivatives.
    const auto x1 = juce::jlimit(0.0f, 1.0f, bezierX1);
    const auto x2 = juce::jlimit(0.0f, 1.0f, bezierX2);
    const auto cubic = [](float t, float first, float second)
    {
        const auto inverse = 1.0f - t;
        return 3.0f * inverse * inverse * t * first
            + 3.0f * inverse * t * t * second + t * t * t;
    };
    const auto derivative = [](float t, float first, float second)
    {
        const auto inverse = 1.0f - t;
        return 3.0f * inverse * inverse * first
            + 6.0f * inverse * t * (second - first)
            + 3.0f * t * t * (1.0f - second);
    };
    auto parameter = u;
    for (auto iteration = 0; iteration < 6; ++iteration)
    {
        const auto slope = derivative(parameter, x1, x2);
        if (std::abs(slope) < 1.0e-5f) break;
        const auto candidate = parameter - (cubic(parameter, x1, x2) - u) / slope;
        if (candidate < 0.0f || candidate > 1.0f) break;
        parameter = candidate;
    }
    auto lower = 0.0f;
    auto upper = 1.0f;
    for (auto iteration = 0; iteration < 18; ++iteration)
    {
        if (cubic(parameter, x1, x2) < u) lower = parameter;
        else upper = parameter;
        parameter = (lower + upper) * 0.5f;
    }
    return cubic(parameter, bezierY1, bezierY2);
}

juce::String utauModeLabel(UtauMode mode)
{
    return mode == UtauMode::jie ? juce::String::fromUTF8("界•UTAU")
         : mode == UtauMode::mou ? juce::String::fromUTF8("谋•UTAU")
                                 : juce::String("UTAU");
}

juce::String utauModeKey(UtauMode mode)
{
    // "utau4" is what 界 has always been called in project files and over
    // MCP, so it stays exactly that; only the new mode needs a new word.
    return mode == UtauMode::jie ? juce::String("utau4")
         : mode == UtauMode::mou ? juce::String("utaumou")
                                 : juce::String("utau");
}

int utauModePickerItem(UtauMode mode)
{
    return mode == UtauMode::jie ? 8 : mode == UtauMode::mou ? 9 : 7;
}

std::optional<UtauMode> utauModeForPickerItem(int itemId)
{
    switch (itemId)
    {
        case 7: return UtauMode::classic;
        case 8: return UtauMode::jie;
        case 9: return UtauMode::mou;
        default: return std::nullopt;
    }
}

float scaledEnvelopeGainDb(float gainDb, double factor)
{
    // Silence is silence however it is scaled, and the renderer reads anything
    // at or below -60 dB as nothing at all.
    if (gainDb <= -59.9f || factor <= 1.0e-9) return -60.0f;
    const auto level = std::pow(10.0, gainDb / 20.0) * factor;
    if (level <= 1.0e-4) return -60.0f;
    // The same ceiling the UST importer writes envelopes against: +12 dB is
    // 400%, which is as far as a base of 200 can take a point already at 200%.
    return juce::jlimit(-60.0f, 12.0f, static_cast<float>(20.0 * std::log10(level)));
}

std::vector<AmplitudeEnvelopePoint> scaledAmplitudeEnvelope(
    const std::vector<AmplitudeEnvelopePoint>& points, float basePercent)
{
    auto scaled = points;
    const auto factor = juce::jlimit(0.0f, 200.0f, basePercent) / 100.0;
    if (std::abs(factor - 1.0) < 1.0e-9) return scaled;
    for (auto& point : scaled) point.gainDb = scaledEnvelopeGainDb(point.gainDb, factor);
    return scaled;
}

std::vector<AmplitudeEnvelopePoint> unscaledAmplitudeEnvelope(
    const std::vector<AmplitudeEnvelopePoint>& points, float basePercent)
{
    auto plain = points;
    const auto factor = juce::jlimit(0.0f, 200.0f, basePercent) / 100.0;
    if (std::abs(factor - 1.0) < 1.0e-9 || factor <= 1.0e-9) return plain;
    for (auto& point : plain) point.gainDb = scaledEnvelopeGainDb(point.gainDb, 1.0 / factor);
    return plain;
}

UtauMode parseUtauMode(const juce::String& text)
{
    const auto value = text.trim().toLowerCase();
    if (value == "utau4" || value == "jie") return UtauMode::jie;
    if (value == "utaumou" || value == "mou") return UtauMode::mou;
    return UtauMode::classic;
}

const std::vector<FlagCurveKind>& flagCurveKinds()
{
    // Ordered as they are offered: the formant shift first, since it is what a
    // curve is usually wanted for, then the rest of the timbre controls.
    static const std::vector<FlagCurveKind> kinds {
        { "g",  "共振峰平移", -50.0f,  50.0f },
        { "MT", "WCS 张力", -100.0f, 100.0f },
        { "MO", "WCS 开口度", -100.0f, 100.0f },
        { "MB", "WCS 元音气声", -100.0f, 100.0f },
        { "Mt", "MO 声源紧张度",      -100.0f, 100.0f },
        { "Rd", "声门 Rd",    -100.0f, 100.0f },
        { "Mo", "MO 开口度",     -100.0f, 100.0f },
        { "ME", "共振峰强调", -100.0f, 100.0f },
        { "Mr", "歌手共振峰", -100.0f, 100.0f },
        { "MH", "高频滚降",   -100.0f, 100.0f },
        { "Mq", "高次谐波滚降", 0.0f,  100.0f },
        { "Mf", "共振峰调谐",   0.0f,  100.0f },
        { "Mg", "MO 颗粒低吼", 0, 100 }, { "Mc", "MO 粗糙度", 0, 100 },
        { "MG", "WCS 低吼", 0, 100 }, { "MC", "WCS 粗糙度", 0, 100 },
        { "Mb", "MO 气声",   -100.0f, 100.0f },
        { "Ab", "全帧气声",   -100.0f, 100.0f },
        { "Md", "干燥度",     -100.0f, 100.0f },
        { "Mn", "噪声平滑",   -100.0f, 100.0f },
        { "NA", "鼻音度",     -100.0f, 100.0f },
        { "RG", "自动混声",   -100.0f, 100.0f },
        { "b",  "清辅音噪声",  -20.0f, 100.0f, true },
        { "bh", "辅音区谐波",  -20.0f, 100.0f, true },
        // 嘶吼 is not a frame parameter like the rest of these: the engine runs
        // it on the finished mix and reads this curve for its depth, sample by
        // sample.  Drawn in the same lane all the same -- one way to shape a
        // flag, whichever end of the engine reads it.
        { "MY", "嘶吼",          0.0f, 100.0f }
    };
    return kinds;
}

const std::vector<FlagCurveKind>& reFlagCurveKinds()
{
    static const std::vector<FlagCurveKind> kinds {
        {"RE:B","周期／噪声混合",0,100,false,50}, {"RE:g","共振峰平移",-100,100},
        {"RE:t","音高偏移（音分）",-1200,1200}, {"RE:P","归一化强度",0,100,false,86},
        {"RE:h","混合前平滑",0,100}, {"RE:H","输出平滑",0,100},
        {"RE:c","混合前居中平滑",0,100,false,50}, {"RE:C","一级居中平滑",0,100},
        {"RE:D","二级居中平滑",0,100}, {"RE:E","三级居中平滑",0,100},
        {"RE:F","基频滤波倍数",0,35,false,1}, {"RE:RL","滤波频点",0,9},
        {"RE:X","波形指数",0.1f,4,false,1}
    };
    return kinds;
}

const std::vector<FlagCurveKind>& nativeWcsFlagCurveKinds()
{
    static const std::vector<FlagCurveKind> kinds{
        {"WCS:g","共振峰平移",-50,50},{"WCS:Mo","MO 开口度",-100,100},
        {"WCS:ME","共振峰强调",-100,100},{"WCS:Mr","歌手共振峰",-100,100},
        {"WCS:NA","鼻音度",-100,100},{"WCS:Mt","MO 声源紧张度",-100,100},{"WCS:Mb","MO 气声",-100,100},
        {"WCS:Mg","MO 颗粒低吼",0,100},{"WCS:Mc","MO 粗糙度",0,100},
        {"WCS:MG","WCS 低吼",0,100},{"WCS:MC","WCS 粗糙度",0,100},{"WCS:MO","WCS 开口度",-100,100},{"WCS:MT","WCS 张力",-100,100},{"WCS:MB","WCS 元音气声",-100,100}};
    return kinds;
}

const std::vector<FlagCurveKind>& hifisamplerFlagCurveKinds()
{
    // Namespace avoids changing the ranges/units of saved WCSNDM curves.
    static const std::vector<FlagCurveKind> kinds {
        {"HIFI:g", "共振峰 / 性别", -600, 600},
        {"HIFI:Hb", "气声 / 噪声", 0, 500, false, 100},
        {"HIFI:Hv", "谐波 / 实声", 0, 150, false, 100},
        {"HIFI:Ht", "张力", -100, 100},
        {"HIFI:HG", "嘶吼 / 沙哑", 0, 100},
        {"HIFI:P", "响度归一化强度", 0, 100, false, 100},
        {"HIFI:t", "音高偏移（音分）", -1200, 1200},
        {"HIFI:A", "随音高变化调制振幅", -100, 100}
    };
    return kinds;
}

const std::vector<FlagCurveKind>& diffSingerFlagCurveKinds()
{
    static const std::vector<FlagCurveKind> kinds {
        { "DS:DYN", "响度（0.1 dB）", -240, 120 },
        { "DS:GENC", "共振峰 / 性别", -100, 100 },
        { "DS:VELC", "发音速度", 0, 200, false, 100 },
        { "DS:ENE", "能量偏移", -100, 100 },
        { "DS:BREC", "气声偏移", -100, 100 },
        { "DS:TENC", "张力偏移", -100, 100 },
        { "DS:VOIC", "实声偏移（100 为零偏移）", 0, 100, false, 100 },
        { "DS:PEXP", "音高表现（生成 pitch 时）", 0, 100, false, 100 },
        { "DS:SHFC", "音区偏移（音分）", -1200, 1200 }
    };
    return kinds;
}

const std::vector<FlagCurveKind>& diffSingerParameterKinds()
{
    static const std::vector<FlagCurveKind> kinds {
        {"DS:ABS:ENE", "能量实参（dB）", -96, 0, false, -40},
        {"DS:ABS:BREC", "气声实参（dB）", -96, 0, false, -40},
        {"DS:ABS:TENC", "张力实参（模型单位）", -10, 10},
        {"DS:ABS:VOIC", "实声量实参（dB）", -96, 0, false, -40}
    };
    return kinds;
}

const FlagCurveKind& flagCurveKindFor(const juce::String& flag)
{
    for(const auto& kind:reFlagCurveKinds())if(flag==kind.flag)return kind;
    for(const auto& kind:nativeWcsFlagCurveKinds())if(flag==kind.flag)return kind;
    for (const auto& kind : hifisamplerFlagCurveKinds())
        if (flag == kind.flag) return kind;
    for (const auto& kind : diffSingerParameterKinds())
        if (isDiffSingerParameter(flag) && flag.fromLastOccurrenceOf(":", false, false)
            == juce::String(kind.flag).fromLastOccurrenceOf(":", false, false)) return kind;
    for (const auto& kind : diffSingerFlagCurveKinds())
        if (flag == kind.flag) return kind;
    static const FlagCurveKind colour { "DS:CLR:", "音色混合权重（%）", 0, 100 };
    if (flag.startsWith("DS:CLR:")) return colour;
    for (const auto& kind : flagCurveKinds())
        if (flag == kind.flag) return kind;
    return flagCurveKinds().front();
}

std::vector<FlagCurvePoint> flagCurvePointsFor(const NoteData& note,
                                               const juce::String& flag)
{
    for (const auto& curve : note.utauFlagCurves)
        if (curve.flag == flag) return curve.points;
    if (flag.startsWith("HIFI:")) return flagCurvePointsFor(note, flag.substring(5));
    if (flag.startsWith("DS:ABS:")) return flagCurvePointsFor(note, "DS:REF:"+flag.substring(7));
    if (flag.startsWith("DS:REF:")) return flagCurvePointsFor(note, "DS:AUTO:"+flag.substring(7));
    return {};
}

std::vector<std::pair<juce::String, std::vector<std::pair<double, double>>>>
sampleDiffSingerFlagCurves(const NoteData& note)
{
    std::vector<std::pair<juce::String, std::vector<std::pair<double, double>>>> result;
    auto all = note.utauFlagCurves;
    for (const auto& kind : diffSingerParameterKinds()) {
        // Automatic snapshots are display/persistence metadata, not frozen synthesis inputs.
        const auto code = juce::String(kind.flag).substring(7);
        const auto explicitBase = std::any_of(note.utauFlagCurves.begin(), note.utauFlagCurves.end(),
            [&](const auto& c) { return !c.points.empty() && (c.flag == kind.flag || c.flag == "DS:REF:"+code); });
        const auto base = explicitBase ? flagCurvePointsFor(note, kind.flag) : std::vector<FlagCurvePoint>{};
        if (!base.empty()) all.push_back({kind.flag, base});
    }
    std::set<juce::String> emitted;
    for (const auto& curve : all)
    {
        if (!curve.flag.startsWith("DS:") || curve.points.empty()) continue;
        if (curve.flag.startsWith("DS:REF:") || curve.flag.startsWith("DS:PTS:") || curve.flag.startsWith("DS:AUTO:")) continue;
        if (!note.utauFlagCurveEnabled && !curve.flag.startsWith("DS:ABS:")) continue;
        if (!emitted.insert(curve.flag).second) continue;
        std::vector<std::pair<double, double>> sampled;
        for (std::size_t i = 0; i < curve.points.size(); ++i)
        {
            const auto& point = curve.points[i];
            if (i > 0 && point.shape != PitchCurveShape::linear)
            {
                const auto from = curve.points[i-1].timeSeconds;
                const auto steps = juce::jlimit(2, 6500, static_cast<int>(std::ceil((point.timeSeconds-from)/.005)));
                for (int step = 1; step < steps; ++step)
                {
                    const auto time = from + (point.timeSeconds-from)*step/steps;
                    sampled.emplace_back(time, flagCurveValueAt(curve.points, time));
                }
            }
            sampled.emplace_back(point.timeSeconds, point.value);
        }
        result.emplace_back(curve.flag, std::move(sampled));
    }
    return result;
}

float flagCurveValueAt(const std::vector<FlagCurvePoint>& points, double timeSeconds)
{
    if (points.empty()) return 0.0f;
    if (timeSeconds <= points.front().timeSeconds) return points.front().value;
    if (timeSeconds >= points.back().timeSeconds) return points.back().value;
    const auto right = std::upper_bound(points.begin(), points.end(), timeSeconds,
        [](double value, const FlagCurvePoint& point)
        {
            return value < point.timeSeconds;
        });
    if (right == points.begin()) return points.front().value;
    if (right == points.end()) return points.back().value;
    const auto& next = *right;
    const auto& left = *std::prev(right);
    const auto span = next.timeSeconds - left.timeSeconds;
    if (span <= 1.0e-9) return next.value;
    const auto u = static_cast<float>((timeSeconds - left.timeSeconds) / span);
    // The shape belongs to the segment arriving at a point, as on the pitch
    // line, so the first point never has its own shape consulted.
    const auto shaped = shapedSegmentProgress(next.shape, u, next.bezierX1,
                                              next.bezierY1, next.bezierX2,
                                              next.bezierY2);
    return left.value + (next.value - left.value) * shaped;
}

float diffSingerPitchOffsetAt(const NoteData& note, double time)
{
    return note.diffSingerPitchOffset.empty() ? 0.0f : evaluatePitchCurve(note.diffSingerPitchOffset, time);
}

static bool hasAuthoredNativeSourceTarget(const NoteData& note)
{
    return note.nativePitchHandlesPlaced||!note.pitchControlPoints.empty()
        ||std::any_of(note.contour.begin(),note.contour.end(),[](const auto& point){return point.hasManualTarget;});
}

std::vector<PitchCurveEditPoint> ownPitchPoints(const NoteData& note)
{
    if (!note.pitchControlPoints.empty()) return note.pitchControlPoints;
    // The contour as the renderer reads it: every point, joined straight.
    std::vector<PitchCurveEditPoint> points;
    points.reserve(note.contour.size());
    const auto target = usesCleanMaterialPitch(note) ? renderedContourCents(note) : std::vector<float>{};
    for (std::size_t i = 0; i < note.contour.size(); ++i)
    {
        const auto& point = note.contour[i];
        PitchCurveEditPoint own { point.timeSeconds,
                                  note.midiNote + (target.empty() ? legacyContourCents(note, point) : target[i]) / 100.0f };
        own.shape = PitchCurveShape::linear;
        points.push_back(own);
    }
    if (points.empty())
        points = { { 0.0, note.midiNote }, { note.durationSeconds, note.midiNote } };
    const auto earlier=[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;};
    if(!std::is_sorted(points.begin(),points.end(),earlier))std::stable_sort(points.begin(),points.end(),earlier);
    return points;
}

float SharedPitchLine::midiAt(double absoluteSeconds) const
{
    if (pieces.empty()) return 60.0f;
    // Pieces are ordered. upper_bound preserves the old LAST-equal boundary
    // ownership without walking every earlier piece for each 1ms sample.
    const auto right=std::upper_bound(pieces.begin(),pieces.end(),absoluteSeconds,
        [](double time,const auto& piece){return time<piece.from;});
    const auto piece=right==pieces.begin()?pieces.begin():std::prev(right);
    return evaluatePitchCurve(piece->points, absoluteSeconds);
}

std::vector<double> SharedPitchLine::cornersBetween(double from, double to) const
{
    std::vector<double> corners { from };
    for (std::size_t index = 0; index < pieces.size(); ++index)
    {
        const auto start = index == 0 ? -std::numeric_limits<double>::infinity()
                                      : pieces[index].from;
        const auto end = index + 1 < pieces.size() ? pieces[index + 1].from
                                                   : std::numeric_limits<double>::infinity();
        if (index > 0 && start > from && start < to) corners.push_back(start);
        const auto lower=std::max(from,start),upper=std::min(to,end);
        if(upper<=lower)continue;
        const auto& points=pieces[index].points;
        const auto first=std::upper_bound(points.begin(),points.end(),lower,
            [](double time,const auto& point){return time<point.timeSeconds;});
        for(auto point=first;point!=points.end()&&point->timeSeconds<upper;++point)
            corners.push_back(point->timeSeconds);
    }
    corners.push_back(to);
    std::sort(corners.begin(), corners.end());
    corners.erase(std::unique(corners.begin(), corners.end(), [](double left, double right)
    {
        return std::abs(left - right) < 1.0e-9;
    }), corners.end());
    return corners;
}

static SharedPitchLines nativeSharedPitchLines(const TrackData& track,
    const juce::String& replacedNoteId, const std::vector<PitchCurveEditPoint>* replacedPoints,
    bool envelopeGrouping,const std::unordered_set<juce::String>* requested=nullptr,juce::Range<double> required={},bool membershipOnly=false)
{
    struct Entry
    {
        juce::String id;
        double start, end;
        bool edited;
        bool independent;
        bool handlesPlaced;
        bool scoreLocked;
        std::vector<PitchCurveEditPoint> points;
        bool noAudioScoreBarrier=false;
        const NoteData* deferred=nullptr;
        juce::String hardNext,hardPrevious;
    };
    std::map<juce::String, std::vector<Entry>> groups;
    std::set<juce::String> physicalSourceGroups;
    // Optional diagnostic timing for this hot path only.
    const auto pitchTracePath=juce::SystemStats::getEnvironmentVariable("HACHI_PITCH_TRACE",{});
    const auto pitchTraceStart=juce::Time::getMillisecondCounterHiRes();
    const auto pitchTrace=[&](const juce::String& stage)
    {if(pitchTracePath.isEmpty())return;juce::File(pitchTracePath).appendText("pitch "+track.id+" "+stage
        +" elapsed_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-pitchTraceStart,3)+"\n");};
    // Expanded owners must outlive deferred point extraction. Keep them
    // only for a scoped preview; normal rendering uses its original lifetime.
    std::vector<std::vector<ClipData>> retainedOwners;
    for (const auto& parent : track.clips)
    {
        // Avoid expandedClipParts' by-value deep copy for the common clip with
        // no parts: this loop runs for every clip of every track on load.
        std::vector<ClipData> expandedStorage;
        std::vector<const ClipData*> expandedViews;
        if (parent.parts.empty()) expandedViews.push_back(&parent);
        else
        {
            expandedStorage = expandedClipParts(parent);
            expandedViews.reserve(expandedStorage.size());
            for (const auto& part : expandedStorage) expandedViews.push_back(&part);
        }
        for (const auto* expandedPtr : expandedViews)
        {
            const auto& clip = *expandedPtr;
            for (const auto& note : clip.notes)
            {
                if (note.nativeUnpitched) continue;
                const auto replaced = replacedPoints && note.id == replacedNoteId && !replacedPoints->empty();
                Entry entry {note.id, clip.startSeconds + note.startSeconds,
                    clip.startSeconds + note.startSeconds + note.durationSeconds,
                    replaced || note.materialTargetPitchLocked || (!membershipOnly&&!nativePitchIsUnedited(note)), note.nativeIndependentPitch && !envelopeGrouping,
                    replaced || note.nativePitchHandlesPlaced, note.materialTargetPitchLocked,
                    (requested||membershipOnly)?std::vector<PitchCurveEditPoint>{}:replaced ? *replacedPoints : ownPitchPoints(note)};
                if(requested)entry.deferred=&note;
                if(!envelopeGrouping){
                    if(!note.connectedToNext)entry.hardNext=note.originallySoftNextNoteId;
                    if(!note.connectedToPrevious)entry.hardPrevious=note.originallySoftPreviousNoteId;
                }
                for (auto& point : entry.points) point.timeSeconds += entry.start;
                // ONE edit line per TRACK: every ordinary sounding note shares a
                // single continuous curve (pen/line/anchor operate on one line).
                // An explicit group id, a native audio-linked parent and an
                // unpitched/independent voice keep their own identity so their
                // geometry can never be mixed into the shared curve.
                const auto group = envelopeGrouping&&note.nativeLocalEnvelope&&!parent.nativeAudioLinked&&clip.nativePitchGroupId.isEmpty()
                    ? clip.id : clip.nativePitchGroupId.isNotEmpty() ? clip.nativePitchGroupId
                    : parent.nativeAudioLinked ? parent.id
                    : note.nativeUnpitched ? clip.id
                    : track.id;
                // A mixed native-audio group must not inherit negative PB from
                // an unrendered score rest/breath placeholder. Keep the original
                // host-only score protocol and all envelope grouping unchanged.
                const bool physicalSource=clip.sourceFile!=juce::File{}&&!clip.sourceFile.hasFileExtension("ust;ustx;mid;midi;mpd;hjpx;hspx");
                if(physicalSource)physicalSourceGroups.insert(group);
                const auto token=physicalSource?juce::String{}:note.label.trim().toLowerCase();
                const bool explicitBarrier=note.pronunciationKind==PronunciationKind::breath||token=="br"||token=="breath"||token=="rest"||token=="r"||token=="rr"||token=="sp"||token=="ap"||token=="ep"||token=="gs"||token=="cl"||token=="sil";
                entry.noAudioScoreBarrier=!physicalSource&&explicitBarrier;
                groups[group].push_back(std::move(entry));
            }
        }
        if(requested&&!expandedStorage.empty())retainedOwners.push_back(std::move(expandedStorage));
    }
    pitchTrace("entries ready groups="+juce::String(static_cast<int>(groups.size())));
    SharedPitchLines result;
    for (auto& [group, entries] : groups)
    {
        if(!envelopeGrouping&&physicalSourceGroups.count(group))
            std::erase_if(entries,[](const auto& entry){return entry.noAudioScoreBarrier;});
        if(entries.empty())continue;
        std::stable_sort(entries.begin(), entries.end(), [](const auto& a, const auto& b)
        { return a.start < b.start; });
        // Independent seams may share a line beyond either immediate neighbour;
        // conservatively resolve that entire group in the existing order.
        const bool scoped=requested&&std::none_of(entries.begin(),entries.end(),[](const auto& e){return e.independent;});
        const auto hardSeam=[](const Entry& a,const Entry& b){
            return a.hardNext.isNotEmpty()&&a.hardNext==b.id&&b.hardPrevious==a.id;
        };
        for (std::size_t first = 0; first < entries.size();)
        {
            auto last = first;
            // Independent overlapping voices cannot be collapsed into one F0.
            while (last + 1 < entries.size() && !entries[last].independent && !entries[last + 1].independent
                && !hardSeam(entries[last],entries[last+1])
                && entries[last + 1].start >= entries[last].end - .002)
                ++last;
            if(requested)
            {
                if(scoped&&std::none_of(entries.begin()+first,entries.begin()+last+1,[&](const auto& e){return requested->contains(e.id);}))
                {first=last+1;continue;}
                // A single monophonic chain can span minutes. In an editor
                // projection, retain every control of the requested members,
                // plus the two nearest *distinct* times on either side. This
                // covers both secants of a Hermite tangent, including all ties.
                double lo=required.getStart(),hi=required.getEnd();
                bool windowed=scoped&&last-first>64;
                if(windowed)for(auto i=first;i<=last;++i)
                {
                    const auto& e=entries[i];const auto& n=*e.deferred;
                    const auto& controls=replacedPoints&&e.id==replacedNoteId&&!replacedPoints->empty()?*replacedPoints:n.pitchControlPoints;
                    if(!std::is_sorted(controls.begin(),controls.end(),[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;})){windowed=false;break;}
                    if(!requested->contains(e.id))continue;
                    lo=std::min(lo,e.start);hi=std::max(hi,std::max(e.end,i<last?entries[i+1].start:e.end));
                    if(i==first||i==last){windowed=false;break;}
                    if(!controls.empty()){lo=std::min(lo,e.start+controls.front().timeSeconds);hi=std::max(hi,e.start+controls.back().timeSeconds);}
                    else for(const auto& p:n.contour){lo=std::min(lo,e.start+p.timeSeconds);hi=std::max(hi,e.start+p.timeSeconds);}
                }
                // When any member can overhang the requested score interval,
                // include its entire control range. Adjacent guards are chosen
                // globally by actual time rather than by nominal note order.
                if(windowed)
                {
                    double l1=-std::numeric_limits<double>::infinity(),l2=l1,r1=-l1,r2=r1;
                    const auto guard=[&](double t){
                        if(t<lo){if(t>l1){l2=l1;l1=t;}else if(t<l1&&t>l2)l2=t;}
                        if(t>hi){if(t<r1){r2=r1;r1=t;}else if(t>r1&&t<r2)r2=t;}
                    };
                    for(auto i=first;i<=last;++i)
                    {
                        const auto& e=entries[i];const auto& n=*e.deferred;
                        if(requested->contains(e.id))continue;
                        if(!n.pitchControlPoints.empty())for(const auto& p:n.pitchControlPoints)guard(e.start+p.timeSeconds);
                        else if(!n.contour.empty())for(const auto& p:n.contour)guard(e.start+p.timeSeconds);
                        else{guard(e.start);guard(e.end);}
                    }
                    lo=l2;hi=r2;
                }
                for(auto i=first;i<=last;++i)
                {
                    auto& e=entries[i];
                    if(windowed&&!requested->contains(e.id))
                    {
                        const auto& n=*e.deferred;
                        if(!n.pitchControlPoints.empty()&&(e.start+n.pitchControlPoints.back().timeSeconds<lo||e.start+n.pitchControlPoints.front().timeSeconds>hi))continue;
                        if(n.pitchControlPoints.empty()&&!n.contour.empty()&&std::none_of(n.contour.begin(),n.contour.end(),[&](const auto& p){return e.start+p.timeSeconds>=lo&&e.start+p.timeSeconds<=hi;}))continue;
                    }
                    e.points=replacedPoints&&e.id==replacedNoteId&&!replacedPoints->empty()?*replacedPoints:ownPitchPoints(*e.deferred);
                    for(auto& p:e.points)p.timeSeconds+=e.start;
                    e.deferred=nullptr;
                }
            }
            if (last == first) { ++first; continue; }
            if(membershipOnly)
            {
                // ownPitchPoints always supplies a nonempty line. A shared
                // gain curve only consumes membership, never MIDI or handles.
                auto token=std::make_shared<SharedPitchLine>();
                for(auto i=first;i<=last;++i)
                {
                    SharedPitchLineMember m;m.nativeSharedCurve=true;m.line=token;
                    result.byNote[entries[i].id]=std::move(m);
                }
                first=last+1;continue;
            }
            struct OwnedPoint { const PitchCurveEditPoint* point; std::size_t owner; bool editable; };
            std::vector<OwnedPoint> points;
            std::size_t total=0;
            for(auto i=first;i<=last;++i)total+=entries[i].points.size();
            points.reserve(total);
            bool edited = false;
            for (auto i = first; i <= last; ++i)
            {
                const auto& entry = entries[i]; edited |= entry.edited;
                for (std::size_t j = 0; j < entry.points.size(); ++j)
                {
                    const auto& point = entry.points[j];
                    // Keep the left limit as geometry: transposed neighbouring
                    // source slices can legitimately have different target Y at
                    // the same cut. Dropping it invents a ramp into the right Y.
                    // The common editable joint still belongs to the next note,
                    // including its unresolvable near-ULP guard aliases.
                    const bool internalJoint = i < last && std::abs(point.timeSeconds - entry.end) < 1.0e-7;
                    points.push_back({&point, i, !internalJoint});
                }
            }
            const auto timeOrder=[](const auto& a,const auto& b)
            {return a.point->timeSeconds<b.point->timeSeconds;};
            if(!std::is_sorted(points.begin(),points.end(),timeOrder))
                std::stable_sort(points.begin(),points.end(),timeOrder);
            const auto redundant = [](const PitchCurveEditPoint& a, const PitchCurveEditPoint& b) {
                return a.timeSeconds == b.timeSeconds && a.targetMidi == b.targetMidi && a.shape == b.shape
                    && a.bezierX1 == b.bezierX1 && a.bezierY1 == b.bezierY1 && a.bezierX2 == b.bezierX2 && a.bezierY2 == b.bezierY2
                    && a.diffSingerRestoreSupport == b.diffSingerRestoreSupport && a.highPrecisionBezier == b.highPrecisionBezier;
            };
            std::size_t retained=0;
            for (const auto point : points)
            {
                // Stable order retains directed same-X steps. Keep the last
                // owner only when the full point is identical.
                if (retained && redundant(*points[retained-1].point, *point.point)) points[retained-1] = point;
                else points[retained++] = point;
            }
            points.resize(retained);
            if (points.empty()) { first = last + 1; continue; }
            auto line = std::make_shared<SharedPitchLine>();
            SharedPitchLine::Piece piece; piece.from = -std::numeric_limits<double>::infinity();
            // A point has exactly one owner. Bucket handles in sorted point
            // order once, rather than rescanning all phrase points per note.
            piece.points.reserve(points.size());
            std::vector<std::vector<double>> handleTimes(last-first+1);
            for (const auto& point : points)
            {
                piece.points.push_back(*point.point);
                // Preserve both sides of a directed pitch step, but expose a
                // single selectable handle at that time within the same note.
                auto& handles=handleTimes[point.owner-first];
                if (point.editable&&(handles.empty()||std::abs(handles.back()-point.point->timeSeconds)>1.e-7))
                    handles.push_back(point.point->timeSeconds);
            }
            line->pieces.push_back(std::move(piece));
            for (auto i = first; i <= last; ++i)
            {
                if(scoped&&!requested->contains(entries[i].id))continue;
                SharedPitchLineMember member; member.line = line;
                member.nativeSharedCurve = true; member.renderSharedCurve = edited;
                member.joinsPrevious = i > first; member.joinsNext = i < last;
                member.drawFrom = i == first ? std::min(entries[i].start, points.front().point->timeSeconds) : entries[i].start;
                member.drawTo = i == last ? std::max(entries[i].end, points.back().point->timeSeconds) : entries[i + 1].start;
                member.nativeHandleTimes = std::move(handleTimes[i-first]);
                result.byNote[entries[i].id] = std::move(member);
            }
            first = last + 1;
        }
        if (envelopeGrouping) continue;
        // Keep each independently edited body as its own interpolation piece.
        // Join touching bodies only in a one-control-point-unit window; never
        // feed their endpoints into a single whole-phrase natural spline.
        const auto ensureMember = [&](const Entry& entry) -> SharedPitchLineMember&
        {
            if (auto found = result.byNote.find(entry.id); found != result.byNote.end()) return found->second;
            auto line = std::make_shared<SharedPitchLine>();
            line->pieces.push_back({-std::numeric_limits<double>::infinity(), entry.points});
            SharedPitchLineMember member;
            member.line = line; member.nativeSharedCurve = true; member.renderSharedCurve = entry.edited;
            member.drawFrom = entry.points.empty() ? entry.start : std::min(entry.start,entry.points.front().timeSeconds);
            member.drawTo = entry.points.empty() ? entry.end : std::max(entry.end,entry.points.back().timeSeconds);
            for (const auto& point : entry.points) member.nativeHandleTimes.push_back(point.timeSeconds);
            return result.byNote.emplace(entry.id, std::move(member)).first->second;
        };
        for(const auto& entry:entries)if(entry.scoreLocked&&!entry.deferred)ensureMember(entry);
        std::vector<double> maximumEnds;
        for (std::size_t i = 1; i < entries.size(); ++i)
        {
            const auto& left = entries[i - 1]; const auto& right = entries[i];
            if(hardSeam(left,right))continue;
            if (!(left.independent || right.independent) || std::abs(left.end - right.start) > 1.e-7) continue;
            if (!left.edited && !right.edited) continue; // Restoring source F0 is not a new glide edit.
            // Overlapping voices (including a third voice crossing the seam)
            // are independent even if two of their edges happen to touch.
            const auto seam = right.start;
            // Sorted starts do not imply sorted ends. Stop only when every
            // earlier entry has ended, so a short note cannot hide a long one.
            if(maximumEnds.empty())
            {
                maximumEnds.reserve(entries.size());
                auto maximum=-std::numeric_limits<double>::infinity();
                for(const auto& e:entries){maximum=std::max(maximum,e.end);maximumEnds.push_back(maximum);}
            }
            bool crossed=false;
            for(std::size_t k=i-1;k-->0;)
            {
                if(maximumEnds[k]<=seam)break;
                const auto& e=entries[k];
                if(e.id!=left.id&&e.id!=right.id&&e.start<seam&&e.end>seam){crossed=true;break;}
            }
            for(std::size_t k=i+1;!crossed&&k<entries.size();++k)
            {
                const auto& e=entries[k];
                if(e.start>=seam)break;
                if(e.id!=left.id&&e.id!=right.id&&e.end>seam){crossed=true;break;}
            }
            if(crossed)continue;
            const auto half = std::min({.0005, (left.end-left.start)*.25, (right.end-right.start)*.25});
            if (half <= 1.e-9) continue;
            // Only seed the original 1 ms bridge for automatic handles.
            // Placed endpoints themselves delimit the bridge; never recreate
            // a handle at the audio boundary after a horizontal drag.
            const auto from = left.independent && left.handlesPlaced && !left.points.empty()
                ? left.points.back().timeSeconds : seam-half;
            const auto to = right.independent && right.handlesPlaced && !right.points.empty()
                ? right.points.front().timeSeconds : seam+half;
            if (from > to) continue; // Invalid external/crossing data is not a reversed spline.
            auto& a = ensureMember(left); auto& b = ensureMember(right);
            const auto aLine = a.line, bLine = b.line;
            const auto low = aLine->midiAt(from), high = bLine->midiAt(to);
            auto joined = std::make_shared<SharedPitchLine>();
            for (const auto& piece : aLine->pieces)
                if (piece.from < from) joined->pieces.push_back(piece);
            PitchCurveEditPoint first {from, low}, last {to, high};
            first.shape = last.shape = PitchCurveShape::linear;
            joined->pieces.push_back({from, {first, last}});
            for (std::size_t p = 0; p < bLine->pieces.size(); ++p)
            {
                if (p+1 < bLine->pieces.size() && bLine->pieces[p+1].from <= to) continue;
                auto piece = bLine->pieces[p]; piece.from = std::max(to, piece.from);
                joined->pieces.push_back(std::move(piece));
            }
            // O(1) membership instead of walking every note of the track for
            // each joined seam (that made a normal bank quadratic on load).
            const auto isMemberOf=[&](const juce::String& id) -> bool
            {
                const auto found=result.byNote.find(id);
                return found!=result.byNote.end()&&(found->second.line==aLine||found->second.line==bLine);
            };
            if(isMemberOf(left.id)){auto& member=result.byNote.at(left.id);member.line=joined;member.renderSharedCurve=true;}
            if(isMemberOf(right.id)){auto& member=result.byNote.at(right.id);member.line=joined;member.renderSharedCurve=true;}
            a.joinsNext = true; b.joinsPrevious = true;
            a.drawTo = seam; b.drawFrom = seam;
            const auto boundaryHandle = [&](SharedPitchLineMember& member, const Entry& entry,
                                            double time, float midi, bool head)
            {
                if (!entry.independent || entry.handlesPlaced) return;
                if (member.nativeBoundaryAnchors.empty())
                {
                    member.nativeBoundaryAnchors = entry.points;
                    for (auto& p : member.nativeBoundaryAnchors) p.timeSeconds -= entry.start;
                }
                auto& anchors = member.nativeBoundaryAnchors;
                const auto local = time-entry.start;
                if (anchors.empty()) return;
                auto& point = head ? anchors.front() : anchors.back();
                point.timeSeconds = local; point.targetMidi = midi;
                member.nativeHandleTimes.clear();
                for (const auto& p : anchors) member.nativeHandleTimes.push_back(p.timeSeconds+entry.start);
            };
            boundaryHandle(a, left, from, low, false);
            boundaryHandle(b, right, to, high, true);
        }
    }
    pitchTrace("complete members="+juce::String(static_cast<int>(result.byNote.size())));
    return result;
}

SharedPitchLines nativeEnvelopeMembership(const TrackData& track)
{
    return nativeSharedPitchLines(track,{},nullptr,true,nullptr,{},true);
}

SharedPitchLines previewPhysicalChains(const TrackData& track,const std::unordered_set<juce::String>& requested,
    const juce::String& id,const std::vector<PitchCurveEditPoint>* points,juce::Range<double> required)
{
    return nativeSharedPitchLines(track,id,points,false,&requested,required);
}

SharedPitchLines sharedPitchLines(const TrackData& track, const juce::String& replacedNoteId,
                                  const std::vector<PitchCurveEditPoint>* replacedPoints, bool nativeEnvelopeGrouping)
{
    SharedPitchLines result;
    if (trackShowsAllNativeRegions(track))
        return nativeSharedPitchLines(track, replacedNoteId, replacedPoints, nativeEnvelopeGrouping);
    if (track.pitchAlgorithm != PitchAlgorithm::utau) return result;
    struct Entry
    {
        juce::String id;
        double start = 0.0;
        double end = 0.0;
        bool placed = false;
        bool rest = false;
        std::vector<PitchCurveEditPoint> points;   // absolute
    };
    std::vector<Entry> entries;
    for (const auto& clip : track.clips)
        for (const auto& note : clip.notes)
        {
            // A rest is sung by nobody, and nothing reaches across it.
            Entry entry;
            entry.rest = note.nativeUnpitched || backend::isRestLyric(note.label);
            entry.id = note.id;
            entry.start = clip.startSeconds + note.startSeconds;
            entry.end = entry.start + note.durationSeconds;
            const auto replaced = replacedPoints != nullptr && note.id == replacedNoteId
                && !replacedPoints->empty();
            entry.placed = replaced || !note.pitchControlPoints.empty();
            // In the order they are stored, not re-sorted: a UST can write a
            // bend whose widths run backwards, and its note has always been
            // sung by evaluating the points as they stand -- sorted, the same
            // points sing something else.  Its first point is the stored first,
            // as the renderer has always started a bend there.
            entry.points = replaced ? *replacedPoints : ownPitchPoints(note);
            for (auto& point : entry.points) point.timeSeconds += entry.start;
            if (!entry.points.empty()) entries.push_back(std::move(entry));
        }
    std::stable_sort(entries.begin(), entries.end(), [](const auto& left, const auto& right)
    {
        if (std::abs(left.start - right.start) > 1.0e-9) return left.start < right.start;
        return left.end < right.end;
    });

    // Joined where the two notes' own points overlap in time, whichever way
    // round: the next note's placed bend begins inside this one, or this
    // note's placed bend runs on past where the next one starts.  Either way
    // one line crosses the boundary, and one line is what both notes are then
    // sung along -- a bend drawn past a note's end used to be drawn and never
    // sung, because nothing carried it into the note it reached into.
    // A UST's rests come in as gaps, and a rest this short is an articulation
    // rather than a break in the line: real songs bend over rests of 46 and
    // 60 ms.  A tenth of a second or more is a real gap.
    constexpr double shortRestSeconds = 0.08;
    const auto joined = [&entries](std::size_t index)
    {
        const auto& left = entries[index];
        const auto& right = entries[index + 1];
        const auto gap = right.start - left.end;
        // Never borrow a line through a rest, a real gap or an independent
        // overlapping voice. Zero-length lead-in notes may share a beat.
        if (left.rest || right.rest || gap < -0.002 || gap > shortRestSeconds)
            return false;
        if (right.placed && right.points.front().timeSeconds <= left.end + 1.0e-9)
            return true;
        // Over a short rest only a bend drawn on both sides joins them: a
        // curve carries on into a note with no points of its own only where
        // the two really touch.
        if (gap > 0.002 && !(left.placed && right.placed)) return false;
        auto source = index;
        while (!entries[source].placed && source > 0)
        {
            const auto& previous = entries[source - 1];
            if (previous.rest || std::abs(entries[source].start - previous.end) > 0.002)
                return false;
            --source;
        }
        const auto& edited = entries[source];
        if (!edited.placed) return false;
        const auto last = std::max_element(edited.points.begin(), edited.points.end(),
            [](const auto& one, const auto& other)
            {
                return one.timeSeconds < other.timeSeconds;
            });
        return last != edited.points.end() && last->timeSeconds > right.start + 1.0e-9;
    };

    std::size_t first = 0;
    while (first < entries.size())
    {
        auto last = first;
        while (last + 1 < entries.size() && joined(last)) ++last;
        if (last == first)
        {
            ++first;
            continue;
        }
        const auto count = last - first + 1;
        // An unedited neighbour is a reader, not an overriding edit. Preserve
        // the preceding explicit curve through its last point, even when that
        // point lies inside (or beyond) the next note. Do not alter stored data.
        for (auto index = first + 1; index <= last; ++index)
        {
            auto& next = entries[index];
            auto source = index - 1;
            while (source > first && !entries[source].placed) --source;
            const auto& previous = entries[source];
            if (next.placed || !previous.placed) continue;
            const auto end = std::max_element(previous.points.begin(), previous.points.end(),
                [](const auto& a, const auto& b) { return a.timeSeconds < b.timeSeconds; });
            if (end == previous.points.end() || end->timeSeconds <= next.start) continue;
            const auto fallbackMidi = next.points.back().targetMidi;
            std::erase_if(next.points, [&](const auto& p) { return p.timeSeconds <= end->timeSeconds; });
            if (next.points.empty())
                next.points.push_back({ std::max(next.end, end->timeSeconds + 0.02),
                                       fallbackMidi });
        }
        // Who owns what: from its first point on, the latest note whose first
        // point has been reached.  A note whose every moment a later note has
        // already reached owns nothing.
        std::vector<double> firstPoint(count), ownFrom(count), ownUntil(count);
        for (std::size_t index = 0; index < count; ++index)
            firstPoint[index] = entries[first + index].points.front().timeSeconds;
        auto laterFirst = std::numeric_limits<double>::infinity();
        for (auto index = count; index-- > 0;)
        {
            ownFrom[index] = index == 0 ? -std::numeric_limits<double>::infinity()
                                        : firstPoint[index];
            ownUntil[index] = laterFirst;   // where the next owner takes over
            laterFirst = std::min(laterFirst, firstPoint[index]);
        }

        // A note with no point of its own inside its stretch owns nothing:
        // it would only be holding a point it no longer has there.
        std::vector<double> lastPoint(count, -std::numeric_limits<double>::infinity());
        for (std::size_t index = 0; index < count; ++index)
        {
            auto any = false;
            // Up to and including the moment the next note takes over: the
            // two may stand on one vertical line, and both count there.
            for (const auto& point : entries[first + index].points)
                if (point.timeSeconds >= ownFrom[index] - 1.0e-9
                    && point.timeSeconds <= ownUntil[index] + 1.0e-9)
                {
                    lastPoint[index] = any ? std::max(lastPoint[index], point.timeSeconds)
                                           : point.timeSeconds;
                    any = true;
                }
            if (!any) ownUntil[index] = ownFrom[index];
        }

        auto shared = std::make_shared<SharedPitchLine>();
        for (std::size_t index = 0; index < count; ++index)
        {
            if (!(ownUntil[index] > ownFrom[index])) continue;
            const auto& own = entries[first + index].points;
            SharedPitchLine::Piece piece;
            // The first stretch holds its start for as long as before it.
            piece.from = shared->pieces.empty() ? -std::numeric_limits<double>::infinity()
                                                : ownFrom[index];
            piece.points = own;
            shared->pieces.push_back(std::move(piece));
            if (!std::isfinite(ownUntil[index])) continue;
            // From this note's last point there to the first point of the note
            // that takes over, smoothly -- in the shape that first point gives
            // its incoming run.  Both ends are points on screen.
            std::size_t taker = index + 1;
            while (taker < count && std::abs(firstPoint[taker] - ownUntil[index]) > 1.0e-12)
                ++taker;
            if (taker >= count) continue;
            const auto& next = entries[first + taker].points;
            SharedPitchLine::Piece join;
            join.from = lastPoint[index];
            PitchCurveEditPoint from { lastPoint[index], evaluatePitchCurve(own, lastPoint[index]) };
            PitchCurveEditPoint into = next.front();
            into.timeSeconds = ownUntil[index];
            into.targetMidi = evaluatePitchCurve(next, ownUntil[index]);
            join.points = { from, into };
            if (ownUntil[index] - lastPoint[index] > 1.0e-9)
                shared->pieces.push_back(std::move(join));
        }
        for (std::size_t index = 0; index < count; ++index)
        {
            SharedPitchLineMember member;
            member.line = shared;
            const auto& own = entries[first + index].points;
            member.ownFrom = ownFrom[index];
            // Up to and including the moment the next note takes over.
            member.ownTo = std::isfinite(ownUntil[index]) ? ownUntil[index]
                                                          : std::numeric_limits<double>::infinity();
            if (!(ownUntil[index] > ownFrom[index]))
                member.ownTo = member.ownFrom;   // owns nothing
            member.drawFrom = std::max(ownFrom[index], own.front().timeSeconds);
            member.drawTo = std::isfinite(ownUntil[index]) ? ownUntil[index]
                                                           : own.back().timeSeconds;
            if (member.drawTo < member.drawFrom || !(ownUntil[index] > ownFrom[index]))
                member.drawTo = member.drawFrom;   // nothing of its own to draw
            member.joinsPrevious = index > 0;
            member.joinsNext = index + 1 < count;
            member.takeover = ownUntil[index];
            result.byNote[entries[first + index].id] = std::move(member);
        }
        first = last + 1;
    }
    return result;
}

float evaluatePitchCurve(const std::vector<PitchCurveEditPoint>& points,
                         double timeSeconds)
{
    if (points.empty()) return 60.0f;
    if (points.size() == 1) return points.front().targetMidi;
    const auto right = std::upper_bound(points.begin(), points.end(), timeSeconds,
        [](double value, const PitchCurveEditPoint& point)
        {
            return value < point.timeSeconds;
        });
    if (right == points.begin()) return points.front().targetMidi;
    if (right == points.end()) return points.back().targetMidi;
    const auto rightIndex = static_cast<std::size_t>(right - points.begin());
    const auto leftIndex = rightIndex - 1;
    const auto& left = points[leftIndex];
    const auto& next = points[rightIndex];
    const auto span = next.timeSeconds - left.timeSeconds;
    // upper_bound already selected the LAST repeated-X control. An exact left
    // control owns its value even when the next corner is only one ULP away.
    if (timeSeconds == left.timeSeconds) return left.targetMidi;
    if (span <= 1.0e-9) return next.targetMidi;
    if(next.shape==PitchCurveShape::customBezier&&next.highPrecisionBezier)
    {
        const auto position=juce::jlimit(0.0,1.0,(timeSeconds-left.timeSeconds)/span);
        const auto x1=std::clamp<double>(next.bezierX1,0,1),x2=std::clamp<double>(next.bezierX2,0,1);
        const auto cubic=[](double t,double a,double b){const auto v=1-t;return 3*v*v*t*a+3*v*t*t*b+t*t*t;};
        double lo=0,hi=1;
        for(int i=0;i<56;++i){const auto t=(lo+hi)*.5;if(cubic(t,x1,x2)<position)lo=t;else hi=t;}
        const auto progress=cubic((lo+hi)*.5,next.bezierY1,next.bezierY2);
        return static_cast<float>(static_cast<double>(left.targetMidi)+(static_cast<double>(next.targetMidi)-left.targetMidi)*progress);
    }
    const auto u = static_cast<float>(juce::jlimit(0.0, 1.0,
        (timeSeconds - left.timeSeconds) / span));

    auto shaped = u;
    switch (next.shape)
    {
        case PitchCurveShape::linear:
        case PitchCurveShape::smooth:
        case PitchCurveShape::easeIn:
        case PitchCurveShape::easeOut:
        case PitchCurveShape::customBezier:
            shaped = shapedSegmentProgress(next.shape, u, next.bezierX1,
                                           next.bezierY1, next.bezierX2,
                                           next.bezierY2);
            break;
        case PitchCurveShape::natural:
        {
            // A monotone cubic Hermite curve.  Interior tangents use the
            // Fritsch-Carlson weighted harmonic mean; note endpoints settle
            // horizontally.  This keeps adjacent segments C1-smooth without
            // introducing accidental overshoot.  With only two points it is
            // exactly a smooth S transition.
            // Fritsch-Carlson is local: a vertex tangent uses only its two
            // neighbouring secants. Evaluating one sample does not require three
            // temporary arrays and a pass over every point of a long pitch line.
            // Keep the exact interval/float arithmetic and endpoint rules.
            const auto tangentAt=[&](std::size_t index)->float
            {
                if(index==0||index+1>=points.size())return 0.f;
                const auto beforeInterval=std::max(1.e-9,points[index].timeSeconds-points[index-1].timeSeconds);
                const auto afterInterval=std::max(1.e-9,points[index+1].timeSeconds-points[index].timeSeconds);
                const auto before=(points[index].targetMidi-points[index-1].targetMidi)/static_cast<float>(beforeInterval);
                const auto after=(points[index+1].targetMidi-points[index].targetMidi)/static_cast<float>(afterInterval);
                if(before==0.f||after==0.f||std::signbit(before)!=std::signbit(after))return 0.f;
                const auto firstWeight=2.*afterInterval+beforeInterval;
                const auto secondWeight=afterInterval+2.*beforeInterval;
                return static_cast<float>((firstWeight+secondWeight)/(firstWeight/before+secondWeight/after));
            };
            const auto leftTangent=tangentAt(leftIndex),rightTangent=tangentAt(rightIndex);
            const auto h00 = 2.0f * u * u * u - 3.0f * u * u + 1.0f;
            const auto h10 = u * u * u - 2.0f * u * u + u;
            const auto h01 = -2.0f * u * u * u + 3.0f * u * u;
            const auto h11 = u * u * u - u * u;
            return h00 * left.targetMidi
                + h10 * static_cast<float>(span) * leftTangent
                + h01 * next.targetMidi
                + h11 * static_cast<float>(span) * rightTangent;
        }
    }
    return left.targetMidi + (next.targetMidi - left.targetMidi) * shaped;
}

juce::String pitchCurveShapeName(PitchCurveShape value)
{
    switch (value)
    {
        case PitchCurveShape::natural: return "natural";
        case PitchCurveShape::linear: return "linear";
        case PitchCurveShape::smooth: return "smooth";
        case PitchCurveShape::easeIn: return "ease-in";
        case PitchCurveShape::easeOut: return "ease-out";
        case PitchCurveShape::customBezier: return "custom-bezier";
    }
    return "natural";
}

PitchCurveShape parsePitchCurveShape(const juce::String& value)
{
    if (value == "linear") return PitchCurveShape::linear;
    if (value == "smooth") return PitchCurveShape::smooth;
    if (value == "ease-in") return PitchCurveShape::easeIn;
    if (value == "ease-out") return PitchCurveShape::easeOut;
    if (value == "custom-bezier") return PitchCurveShape::customBezier;
    return PitchCurveShape::natural;
}

juce::String pitchAlgorithmName(PitchAlgorithm value)
{
    switch (value)
    {
        case PitchAlgorithm::mld5: return "mld5";
        case PitchAlgorithm::mld3: return "mld3";
        case PitchAlgorithm::mld3Smooth: return "mld3-smooth";
        case PitchAlgorithm::nsfHifigan: return "nsf-hifigan";
        case PitchAlgorithm::world: return "world";
        case PitchAlgorithm::vocalShifter: return "vslib";
        case PitchAlgorithm::utau: return "utau";
        default: if(auto* c=wcsChoice(value))return c->key;break;
    }
    return "wcsndm-k2";
}

std::optional<PitchAlgorithm> parsePitchAlgorithm(const juce::String& value)
{
    if (value == "nsf-hifigan") return PitchAlgorithm::nsfHifigan;
    if (value == "mld3") return PitchAlgorithm::mld3;
    if (value == "mld3-smooth") return PitchAlgorithm::mld3Smooth;
    if (value == "mld5") return PitchAlgorithm::mld5;
    if (value == "world") return PitchAlgorithm::world;
    if (value == "vslib") return PitchAlgorithm::vocalShifter;
    for(auto& c:nativeWcsChoices)if(value==c.key)return c.algorithm;
    if (value == "utau") return PitchAlgorithm::utau;
    return std::nullopt;
}

namespace
{
juce::String stretchAlgorithmName(StretchAlgorithm value)
{
    switch (value)
    {
        case StretchAlgorithm::melodyneHybrid: return "melodyne-hybrid";
        case StretchAlgorithm::variableMelHop: return "variable-mel-hop";
        case StretchAlgorithm::loop: return "loop";
        case StretchAlgorithm::soundTouch: return "soundtouch";
        case StretchAlgorithm::nsfShiftThenSplice: return "nsf-shift-then-splice";
        case StretchAlgorithm::hifiShifterMel: return "hifishifter-mel";
        case StretchAlgorithm::wcsNonLoop: return "wcsndm-nonloop";
    }
    return "melodyne-hybrid";
}

StretchAlgorithm parseStretchAlgorithm(const juce::String& value)
{
    if (value == "variable-mel-hop") return StretchAlgorithm::variableMelHop;
    if (value == "loop") return StretchAlgorithm::loop;
    if (value == "soundtouch") return StretchAlgorithm::soundTouch;
    if (value == "nsf-shift-then-splice") return StretchAlgorithm::nsfShiftThenSplice;
    if (value == "hifishifter-mel") return StretchAlgorithm::hifiShifterMel;
    if (value == "wcsndm-nonloop") return StretchAlgorithm::wcsNonLoop;
    return StretchAlgorithm::melodyneHybrid;
}

juce::String renderOrderName(RenderOrder value)
{
    switch (value)
    {
        case RenderOrder::processThenSplice: return "process-then-splice";
        case RenderOrder::stretchSpliceThenPitch: return "stretch-splice-then-pitch";
    }
    return "process-then-splice";
}

RenderOrder parseRenderOrder(const juce::String& value)
{
    if (value == "stretch-splice-then-pitch") return RenderOrder::stretchSpliceThenPitch;
    return RenderOrder::processThenSplice;
}
}

namespace
{
struct GraphPitchEndpoint
{
    const NoteData* note=nullptr;const ClipData* parent=nullptr;
    double start=0,end=0,anchor=0;
    bool sourceOwnerValid=true;
};
std::vector<GraphPitchEndpoint> graphPitchEndpoints(const TrackData& track)
{
    std::vector<GraphPitchEndpoint> result;
    for(const auto& parent:track.clips)for(const auto& n:parent.notes)
    {
        const auto start=parent.startSeconds+n.startSeconds;double anchor=start;
        const ClipData* source=&parent;
        if(!parent.parts.empty())
        {
            source=nullptr;for(const auto& part:parent.parts)if(part.id==n.clipPartId){if(source){source=nullptr;break;}source=&part;}
        }
        if(source&&trackShowsAllNativeRegions(track)&&source->sourceFile!=juce::File{}
            &&!source->sourceFile.hasFileExtension("ust;mid;midi;mpd;hjpx;hspx"))
            anchor=parent.startSeconds+nativeNotePreutteranceTarget(n,parent);
        result.push_back({&n,&parent,start,start+n.durationSeconds,anchor,!trackShowsAllNativeRegions(track)||source!=nullptr});
    }
    std::stable_sort(result.begin(),result.end(),[](const auto& a,const auto& b){return a.start<b.start;});return result;
}
juce::String graphPitchPairIssue(const TrackData& track,const std::vector<GraphPitchEndpoint>& all,std::size_t a,std::size_t b,
    const NativeConnection* explicitAssembly=nullptr)
{
    if(!track.compose||track.accompaniment)return "The track has no note-pitch renderer";
    if(b!=a+1)return "Portamento requires consecutive notes, with no intervening note or rest";
    const auto& left=all[a];const auto& right=all[b];
    if(!left.sourceOwnerValid||!right.sourceOwnerValid)return "Ambiguous physical source ownership for the P anchor";
    if(!std::isfinite(left.start)||!std::isfinite(left.end)||!std::isfinite(right.start)||!std::isfinite(right.end)||!std::isfinite(right.anchor)
        ||left.end-left.start<.001||right.end-right.start<.001)return "Invalid or zero-duration pitch endpoint";
    if(explicitAssembly)
    {
        ResolvedNativeOverlapBoundary boundary;juce::String issue;
        if(!resolveNativeOverlapBoundary(track,*explicitAssembly,boundary,issue))return issue;
    }
    else if(left.end>right.start+1.e-7)return "Overlapping notes cannot share a forced portamento";
    if(right.start-left.end>.001)return "A gap is not filled by forcing pitch; move the notes together explicitly";
    const auto silent=[&](const NoteData& n){return n.nativeUnpitched||n.pronunciationKind==PronunciationKind::breath
        ||(trackUsesVoicebankSynthesis(track)&&backend::isRestLyric(n.label));};
    if(silent(*left.note)||silent(*right.note))return "A rest, breath or unpitched source cannot be forced voiced";
    return {};
}
float graphBaseMidiAt(const SharedPitchLines& lines,const GraphPitchEndpoint& note,double t,
                      const juce::String& replacedId,const std::vector<PitchCurveEditPoint>* replaced)
{
    if(const auto* member=lines.memberFor(note.note->id))return member->line->midiAt(t);
    return evaluatePitchCurve(replaced&&!replaced->empty()&&note.note->id==replacedId?*replaced:ownPitchPoints(*note.note),t-note.start);
}
bool finiteGraphPoint(const PitchCurveEditPoint& p)
{
    return std::isfinite(p.timeSeconds)&&std::isfinite(p.targetMidi)&&std::isfinite(p.bezierX1)&&std::isfinite(p.bezierX2)
        &&std::isfinite(p.bezierY1)&&std::isfinite(p.bezierY2)&&p.bezierX1>=0&&p.bezierX1<=1&&p.bezierX2>=0&&p.bezierX2<=1
        &&static_cast<int>(p.shape)>=0&&static_cast<int>(p.shape)<=static_cast<int>(PitchCurveShape::customBezier);
}
bool sameGraphPitchData(const NativeConnection& a,const NativeConnection& b)
{
    if(a.id!=b.id||a.pitchCurveEndpointRelative!=b.pitchCurveEndpointRelative||a.pitchStartOffsetSeconds!=b.pitchStartOffsetSeconds
        ||a.pitchEndOffsetSeconds!=b.pitchEndOffsetSeconds||a.pitchCurve.size()!=b.pitchCurve.size())return false;
    for(std::size_t i=0;i<a.pitchCurve.size();++i)
    {
        const auto& x=a.pitchCurve[i];const auto& y=b.pitchCurve[i];
        if(x.timeSeconds!=y.timeSeconds||x.targetMidi!=y.targetMidi||x.shape!=y.shape||x.bezierX1!=y.bezierX1||x.bezierX2!=y.bezierX2
            ||x.bezierY1!=y.bezierY1||x.bezierY2!=y.bezierY2||x.diffSingerRestoreSupport!=y.diffSingerRestoreSupport||x.highPrecisionBezier!=y.highPrecisionBezier)return false;
    }
    return true;
}
}

std::vector<ResolvedConnectionPitchCurve> resolvedConnectionPitchCurves(const TrackData& track,
    const std::vector<NativeConnection>& connections,const juce::String& replacedId,const std::vector<PitchCurveEditPoint>* replaced)
{
    // Audio-intent-only edges have no target curve. Do not build a second full
    // track pitch projection when the loop below would emit nothing at all.
    if(std::none_of(connections.begin(),connections.end(),[](const auto& c){return !c.pitchCurve.empty();}))return {};
    const auto endpoints=graphPitchEndpoints(track);const auto base=sharedPitchLines(track,replacedId,replaced,false);
    // One id -> endpoint index for the whole track. The per-connection linear
    // sweep made this quadratic in (connections x notes) on every load/refresh.
    std::unordered_map<juce::String,std::size_t> endpointById;
    endpointById.reserve(endpoints.size()*2);
    for(std::size_t i=0;i<endpoints.size();++i)
    {
        const auto& id=endpoints[i].note->id;
        if(endpointById.find(id)==endpointById.end())endpointById.emplace(id,i);
        else endpointById[id]=std::numeric_limits<std::size_t>::max(); // ambiguous
    }
    std::vector<ResolvedConnectionPitchCurve> result;
    for(const auto& connection:connections)
    {
        if(connection.pitchCurve.empty())continue;
        std::vector<std::size_t> left,right;
        const auto located=[&](const juce::String& id,std::vector<std::size_t>& out)
        {
            const auto at=endpointById.find(id);
            if(at==endpointById.end())return;
            if(at->second==std::numeric_limits<std::size_t>::max()){out.push_back(0);out.push_back(0);return;} // ambiguous
            out.push_back(at->second);
        };
        located(connection.leftNoteId,left);located(connection.rightNoteId,right);
        if(left.empty()&&right.empty())continue;
        ResolvedConnectionPitchCurve resolved;resolved.connectionId=connection.id;resolved.leftNoteId=connection.leftNoteId;resolved.rightNoteId=connection.rightNoteId;
        if(left.size()!=1||right.size()!=1){resolved.issue="Missing, ambiguous or cross-track pitch endpoint";result.push_back(std::move(resolved));continue;}
        const auto& a=endpoints[left.front()];const auto& b=endpoints[right.front()];resolved.anchorSeconds=b.anchor;
        resolved.issue=graphPitchPairIssue(track,endpoints,left.front(),right.front(),connection.type=="native-overlap"?&connection:nullptr);
        if(resolved.issue.isNotEmpty()){result.push_back(std::move(resolved));continue;}
        // During a physical overlap both owners must read the same authored
        // pitch. Independent note budgets would split that shared line again.
        resolved.manualGroupPitch=connection.type=="native-overlap";
        if(connection.pitchCurve.size()<2||connection.pitchCurve.size()>2048){resolved.issue="A graph pitch curve needs 2..2048 controls";result.push_back(std::move(resolved));continue;}
        bool valid=true;double previous=-std::numeric_limits<double>::infinity();
        for(const auto& p:connection.pitchCurve){valid&=finiteGraphPoint(p)&&p.timeSeconds>previous;previous=p.timeSeconds;}
        if(!valid){resolved.issue="Invalid graph pitch controls";result.push_back(std::move(resolved));continue;}
        if(connection.pitchCurveEndpointRelative)
        {
            const auto& points=connection.pitchCurve;
            if(!std::isfinite(connection.pitchStartOffsetSeconds)||!std::isfinite(connection.pitchEndOffsetSeconds)
                ||std::abs(points.front().timeSeconds)>1.e-8||std::abs(points.back().timeSeconds-1)>1.e-8
                ||std::abs(points.front().targetMidi)>1.e-4f||std::abs(points.back().targetMidi)>1.e-4f)
                resolved.issue="Invalid live-endpoint graph encoding";
            else
            {
                resolved.fromSeconds=juce::jlimit(a.start,a.end,a.end+connection.pitchStartOffsetSeconds);
                resolved.toSeconds=juce::jlimit(b.start,b.end,b.anchor+connection.pitchEndOffsetSeconds);
                const auto low=graphBaseMidiAt(base,a,resolved.fromSeconds,replacedId,replaced);
                const auto high=graphBaseMidiAt(base,b,resolved.toSeconds,replacedId,replaced);
                for(auto p:points)
                {
                    const auto u=p.timeSeconds;p.timeSeconds=resolved.fromSeconds+u*(resolved.toSeconds-resolved.fromSeconds);
                    p.targetMidi=static_cast<float>(low+(high-low)*u)+p.targetMidi;resolved.points.push_back(p);
                }
            }
        }
        else
        {
            resolved.points=connection.pitchCurve;resolved.fromSeconds=resolved.points.front().timeSeconds;resolved.toSeconds=resolved.points.back().timeSeconds;
            if(resolved.fromSeconds<a.start-1.e-8||resolved.fromSeconds>a.end+1.e-8||resolved.toSeconds<b.start-1.e-8||resolved.toSeconds>b.end+1.e-8)
                resolved.issue="The legacy absolute bridge no longer fits its live endpoints";
        }
        if(resolved.toSeconds-resolved.fromSeconds<.001)resolved.issue="The bridge has less than 1ms of target time";
        for(std::size_t i=0;i<endpoints.size();++i)if(i!=left.front()&&i!=right.front()
            &&endpoints[i].start<resolved.toSeconds-1.e-8&&endpoints[i].end>resolved.fromSeconds+1.e-8)
            resolved.issue="An overlapping third voice makes this bridge window ambiguous";
        resolved.active=resolved.issue.isEmpty();result.push_back(std::move(resolved));
    }
    std::vector<bool> overlaps(result.size(),false);
    for(std::size_t i=0;i<result.size();++i)for(std::size_t j=0;j<i;++j)
        if(result[i].active&&result[j].active&&(result[i].leftNoteId==result[j].leftNoteId||result[i].leftNoteId==result[j].rightNoteId
            ||result[i].rightNoteId==result[j].leftNoteId||result[i].rightNoteId==result[j].rightNoteId)
            &&std::min(result[i].toSeconds,result[j].toSeconds)>std::max(result[i].fromSeconds,result[j].fromSeconds)+1.e-8)
        {overlaps[i]=overlaps[j]=true;}
    for(std::size_t i=0;i<result.size();++i)if(overlaps[i]){result[i].active=false;result[i].issue="Incident graph bridge windows overlap; shorten a bridge explicitly";}
    return result;
}

SharedPitchLines sharedPitchLines(const TrackData& track,const std::vector<NativeConnection>& connections,
    const juce::String& replacedId,const std::vector<PitchCurveEditPoint>* replaced)
{
    const auto tracePath=juce::SystemStats::getEnvironmentVariable("HACHI_PITCH_TRACE",{});
    const auto t0=juce::Time::getMillisecondCounterHiRes();
    auto base=sharedPitchLines(track,replacedId,replaced,false);
    const auto t1=juce::Time::getMillisecondCounterHiRes();
    auto curves=resolvedConnectionPitchCurves(track,connections,replacedId,replaced);
    const auto t2=juce::Time::getMillisecondCounterHiRes();
    auto out=overlayResolvedConnectionPitchCurves(track,std::move(base),std::move(curves),replacedId,replaced);
    if(tracePath.isNotEmpty())
        juce::File(tracePath).appendText("connections "+track.id+" connections="+juce::String(static_cast<int>(connections.size()))
            +" base_ms="+juce::String(t1-t0,3)+" resolve_ms="+juce::String(t2-t1,3)+" overlay_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-t2,3)+"\n");
    return out;
}

SharedPitchLines overlayResolvedConnectionPitchCurves(const TrackData& track,SharedPitchLines result,
    std::vector<ResolvedConnectionPitchCurve> curves,const juce::String& replacedId,const std::vector<PitchCurveEditPoint>* replaced)
{
    if(curves.empty())return result;
    // Most overlays already have a physical base member. Avoid scanning the
    // entire track just to serve the fallback for a missing member.
    std::optional<decltype(graphPitchEndpoints(track))> endpoints;
    const bool native=trackShowsAllNativeRegions(track);
    std::stable_sort(curves.begin(),curves.end(),[](const auto& a,const auto& b){return a.fromSeconds<b.fromSeconds;});
    for(const auto& curve:curves)if(curve.active)
    {
    // One immutable base plus one curve has ONE immutable overlay, even if
    // hundreds of members read it. Previously each member deep-copied the full
    // song's points again. Retain base ownership in the key (not a dangling raw
    // address), and keep this memo local to this exact curve application.
    using LinePtr=std::shared_ptr<const SharedPitchLine>;
    std::map<LinePtr,LinePtr> overlaidBases;
    const SharedPitchLine::Piece inserted{curve.fromSeconds,curve.points};
    const std::array fallbackIds{curve.leftNoteId,curve.rightNoteId};
    const auto ids=curve.affectedNoteIds.empty()?std::span<const juce::String>(fallbackIds):std::span<const juce::String>(curve.affectedNoteIds);
    for(const auto& id:ids)
    {
        auto found=result.byNote.find(id);
        if(found==result.byNote.end())
        {
            if(!endpoints)endpoints.emplace(graphPitchEndpoints(track));
            const auto endpoint=std::find_if(endpoints->begin(),endpoints->end(),[&](const auto& p){return p.note->id==id;});
            if(endpoint==endpoints->end())continue;
            auto own=replaced&&!replaced->empty()&&id==replacedId?*replaced:ownPitchPoints(*endpoint->note);for(auto& p:own)p.timeSeconds+=endpoint->start;
            auto line=std::make_shared<SharedPitchLine>();line->pieces.push_back({-std::numeric_limits<double>::infinity(),std::move(own)});
            SharedPitchLineMember member;member.line=line;member.drawFrom=endpoint->start;member.drawTo=endpoint->end;
            for(const auto& p:line->pieces.front().points)member.nativeHandleTimes.push_back(p.timeSeconds);
            found=result.byNote.emplace(id,std::move(member)).first;
        }
        const auto old=found->second.line;if(!old||old->pieces.empty())continue;
        auto overlay=overlaidBases.find(old);
        if(overlay==overlaidBases.end())
        {
            auto line=std::make_shared<SharedPitchLine>();std::size_t restore=0;
            for(std::size_t i=0;i<old->pieces.size();++i)
            {
                if(old->pieces[i].from<curve.fromSeconds)line->pieces.push_back(old->pieces[i]);
                if(old->pieces[i].from<=curve.toSeconds)restore=i;
            }
            line->pieces.push_back(inserted);
            auto restored=old->pieces[restore];restored.from=curve.toSeconds;line->pieces.push_back(std::move(restored));
            for(const auto& piece:old->pieces)if(piece.from>curve.toSeconds)line->pieces.push_back(piece);
            overlay=overlaidBases.emplace(old,std::move(line)).first;
        }
        if(found->second.connectionPitchWindows.empty())found->second.connectionPitchOnly=!found->second.renderSharedCurve;
        found->second.line=overlay->second;found->second.renderSharedCurve=true;
        if(curve.virtualSinglePitch)found->second.virtualSinglePitch=true;
        found->second.nativeSharedCurve=native;
        found->second.connectionPitchWindows.emplace_back(curve.fromSeconds,curve.toSeconds);
        if(curve.manualGroupPitch)found->second.manualPitchWindows.emplace_back(curve.fromSeconds,curve.toSeconds);
        // Graph handles remain owned/editable on the graph, never impersonated
        // as a second set of writable note-local pitch controls.
    }
    }
    return result;
}

juce::String connectionPitchDigest(const TrackData& track,const std::vector<NativeConnection>& connections,const ClipData& clip)
{
    juce::MemoryOutputStream stream;bool any=false;
    for(const auto& curve:resolvedConnectionPitchCurves(track,connections))
    {
        if(std::none_of(clip.notes.begin(),clip.notes.end(),[&](const auto& n){return n.id==curve.leftNoteId||n.id==curve.rightNoteId;}))continue;
        any=true;stream.writeString(curve.connectionId);stream.writeString(curve.leftNoteId);stream.writeString(curve.rightNoteId);
        stream.writeBool(curve.active);stream.writeString(curve.issue);stream.writeDouble(curve.fromSeconds);stream.writeDouble(curve.toSeconds);stream.writeDouble(curve.anchorSeconds);
        for(const auto& p:curve.points){stream.writeDouble(p.timeSeconds);stream.writeFloat(p.targetMidi);stream.writeInt(static_cast<int>(p.shape));
            stream.writeFloat(p.bezierX1);stream.writeFloat(p.bezierY1);stream.writeFloat(p.bezierX2);stream.writeFloat(p.bezierY2);
            if(p.highPrecisionBezier)stream.writeString("high-precision-bezier-v1");}
    }
    return any?juce::SHA256(stream.getData(),stream.getDataSize()).toHexString():juce::String{};
}

namespace
{
bool prepareConnectionPitchEdit(const TrackData& track,std::vector<NativeConnection>& graph,const juce::String& id,
                                 const std::vector<PitchCurveEditPoint>& absolute,juce::String& error)
{
    error.clear();const auto found=std::find_if(graph.begin(),graph.end(),[&](const auto& c){return c.id==id;});
    if(found==graph.end()||std::count_if(graph.begin(),graph.end(),[&](const auto& c){return c.id==id;})!=1){error="Unknown or ambiguous connection";return false;}
    const auto endpoints=graphPitchEndpoints(track);std::size_t a=endpoints.size(),b=endpoints.size();int countA=0,countB=0;
    for(std::size_t i=0;i<endpoints.size();++i){if(endpoints[i].note->id==found->leftNoteId){a=i;++countA;}if(endpoints[i].note->id==found->rightNoteId){b=i;++countB;}}
    if(countA!=1||countB!=1){error="Missing or ambiguous connection endpoints";return false;}
    if(trackShowsAllNativeRegions(track))
    {
        const auto physical=[&](const GraphPitchEndpoint& endpoint)->const ClipData*
        {
            if(endpoint.parent->parts.empty())return endpoint.parent;
            const ClipData* owner=nullptr;for(const auto& part:endpoint.parent->parts)if(part.id==endpoint.note->clipPartId)
            {if(owner)return nullptr;owner=&part;}return owner;
        };
        const auto* left=physical(endpoints[a]);const auto* right=physical(endpoints[b]);
        const auto audio=[](const ClipData* owner){return owner&&owner->sourceFile!=juce::File{}&&!owner->sourceFile.hasFileExtension("ust;ustx;mid;midi;mpd;hjpx;hspx");};
        if(audio(left)&&audio(right)&&left->sourceFile!=right->sourceFile)
        {error="Legacy cross-source curves are read-only; create a virtual connection and edit its group curve";return false;}
    }
    error=graphPitchPairIssue(track,endpoints,a,b,found->type=="native-overlap"?&*found:nullptr);if(error.isNotEmpty())return false;
    if(absolute.size()<2||absolute.size()>2048){error="A bridge needs 2..2048 controls";return false;}
    double previous=-std::numeric_limits<double>::infinity();
    for(const auto& p:absolute)if(!finiteGraphPoint(p)||p.timeSeconds<=previous||p.targetMidi<0||p.targetMidi>127)
    {error="Invalid editable bridge points";return false;}else previous=p.timeSeconds;
    const auto prior=resolvedConnectionPitchCurves(track,graph);
    const auto current=std::find_if(prior.begin(),prior.end(),[&](const auto& c){return c.connectionId==id;});
    if(current!=prior.end()&&current->active&&current->points.size()==absolute.size())
    {
        bool same=true;
        for(std::size_t i=0;i<absolute.size();++i)
        {
            const auto& x=current->points[i];const auto& y=absolute[i];
            same&=std::abs(x.timeSeconds-y.timeSeconds)<1.e-10&&x.targetMidi==y.targetMidi&&x.shape==y.shape
                &&x.bezierX1==y.bezierX1&&x.bezierY1==y.bezierY1&&x.bezierX2==y.bezierX2&&x.bezierY2==y.bezierY2&&x.highPrecisionBezier==y.highPrecisionBezier;
        }
        if(same)return false;
    }
    const auto from=absolute.front().timeSeconds,to=absolute.back().timeSeconds;
    if(from<endpoints[a].start-1.e-8||from>endpoints[a].end+1.e-8||to<endpoints[b].start-1.e-8||to>endpoints[b].end+1.e-8||to-from<.001)
    {error="Bridge endpoints must remain inside their own note bodies with at least 1ms duration";return false;}
    const auto base=sharedPitchLines(track);const auto low=graphBaseMidiAt(base,endpoints[a],from,{},nullptr),high=graphBaseMidiAt(base,endpoints[b],to,{},nullptr);
    if(std::abs(absolute.front().targetMidi-low)>.0002f||std::abs(absolute.back().targetMidi-high)>.0002f)
    {error="Outer endpoint pitch follows the live score; edit endpoint time/curvature or interior pitch instead";return false;}
    auto candidate=*found;candidate.pitchCurve.clear();candidate.pitchCurveEndpointRelative=true;
    candidate.pitchStartOffsetSeconds=from-endpoints[a].end;candidate.pitchEndOffsetSeconds=to-endpoints[b].anchor;
    for(auto p:absolute)
    {
        const auto u=(p.timeSeconds-from)/(to-from);p.timeSeconds=u;p.targetMidi-=static_cast<float>(low+(high-low)*u);candidate.pitchCurve.push_back(p);
    }
    candidate.pitchCurve.front().timeSeconds=0;candidate.pitchCurve.back().timeSeconds=1;
    candidate.pitchCurve.front().targetMidi=candidate.pitchCurve.back().targetMidi=0;
    const auto old=*found;*found=candidate;
    const auto resolved=resolvedConnectionPitchCurves(track,graph);const auto check=std::find_if(resolved.begin(),resolved.end(),[&](const auto& c){return c.connectionId==id;});
    if(check==resolved.end()||!check->active){*found=old;error=check==resolved.end()?juce::String("Bridge cannot be resolved"):check->issue;return false;}
    return !sameGraphPitchData(old,candidate);
}
const TrackData* graphConnectionTrack(const ProjectData& project,const std::vector<NativeConnection>& graph,const juce::String& id,juce::String& error)
{
    const auto c=std::find_if(graph.begin(),graph.end(),[&](const auto& c){return c.id==id;});
    if(c==graph.end()){error="Unknown connection";return nullptr;}
    const TrackData* owner=nullptr;
    for(const auto& t:project.tracks)
    {
        int left=0,right=0;for(const auto& p:t.clips)for(const auto& n:p.notes){left+=n.id==c->leftNoteId;right+=n.id==c->rightNoteId;}
        if(left&&right){if(owner||left!=1||right!=1){error="Ambiguous connection track";return nullptr;}owner=&t;}
    }
    if(!owner)error="Connection endpoints are not on one track";return owner;
}
}

double ProjectData::durationSeconds() const
{
    double duration = 8.0;
    for (const auto& track : tracks)
        for (const auto& clip : track.clips)
            duration = std::max(duration, clip.startSeconds + clip.durationSeconds);
    return duration;
}

double ProjectData::secondsForQuarterPosition(double quarterPosition) const
{
    const auto baseTempo = juce::jlimit(20.0, 400.0, bpm);
    if (quarterPosition <= 0.0)
        return beatOriginSeconds + quarterPosition * 60.0 / baseTempo;

    auto seconds = beatOriginSeconds;
    auto previousQuarter = 0.0;
    auto tempo = baseTempo;
    for (const auto& change : tempoChanges)
    {
        const auto changeQuarter = std::max(0.0, change.quarterPosition);
        if (changeQuarter <= previousQuarter + 1.0e-9)
        {
            tempo = juce::jlimit(20.0, 400.0, change.bpm);
            continue;
        }
        if (quarterPosition <= changeQuarter)
            return seconds + (quarterPosition - previousQuarter) * 60.0 / tempo;
        seconds += (changeQuarter - previousQuarter) * 60.0 / tempo;
        previousQuarter = changeQuarter;
        tempo = juce::jlimit(20.0, 400.0, change.bpm);
    }
    return seconds + (quarterPosition - previousQuarter) * 60.0 / tempo;
}

double ProjectData::quarterPositionForSeconds(double targetSeconds) const
{
    const auto baseTempo = juce::jlimit(20.0, 400.0, bpm);
    if (targetSeconds <= beatOriginSeconds)
        return (targetSeconds - beatOriginSeconds) * baseTempo / 60.0;

    auto seconds = beatOriginSeconds;
    auto previousQuarter = 0.0;
    auto tempo = baseTempo;
    for (const auto& change : tempoChanges)
    {
        const auto changeQuarter = std::max(0.0, change.quarterPosition);
        if (changeQuarter <= previousQuarter + 1.0e-9)
        {
            tempo = juce::jlimit(20.0, 400.0, change.bpm);
            continue;
        }
        const auto changeSeconds = seconds
            + (changeQuarter - previousQuarter) * 60.0 / tempo;
        if (targetSeconds <= changeSeconds)
            return previousQuarter + (targetSeconds - seconds) * tempo / 60.0;
        seconds = changeSeconds;
        previousQuarter = changeQuarter;
        tempo = juce::jlimit(20.0, 400.0, change.bpm);
    }
    return previousQuarter + (targetSeconds - seconds) * tempo / 60.0;
}

double ProjectData::tempoAtQuarterPosition(double quarterPosition) const
{
    auto tempo = juce::jlimit(20.0, 400.0, bpm);
    for (const auto& change : tempoChanges)
    {
        if (change.quarterPosition > quarterPosition + 1.0e-9) break;
        tempo = juce::jlimit(20.0, 400.0, change.bpm);
    }
    return tempo;
}

double ProjectData::tempoAtSeconds(double seconds) const
{
    return tempoAtQuarterPosition(quarterPositionForSeconds(seconds));
}

ProjectModel::ProjectModel()
{
    project.name = "Untitled";
}

std::optional<ProjectModel::NativeSelection> ProjectModel::nativeSelection(const std::vector<juce::String>& ids,
    const juce::String& focus,const juce::String& activeTrack,const juce::String& activeClip) const
{
    const juce::ScopedLock guard(lock);
    NativeSelection result;
    const std::unordered_set<juce::String> wanted(ids.begin(),ids.end());
    for(const auto& track:project.tracks)
    {
        if(trackUsesVoicebankSynthesis(track))return {};
        for(const auto& clip:track.clips)for(const auto& note:clip.notes)
        {
            if(note.id==focus)
            {
                if(result.track.isNotEmpty()||track.id!=activeTrack||!trackShowsAllNativeRegions(track))return {};
                result.track=track.id;result.clip=clip.id;
                result.keepRegion=clip.showNormalDisplay&&track.compose&&!track.accompaniment&&std::any_of(track.clips.begin(),track.clips.end(),[&](const auto& c){return c.id==activeClip;});
            }
            if(!wanted.contains(note.id))continue;
            result.found.push_back(note.id);
            const auto start=clip.startSeconds+note.startSeconds;
            result.first=result.first?std::min(*result.first,start):start;
        }
    }
    if(result.track.isEmpty())return {};
    return result;
}

std::pair<int,int> ProjectModel::selectionCounts(const std::vector<juce::String>& ids) const
{
    const std::unordered_set<juce::String> selected(ids.begin(),ids.end());
    const juce::ScopedLock guard(lock);
    int notes=0,regions=0;
    for(const auto& track:project.tracks)for(const auto& clip:track.clips)
    {
        const auto before=notes;
        for(const auto& note:clip.notes)if(selected.contains(note.id))++notes;
        if(notes!=before)++regions;
    }
    return {notes,regions};
}

ProjectData ProjectModel::trackListSnapshot() const
{
    const juce::ScopedLock guard(lock);
    ProjectData result;result.name=project.name;result.tracks.reserve(project.tracks.size());
    result.materialBrowserSessionId=project.materialBrowserSessionId;result.materialBrowserState=project.materialBrowserState;
    result.recoveredTtsStagingId=project.recoveredTtsStagingId;
    for(const auto& t:project.tracks)
    {
        auto& r=result.tracks.emplace_back();
        r.id=t.id;r.name=t.name;r.compose=t.compose;r.muted=t.muted;r.solo=t.solo;
        r.referenceOnly=t.referenceOnly;r.scoreReferenceOnly=t.scoreReferenceOnly;r.volume=t.volume;r.pan=t.pan;
        r.referenceTrackId=t.referenceTrackId;
        r.smoothOverlaps=t.smoothOverlaps;r.normalizeVolume=t.normalizeVolume;r.accompaniment=t.accompaniment;
        r.pitchAlgorithm=t.pitchAlgorithm;r.stretchAlgorithm=t.stretchAlgorithm;r.trackType=t.trackType;
        r.utauMode=t.utauMode;r.utauGlobalFlags=t.utauGlobalFlags;r.utauConsonantVelocity=t.utauConsonantVelocity;
        r.outputEngine=t.outputEngine;r.outputResampler=t.outputResampler;r.outputWavtool=t.outputWavtool;r.voicebankDirectory=t.voicebankDirectory;
        r.nativeNsfAudio=t.nativeNsfAudio;r.chineseCvvc=t.chineseCvvc;
    }
    return result;
}

std::shared_ptr<const ProjectData> ProjectModel::readSnapshot() const
{
    const juce::ScopedLock guard(lock);
    // Private editing drafts deliberately suppress revision changes.
    if (suppressNestedUndo) return std::make_shared<const ProjectData>(project);
    if (!publishedRead || publishedRevision != revision)
    {
        publishedRead = std::make_shared<const ProjectData>(project);
        publishedRevision = revision;
    }
    return publishedRead;
}

ProjectData ProjectModel::snapshot() const
{
    const juce::ScopedLock guard(lock);
    return project;
}

ProjectModel::TrackFlagContext ProjectModel::trackFlagContext(const juce::String& trackId,
                                                              UtauOutputEngine fallback) const
{
    const juce::ScopedLock guard(lock);
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(),
        [&](const auto& t) { return t.id == trackId; });
    if (track == project.tracks.end()) return {};
    if (trackIsDiffSinger(*track))
        return {true, false, track->voicebankDirectory, track->diffSingerLanguage};
    return {false, trackUsesVoicebankSynthesis(*track)
        && effectiveUtauOutputEngine(*track, fallback) == UtauOutputEngine::pcNsfHifigan, {}, {}};
}

ProjectModel::SelectedNoteFacts ProjectModel::selectedNoteFacts(const std::vector<juce::String>& ids,
                                                               const juce::String& currentNoteId) const
{
    SelectedNoteFacts facts;
    if(ids.empty()&&currentNoteId.isEmpty())return facts;
    facts.notes.reserve(ids.size());
    facts.effectiveConsonantVelocities.reserve(ids.size());
    // One pass, one lock: the same values the inspector read from a full
    // snapshot, without copying every unrelated note and its dense contour.
    const juce::ScopedLock guard(lock);
    for(const auto& track:project.tracks)
        for(const auto& clip:track.clips)
            for(const auto& note:clip.notes)
            {
                const bool chosen=!ids.empty()&&std::find(ids.begin(),ids.end(),note.id)!=ids.end();
                if(chosen)
                {
                    facts.notes.push_back(note);
                    facts.absoluteStarts.push_back(clip.startSeconds+note.startSeconds);
                    facts.effectiveConsonantVelocities.push_back(
                        note.utauConsonantVelocity!=inheritedUtauConsonantVelocity
                            ? note.utauConsonantVelocity
                            : note.automaticConsonantVelocity
                                ? juce::roundToInt(*note.automaticConsonantVelocity)
                                : track.utauConsonantVelocity);
                    facts.allTracksTakeFlagCurves=facts.allTracksTakeFlagCurves&&trackTakesFlagCurves(track);
                }
                if(note.id==currentNoteId){facts.current=note;facts.foundCurrent=true;}
            }
    return facts;
}

std::uint64_t ProjectModel::revisionNumber() const
{
    const juce::ScopedLock guard(lock);
    return revision;
}

std::uint64_t ProjectModel::documentIdentity() const
{
    const juce::ScopedLock guard(lock);
    return documentSerial;
}

static std::optional<TrackEditorView> validatedTrackEditorView(TrackEditorView v)
{
    if(!std::isfinite(v.horizontalZoom)||!std::isfinite(v.verticalZoom)||!std::isfinite(v.leftSeconds)
        ||!std::isfinite(v.topMidi)||v.horizontalZoom<=0||v.verticalZoom<=0)return {};
    v.horizontalZoom=std::clamp(v.horizontalZoom,40.,8000.);
    v.verticalZoom=std::clamp(v.verticalZoom,.5,2.);
    v.leftSeconds=std::clamp(v.leftSeconds,-58./v.horizontalZoom,3.2e7/v.horizontalZoom);
    v.topMidi=std::clamp(v.topMidi,-128.,255.);
    return v;
}

void ProjectModel::setTrackEditorView(const juce::String& id,TrackEditorView view,std::uint64_t document)
{
    const auto valid=validatedTrackEditorView(view);if(!valid||id.isEmpty())return;
    const juce::ScopedLock guard(lock);
    if(document!=documentSerial||std::none_of(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==id;}))return;
    if (const auto it=project.trackEditorViews.find(id);it!=project.trackEditorViews.end() && project.lastActiveTrackId==id) {
        const auto& old=it->second;
        if(old.horizontalZoom==valid->horizontalZoom && old.verticalZoom==valid->verticalZoom
           && old.leftSeconds==valid->leftSeconds && old.topMidi==valid->topMidi)return;
    }
    project.trackEditorViews[id]=*valid;project.lastActiveTrackId=id;
    publishedRead.reset();
}

std::optional<TrackEditorView> ProjectModel::trackEditorView(const juce::String& id) const
{
    const juce::ScopedLock guard(lock);
    if(auto it=project.trackEditorViews.find(id);it!=project.trackEditorViews.end())return validatedTrackEditorView(it->second);
    return {};
}

static void preserveTrackViews(ProjectData& destination,const ProjectData& current)
{
    for(const auto& t:destination.tracks)
        if(auto it=current.trackEditorViews.find(t.id);it!=current.trackEditorViews.end())destination.trackEditorViews[t.id]=it->second;
    if(std::any_of(destination.tracks.begin(),destination.tracks.end(),[&](const auto& t){return t.id==current.lastActiveTrackId;}))
        destination.lastActiveTrackId=current.lastActiveTrackId;
}

ProjectModel::SavePoint ProjectModel::savePoint() const
{
    const juce::ScopedLock guard(lock);
    return {documentSerial,editIdentity,project.assetManagerVisible,project.materialBrowserState};
}

ProjectData ProjectModel::persistenceSnapshot(SavePoint& point,std::uint64_t& capturedRevision) const
{
    const juce::ScopedLock guard(lock);
    point={documentSerial,editIdentity,project.assetManagerVisible,project.materialBrowserState};
    capturedRevision=revision;
    return project;
}

void ProjectModel::pushUndoLocked()
{
    if (suppressNestedUndo) return;
    recordHistoryLocked({project,editIdentity,derivedIdentity});
}

void ProjectModel::saveVirtualGroupLocked(const NativeVirtualGroup& group)
{
    if(suppressNestedUndo)return;
    if(group.id.isEmpty()||std::count_if(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),
        [&](const auto& other){return other.id==group.id;})!=1){pushUndoLocked();return;}
    HistoryState state{{},editIdentity,derivedIdentity,true};
    state.data.nativeVirtualGroups.push_back(group);
    recordHistoryLocked(std::move(state));
}

bool ProjectModel::saveClipFieldLocked(const TrackData& track,const ClipData& clip,ClipDelta::Field field,bool output)
{
    if(clip.id.isEmpty()||track.id.isEmpty())return false;
    for(const auto& t:project.tracks)for(const auto& c:t.clips)if(c.id==clip.id && &c!=&clip)return false;
    if(suppressNestedUndo)return true;
    HistoryState state{{},editIdentity,derivedIdentity};
    auto& delta=state.clip.emplace();delta.field=field;delta.trackId=track.id;delta.clipId=clip.id;
    switch(field){
        case ClipDelta::gain:delta.level=clip.gain;break;
        case ClipDelta::fades:delta.first=clip.fadeInSeconds;delta.second=clip.fadeOutSeconds;break;
        case ClipDelta::mute:delta.flag=clip.requestedMute();break;
        case ClipDelta::hints:delta.flag=clip.showNoteHints;break;
        case ClipDelta::display:delta.flag=clip.showNormalDisplay;break;
        case ClipDelta::envelope:delta.points=clip.gainEnvelope;break;
        case ClipDelta::length:
            delta.first=clip.durationSeconds;delta.second=clip.audioDurationSeconds;
            if(output)delta.output=ClipOutputDraft{track.outputEngine,track.outputResampler,track.outputWavtool};
            break;
    }
    recordHistoryLocked(std::move(state));return true;
}

bool ProjectModel::saveLevelsLocked(const std::vector<NoteData*>& notes,LevelDelta::Field field)
{
    if(notes.empty())return false;
    std::set<juce::String> ids;
    for(const auto* note:notes)if(note->id.isEmpty()||!ids.insert(note->id).second)return false;
    size_t matches=0;
    for(const auto& t:project.tracks)for(const auto& c:t.clips){
        for(const auto& n:c.notes)if(ids.contains(n.id)){if(t.scoreReferenceOnly)return false;++matches;}
        for(const auto& part:c.parts)for(const auto& n:part.notes)if(ids.contains(n.id)){if(t.scoreReferenceOnly)return false;++matches;}
    }
    if(matches!=notes.size())return false;
    if(suppressNestedUndo)return true;
    HistoryState state{{},editIdentity,derivedIdentity};state.levels.reserve(notes.size());
    for(const auto* n:notes){
        auto& d=state.levels.emplace_back();d.field=field;d.id=n->id;
        if(field==LevelDelta::gain){d.value=n->gain;d.previous=n->gainBeforeAmplitudeMute;}
        else if(field==LevelDelta::base)d.value=n->amplitudeEnvelopeBasePercent;
        else {d.points=n->amplitudeEnvelope;d.parts=n->cvvcEnvelopes;}
    }
    recordHistoryLocked(std::move(state));return true;
}

void ProjectModel::recordHistoryLocked(HistoryState state)
{
    undoHistory.push_back(std::move(state));
    if (undoHistory.size() > maxHistory)
        undoHistory.erase(undoHistory.begin());
    redoHistory.clear();
    editIdentity=++revision;
}

void ProjectModel::replace(ProjectData replacement)
{
    replaceInternal(std::move(replacement), false);
}

void ProjectModel::resetDocument(ProjectData replacement)
{
    replaceInternal(std::move(replacement), true);
}

bool ProjectModel::replaceIfCurrent(ProjectData replacement, std::uint64_t document, std::uint64_t expectedRevision)
{
    return replaceInternal(std::move(replacement), false, std::pair{document, expectedRevision});
}

bool ProjectModel::replaceInternal(ProjectData replacement, bool newDocument,
                                   std::optional<std::pair<std::uint64_t, std::uint64_t>> expected)
{
    for (auto& track : replacement.tracks)
    {
        if (track.accompaniment) { track.compose = false; track.referenceOnly = false; track.scoreReferenceOnly = false; }
        // A score reference is never audible or editable, even if a saved or
        // legacy field said otherwise.
        if(track.scoreReferenceOnly){track.compose=false;track.accompaniment=false;track.referenceOnly=false;}
        if(!track.trackType)
        {
            if(!track.accompaniment&&track.voicebankDirectory.getChildFile("dsconfig.yaml").existsAsFile())track.utauMode=UtauMode::mou;
            track.trackType=effectiveTrackType(track);
        }
    }
    {
        const juce::ScopedLock guard(lock);
        if (expected && *expected != std::pair{documentSerial, revision}) return false;
        if (newDocument) {
            replacement.materialBrowserSessionId=juce::Uuid().toString();
            undoHistory.clear();redoHistory.clear();trimAnalysisCache.clear();materialSourceAnalysisCache.clear();
            derivedIdentity=0;editIdentity=++revision;++documentSerial;
        }
        else
        {
            replacement.assetManagerVisible = project.assetManagerVisible;
            replacement.materialBrowserState=project.materialBrowserState;
            replacement.materialBrowserSessionId=project.materialBrowserSessionId;
            replacement.recoveredTtsStagingId=project.recoveredTtsStagingId;
            preserveTrackViews(replacement,project);
            pushUndoLocked();
        }
        project = std::move(replacement);
        publishedRead.reset();
    }
    sendChangeMessage();
    return true;
}

bool ProjectModel::setHamoodState(const juce::String& state, juce::String& error)
{
    const auto parsed=juce::JSON::parse(state);
    if(!hamoodstate::validate(parsed,error))return false;
    const auto canonical=hamoodstate::encode(parsed);
    {const juce::ScopedLock guard(lock);if(project.hamoodState==canonical)return true;pushUndoLocked();project.hamoodState=canonical;}
    sendChangeMessage();return true;
}

void ProjectModel::clear()
{
    resetDocument();
}

bool ProjectModel::setMaterialBrowserState(const juce::String& state,const juce::String& session)
{
    if(session.isEmpty()||(state.isNotEmpty()&&!juce::JSON::parse(state).isObject()))return false;
    const juce::ScopedLock guard(lock);
    if(project.materialBrowserSessionId!=session)return false;
    if(project.materialBrowserState!=state){project.materialBrowserState=state;++revision;}
    return true;
}

void ProjectModel::setAssetManagerVisible(bool visible)
{
    const juce::ScopedLock guard(lock);
    if (project.assetManagerVisible == visible) return;
    project.assetManagerVisible = visible;
    ++revision;
}

bool ProjectModel::transferHistoryLocked(std::vector<HistoryState>& from,std::vector<HistoryState>& to)
{
    if(from.empty())return false;
    auto& state=from.back();
    if(state.mix){
        const auto it=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==state.mix->id;});
        if(it==project.tracks.end()||it->scoreReferenceOnly)return false;
        const auto restored=state.derived==derivedIdentity?state.edit:revision+1;
        to.emplace_back(std::move(state));auto& inverse=to.back();auto& mix=*inverse.mix;
        std::swap(it->volume,mix.volume);std::swap(it->pan,mix.pan);
        std::swap(it->muted,mix.muted);std::swap(it->solo,mix.solo);
        inverse.edit=editIdentity;inverse.derived=derivedIdentity;editIdentity=restored;
        if(mixEnd!=revision)mixStart=revision;
        mixEnd=revision+1;
    }else if(!state.trackOrder.empty()){
        if(!exchangeTrackOrderLocked(state.trackOrder))return false;
        const auto restored=state.derived==derivedIdentity?state.edit:revision+1;
        to.emplace_back(std::move(state));to.back().edit=editIdentity;to.back().derived=derivedIdentity;editIdentity=restored;
    }else if(!state.levels.empty()){
        std::map<juce::String,NoteData*> targets;
        for(const auto& d:state.levels)targets.emplace(d.id,nullptr);
        const auto locate=[&](NoteData& n){
            const auto it=targets.find(n.id);if(it==targets.end())return true;
            if(it->second)return false;it->second=&n;return true;
        };
        for(auto& t:project.tracks)for(auto& c:t.clips){
            for(auto& n:c.notes)if(!locate(n))return false;
            for(auto& part:c.parts)for(auto& n:part.notes)if(!locate(n))return false;
        }
        for(const auto& [id,n]:targets)if(!n)return false;
        const auto restored=state.derived==derivedIdentity?state.edit:revision+1;
        to.emplace_back(std::move(state));auto& inverse=to.back();
        for(auto& d:inverse.levels){
            auto& n=*targets.at(d.id);
            if(d.field==LevelDelta::gain){std::swap(n.gain,d.value);std::swap(n.gainBeforeAmplitudeMute,d.previous);}
            else if(d.field==LevelDelta::base)std::swap(n.amplitudeEnvelopeBasePercent,d.value);
            else {n.amplitudeEnvelope.swap(d.points);n.cvvcEnvelopes.swap(d.parts);}
        }
        inverse.edit=editIdentity;inverse.derived=derivedIdentity;editIdentity=restored;
    }else if(state.clip){
        TrackData* owner=nullptr;ClipData* target=nullptr;
        for(auto& t:project.tracks)for(auto& c:t.clips)if(c.id==state.clip->clipId){
            if(target||t.id!=state.clip->trackId)return false;
            owner=&t;target=&c;
        }
        if(!target)return false;
        const auto restored=state.derived==derivedIdentity?state.edit:revision+1;
        to.emplace_back(std::move(state));auto& inverse=to.back();auto& delta=*inverse.clip;
        switch(delta.field){
            case ClipDelta::gain:std::swap(target->gain,delta.level);break;
            case ClipDelta::fades:std::swap(target->fadeInSeconds,delta.first);std::swap(target->fadeOutSeconds,delta.second);break;
            case ClipDelta::mute:std::swap(target->materialSourceAnalysisPending?target->materialSourceResumeMuted:target->muted,delta.flag);break;
            case ClipDelta::hints:std::swap(target->showNoteHints,delta.flag);break;
            case ClipDelta::display:std::swap(target->showNormalDisplay,delta.flag);break;
            case ClipDelta::envelope:target->gainEnvelope.swap(delta.points);break;
            case ClipDelta::length:
                std::swap(target->durationSeconds,delta.first);std::swap(target->audioDurationSeconds,delta.second);
                if(delta.output){std::swap(owner->outputEngine,delta.output->engine);std::swap(owner->outputResampler,delta.output->resampler);std::swap(owner->outputWavtool,delta.output->wavtool);}
                break;
        }
        inverse.edit=editIdentity;inverse.derived=derivedIdentity;editIdentity=restored;
    }else if(state.groupOnly){
        auto& saved=state.data.nativeVirtualGroups.front();
        auto* target=static_cast<NativeVirtualGroup*>(nullptr);
        for(auto& group:project.nativeVirtualGroups)if(group.id==saved.id){
            if(target||group.trackId!=saved.trackId||group.orderedNoteIds!=saved.orderedNoteIds)return false;
            target=&group;
        }
        if(!target)return false;
        // Later non-undoable predictions stay live. Their combination with the
        // restored group is not the old saved document, even on a matching ID.
        const auto restored=state.derived==derivedIdentity?state.edit:revision+1;
        to.emplace_back(std::move(state));
        auto& inverse=to.back();
        std::swap(*target,inverse.data.nativeVirtualGroups.front());
        inverse.edit=editIdentity;inverse.derived=derivedIdentity;editIdentity=restored;
    }else{
        if(!state.imports.empty())for(auto& t:state.data.tracks)for(auto& c:t.clips)
            if(const auto it=state.imports.find(c.id);it!=state.imports.end()&&c.notes.empty())c.notes=*it->second;
        to.push_back({std::move(project),editIdentity,derivedIdentity});
        project=std::move(state.data);editIdentity=state.imports.empty()?state.edit:revision+1;derivedIdentity=state.derived;
        preserveTrackViews(project,to.back().data);
        project.assetManagerVisible=to.back().data.assetManagerVisible;
        project.materialBrowserState=to.back().data.materialBrowserState;
        project.materialBrowserSessionId=to.back().data.materialBrowserSessionId;
        project.recoveredTtsStagingId=to.back().data.recoveredTtsStagingId;
    }
    from.pop_back();if(to.size()>maxHistory)to.erase(to.begin());
    return true;
}

bool ProjectModel::undo()
{
    {
        const juce::ScopedLock guard(lock);
        if(!transferHistoryLocked(undoHistory,redoHistory))return false;
        if(gainRevision==revision&&gainUndoAvailable)gainRevision=revision+1;else gainNote.clear();
        gainUndoAvailable=false;
        ++revision;
    }
    sendChangeMessage();
    return true;
}

bool ProjectModel::redo()
{
    {
        const juce::ScopedLock guard(lock);
        if(!transferHistoryLocked(redoHistory,undoHistory))return false;
        gainNote.clear();
        ++revision;
    }
    sendChangeMessage();
    return true;
}

bool ProjectModel::canUndo() const
{
    const juce::ScopedLock guard(lock);
    return !undoHistory.empty();
}

bool ProjectModel::canRedo() const
{
    const juce::ScopedLock guard(lock);
    return !redoHistory.empty();
}

juce::String ProjectModel::makeId(const char* prefix)
{
    return juce::String(prefix) + "_" + juce::Uuid().toString().removeCharacters("-");
}

namespace
{
struct MaterialAliasProjection
{
    juce::String bound, label, previousEffective;
    bool missing = false;
    bool labelFollowsAlias = false;
};
MaterialAliasProjection materialAliasProjection(const NoteData& note,const SampleRegionSetting& row)
{
    const auto primary=row.name.trim().isEmpty()?juce::String("-"):row.name.trim();
    const auto effective=note.materialBoundAlias.isNotEmpty()?note.materialBoundAlias
        :note.materialLabelFollowsAlias?note.label:primary;
    const auto bound=note.materialAliasFollowsPrimary?primary:effective;
    // Carried Melodyne placements were registered with a '-' display snapshot.
    // Naming that placeholder starts following the primary alias; explicitly
    // renamed note labels remain independent of subsequent source publications.
    const bool followsLabel=note.materialLabelFollowsAlias
        || (note.materialAliasFollowsPrimary&&note.label=="-"&&effective=="-"&&primary!="-");
    return {bound,followsLabel?bound:note.label,effective,
        !note.materialAliasFollowsPrimary&&bound!=primary&&!row.additionalAliases.contains(bound),followsLabel};
}
// Source-snapshot whitelist shared by source publication and note-local edits.
// This deliberately does not initialize/reset any musical target or source F0.
void applyMaterialAnnotationSnapshot(NoteData& note,const SampleRegionSetting& row,
    bool intact,const std::vector<NativeSegment>& segments)
{
    const auto alias=materialAliasProjection(note,row);
    note.label=alias.label;note.materialBoundAlias=alias.bound;note.materialLabelFollowsAlias=alias.labelFollowsAlias;note.nativeRole=row.role;
    note.nativeProvenance=row.provenance;note.nativeConfidence=row.confidence;
    note.materialAudioId=row.materialAudioId;note.materialRegionId=row.materialRegionId;
    note.materialAdditionalAliases=row.additionalAliases;note.materialConnectedNextRegionId=row.connectedNextRegionId;
    note.pronunciationKind=row.pronunciationKind;note.simplifiedConsonant=row.simplifiedConsonant;note.vowelSplitsExplicit=row.vowelSplitsExplicit;
    note.nativePronunciationEdges=row.nativePronunciationEdges;note.nativeTransition=row.nativeTransition;
    note.materialReferenceUnresolved=false;note.materialSourceStartSeconds=row.regionStartSeconds;note.materialSourceEndSeconds=row.regionEndSeconds;
    if(intact){note.nativeSourceStartSeconds=row.regionStartSeconds;note.nativeSourceEndSeconds=row.regionEndSeconds;note.nativeSegments=segments;}
}

// Preserve hidden absolute-file trim anchors while publishing a validated clock.
// Both full-source updates and local edits use this one ownership operation.
bool publishMaterialSourceClock(ClipData& owner,const std::vector<SourceTimePoint>& oldClock,
    std::vector<SourceTimePoint> newClock,double first,double last,juce::String& error)
{
    constexpr double epsilon=1.e-8;
    if(!owner.nativeTrimClock.empty())
    {
        std::vector<SourceTimePoint> trim;
        for(const auto& point:owner.nativeTrimClock)
            if(point.targetSeconds<oldClock.front().targetSeconds-epsilon||point.targetSeconds>oldClock.back().targetSeconds+epsilon)trim.push_back(point);
        for(auto point:newClock){point.sourceSeconds+=first;trim.push_back(point);}
        std::stable_sort(trim.begin(),trim.end(),[](const auto& a,const auto& b){return a.targetSeconds<b.targetSeconds;});
        for(std::size_t i=1;i<trim.size();++i)if(trim[i].sourceSeconds<=trim[i-1].sourceSeconds+epsilon)
        {error="Boundary conflicts with retained trim history.";return false;}
        owner.nativeTrimClock=std::move(trim);
    }
    owner.sourceTimeMap=std::move(newClock);owner.sourceOffsetSeconds=first;owner.sourceDurationSeconds=last-first;return true;
}

// Pure annotation-to-native-note builder shared by ordinary annotated audio
// and explicit pronunciation insertion. The caller owns identity and timing.
void initialiseMaterialNote(NoteData& note, const SampleRegionSetting& row,
                            bool legacyUnpitchedMeasured = false)
{
    note.label = row.name.trim().isEmpty() ? "-" : row.name.trim();
    note.materialBoundAlias=note.label;note.materialAliasFollowsPrimary=true;note.materialLabelFollowsAlias=true;
    note.nativeRole = row.role; note.nativeUnpitched = row.nativeUnpitched;
    note.nativeProvenance = row.provenance; note.nativeConfidence = row.confidence;
    note.materialAudioId = row.materialAudioId; note.materialRegionId = row.materialRegionId;
    note.materialSourceStartSeconds = note.nativeSourceStartSeconds = row.regionStartSeconds;
    note.materialSourceEndSeconds = note.nativeSourceEndSeconds = row.regionEndSeconds;
    note.materialAdditionalAliases = row.additionalAliases;
    note.materialConnectedNextRegionId = row.connectedNextRegionId;
    note.pronunciationKind=row.pronunciationKind;note.simplifiedConsonant=row.simplifiedConsonant;note.vowelSplitsExplicit=row.vowelSplitsExplicit;
    note.nativePronunciationEdges=row.nativePronunciationEdges;note.nativeTransition=row.nativeTransition;
    note.consonantSeconds = row.pronunciationKind==PronunciationKind::transition?0.0:juce::jlimit(0.0, note.durationSeconds, row.fixedDurationSeconds);
    const auto storedSource = row.melodyneOriginalPitchCenterCents > 0.0
        ? static_cast<float>(row.melodyneOriginalPitchCenterCents / 100.0)
        : row.melodynePitchCenterCents > 0.0
            ? static_cast<float>(row.melodynePitchCenterCents / 100.0) : 60.0f;
    note.sourceMidiCenter = row.melodyneOriginalPitchCenterCents > 0.0 || row.melodynePitchCenterCents > 0.0
        ? juce::jlimit(0.0f, 127.0f, storedSource) : -1.0f;
    note.midiNote = row.melodynePitchCenterCents > 0.0
        ? juce::jlimit(0.0f, 127.0f, static_cast<float>(row.melodynePitchCenterCents / 100.0))
        : juce::jlimit(0.0f, 127.0f, storedSource + static_cast<float>(row.relativePitchCents / 100.0));
    note.drift = juce::jlimit(0.0f, 2.0f, static_cast<float>(row.melodynePitchDrift));
    note.modulation = juce::jlimit(0.0f, 2.0f, static_cast<float>(row.melodynePitchModulation));
    note.formantSemitones = juce::jlimit(-12.0f, 12.0f, static_cast<float>(row.melodyneFormantCents / 100.0));
    note.breath = juce::jlimit(0.0f, 1.0f, static_cast<float>(row.melodyneSibilantBalance));
    note.gain = juce::jlimit(0.0f, 4.0f, static_cast<float>(row.melodyneAmplitude));
    note.attackSpeed = juce::jlimit(0.05f, 20.0f, static_cast<float>(row.melodyneAttackSeconds > 1.0e-6
        ? row.fixedDurationSeconds / row.melodyneAttackSeconds : 1.0));
    note.nativeSegments = SampleSettings::nativeSegmentsFor(row);
    note.amplitudeEnvelope = row.amplitudeEnvelope;
    note.utauPreutteranceOverrideEnabled = true;
    note.utauPreutteranceSeconds = row.pronunciationKind==PronunciationKind::transition?0.0:std::max(0.0, row.alignmentSeconds - row.regionStartSeconds);
    note.utauOverlapOverrideEnabled = std::abs(row.overlapSeconds) > 1.0e-9;
    note.utauOverlapSeconds = row.overlapSeconds;
    // A source centre in metadata is not sampled F0. Analysis can replace this
    // explicitly unmeasured neutral stub without mistaking it for real data.
    note.sourcePitchMeasured = false;
    note.contour = {{0.0, 0.0f, 0.0f, !note.nativeUnpitched},
                    {note.durationSeconds, 0.0f, 0.0f, !note.nativeUnpitched}};
    if (note.nativeUnpitched)
    {
        note.sourceMidiCenter = note.midiNote;
        note.sourcePitchMeasured = legacyUnpitchedMeasured;
        note.nativeIndependentPitch = true; note.utauAutoPitchTransition = false;
    }
}
}

juce::String ProjectModel::addAudioFile(const juce::File& file, double durationSeconds,
                                        double startSeconds,
                                        const juce::String& targetTrackId,
                                        const VoicebankOtoEntry* oto, UtauMode otoMode, bool readSourceAnnotations)
{
    ClipData clip;
    clip.id = makeId("clip");
    clip.sourceFile = file;
    clip.startSeconds = std::max(0.0, startSeconds);
    clip.durationSeconds = std::max(0.01, durationSeconds);
    clip.sourceDurationSeconds = clip.durationSeconds;

    // Explicit material/OTO imports may consume registered timing. Raw audio
    // import is a separate, optional path: it can ignore even existing/broken
    // annotations and remain an ordinary editable Melodyne-style recording.
    const auto current = snapshot();
    const auto accompaniment = std::any_of(current.tracks.begin(), current.tracks.end(),
        [&](const auto& track) { return track.id == targetTrackId && track.accompaniment; });
    juce::String annotationError;
    const auto nativeAnnotated = readSourceAnnotations&&SampleSettings::hasNativeAnnotation(file, &annotationError);
    if (annotationError.isNotEmpty() && oto == nullptr) return {};
    if (oto != nullptr)
    {
        if (oto->audioFile != file || accompaniment) return {};
        for (const auto& track : current.tracks)
            if (track.id == targetTrackId && !trackShowsAllNativeRegions(track)) return {};
        auto prepared = SampleSettings::nativeAudioFromOto(*oto, otoMode, durationSeconds);
        if (!prepared) return {};
        prepared->id = clip.id;
        prepared->startSeconds = clip.startSeconds;
        clip = std::move(*prepared);
        for (auto& note : clip.notes) note.id = makeId("note");
    }
    else if (!accompaniment && nativeAnnotated)
    {
        const auto rows = SampleSettings::loadOrDerive(file, ProjectData{}, &annotationError);
        if (annotationError.isNotEmpty()) return {};
        std::vector<RegionSpan> spans;
        spans.reserve(rows.size());
        for (const auto& row : rows)
        {
            const auto regionStart = juce::jlimit(0.0, clip.durationSeconds,
                                                   row.regionStartSeconds);
            const auto regionEnd = juce::jlimit(regionStart, clip.durationSeconds,
                                                 row.regionEndSeconds);
            spans.push_back({ regionStart,
                              regionEnd - regionStart < 0.001 ? regionStart : regionEnd });
        }
        for (const auto index : regionsToImport(spans))
        {
            const auto& row = rows[index];
            const auto regionStart = spans[index].startSeconds;
            const auto regionEnd = spans[index].endSeconds;
            if (regionEnd - regionStart < 0.001) continue;
            NoteData note;
            note.id = makeId("note");
            note.startSeconds = regionStart;
            note.durationSeconds = regionEnd - regionStart;
            initialiseMaterialNote(note, row, true);
            clip.notes.push_back(std::move(note));
        }
    }
    const auto clipId = clip.id;

    {
        const juce::ScopedLock guard(lock);
        pushUndoLocked();
        const auto target = std::find_if(project.tracks.begin(), project.tracks.end(),
            [&targetTrackId](const auto& track)
            {
                return targetTrackId.isNotEmpty() && track.id == targetTrackId;
            });
        if (target != project.tracks.end())
        {
            if (!trackShowsAllNativeRegions(*target))
                std::erase_if(clip.notes, [](const auto& n) { return n.nativeUnpitched; });
            if (trackIsDiffSinger(*target)) for (auto& note : clip.notes) note.utauFlagCurveEnabled = true;
            auto relative=clip;relative.startSeconds=0;clip.startSeconds=nativePasteStart(*target,{relative},clip.startSeconds);
            target->clips.push_back(std::move(clip));
        }
        else
        {
            TrackData track;configureNewTrackType(track,TrackType::hachi);
            track.id = makeId("track");
            track.name = file.getFileNameWithoutExtension();
            track.clips.push_back(std::move(clip));
            project.tracks.push_back(std::move(track));
        }
        if (project.name == "Untitled")
            project.name = file.getFileNameWithoutExtension();
    }
    sendChangeMessage();
    return clipId;
}

bool ProjectModel::buildMaterialPronunciationsClip(
    const juce::File& audio, const std::vector<SampleRegionSetting>& completeRows,
    const std::vector<juce::String>& selectedRegionIds, double absoluteStart,
    ClipData& output, std::vector<NativeConnection>& outputConnections,
    juce::String& error, const juce::String& chosenAlias)
{
    error.clear();
    const auto fail = [&](const juce::String& message) -> bool { error = message; return false; };
    if (!std::isfinite(absoluteStart) || absoluteStart < 0)
        return fail("Invalid material insertion time.");
    if (completeRows.empty() || selectedRegionIds.empty()) return fail("No material pronunciations selected.");
    // Reuse the manifest authority, including scoped identities, finite source
    // metadata, alias uniqueness within a row, explicit links and cycle checks.
    OttoMaterialIO::Document document;
    document.audio.push_back({completeRows.front().materialAudioId, audio.getFileName(), completeRows});
    if (!OttoMaterialIO::validate(document, error)) return {};
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(audio));
    if (!reader || reader->sampleRate <= 0) return fail("Cannot read material source audio.");
    const auto sourceDuration = reader->lengthInSamples / reader->sampleRate;
    constexpr double epsilon = 1.0e-8;
    for (const auto& row : completeRows)
        if (row.regionEndSeconds > sourceDuration + epsilon)
            return fail("Material pronunciation lies outside source audio: " + row.materialRegionId);
    NativeMaterialSelectionPlan coverage;
    if (!planNativeMaterialSelection(completeRows, selectedRegionIds, coverage, error)) return {};
    std::vector<const SampleRegionSetting*> selected;
    for (const auto& member : coverage.members) selected.push_back(&completeRows[member.rowIndex]);

    if(chosenAlias.isNotEmpty()&&(selected.size()!=1
        ||(chosenAlias!=selected.front()->name&&!selected.front()->additionalAliases.contains(chosenAlias))))
        return fail("Chosen alias must belong to the single selected pronunciation.");
    const auto firstSource = coverage.sourceBegin;
    const auto lastSource = coverage.sourceEnd;
    ClipData clip; clip.id = makeId("clip"); clip.sourceFile = audio;
    clip.startSeconds = absoluteStart;
    clip.durationSeconds = clip.sourceDurationSeconds = lastSource - firstSource;
    clip.sourceOffsetSeconds = firstSource;
    // An explicit identity map preserves authored source geometry rather than
    // letting consonant expression derive a second implicit warp on insertion.
    clip.sourceTimeMap = {{0, 0}, {clip.durationSeconds, clip.sourceDurationSeconds}};
    struct Run { std::size_t first, last; };
    std::vector<Run> runs;
    for (std::size_t i = 0; i < selected.size(); ++i)
    {
        NoteData note; note.id = makeId("note");
        const auto& body = coverage.members[i];
        note.startSeconds = body.sourceBegin - firstSource;
        note.durationSeconds = body.sourceEnd - body.sourceBegin;
        initialiseMaterialNote(note, *selected[i]);
        if (body.sourceBegin != selected[i]->regionStartSeconds || body.sourceEnd != selected[i]->regionEndSeconds)
        {
            // Bind retained segments through the shared clock authority; merely
            // replacing nativeSourceStart would shift all relative C/V anchors.
            bindNativeNoteSource(note, clip);
            // Automation is note-local (negative preutterance points are legal).
            // Rebase every authored mark, retaining its physical source time.
            const auto sourceShift = body.sourceBegin - selected[i]->regionStartSeconds;
            for (auto& point : note.amplitudeEnvelope) point.timeSeconds -= sourceShift;
            const auto cEnd = selected[i]->regionStartSeconds + selected[i]->fixedDurationSeconds;
            note.consonantSeconds = juce::jlimit(0.0, note.durationSeconds, cEnd - body.sourceBegin);
        }
        if (body.usageEdges) note.nativePronunciationEdges = body.usageEdges;
        if (body.retainedNext)
            note.materialConnectedNextRegionId = selected[i+1]->materialRegionId;
        if(chosenAlias.isNotEmpty())
        {note.label=note.materialBoundAlias=chosenAlias;note.materialAliasFollowsPrimary=chosenAlias==selected[i]->name;}
        clip.notes.push_back(std::move(note));
        if (i == 0 || selected[i]->regionStartSeconds > selected[i-1]->regionEndSeconds + epsilon)
            runs.push_back({i, i});
        else runs.back().last = i;
    }
    // Discontinuous runs never share an audible source window. The parent
    // keeps original-source spacing; only children are expanded for rendering.
    if (runs.size() > 1)
    {
        clip.sourceTimeMap.clear();
        for (const auto& run : runs)
        {
            ClipData part; part.id = makeId("material-part"); part.sourceFile = audio;
            const auto begin = selected[run.first]->regionStartSeconds;
            const auto end = selected[run.last]->regionEndSeconds;
            part.startSeconds = begin - firstSource; part.sourceOffsetSeconds = begin;
            part.durationSeconds = part.sourceDurationSeconds = end - begin;
            part.sourceTimeMap = {{0, 0}, {part.durationSeconds, part.sourceDurationSeconds}};
            for (auto i = run.first; i <= run.last; ++i) clip.notes[i].clipPartId = part.id;
            clip.parts.push_back(std::move(part));
        }
    }
    std::vector<NativeConnection> connections;
    for (std::size_t i = 1; i < selected.size(); ++i)
    {
        const auto& left = *selected[i-1]; const auto& right = *selected[i];
        if (left.connectedNextRegionId != right.materialRegionId) continue;
        // Only explicit links with consecutive selected endpoints become
        // project connections. The codec already checked <=1ms continuity.
        if (std::abs(left.regionEndSeconds - right.regionStartSeconds)
            > OttoMaterialIO::connectionToleranceSeconds + epsilon) continue;
        clip.notes[i-1].connectedToNext = true; clip.notes[i].connectedToPrevious = true;
        connections.push_back({makeId("connection"), clip.notes[i-1].id, clip.notes[i].id,
            "pitch-and-amplitude", (left.regionEndSeconds + right.regionStartSeconds) * .5 - firstSource,
            {}, {}});
        if (clip.notes[i-1].clipPartId != clip.notes[i].clipPartId)
            for (auto& part : clip.parts)
            {
                if (part.id == clip.notes[i-1].clipPartId) part.glideConnectedToNext = true;
                if (part.id == clip.notes[i].clipPartId) part.glideConnectedFromPrevious = true;
            }
    }
    if (!clip.parts.empty())
        clip.nativeAudioLinked = std::all_of(clip.parts.begin() + 1, clip.parts.end(),
            [](const auto& part) { return part.glideConnectedFromPrevious; });
    output = std::move(clip); outputConnections = std::move(connections);
    return true;
}

juce::String ProjectModel::addMaterialPronunciations(
    const juce::File& audio, const std::vector<SampleRegionSetting>& completeRows,
    const std::vector<juce::String>& selectedRegionIds, double absoluteStart,
    const juce::String& targetTrackId, juce::String& error, const juce::String& chosenAlias)
{
    ClipData clip; std::vector<NativeConnection> connections;
    if (!buildMaterialPronunciationsClip(audio, completeRows, selectedRegionIds, absoluteStart,
                                         clip, connections, error, chosenAlias)) return {};
    const auto clipId = clip.id;
    {
        const juce::ScopedLock guard(lock);
        auto target = std::find_if(project.tracks.begin(), project.tracks.end(),
            [&](const auto& track) { return targetTrackId.isNotEmpty()
                && track.id == targetTrackId && trackShowsAllNativeRegions(track); });
        if (target != project.tracks.end())
        {
            auto relative = clip; relative.startSeconds = 0;
            clip.startSeconds = nativePasteStart(*target, {relative}, absoluteStart);
            for (auto& connection : connections) connection.boundarySeconds += clip.startSeconds;
            pushUndoLocked();
            target->clips.push_back(std::move(clip));
        }
        else
        {
            TrackData track;configureNewTrackType(track,TrackType::hachi); track.id = makeId("track"); track.name = audio.getFileNameWithoutExtension();
            track.compose = true; track.nativeNsfAudio = true;
            // A newly created native track keeps the explicit native defaults.
            for (auto& connection : connections) connection.boundarySeconds += clip.startSeconds;
            track.clips.push_back(std::move(clip));
            pushUndoLocked();
            project.tracks.push_back(std::move(track));
        }
        project.nativeConnections.insert(project.nativeConnections.end(), connections.begin(), connections.end());
        if (project.name == "Untitled") project.name = audio.getFileNameWithoutExtension();
    }
    sendChangeMessage();
    return clipId;
}

juce::String ProjectModel::addTypedTrack(TrackType type,const juce::String& name)
{
    return addTrack(name,true,false,false,type);
}

juce::String ProjectModel::addTrack(const juce::String& requestedName, bool compose,
                                   bool referenceOnly, bool accompaniment,TrackType type)
{
    juce::String id;
    {
        const juce::ScopedLock guard(lock);
        pushUndoLocked();
        TrackData track;
        track.id = makeId("track");
        track.name = requestedName.trim().substring(0, 80);
        if (track.name.isEmpty())
            track.name = accompaniment ? "Accompaniment" : compose ? "Melodic Track" : "Audio Track";
        track.accompaniment = accompaniment;
        track.compose = compose && !accompaniment;
        track.referenceOnly = referenceOnly && !accompaniment;
        configureNewTrackType(track,accompaniment?TrackType::hachi:type);
        // A new editable MLD5 track must be initialized before a picker click:
        // choosing an already selected engine may not fire the change handler.
        // Existing tracks keep the explicit settings loaded from their project.
        track.referencePitchHz=project.referencePitchHz;
        if(trackAllowsMld5NativeGridChoice(track))initialiseMld5RenderPolicy(track);
        id = track.id;
        project.tracks.push_back(std::move(track));
    }
    sendChangeMessage();
    return id;
}

void ProjectModel::setTrackReferenceOnly(const juce::String& trackId,
                                         bool referenceOnly)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && !track.scoreReferenceOnly && !track.accompaniment && track.referenceOnly != referenceOnly)
            {
                pushUndoLocked();
                track.referenceOnly = referenceOnly;
                changed = true;
            }
    }
    if (changed) sendChangeMessage();
}

bool ProjectModel::swapReferenceTrackRoles(const juce::String& editTrackId,
    const juce::String& referenceTrackId, juce::String& error)
{
    error.clear();
    if(editTrackId.isEmpty()||referenceTrackId.isEmpty()||editTrackId==referenceTrackId)
    { error="A real-audio edit/reference pair is required"; return false; }
    {
        const juce::ScopedLock guard(lock);
        TrackData *edit=nullptr,*reference=nullptr;
        for(auto& track:project.tracks)
        { if(track.id==editTrackId)edit=&track; if(track.id==referenceTrackId)reference=&track; }
        const auto eligible=[](const TrackData* track)
        { return track&&!track->accompaniment&&!track->scoreReferenceOnly
            &&effectiveTrackType(*track)==TrackType::hachi; };
        if(!eligible(edit)||!eligible(reference)||edit->referenceOnly||!reference->referenceOnly
            ||!edit->compose||!reference->referenceTrackId.isEmpty()||edit->referenceTrackId!=reference->id)
        { error="The tracks are not a unique real-audio edit/reference pair"; return false; }
        const auto shared=std::count_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t)
        { return t.id!=edit->id&&t.referenceTrackId==reference->id; });
        if(shared!=0){error="Another track shares this audio reference";return false;}
        pushUndoLocked();
        edit->referenceOnly=true; edit->compose=false; edit->referenceTrackId.clear();
        reference->referenceOnly=false; reference->compose=true; reference->referenceTrackId=edit->id;
    }
    sendChangeMessage(); return true;
}

std::optional<bool> ProjectModel::nativeSeparationState(const ProjectData& data,const juce::String& leftId,const juce::String& rightId)
{
    if(leftId.isEmpty()||rightId.isEmpty()||leftId==rightId)return {};
    for(const auto& track:data.tracks){
        if(!trackShowsAllNativeRegions(track)||track.referenceOnly||track.scoreReferenceOnly)continue;
        const ClipData *a=nullptr,*b=nullptr;const NoteData *left=nullptr,*right=nullptr;
        for(const auto& c:track.clips)for(const auto& n:c.notes){
            if(n.id==leftId){a=&c;left=&n;}
            if(n.id==rightId){b=&c;right=&n;}
        }
        if(!left||!right)continue;
        if(a->startSeconds+left->startSeconds>b->startSeconds+right->startSeconds){std::swap(a,b);std::swap(left,right);}
        const auto* sourceA=exactMaterialOwner(*a,left);const auto* sourceB=exactMaterialOwner(*b,right);
        if(!sourceA||!sourceB||(a==b&&sourceA!=sourceB))return {};
        const double end=left->startSeconds+left->durationSeconds;
        if(std::abs(a->startSeconds+end-b->startSeconds-right->startSeconds)>1.e-7)return {};
        const bool recorded=left->originallySoftNextNoteId==right->id&&right->originallySoftPreviousNoteId==left->id;
        if(left->connectedToNext!=right->connectedToPrevious||(!left->connectedToNext&&!recorded))return {};
        if(a!=b){
            const bool sameUsage=a->materialSourceUsageGroupId.isNotEmpty()&&a->materialSourceUsageGroupId==b->materialSourceUsageGroupId;
            if(!recorded&&!(sameUsage&&a->glideConnectedToNext&&b->glideConnectedFromPrevious))return {};
            if(sourceA->sourceFile==juce::File{}||sourceA->sourceFile!=sourceB->sourceFile)return {};
            const auto ac=nativeClipClock(*sourceA),bc=nativeClipClock(*sourceB);
            const auto localA=end-(a==sourceA?0.:sourceA->startSeconds);
            const auto localB=right->startSeconds-(b==sourceB?0.:sourceB->startSeconds);
            if(ac.size()<2||bc.size()<2||std::abs(sourceA->sourceOffsetSeconds+nativeSourceTimeAt(ac,localA)
                -sourceB->sourceOffsetSeconds-nativeSourceTimeAt(bc,localB))>1.e-6)return {};
        }
        return !left->connectedToNext;
    }
    return {};
}

bool ProjectModel::setNativeSeparationHard(const juce::String& leftId,
    const juce::String& rightId, bool hard, juce::String& error)
{
    error.clear();
    if(leftId.isEmpty()||rightId.isEmpty()||leftId==rightId){error="Two distinct notes are required";return false;}
    bool changed=false;
    {
        const juce::ScopedLock guard(lock);
        const auto state=nativeSeparationState(project,leftId,rightId);
        if(!state||*state==hard){error="No matching original soft boundary at this position";return false;}
        for(auto& track:project.tracks){
            ClipData *a=nullptr,*b=nullptr;NoteData *left=nullptr,*right=nullptr;
            for(auto& clip:track.clips)for(auto& n:clip.notes){
                if(n.id==leftId){a=&clip;left=&n;}
                if(n.id==rightId){b=&clip;right=&n;}
            }
            if(!left||!right)continue;
            if(a->startSeconds+left->startSeconds>b->startSeconds+right->startSeconds){std::swap(a,b);std::swap(left,right);}
            // Never silently discard a user-authored transition or leave an
            // active warp over a boundary displayed as independent.
            for(const auto& g:project.nativeVirtualGroups){
                const auto member=[&](const auto& id){return std::find(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),id)!=g.orderedNoteIds.end();};
                if(member(left->id)&&member(right->id)){error="Dissolve the virtual connection before changing this separation";return false;}
            }
            for(const auto& edge:project.nativeConnections)if(edge.leftNoteId==left->id&&edge.rightNoteId==right->id){
                error="Disconnect the explicit transition before changing this separation";return false;
            }
            if(hard)
            {
                if (!left->connectedToNext || !right->connectedToPrevious)
                { error = "The separation is not a reciprocal soft boundary"; return false; }
                pushUndoLocked();
                left->connectedToNext = false;
                right->connectedToPrevious = false;
                left->originallySoftNextNoteId = right->id;
                right->originallySoftPreviousNoteId = left->id;
            }
            else
            {
                if (left->originallySoftNextNoteId != right->id || right->originallySoftPreviousNoteId != left->id)
                { error = "There is no original soft-separation record for this boundary"; return false; }
                if (left->connectedToNext || right->connectedToPrevious)
                { error = "The separation is not a reciprocal hard boundary"; return false; }
                pushUndoLocked();
                left->connectedToNext = true;
                right->connectedToPrevious = true;
            }
            if(a!=b){a->glideConnectedToNext=!hard;b->glideConnectedFromPrevious=!hard;}
            changed=true;break;
        }
    }
    if(changed){sendChangeMessage();return true;}
    error="The notes were not found in one track";return false;
}

bool ProjectModel::moveNativeSeparation(const juce::String& leftId,const juce::String& rightId,double boundarySeconds,juce::String& error)
{
    error.clear();
    if (leftId == rightId || !std::isfinite(boundarySeconds))
    { error = "A finite boundary and two distinct notes are required"; return false; }
    const auto apply = [&]() {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks) for (auto& clip : track.clips)
        {
            auto left = std::find_if(clip.notes.begin(), clip.notes.end(), [&](const auto& n) { return n.id == leftId; });
            auto right = std::find_if(clip.notes.begin(), clip.notes.end(), [&](const auto& n) { return n.id == rightId; });
            if (left == clip.notes.end() || right == clip.notes.end()) continue;
            if (track.scoreReferenceOnly) { error = "The score reference is read-only"; return false; }
            if (!trackShowsAllNativeRegions(track) || track.referenceOnly || !clip.parts.empty())
            { error = "This boundary cannot be moved in the separation tool"; return false; }
            if (left->startSeconds > right->startSeconds) std::swap(left, right);
            const auto oldBoundary = right->startSeconds;
            if (std::abs(left->startSeconds + left->durationSeconds - oldBoundary) > 1.e-7)
            { error = "The notes do not share a boundary"; return false; }
            const auto local = boundarySeconds - clip.startSeconds;
            if (std::abs(local - oldBoundary) < 1.e-7) return false;
            const auto needsRetiming = [](const NoteData& note) {
                return note.nativeScoreMaterialAligned || note.materialAudioId.isNotEmpty()
                    || note.materialRegionId.isNotEmpty() || note.nativeTransition.has_value()
                    || note.pronunciationKind != PronunciationKind::normal;
            };
            const auto touchesBoundary = [&](const juce::String& id) { return id == left->id || id == right->id; };
            const auto hasConnection = std::any_of(project.nativeConnections.begin(), project.nativeConnections.end(),
                [&](const auto& edge) { return touchesBoundary(edge.leftNoteId) || touchesBoundary(edge.rightNoteId); });
            const auto hasVirtualGroup = std::any_of(project.nativeVirtualGroups.begin(), project.nativeVirtualGroups.end(),
                [&](const auto& group) {
                    return std::any_of(group.orderedNoteIds.begin(), group.orderedNoteIds.end(), touchesBoundary);
                });
            if (needsRetiming(*left) || needsRetiming(*right) || hasConnection || hasVirtualGroup)
            { error = "Moving this separation requires retiming its material or connection"; return false; }
            const auto end = oldBoundary + right->durationSeconds;
            if (local <= left->startSeconds + std::max(.01, left->consonantSeconds)
                || local >= end - std::max(.01, right->consonantSeconds))
            { error = "Boundary is outside note support"; return false; }
            pushUndoLocked();
            left->durationSeconds = local - left->startSeconds;
            right->startSeconds = local;
            right->durationSeconds = end - local;
            return true;
        }
        error = "The notes were not found in one clip";
        return false;
    };
    const bool changed = apply();
    if (changed) sendChangeMessage();
    return changed;
}

bool ProjectModel::moveNativeSeparations(const juce::String& leftId, const juce::String& rightId,
    double deltaSeconds, const std::vector<juce::String>& selectedNoteIds, juce::String& error)
{
    error.clear();
    if (!std::isfinite(deltaSeconds) || std::abs(deltaSeconds) < 1.e-7) return false;
    {
        const juce::ScopedLock guard(lock);
        struct Seam { juce::String left, right; double time; };
        std::vector<Seam> seams;
        const std::set<juce::String> selected(selectedNoteIds.begin(), selectedNoteIds.end());
        const bool batch = selected.contains(leftId);
        bool foundAnchor = false;
        for (const auto& track : project.tracks) for (const auto& clip : track.clips)
            for (const auto& left : clip.notes)
            {
                if (left.id != leftId && (!batch || !selected.contains(left.id))) continue;
                if (batch && !selected.contains(left.id)) continue;
                const auto end = left.startSeconds + left.durationSeconds;
                const NoteData* right = nullptr;
                for (const auto& candidate : clip.notes)
                    if (&candidate != &left && std::abs(candidate.startSeconds - end) < 1.e-7)
                    {
                        if (right) { error = "The separation has more than one successor"; return false; }
                        right = &candidate;
                    }
                if (!right) continue;
                if (left.id == leftId)
                {
                    if (foundAnchor || right->id != rightId) return false;
                    foundAnchor = true;
                }
                seams.push_back({left.id, right->id, clip.startSeconds + right->startSeconds});
            }
        if (!foundAnchor) { error = "The notes do not share a boundary"; return false; }
        if (seams.size() == 1)
            return moveNativeSeparation(leftId, rightId, seams.front().time + deltaSeconds, error);
        // Move the leading boundary first in the direction of travel so an
        // intermediate edit does not shorten a note whose two ends both move.
        std::stable_sort(seams.begin(), seams.end(), [deltaSeconds](const auto& a, const auto& b) {
            return deltaSeconds > 0 ? a.time > b.time : a.time < b.time;
        });
        ProjectModel draft;
        draft.project = project;
        draft.suppressNestedUndo = true;
        for (const auto& seam : seams)
            if (!draft.moveNativeSeparation(seam.left, seam.right, seam.time + deltaSeconds, error)) return false;
        pushUndoLocked();
        project = std::move(draft.project);
    }
    sendChangeMessage();
    return true;
}

bool ProjectModel::setTrackReference(const juce::String& tunedTrackId,
                                     const juce::String& referenceTrackId,juce::String& error){
    error.clear();
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        TrackData* tuned = nullptr; TrackData* reference = nullptr;
        for (auto& track : project.tracks)
        {
            if (track.id == tunedTrackId) tuned = &track;
            if (track.id == referenceTrackId) reference = &track;
        }
        if (tuned == nullptr) { error = "The tuned track does not exist"; return false; }
        if (reference == nullptr) { error = "The reference track does not exist"; return false; }
        if (tuned == reference) { error = "A track cannot reference itself"; return false; }
        if (tuned->scoreReferenceOnly) { error = "The score reference is read-only"; return false; }
        if (tuned->accompaniment) { error = "An accompaniment track cannot be tuned"; return false; }
        if (tuned->referenceTrackId == referenceTrackId) return true;
        if (reference->scoreReferenceOnly || scoreReferenceFor(project, tunedTrackId) != nullptr)
        {
            error = "Imported score-reference pairs cannot be reassigned";
            return false;
        }
        pushUndoLocked();
        tuned->referenceTrackId = referenceTrackId;
        changed = true;
    }
    if (changed) sendChangeMessage();
    return true;
}

std::size_t ProjectModel::captureScoreBaseline(const juce::String& trackId)
{
    std::size_t stamped = 0;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
        {
            if (track.id != trackId) continue;
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                {
                    if (note.scoreBaseline.valid) continue;
                    // The first capture is the truth. A second import onto the
                    // same lane must not re-stamp notes that were already tuned,
                    // or "restore original" would drift with the edits.
                    note.scoreBaseline.valid = true;
                    note.scoreBaseline.midi = note.midiNote;
                    note.scoreBaseline.startSeconds = note.startSeconds;
                    note.scoreBaseline.durationSeconds = note.durationSeconds;
                    note.scoreBaseline.label = note.label;
                    note.scoreBaseline.kind = note.pronunciationKind;
                    ++stamped;
                }
            if(stamped)publishedRead.reset();
            break;
        }
    }
    // No undo entry and no revision change: this is provenance, not music. The
    // change message only lets the intended-note overlay redraw.
    if (stamped > 0) sendChangeMessage();
    return stamped;
}

bool ProjectModel::restoreNotesToScoreBaseline(const std::vector<juce::String>& noteIds,
                                               juce::String& error)
{
    error.clear();
    const std::set<juce::String> wanted(noteIds.begin(), noteIds.end());
    bool changed = false;
    std::size_t restored = 0, missing = 0;
    {
        const juce::ScopedLock guard(lock);
        auto staged = project;
        for (auto& track : staged.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                {
                    if (!wanted.empty() && wanted.count(note.id) == 0) continue;
                    if (!note.scoreBaseline.valid) { ++missing; continue; }
                    const auto& baseline = note.scoreBaseline;
                    const auto same = note.label == baseline.label
                        && std::abs(note.midiNote - baseline.midi) <= 1.e-5f
                        && std::abs(note.startSeconds - baseline.startSeconds) <= 1.e-9
                        && std::abs(note.durationSeconds - baseline.durationSeconds) <= 1.e-9
                        && note.pronunciationKind == baseline.kind;
                    if (same) continue;
                    note.label = baseline.label;
                    note.midiNote = baseline.midi;
                    note.startSeconds = baseline.startSeconds;
                    note.durationSeconds = baseline.durationSeconds;
                    note.pronunciationKind = baseline.kind;
                    ++restored;
                    changed = true;
                }
        if (!changed)
        {
            // An empty selection means "everything on the lane", which is only
            // meaningful when at least one note carries a baseline.
            error = missing > 0
                ? "These notes have no imported score to restore (they were drawn or created here)"
                : "These notes are already on their imported score value";
            return false;
        }
        pushUndoLocked();
        project = std::move(staged);
    }
    sendChangeMessage();
    return true;
}

bool ProjectModel::layerImportedScore(const std::vector<juce::String>& previousIds,
                                      std::vector<juce::String>& tuningIds, juce::String& error)
{
    tuningIds.clear();
    const auto imported = snapshot();
    for (const auto& track : imported.tracks)
    {
        if (!trackShowsAllNativeRegions(track) || track.referenceTrackId.isNotEmpty()
            || std::find(previousIds.begin(), previousIds.end(), track.id) != previousIds.end()) continue;
        auto tuningId = createScoreReferenceLayers(track.id, track.name + " Tuning", error);
        if (tuningId.isEmpty()) return false;
        tuningIds.push_back(std::move(tuningId));
    }
    return true;
}

juce::String ProjectModel::createScoreReferenceLayers(const juce::String& referenceTrackId,
    const juce::String& tuningName, juce::String& error)
{
    error.clear();
    juce::String tuningId;
    {
        const juce::ScopedLock guard(lock);
        TrackData* reference=nullptr;
        for(auto& track:project.tracks)if(track.id==referenceTrackId)reference=&track;
        if(!reference){error="The imported score lane no longer exists";return {};}
        if(reference->scoreReferenceOnly){error="That lane is already a score reference";return {};}
        pushUndoLocked();
        // The imported lane keeps every note/lyric/time byte-for-byte and simply
        // stops being editable or audible. Nothing is copied or re-imported.
        reference->scoreReferenceOnly=true;
        reference->compose=false;
        reference->accompaniment=false;
        reference->referenceOnly=false;
        reference->muted=false;reference->solo=false;
        reference->referenceTrackId.clear();
        TrackData tuning;tuning.id=makeId("track");
        tuning.name=tuningName.trim().isNotEmpty()?tuningName.trim().substring(0,80)
            :juce::String("Tuning");
        configureNewTrackType(tuning,TrackType::hachi);
        tuning.compose=true;tuning.referenceOnly=false;tuning.scoreReferenceOnly=false;
        tuning.accompaniment=false;
        tuning.referenceTrackId=reference->id;
        tuning.referencePitchHz=project.referencePitchHz;
        tuning.pitchAlgorithm=reference->pitchAlgorithm;tuning.nativeNsfAudio=reference->nativeNsfAudio;
        tuning.utauGlobalFlags=reference->utauGlobalFlags;
        tuningId=tuning.id;
        project.tracks.push_back(std::move(tuning));
    }
    sendChangeMessage();
    return tuningId;
}

static TrackData lightweightScore(const TrackData& sourceTrack,const TrackData* tuning,const juce::String& referenceName)
{
        const auto makeId=[](const char* prefix){return juce::String(prefix)+"_"+juce::Uuid().toString().removeCharacters("-");};
        // Minimal SCORE lane, not a clone. A score reference is a picture of the
        // imported notes and nothing else: it must never carry source audio
        // facts, pitch analysis, envelopes, tuning snapshots or a render plan.
        // Cloning the tuned lane doubled the project file (242 MB -> 483 MB) and
        // pushed the real Main open past its 60 s preparation budget, because
        // every copied clip still referenced the same recordings.
        TrackData reference;
        reference.id=makeId("track");
        configureNewTrackType(reference,TrackType::hachi);
        reference.name=(referenceName.trim().isNotEmpty()?referenceName.trim():sourceTrack.name+" (score)").substring(0,80);
        reference.scoreReferenceOnly=true;
        reference.compose=false;
        reference.accompaniment=false;
        reference.referenceOnly=false;
        reference.muted=false;reference.solo=false;
        reference.pitchAlgorithm=sourceTrack.pitchAlgorithm;
        for(const auto& sourceClip:sourceTrack.clips)
        {
            ClipData clip;
            clip.id=makeId("clip");
            clip.startSeconds=sourceClip.startSeconds;
            clip.durationSeconds=sourceClip.durationSeconds;
            for(const auto& sourceNote:sourceClip.notes)
            {
                NoteData note;
                note.id=makeId("note");
                // A delivered lane already has editable targets. Pair by the
                // original score identity before any pitch or time edits occur.
                const NoteData* target = nullptr;
                bool ambiguous = false;
                if(tuning==&sourceTrack)target=&sourceNote;
                else for (const auto& tunedClip : tuning->clips)
                    for (const auto& candidate : tunedClip.notes)
                    {
                        if (candidate.pronunciationKind == PronunciationKind::transition
                            || candidate.label != sourceNote.label
                            || std::abs(candidate.midiNote - sourceNote.midiNote) > 1.e-4f
                            || std::abs(candidate.durationSeconds - sourceNote.durationSeconds) > 1.e-7
                            || std::abs(tunedClip.startSeconds + candidate.startSeconds
                                - sourceClip.startSeconds - sourceNote.startSeconds) > 1.e-7) continue;
                        ambiguous |= target != nullptr;
                        target = &candidate;
                    }
                if (target && !ambiguous) note.id = "reference-linked:" + tuning->id + ":" + target->id;
                note.label=sourceNote.label;
                note.midiNote=sourceNote.midiNote;
                note.startSeconds=sourceNote.startSeconds;
                note.durationSeconds=sourceNote.durationSeconds;
                note.pronunciationKind=sourceNote.pronunciationKind;
                note.nativeUnpitched=sourceNote.nativeUnpitched;
                clip.notes.push_back(std::move(note));
            }
            if(!clip.notes.empty())reference.clips.push_back(std::move(clip));
        }
        return reference;
}

void attachImportedScoreReferences(ProjectData& data)
{
    const auto count=data.tracks.size();
    for(size_t i=0;i<count;++i)
    {
        auto& lane=data.tracks[i];
        if(!trackShowsAllNativeRegions(lane)||lane.referenceOnly||lane.referenceTrackId.isNotEmpty())continue;
        auto reference=lightweightScore(lane,&lane,{});
        if(reference.clips.empty())continue;
        lane.referenceTrackId=reference.id;
        data.tracks.push_back(std::move(reference));
    }
}

juce::String ProjectModel::appendScoreReferenceCopy(const TrackData& sourceTrack,
    const juce::String& tuningTrackId, const juce::String& referenceName, juce::String& error)
{
    error.clear();
    juce::String referenceId;
    {
        const juce::ScopedLock guard(lock);
        const TrackData* tuning=nullptr;
        for(const auto& track:project.tracks)if(track.id==tuningTrackId){tuning=&track;break;}
        if(!tuning || tuning->scoreReferenceOnly || tuning->referenceTrackId.isNotEmpty())
        {
            error = "Score reference requires an unpaired editable lane";
            return {};
        }
        auto reference=lightweightScore(sourceTrack,tuning,referenceName);
        referenceId=reference.id;
        pushUndoLocked();
        project.tracks.push_back(std::move(reference));
        // Pair the TUNED lane to the new reference; its own data is untouched.
        for(auto& track:project.tracks)
            if(track.id==tuningTrackId){track.referenceTrackId=referenceId;break;}
    }
    sendChangeMessage();
    return referenceId;
}

bool ProjectModel::captureTuningFragment(const juce::String& trackId,
    const std::vector<juce::String>& noteIds, ProjectData& fragment,
    juce::StringArray& sourceFiles, juce::StringArray& sourceAudios, juce::String& error) const
{
    error.clear(); fragment = {}; sourceFiles.clear(); sourceAudios.clear();
    if (noteIds.empty()) { error = "Select at least one note to capture"; return false; }
    const juce::ScopedLock guard(lock);
    const TrackData* track = nullptr;
    for (const auto& candidate : project.tracks) if (candidate.id == trackId) track = &candidate;
    if (!track) { error = "The capture track no longer exists"; return false; }
    if (track->scoreReferenceOnly) { error = "A score reference carries no tuning to capture"; return false; }
    const std::set<juce::String> wanted(noteIds.begin(), noteIds.end());
    // Copy every parent clip that holds a selected note. Two layouts exist:
    // notes in parent.notes bound to a source-owning part via clipPartId (the
    // automatic-material layout), and notes stored inside part.notes. In both,
    // the physical owner (part or whole clip) is copied verbatim, so every
    // source fact, clock, segment and tuning field is kept exactly as tuned;
    // only unselected notes and owners no kept note uses are dropped.
    TrackData captured;
    captured.id = "fragment-track";
    captured.name = track->name;
    configureNewTrackType(captured, TrackType::hachi);
    captured.pitchAlgorithm = track->pitchAlgorithm;
    captured.renderOrder=track->renderOrder;captured.mergeContiguousSource=track->mergeContiguousSource;
    captured.mld5RenderPolicyInitialized=track->mld5RenderPolicyInitialized;
    captured.mld5UseNativeGrid=track->mld5UseNativeGrid;captured.stretchAlgorithm=track->stretchAlgorithm;
    captured.referencePitchHz=track->referencePitchHz;captured.normalizeVolume=track->normalizeVolume;
    captured.smoothOverlaps=track->smoothOverlaps;
    captured.nativeNsfAudio = track->nativeNsfAudio;
    captured.utauGlobalFlags = track->utauGlobalFlags;
    std::set<juce::String> seenNotes; int noteCount = 0;
    double earliestClip = 0; bool haveClip = false;
    const auto addSource = [&](const ClipData& owner)
    {
        if (owner.sourceFile != juce::File{} && owner.sourceFile.existsAsFile()
            && !sourceFiles.contains(owner.sourceFile.getFullPathName())) sourceFiles.add(owner.sourceFile.getFullPathName());
    };
    const auto addAudio = [&](const NoteData& note)
    { if (note.materialAudioId.isNotEmpty() && !sourceAudios.contains(note.materialAudioId)) sourceAudios.add(note.materialAudioId); };
    for (const auto& parent : track->clips)
    {
        ClipData clip = parent;
        std::erase_if(clip.notes, [&](const auto& n) { return !wanted.count(n.id); });
        std::set<juce::String> usedParts;
        for (const auto& n : clip.notes) if (n.clipPartId.isNotEmpty()) usedParts.insert(n.clipPartId);
        std::erase_if(clip.parts, [&](auto& part)
        {
            std::erase_if(part.notes, [&](const auto& n) { return !wanted.count(n.id); });
            return part.notes.empty() && !usedParts.count(part.id);
        });
        int kept = int(clip.notes.size());
        for (const auto& part : clip.parts) kept += int(part.notes.size());
        if (kept == 0) continue;
        // A bound part note must resolve to its owner; never keep a dangling bind.
        for (const auto& n : clip.notes)
            if (n.clipPartId.isNotEmpty() && std::none_of(clip.parts.begin(), clip.parts.end(),
                [&](const auto& part) { return part.id == n.clipPartId; }))
            { error = "A selected note's source owner is missing"; return false; }
        for (const auto& n : clip.notes) { seenNotes.insert(n.id); addAudio(n); }
        for (const auto& part : clip.parts) { for (const auto& n : part.notes) { seenNotes.insert(n.id); addAudio(n); } addSource(part); }
        if (clip.parts.empty()) addSource(clip);
        noteCount += kept;
        if (!haveClip || clip.startSeconds < earliestClip) { earliestClip = clip.startSeconds; haveClip = true; }
        captured.clips.push_back(std::move(clip));
    }
    for (const auto& id : wanted) if (!seenNotes.count(id)) { error = "Capture selection contains an unrelated note"; return false; }
    if (noteCount == 0 || captured.clips.empty()) { error = "Nothing capturable in that selection"; return false; }
    // Rebase so the fragment's earliest clip starts at zero (never negative);
    // apply places the earliest selected NOTE at the requested position.
    for (auto& clip : captured.clips) clip.startSeconds -= earliestClip;
    // Retain only closed relationships. A subset must never connect back to
    // an unrelated note when the phrase is pasted into another document.
    for(auto edge:project.nativeConnections)if(wanted.contains(edge.leftNoteId)&&wanted.contains(edge.rightNoteId))
    {
        edge.boundarySeconds-=earliestClip;
        if(!edge.pitchCurveEndpointRelative)for(auto& p:edge.pitchCurve)p.timeSeconds-=earliestClip;
        for(auto& p:edge.amplitudeCurve)p.timeSeconds-=earliestClip;
        fragment.nativeConnections.push_back(std::move(edge));
    }
    for(auto g:project.nativeVirtualGroups)if(g.trackId==trackId&&!g.orderedNoteIds.empty()
        &&std::all_of(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),[&](const auto& id){return wanted.contains(id);}))
    {g.trackId=captured.id;fragment.nativeVirtualGroups.push_back(std::move(g));}
    for(const auto& link:project.logicalTransitions)if(wanted.contains(link.evidence.frontNoteId)&&wanted.contains(link.evidence.backNoteId))
        fragment.logicalTransitions.push_back(link);
    fragment.tracks.push_back(std::move(captured));
    fragment.bpm = project.bpm;
    fragment.numerator = project.numerator;
    fragment.denominator = project.denominator;
    return true;
}
juce::String ProjectModel::applyTuningFragment(const ProjectData& fragment,
    const juce::String& trackId, double atSeconds, juce::String& error)
{
    error.clear();
    if (!std::isfinite(atSeconds) || atSeconds < 0) { error = "Invalid placement position"; return {}; }
    if (fragment.tracks.empty() || fragment.tracks.front().clips.empty())
    { error = "That favourite has no content"; return {}; }
    juce::String firstClipId;
    const juce::ScopedLock guard(lock);
    std::size_t targetIndex = 0; bool haveTarget = false;
    for (std::size_t i = 0; i < project.tracks.size(); ++i) if (project.tracks[i].id == trackId) { targetIndex = i; haveTarget = true; }
    if (!haveTarget) { error = "The target track no longer exists"; return {}; }
    if (!trackShowsAllNativeRegions(project.tracks[targetIndex])||project.tracks[targetIndex].referenceOnly)
    { error = "Select an editable native tuning track"; return {}; }
    // Place the earliest selected NOTE at atSeconds (clips keep their offsets).
    double earliest = 0; bool haveEarliest = false;
    for (const auto& clip : fragment.tracks.front().clips)
    {
        const auto consider = [&](double start) { if (!haveEarliest || start < earliest) { earliest = start; haveEarliest = true; } };
        for (const auto& note : clip.notes) consider(clip.startSeconds + note.startSeconds);
        for (const auto& part : clip.parts) for (const auto& note : part.notes) consider(clip.startSeconds + part.startSeconds + note.startSeconds);
    }
    if (!haveEarliest) { error = "That favourite has no notes"; return {}; }
    const auto shift = atSeconds - earliest;
    for (const auto& source : fragment.tracks.front().clips)
        if (source.startSeconds + shift < -1.e-9) { error = "Too close to the start of the project for this favourite"; return {}; }
    std::map<juce::String,juce::String> noteIds,usageIds,pitchIds,logicalIds;
    const auto fresh=[&](auto& ids,const auto& old,const char* kind)->juce::String{
        if(old.isEmpty())return {};auto& value=ids[old];if(value.isEmpty())value=makeId(kind);return value;};
    const auto registerNotes=[&](const auto& notes){for(const auto& n:notes)
        if(n.id.isEmpty()||!noteIds.emplace(n.id,makeId("note")).second)return false;return true;};
    for(const auto& c:fragment.tracks.front().clips)
    {
        if(!registerNotes(c.notes)){error="Duplicate favourite note identity";return {};}
        for(const auto& part:c.parts)if(!registerNotes(part.notes)){error="Duplicate favourite part note identity";return {};}
    }
    auto edges=fragment.nativeConnections;auto groups=fragment.nativeVirtualGroups;auto transitions=fragment.logicalTransitions;
    const auto mapId=[&](juce::String& id){const auto it=noteIds.find(id);if(it==noteIds.end())return false;id=it->second;return true;};
    const auto remapEdge=[&](auto& edge){return mapId(edge.leftNoteId)&&mapId(edge.rightNoteId);};
    const auto proof=[&](auto& link){link.logicalId=fresh(logicalIds,link.logicalId,"logical");return mapId(link.frontNoteId)&&mapId(link.backNoteId);};
    const auto invalid=[&](){error="Favourite contains a disconnected note reference";return juce::String{};};
    for(auto& edge:edges)
    {
        if(!remapEdge(edge))return invalid();edge.id=makeId("connection");edge.boundarySeconds+=shift;
        if(!edge.pitchCurveEndpointRelative)for(auto& p:edge.pitchCurve)p.timeSeconds+=shift;
        for(auto& p:edge.amplitudeCurve)p.timeSeconds+=shift;
    }
    for(auto& g:groups)
    {
        g.id=makeId("virtual");g.trackId=trackId;
        for(auto& id:g.orderedNoteIds)if(!mapId(id))return invalid();
        for(auto& h:g.hopPitchCurves)if(!remapEdge(h))return invalid();
        for(auto& h:g.handoverWindows)if(!remapEdge(h))return invalid();
        if(g.splitTransition&&!proof(*g.splitTransition))return invalid();
        for(auto& link:g.extraSplitTransitions)if(!proof(link))return invalid();
    }
    for(auto& link:transitions)if(!proof(link.evidence))return invalid();
    const auto remapNote=[&](NoteData& n){
        n.id=noteIds.at(n.id);
        for(auto* id:{&n.melodyneVowelNoteId,&n.originallySoftPreviousNoteId,&n.originallySoftNextNoteId})if(!mapId(*id))id->clear();
    };
    const auto remapOwner=[&](ClipData& owner){owner.materialSourceUsageGroupId=fresh(usageIds,owner.materialSourceUsageGroupId,"usage");
        owner.nativePitchGroupId=fresh(pitchIds,owner.nativePitchGroupId,"pitch");};
    std::vector<ClipData> placed;
    // Fresh identities so the same favourite can be placed many times; every
    // clipPartId bind is remapped to its part's fresh id.
    for (const auto& source : fragment.tracks.front().clips)
    {
        ClipData clip = source;
        clip.id = makeId("clip");
        remapOwner(clip);
        clip.startSeconds = std::max(0.0, source.startSeconds + shift);
        if (firstClipId.isEmpty()) firstClipId = clip.id;
        std::map<juce::String, juce::String> partIds;
        for (auto& part : clip.parts)
        {
            const auto fresh = makeId("part");
            partIds[part.id] = fresh;
            part.id = fresh;
            remapOwner(part);
            for (auto& note : part.notes){remapNote(note);if(note.clipPartId.isNotEmpty())note.clipPartId=fresh;}
        }
        for (auto& note : clip.notes)
        {
            remapNote(note);
            if (note.clipPartId.isNotEmpty())
            {
                const auto mapped = partIds.find(note.clipPartId);
                if(mapped==partIds.end())return invalid();note.clipPartId=mapped->second;
            }
        }
        placed.push_back(std::move(clip));
    }
    pushUndoLocked();
    for(auto& c:placed)project.tracks[targetIndex].clips.push_back(std::move(c));
    for(auto& e:edges)project.nativeConnections.push_back(std::move(e));
    for(auto& g:groups)project.nativeVirtualGroups.push_back(std::move(g));
    for(auto& link:transitions)project.logicalTransitions.push_back(std::move(link));
    sendChangeMessage();
    return firstClipId;
}

const TrackData* ProjectModel::scoreReferenceFor(const ProjectData& data,
                                                 const juce::String& tuningTrackId) const
{
    for(const auto& track:data.tracks)
        if(track.id==tuningTrackId)
        {
            if(track.referenceTrackId.isEmpty())return nullptr;
            for(const auto& candidate:data.tracks)
                if(candidate.id==track.referenceTrackId&&candidate.scoreReferenceOnly)return &candidate;
            return nullptr;
        }
    return nullptr;
}

juce::String ProjectModel::materializeScoreReferenceNote(const juce::String& referenceNoteId,
    juce::String& tuningTrackId,juce::String& error)
{
    juce::String targetId;bool changed=false;
    {
        const juce::ScopedLock guard(lock);auto staged=project;juce::String referenceId;
        for(const auto& t:staged.tracks)if(t.scoreReferenceOnly)for(const auto& c:t.clips)for(const auto& n:c.notes)
            if(n.id==referenceNoteId)referenceId=t.id;
        if(referenceId.isEmpty()){error="Unknown reference note";return {};}
        std::vector<juce::String> ids{referenceNoteId};
        if(!projectScoreReferenceTargets(staged,referenceId,ids,error)||ids.size()!=1)return {};
        targetId=ids.front();tuningTrackId=referenceId;
        bool present=false;for(const auto& t:project.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==targetId)present=true;
        if(!present){pushUndoLocked();project=std::move(staged);changed=true;}
    }
    if(changed)sendChangeMessage();return targetId;
}

juce::String ProjectModel::scoreReferenceTargetId(const TrackData& tuning, const NoteData& referenceNote)
{
    const auto prefix = "reference-linked:" + tuning.id + ":";
    if (referenceNote.id.startsWith(prefix))
    {
        const auto linkedId = referenceNote.id.substring(prefix.length());
        for (const auto& clip : tuning.clips)
            for (const auto& note : clip.notes)
                if (note.id == linkedId) return linkedId;
    }
    return "reference-target:" + tuning.id + ":" + referenceNote.id;
}

bool ProjectModel::projectScoreReferenceTargets(ProjectData& data, juce::String& trackId,
    std::vector<juce::String>& noteIds, juce::String& error)
{
    error.clear();
    TrackData* selected=nullptr;
    for(auto& t:data.tracks)if(t.id==trackId)selected=&t;
    if(!selected){error="Unknown score-reference scope";return false;}
    TrackData* reference=selected->scoreReferenceOnly?selected:nullptr;
    TrackData* tuning=selected->scoreReferenceOnly?nullptr:selected;
    if(!reference&&selected->referenceTrackId.isNotEmpty())
        for(auto& t:data.tracks)if(t.id==selected->referenceTrackId&&t.scoreReferenceOnly)reference=&t;
    if(!reference)return true; // ordinary legacy/native tuning scope
    if(!tuning)for(auto& t:data.tracks)if(t.referenceTrackId==reference->id&&!t.scoreReferenceOnly)
    {if(tuning){error="Ambiguous paired tuning layer";return false;}tuning=&t;}
    if(!tuning||!trackShowsAllNativeRegions(*tuning))
    {error="Reference score requires one editable paired native tuning layer";return false;}
    const auto requested=noteIds;
    std::set<juce::String> matched;std::vector<juce::String> mapped;
    for(const auto& source:reference->clips)for(const auto& original:source.notes)
    {
        const auto targetId = scoreReferenceTargetId(*tuning, original);
        if(!requested.empty()&&std::find(requested.begin(),requested.end(),original.id)==requested.end()
            &&std::find(requested.begin(),requested.end(),targetId)==requested.end())continue;
        if(std::find(requested.begin(),requested.end(),original.id)!=requested.end())matched.insert(original.id);
        if(std::find(requested.begin(),requested.end(),targetId)!=requested.end())matched.insert(targetId);
        bool present=false;for(const auto& c:tuning->clips)for(const auto& n:c.notes)if(n.id==targetId)present=true;
        if(!present)
        {
            const auto parentId="reference-target-clip:"+tuning->id+":"+source.id;
            ClipData* parent=nullptr;for(auto& c:tuning->clips)if(c.id==parentId)parent=&c;
            if(!parent)
            {
                ClipData c;c.id=parentId;c.startSeconds=source.startSeconds;
                c.durationSeconds=source.durationSeconds;
                tuning->clips.push_back(std::move(c));parent=&tuning->clips.back();
            }
            auto note=original;note.id=targetId;note.clipPartId.clear();
            const auto sourceOwnerId="reference-score-owner:"+targetId;
            if(!parent->parts.empty())
            {
                ClipData owner;owner.id=sourceOwnerId;owner.startSeconds=0;
                owner.durationSeconds=parent->durationSeconds;
                parent->parts.push_back(std::move(owner));note.clipPartId=sourceOwnerId;
            }
            else if(parent->sourceFile!=juce::File{})
            {
                // Earlier subset generation may have bound this whole parent.
                // Preserve it as its existing physical owner; new score targets
                // need their own source-empty owner, not that prior recording.
                auto owner=*parent;owner.id="reference-existing-owner:"+parent->id;
                owner.startSeconds=0;owner.notes.clear();
                for(auto& existing:parent->notes)existing.clipPartId=owner.id;
                parent->parts.push_back(std::move(owner));
                ClipData score;score.id=sourceOwnerId;score.durationSeconds=parent->durationSeconds;
                parent->parts.push_back(std::move(score));note.clipPartId=sourceOwnerId;
                parent->sourceFile=juce::File{};
            }
            note.materialAudioId.clear();note.materialRegionId.clear();note.materialBoundAlias.clear();
            note.nativeSourceStartSeconds=-1;note.nativeSourceEndSeconds=-1;
            parent->notes.push_back(std::move(note));
        }
        mapped.push_back(targetId);
    }
    // Explicit tuning-note scopes already present are not reference re-seeding.
    for(const auto& id:requested)if(!matched.count(id))
    {
        bool present=false;for(const auto& c:tuning->clips)for(const auto& n:c.notes)if(n.id==id)present=true;
        if(!present){error="Reference selection contains an unrelated or missing note";return false;}
        mapped.push_back(id);
    }
    trackId=tuning->id;noteIds=std::move(mapped);return true;
}

void ProjectModel::setTrackName(const juce::String& trackId,
                                const juce::String& requestedName)
{    const auto name = requestedName.trim().substring(0, 80);
    if (name.isEmpty()) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && !track.scoreReferenceOnly && track.name != name)
            {
                pushUndoLocked();
                track.name = name;
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::finishImportLocked(const ClipData& clip)
{
    // Segmentation completes an import. Unlike a source-only cache refresh it
    // creates editable score content, but it is not another user undo step.
    derivedIdentity=editIdentity=++revision;
    std::shared_ptr<const std::vector<NoteData>> notes;
    for(auto* history:{&undoHistory,&redoHistory}){
        for(auto it=history->rbegin();it!=history->rend();++it){
            if(it->clip||it->groupOnly||!it->levels.empty()||!it->trackOrder.empty())continue;
            ClipData* pending=nullptr;bool ambiguous=false;
            for(auto& t:it->data.tracks)for(auto& c:t.clips)if(c.id==clip.id){
                ambiguous|=pending!=nullptr||t.scoreReferenceOnly||t.accompaniment;pending=&c;
            }
            if(ambiguous||!pending||!pending->notes.empty()||!pending->parts.empty()||it->imports.contains(clip.id)
                ||pending->sourceFile!=clip.sourceFile||pending->materialSourceFingerprint!=clip.materialSourceFingerprint
                ||pending->sourceOffsetSeconds!=clip.sourceOffsetSeconds||pending->sourceDurationSeconds!=clip.sourceDurationSeconds
                ||pending->audioStartSeconds!=clip.audioStartSeconds||pending->audioLength()!=clip.audioLength()
                ||!std::equal(pending->sourceTimeMap.begin(),pending->sourceTimeMap.end(),clip.sourceTimeMap.begin(),clip.sourceTimeMap.end(),
                    [](const auto& a,const auto& b){return a.sourceSeconds==b.sourceSeconds&&a.targetSeconds==b.targetSeconds;}))break;
            if(!notes)notes=std::make_shared<const std::vector<NoteData>>(clip.notes);
            it->imports.emplace(clip.id,notes);
            pending->nativeSourcePitch=clip.nativeSourcePitch;pending->nativeSourcePitchComplete=clip.nativeSourcePitchComplete;
            pending->nativeSourcePitchPending=clip.nativeSourcePitchPending;
            // Never match a clean token captured before the notes arrived. Keep
            // each distinct historical edit distinct when traversing the stack.
            it->derived=derivedIdentity;
        }
    }
}

bool ProjectModel::setClipNotesIfEmpty(const juce::String& clipId,
                                       std::vector<NoteData> notes)
{
    if (notes.empty()) return false;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
        {
            for (auto& clip : track.clips)
                if (!track.scoreReferenceOnly && !track.accompaniment && clip.id == clipId && clip.notes.empty())
                {
                    // Import analysis is one operation.  More importantly,
                    // do not replace notes the user drew while it was running.
                    const auto ratio = clip.durationSeconds > 1.0e-9
                        ? clip.sourceDurationSeconds / clip.durationSeconds : 1.0;
                    const auto clock=nativeClipClock(clip);
                    // One analysis can seed several placements. A detector ID
                    // is not a globally unique editable note identity.
                    std::set<juce::String> used;
                    for(const auto& lane:project.tracks)for(const auto& parent:lane.clips){
                        for(const auto& n:parent.notes)used.insert(n.id);
                        for(const auto& part:parent.parts)for(const auto& n:part.notes)used.insert(n.id);
                    }
                    for (auto& note : notes)
                    {
                        if(note.id.isEmpty()||!used.insert(note.id).second){note.id=makeId("note");used.insert(note.id);}
                        if (trackIsDiffSinger(track)) note.utauFlagCurveEnabled = true;
                        if (note.label.trim().isEmpty()) note.label = "-";
                        note.nativeRole = note.label == "_"
                            ? NativeSegmentRole::transition : NativeSegmentRole::unknown;
                        note.nativeProvenance = note.nativeUnpitched ? "uncovered-audio" : "estimated";
                        note.nativeConfidence = 0.0f;
                        note.nativeSourceStartSeconds = clip.sourceOffsetSeconds
                            + note.startSeconds * ratio;
                        note.nativeSourceEndSeconds = note.nativeSourceStartSeconds
                            + note.durationSeconds * ratio;
                        const bool rawSinging=trackShowsAllNativeRegions(track)&&!note.nativeUnpitched
                            &&note.nativeRole==NativeSegmentRole::unknown&&note.materialAudioId.isEmpty()
                            &&note.materialRegionId.isEmpty()&&note.pronunciationKind==PronunciationKind::normal;
                        double length=note.durationSeconds,alignment=length;
                        if(rawSinging)
                        {
                            // P is relative to this segment in source seconds, not
                            // the segment end. A voiced attack can start at zero.
                            const auto begin=nativeSourceTimeAt(clock,note.startSeconds);
                            const auto end=nativeSourceTimeAt(clock,note.startSeconds+note.durationSeconds);
                            note.nativeSourceStartSeconds=clip.sourceOffsetSeconds+begin;
                            note.nativeSourceEndSeconds=clip.sourceOffsetSeconds+end;
                            length=std::max(0.,end-begin);
                            alignment=std::clamp(nativeSourceTimeAt(clock,note.startSeconds+
                                std::clamp(note.consonantSeconds,0.,note.durationSeconds))-begin,0.,length);
                        }
                        note.nativeSegments = { { "segment_1", note.label,
                            note.nativeRole, 0.0, length,
                            "estimated", 0.0f, alignment, 0.0,
                            true, 1.0 } };
                    }
                    clip.notes = std::move(notes);
                    finishImportLocked(clip);
                    changed = true;
                    break;
                }
            if (changed) break;
        }
    }
    // Acoustic import/segmentation belongs to the project. Publishing source
    // annotations/materials is a separate explicit registration operation.
    // Merely analysing an unregistered recording must never create a sidecar
    // or mutate an existing source manifest behind the user's back.
    if (changed) sendChangeMessage();
    return changed;
}

bool ProjectModel::attachSourceAnalysisLocked(const juce::File& file,const std::vector<NoteData>& sourceNotes,
                                               const juce::String& guardedFingerprint,bool exactSourceTicket)
{
    const auto reference=nativeSourcePitchReference(sourceNotes,[](double t){return t;});
    if(reference->empty())return false;
    bool changed=false;
    for(auto& track:project.tracks)if(trackShowsAllNativeRegions(track))for(auto& parent:track.clips)
    {
        std::vector<ClipData*> owners;
        if(parent.parts.empty())owners.push_back(&parent);else for(auto& p:parent.parts)owners.push_back(&p);
        for(auto* owner:owners)
        {
            if(owner->sourceFile!=file)continue;
            const bool guarded=owner->materialSourceFingerprint.isNotEmpty();
            // Registered replacements consume full-file facts ONLY via their
            // exact ticket. A late generic trim/semantic result must not claim
            // the current pending owner just because the file hash still fits.
            if(guarded&&!exactSourceTicket)continue;
            if(guarded&&(guardedFingerprint.isEmpty()||guardedFingerprint!=owner->materialSourceFingerprint))continue;
            if(guarded&&!owner->materialSourceAnalysisPending&&!owner->nativeSourcePitchPending)continue;
            auto proxy=*owner;proxy.parts.clear();proxy.notes.clear();
            const auto offset=parent.parts.empty()?0.0:owner->startSeconds;
            for(auto n:parent.notes)if(parent.parts.empty()||n.clipPartId==owner->id)
            {n.startSeconds-=offset;proxy.notes.push_back(std::move(n));}
            if(guarded&&proxy.notes.empty())continue; // never resurrect deleted source audio
            const bool pending=owner->nativeSourcePitchPending;
            if(guarded)
            {
                // The one acoustic mapper is reused, but its placeholder-pitch
                // adoption must NEVER become a source-replacement score edit.
                auto measured=proxy;
                if(backend::AnalysisService::applySourcePitch(measured,sourceNotes)==0)continue;
                proxy.nativeSourcePitch=reference;proxy.nativeSourcePitchComplete=true;
                const auto clock=nativeClipClock(proxy);
                for(auto& live:parent.notes)if(parent.parts.empty()||live.clipPartId==owner->id)
                {
                    const auto found=std::find_if(measured.notes.begin(),measured.notes.end(),[&](const auto& n){return n.id==live.id;});
                    if(found==measured.notes.end())continue;
                    const bool natural=live.nativeSourceTrendTranspose&&!hasAuthoredNativeSourceTarget(live);
                    const auto score=natural?std::vector<PitchCurveEditPoint>{}:ownPitchPoints(live); // CURRENT explicit edits win over a late analysis result
                    std::vector<double> times{0,live.durationSeconds};
                    for(const auto& p:found->contour)times.push_back(p.timeSeconds);
                    for(const auto& p:live.contour)if(p.hasManualTarget&&p.timeSeconds>0&&p.timeSeconds<live.durationSeconds)times.push_back(p.timeSeconds);
                    for(const auto& p:score)if(p.timeSeconds>0&&p.timeSeconds<live.durationSeconds)times.push_back(p.timeSeconds);
                    std::sort(times.begin(),times.end());times.erase(std::unique(times.begin(),times.end()),times.end());
                    std::vector<PitchPoint> facts;const auto centre=found->sourceMidiCenter>=0?found->sourceMidiCenter:live.midiNote;
                    for(auto t:times)
                    {
                        const auto source=owner->sourceOffsetSeconds+nativeSourceTimeAt(clock,live.startSeconds-offset+t);
                        const auto ref=nativeReferencePitchAt(proxy,source);PitchPoint p;p.timeSeconds=t;
                        p.voiced=!live.nativeUnpitched&&ref&&ref->voiced;
                        if(p.voiced){p.relativeCents=(ref->midi-centre)*100;p.withoutVibratoCents=(ref->withoutVibratoMidi-centre)*100;}
                        p.hasManualTarget=!natural;
                        if(!natural)p.manualTargetCents=(evaluatePitchCurve(score,t)-live.midiNote)*100;
                        facts.push_back(p);
                    }
                    live.contour=std::move(facts);live.sourceMidiCenter=found->sourceMidiCenter;
                    live.sourcePitchMeasured=true; // only real full-file facts reach this branch
                }
                owner->muted=owner->materialSourceResumeMuted;owner->materialSourceAnalysisPending=false;
            }
            else if(pending)
            {
                proxy.nativeSourcePitch=reference;proxy.nativeSourcePitchComplete=true;
                for(auto& n:proxy.notes)refreshNativeTrimPitch(n,proxy);
                for(auto& live:parent.notes)
                    if(const auto n=std::find_if(proxy.notes.begin(),proxy.notes.end(),[&](const auto& n){return n.id==live.id;});n!=proxy.notes.end())
                    {live.contour=n->contour;live.sourceMidiCenter=n->sourceMidiCenter;live.sourcePitchMeasured=n->sourcePitchMeasured;}
            }
            owner->nativeSourcePitch=reference;owner->nativeSourcePitchComplete=true;owner->nativeSourcePitchPending=false;
            if(owner==&parent)(void)adoptSplicePitch(parent);
            changed=true;
        }
    }
    return changed;
}

bool ProjectModel::attachSourceAnalysisStaged(const juce::File& file,const std::vector<NoteData>& notes,
    const juce::String& fingerprint,bool exact,std::uint64_t expectedDocument,bool pendingTrimOnly)
{
    // Copy only matching source parents. No live pointer survives the lock and
    // the expensive source-clock/contour mapper runs on this owned projection.
    ProjectModel staged; std::uint64_t beforeRevision=0,beforeDocument=0;
    using Key=std::tuple<juce::String,juce::String,juce::String>;
    struct State { std::shared_ptr<const void> pitch; bool complete,pending,materialPending; };
    std::map<Key,State> before;
    const auto remember=[&](const TrackData& t,const ClipData& p,const ClipData& o)
    {before[{t.id,p.id,o.id}]={o.nativeSourcePitch,o.nativeSourcePitchComplete,o.nativeSourcePitchPending,o.materialSourceAnalysisPending};};
    {
        const juce::ScopedLock guard(lock);
        if(expectedDocument&&expectedDocument!=documentSerial)return false;
        beforeRevision=revision;beforeDocument=documentSerial;
        for(const auto& t:project.tracks)if(trackShowsAllNativeRegions(t))
        {
            TrackData projection;projection.id=t.id;projection.trackType=TrackType::hachi;projection.compose=true;
            for(const auto& p:t.clips)
            {
                const auto eligible=[&](const ClipData& o){return o.sourceFile==file
                    &&(!pendingTrimOnly||((o.nativeSourcePitchPending||splicePitchMissing(o))&&!o.materialSourceAnalysisPending))
                    &&(o.materialSourceFingerprint.isEmpty()||(exact&&o.materialSourceFingerprint==fingerprint
                        &&(o.materialSourceAnalysisPending||o.nativeSourcePitchPending)));};
                if(!(p.parts.empty()?eligible(p):std::any_of(p.parts.begin(),p.parts.end(),eligible)))continue;
                projection.clips.push_back(p);
                if(p.parts.empty())remember(t,p,p);else for(const auto& o:p.parts)remember(t,p,o);
            }
            if(!projection.clips.empty())staged.project.tracks.push_back(std::move(projection));
        }
    }
    if(!staged.attachSourceAnalysisLocked(file,notes,fingerprint,exact))return false;
    // Mapping can be long. Re-prove the full source bytes immediately before
    // adoption, outside the live lock; size/mtime are only mutation guards.
    if(fingerprint.isNotEmpty())
    {
        const auto size=file.getSize();const auto modified=file.getLastModificationTime();
        if(!file.existsAsFile()||juce::SHA256(file).toHexString()!=fingerprint
            ||file.getSize()!=size||file.getLastModificationTime()!=modified)return false;
    }
    {
        const juce::ScopedLock guard(lock);
        if(revision!=beforeRevision||documentSerial!=beforeDocument)return false;
        // Analysis deliberately does not bump musical revision. Check every
        // captured owner before moving ONLY derived fields, not an old project.
        for(const auto& t:project.tracks)for(const auto& p:t.clips)
        {
            const auto unchanged=[&](const ClipData& o){const auto i=before.find({t.id,p.id,o.id});if(i==before.end())return true;
                const auto& b=i->second;return o.nativeSourcePitch==b.pitch&&o.nativeSourcePitchComplete==b.complete
                    &&o.nativeSourcePitchPending==b.pending&&o.materialSourceAnalysisPending==b.materialPending;};
            if(p.parts.empty()){if(!unchanged(p))return false;}else for(const auto& o:p.parts)if(!unchanged(o))return false;
        }
        for(auto& t:staged.project.tracks)for(auto& p:t.clips)
            for(auto& liveTrack:project.tracks)if(liveTrack.id==t.id)for(auto& liveParent:liveTrack.clips)if(liveParent.id==p.id)
            {
                const auto merge=[&](ClipData& o,ClipData& live)
                {
                    if(pendingTrimOnly&&((!live.nativeSourcePitchPending&&!splicePitchMissing(live))||live.materialSourceAnalysisPending))return;
                    const auto i=before.find({t.id,p.id,o.id});if(i==before.end()||o.nativeSourcePitch==i->second.pitch)return;
                    publishedRead.reset();
                    live.nativeSourcePitch.swap(o.nativeSourcePitch);live.nativeSourcePitchComplete=o.nativeSourcePitchComplete;
                    live.nativeSourcePitchPending=o.nativeSourcePitchPending;live.materialSourceAnalysisPending=o.materialSourceAnalysisPending;live.muted=o.muted;
                    for(auto& n:p.notes)if(p.parts.empty()||n.clipPartId==o.id)
                        for(auto& ln:liveParent.notes)if(ln.id==n.id)
                        {ln.contour.swap(n.contour);ln.sourceMidiCenter=n.sourceMidiCenter;ln.sourcePitchMeasured=n.sourcePitchMeasured;ln.midiNote=n.midiNote;}
                };
                if(p.parts.empty())merge(p,liveParent);else for(auto& o:p.parts)for(auto& live:liveParent.parts)if(live.id==o.id)merge(o,live);
            }
    }
    sendChangeMessage();return true;
}

bool ProjectModel::setNativeTrimSourceAnalysis(const juce::File& file,const std::vector<NoteData>& sourceNotes,
                                               const juce::String& expectedSourceFingerprint,std::uint64_t expectedDocument)
{
    if(sourceNotes.empty())return false;
    if(expectedSourceFingerprint.isNotEmpty()&&(!file.existsAsFile()||juce::SHA256(file).toHexString()!=expectedSourceFingerprint))return false;
    auto facts=std::make_shared<const std::vector<NoteData>>(sourceNotes);
    {
        const juce::ScopedLock guard(lock);
        if(expectedDocument&&expectedDocument!=documentSerial)return false;
        if(expectedSourceFingerprint.isNotEmpty())
        {
            trimAnalysisCache[expectedSourceFingerprint]=facts;
            if(trimAnalysisCache.size()>8){
                auto victim=trimAnalysisCache.begin();if(victim->first==expectedSourceFingerprint)++victim;
                trimAnalysisCache.erase(victim);
            }
        }
    }
    return attachSourceAnalysisStaged(file,*facts,expectedSourceFingerprint,false,expectedDocument);
}

bool ProjectModel::restorePendingTrimAnalysis(const juce::File& file,const juce::String& fingerprint,std::uint64_t document)
{
    if(fingerprint.isEmpty()||!document)return false;
    std::shared_ptr<const std::vector<NoteData>> facts;
    {
        const juce::ScopedLock guard(lock);
        if(documentSerial!=document)return false;
        const auto found=trimAnalysisCache.find(fingerprint);if(found==trimAnalysisCache.end())return false;
        facts=found->second;
    }
    // The staged mapper verifies the full file hash again before adoption.
    return attachSourceAnalysisStaged(file,*facts,fingerprint,false,document,true);
}

std::vector<ProjectModel::MaterialSourceBindingTicket> ProjectModel::pendingMaterialSourceAnalyses() const
{
    const juce::ScopedLock guard(lock);std::vector<MaterialSourceBindingTicket> result;
    for(const auto& track:project.tracks)for(const auto& parent:track.clips)
    {
        const auto add=[&](const ClipData& owner,bool root)
        {
            if(!owner.materialSourceAnalysisPending||owner.materialSourceFingerprint.isEmpty())return;
            const auto note=std::find_if(parent.notes.begin(),parent.notes.end(),[&](const auto& n){return root||n.clipPartId==owner.id;});
            if(note!=parent.notes.end())result.push_back({note->id,parent.id,owner.id,owner.sourceFile,owner.materialSourceFingerprint});
        };
        if(parent.parts.empty())add(parent,true);else for(const auto& owner:parent.parts)add(owner,false);
    }
    return result;
}

bool ProjectModel::completeMaterialSourceAnalysis(const MaterialSourceBindingTicket& ticket,
    const std::vector<NoteData>& fullFileSourceNotes,juce::String& error,std::uint64_t expectedDocument)
{
    error.clear();
    if(ticket.noteId.isEmpty()||ticket.parentClipId.isEmpty()||ticket.sourcePartId.isEmpty()||ticket.sourceFingerprint.isEmpty())
    {error="Incomplete source binding ticket";return false;}
    if(!ticket.sourceFile.existsAsFile()||juce::SHA256(ticket.sourceFile).toHexString()!=ticket.sourceFingerprint)
    {error="Source audio changed while acoustic analysis was pending; reselect the recording.";return false;}
    for(const auto& n:fullFileSourceNotes)
    {
        if(!std::isfinite(n.startSeconds)||!std::isfinite(n.durationSeconds)||n.durationSeconds<=0||!std::isfinite(n.midiNote)||!std::isfinite(n.sourceMidiCenter))
        {error="Invalid acoustic source analysis";return false;}
        double previous=-std::numeric_limits<double>::infinity();
        for(const auto& p:n.contour)
        {
            if(!std::isfinite(p.timeSeconds)||p.timeSeconds<previous||!std::isfinite(p.relativeCents)||!std::isfinite(p.withoutVibratoCents))
            {error="Invalid acoustic source contour";return false;}
            previous=p.timeSeconds;
        }
    }
    std::shared_ptr<const std::vector<NoteData>> facts;
    if(!fullFileSourceNotes.empty())facts=std::make_shared<const std::vector<NoteData>>(fullFileSourceNotes);
    {
        const juce::ScopedLock guard(lock);
        if(expectedDocument&&expectedDocument!=documentSerial){error="The analysis belongs to another project document";return false;}
        if(facts)
        {
            materialSourceAnalysisCache[ticket.sourceFingerprint]=facts;
            if(materialSourceAnalysisCache.size()>8){
                auto victim=materialSourceAnalysisCache.begin();if(victim->first==ticket.sourceFingerprint)++victim;
                materialSourceAnalysisCache.erase(victim);
            }
        }
        else if(const auto cached=materialSourceAnalysisCache.find(ticket.sourceFingerprint);cached!=materialSourceAnalysisCache.end())facts=cached->second;
    }
    if(!facts){error="Full-file source analysis is required (cache miss); reschedule the pending ticket.";return false;}
    // File facts may warm the cache, but never restore an old score/owner.
    return attachSourceAnalysisStaged(ticket.sourceFile,*facts,ticket.sourceFingerprint,true,expectedDocument);
}

std::size_t ProjectModel::markNativeUnpitchedRegions(const juce::String& clipId)
{
    std::size_t added = 0;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks) if (trackShowsAllNativeRegions(track))
            for (auto& clip : track.clips) if (clip.id == clipId)
            {
                auto updated = clip;
                if (clip.parts.empty()) added = appendNativeUnpitchedRegions(updated);
                else for (auto part : expandedClipParts(clip))
                {
                    const auto before = part.notes;
                    added += appendNativeUnpitchedRegions(part);
                    for (auto note : part.notes)
                        if (std::none_of(before.begin(), before.end(), [&](const auto& n) { return n.id == note.id; }))
                        {
                            note.startSeconds += part.startSeconds - clip.startSeconds;
                            note.clipPartId = part.id.substring(clip.id.length() + 1);
                            updated.notes.push_back(std::move(note));
                        }
                }
                if (added) { pushUndoLocked(); clip = std::move(updated); }
                break;
            }
    }
    if (added) sendChangeMessage();
    return added;
}

bool ProjectModel::setClipAudioAnalysis(const juce::String& clipId,
                                        std::vector<NoteData> notes,
                                        const ClipData& importedClip,std::uint64_t expectedDocument)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        if(expectedDocument&&expectedDocument!=documentSerial)return false;
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
            {
                if (clip.id != clipId || track.scoreReferenceOnly || track.accompaniment || !clip.parts.empty()) continue;
                const auto& imported = importedClip.id.isEmpty() ? clip : importedClip;
                if (clip.sourceFile != imported.sourceFile||imported.id!=clipId||clip.materialSourceAnalysisPending)continue;
                const auto native = !trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track);
                if (imported.notes.empty())
                {
                    // Analysis cannot replace notes drawn while it was pending.
                    if (!clip.notes.empty()) return false;
                    if (!native) return setClipNotesIfEmpty(clipId, std::move(notes));
                    publishedRead.reset();
                    clip.nativeSourcePitch=nativeSourcePitchReference(notes,[](double t){return t;});
                    clip.nativeSourcePitchComplete=true;
                    const auto audio = nativeAudioPreviewClip(clip);
                    const auto map = nativeSourceTimeMap(audio);
                    const auto sourceEnd = audio.sourceOffsetSeconds + audio.sourceDurationSeconds;
                    auto mapped = clip;
                    for (auto note : notes)
                    {
                        const auto first = std::max(audio.sourceOffsetSeconds, note.startSeconds);
                        const auto last = std::min(sourceEnd, note.startSeconds + note.durationSeconds);
                        if (last - first < 0.001) continue;
                        const auto targetStart = nativeTargetTimeAt(map, first - audio.sourceOffsetSeconds);
                        const auto targetEnd = nativeTargetTimeAt(map, last - audio.sourceOffsetSeconds);
                        const auto attackEnd = nativeTargetTimeAt(map, juce::jlimit(0.0,
                            audio.sourceDurationSeconds, note.startSeconds + note.consonantSeconds
                                - audio.sourceOffsetSeconds));
                        const auto sourceAttack = std::max(0.0,
                            std::min(last, note.startSeconds + note.consonantSeconds) - first);
                        note.startSeconds = clip.audioStartSeconds + targetStart;
                        note.durationSeconds = std::max(0.001, targetEnd - targetStart);
                        note.consonantSeconds = juce::jlimit(0.0, note.durationSeconds, attackEnd - targetStart);
                        if (note.consonantSeconds > 1.0e-9)
                            note.attackSpeed = juce::jlimit(0.05f, 20.0f,
                                static_cast<float>(sourceAttack / note.consonantSeconds));
                        note.contour.clear();
                        mapped.notes.push_back(std::move(note));
                    }
                    appendNativeUnpitchedRegions(mapped);
                    backend::AnalysisService::applySourcePitch(mapped, notes);
                    for (auto& note : mapped.notes)
                    {
                        note.midiNote = note.sourceMidiCenter;
                        // Acoustic breath evidence describes the original
                        // recording; it is not a request to add more breath.
                        note.breath = 0.0f;
                    }
                    return setClipNotesIfEmpty(clipId, std::move(mapped.notes));
                }
                if (!native) return false;
                if (clip.spliceImported)
                {
                    // A splice block is one sample. Give it the pitch, never
                    // the phrase segmentation or extra unpitched regions.
                    const auto reference=nativeSourcePitchReference(notes,[](double t){return t;});
                    if(reference->empty())return false;
                    publishedRead.reset();clip.nativeSourcePitch=reference;clip.nativeSourcePitchComplete=true;clip.nativeSourcePitchPending=false;
                    (void)adoptSplicePitch(clip);changed=true;break;
                }
                auto measured = clip;
                std::erase_if(measured.notes, [&](const auto& note)
                {
                    return std::none_of(imported.notes.begin(), imported.notes.end(),
                        [&](const auto& original) { return original.id == note.id; });
                });
                if (backend::AnalysisService::applySourcePitch(measured, notes) == 0) return false;
                publishedRead.reset();
                clip.nativeSourcePitch=measured.nativeSourcePitch;
                clip.nativeSourcePitchComplete=measured.nativeSourcePitchComplete;
                for (auto& note : clip.notes)
                    if (const auto found = std::find_if(measured.notes.begin(), measured.notes.end(),
                        [&](const auto& measuredNote) { return measuredNote.id == note.id; });
                        found != measured.notes.end())
                    {
                        note.sourceMidiCenter = found->sourceMidiCenter;
                        note.sourcePitchMeasured = found->sourcePitchMeasured;
                        note.midiNote = found->midiNote;
                        note.contour = std::move(found->contour);
                    }
                // Do not refill gaps in a clip already changed by the user.
                if (clip.startSeconds == imported.startSeconds && clip.durationSeconds == imported.durationSeconds
                    && clip.sourceOffsetSeconds == imported.sourceOffsetSeconds
                    && clip.sourceDurationSeconds == imported.sourceDurationSeconds
                    && clip.notes.size() == imported.notes.size())
                    appendNativeUnpitchedRegions(clip);
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
    return changed;
}

bool ProjectModel::writeMidiFile(const ProjectData& data, const juce::File& file,
                                 juce::String& error, const juce::String& trackId,
                                 bool includeMuted)
{
    error.clear();
    if (trackId.isNotEmpty() && std::none_of(data.tracks.begin(), data.tracks.end(),
        [&](const auto& track) { return track.id == trackId; }))
    {
        error = "unknown MIDI export track: " + trackId;
        return false;
    }
    // Ticks, because that is what a MIDI file counts in and what keeps the
    // song on its beats wherever it is opened.  480 to the quarter is what a
    // UST counts in as well, so a note written as a whole number of ticks
    // there comes back out as one here.
    constexpr auto ticksPerQuarter = 480;
    const auto tickOf = [&data](double seconds)
    {
        // Tick zero is the project's first beat.  Anything before it -- a
        // note dragged ahead of the timeline's origin -- has nowhere to go in
        // a MIDI file, which starts where it starts.
        return juce::jmax(0, juce::roundToInt(
            data.quarterPositionForSeconds(seconds) * ticksPerQuarter));
    };

    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(ticksPerQuarter);

    // The conductor track: what the song is called, how fast it goes and how
    // it is counted.  Its own track, as a type 1 file wants it.
    juce::MidiMessageSequence conductor;
    conductor.addEvent(juce::MidiMessage::textMetaEvent(3, data.name), 0.0);
    conductor.addEvent(juce::MidiMessage::timeSignatureMetaEvent(
        juce::jmax(1, data.numerator), juce::jmax(1, data.denominator)), 0.0);
    const auto tempoEvent = [](double bpm)
    {
        return juce::MidiMessage::tempoMetaEvent(juce::roundToInt(
            60.0e6 / juce::jlimit(20.0, 400.0, bpm)));
    };
    // The speed, and every change of it, at one event per tick: a change
    // written at the very start is the song's speed rather than a second
    // answer beside it -- which is what a UST whose first note carries a
    // tempo of its own leaves behind.  Readers that take the first of two
    // would play the whole song at a speed nothing is sung at.
    std::vector<std::pair<double, double>> speeds { { 0.0, data.bpm } };
    for (const auto& change : data.tempoChanges)
        speeds.emplace_back(juce::jmax(0.0, change.quarterPosition) * ticksPerQuarter,
                            change.bpm);
    std::stable_sort(speeds.begin(), speeds.end(),
                     [](const auto& left, const auto& right)
                     { return left.first < right.first; });
    for (std::size_t index = 0; index < speeds.size(); ++index)
    {
        if (index + 1 < speeds.size()
            && std::abs(speeds[index + 1].first - speeds[index].first) < 1.0e-9)
            continue;
        conductor.addEvent(tempoEvent(speeds[index].second), speeds[index].first);
    }
    conductor.updateMatchedPairs();
    midi.addTrack(conductor);

    auto notesWritten = 0;
    for (const auto& track : data.tracks)
    {
        if ((trackId.isNotEmpty() && track.id != trackId) || (!includeMuted && track.muted)) continue;
        struct Written
        {
            int start = 0, end = 0, number = 0, velocity = 100;
            juce::String lyric;
        };
        std::vector<Written> notes;
        for (const auto& clip : track.clips)
        {
            if (!includeMuted && clip.muted) continue;
            for (const auto& note : clip.notes)
            {
                if (note.nativeUnpitched || backend::isRestLyric(note.label)) continue;
                Written written;
                written.start = tickOf(clip.startSeconds + note.startSeconds);
                written.end = juce::jmax(written.start + 1,
                    tickOf(clip.startSeconds + note.startSeconds + note.durationSeconds));
                written.number = juce::jlimit(0, 127, juce::roundToInt(note.midiNote));
                // A note's loudness here is a multiplier of its own level and
                // is 1 almost everywhere; velocity 100 is what a UST calls
                // that, so the two agree about what "as written" means.
                written.velocity = juce::jlimit(1, 127,
                    juce::roundToInt(note.gain * 100.0f));
                written.lyric = note.label.trim();
                notes.push_back(std::move(written));
            }
        }
        if (notes.empty()) continue;
        std::stable_sort(notes.begin(), notes.end(),
                         [](const Written& left, const Written& right)
                         {
                             if (left.start != right.start) return left.start < right.start;
                             return left.number < right.number;
                         });
        // Two notes of the same pitch that overlap are one note-off short of
        // each other: whichever off arrives first ends both, and the second
        // hangs to the end of the song.  The earlier one gives way.
        for (std::size_t index = 0; index + 1 < notes.size(); ++index)
            for (auto later = index + 1; later < notes.size(); ++later)
            {
                if (notes[later].start >= notes[index].end) break;
                if (notes[later].number != notes[index].number) continue;
                notes[index].end = juce::jmax(notes[index].start + 1, notes[later].start);
                break;
            }

        juce::MidiMessageSequence sequence;
        sequence.addEvent(juce::MidiMessage::textMetaEvent(3, track.name), 0.0);
        for (const auto& note : notes)
        {
            // The lyric sits with the note it is sung on, which is where every
            // reader of a singing MIDI looks for it.
            if (note.lyric.isNotEmpty())
                sequence.addEvent(juce::MidiMessage::textMetaEvent(5, note.lyric),
                                  note.start);
            sequence.addEvent(juce::MidiMessage::noteOn(1, note.number,
                static_cast<juce::uint8>(note.velocity)), note.start);
            sequence.addEvent(juce::MidiMessage::noteOff(1, note.number), note.end);
            ++notesWritten;
        }
        sequence.updateMatchedPairs();
        midi.addTrack(sequence);
    }

    if (notesWritten == 0)
    {
        error = trackId.isEmpty() ? "this project has no exportable notes (muted notes may be excluded)"
                                  : "the selected track has no exportable notes (muted notes may be excluded)";
        return false;
    }
    juce::TemporaryFile temporary(file);
    {
        // Written beside the target and moved into place, so a write that
        // fails partway leaves the file that was there untouched.
        std::unique_ptr<juce::FileOutputStream> stream(
            temporary.getFile().createOutputStream());
        if (stream == nullptr || !midi.writeTo(*stream))
        {
            error = "could not write the MIDI file: " + file.getFullPathName();
            return false;
        }
    }
    if (!temporary.overwriteTargetFileWithTemporary())
    {
        error = "could not write the MIDI file: " + file.getFullPathName();
        return false;
    }
    return true;
}

namespace
{
// Labels are indexed by sequence event, not by a guessed lyric/note ordering.
std::vector<juce::String> midiNoteLabels(const juce::MidiMessageSequence& sequence,
                                         juce::String* trackName = nullptr);
}

bool ProjectModel::addMidiFile(const juce::File& file, juce::String& error)
{
    auto input = file.createInputStream();
    if (input == nullptr)
    {
        error = "Could not open MIDI file: " + file.getFullPathName();
        return false;
    }
    juce::MidiFile midi;
    if (!midi.readFrom(*input))
    {
        error = "Invalid MIDI file: " + file.getFullPathName();
        return false;
    }
    std::optional<double> importedBpm;
    for (int trackIndex = 0; trackIndex < midi.getNumTracks() && !importedBpm; ++trackIndex)
        if (const auto* sequence = midi.getTrack(trackIndex))
            for (int eventIndex = 0; eventIndex < sequence->getNumEvents(); ++eventIndex)
                if (const auto* event = sequence->getEventPointer(eventIndex);
                    event != nullptr && event->message.isTempoMetaEvent())
                {
                    const auto secondsPerQuarter = event->message.getTempoSecondsPerQuarterNote();
                    if (secondsPerQuarter > 1.0e-9)
                        importedBpm = 60.0 / secondsPerQuarter;
                    break;
                }
    midi.convertTimestampTicksToSeconds();
    std::vector<TrackData> importedTracks;
    for (int trackIndex = 0; trackIndex < midi.getNumTracks(); ++trackIndex)
    {
        const auto* sequence = midi.getTrack(trackIndex);
        if (sequence == nullptr) continue;
        juce::MidiMessageSequence matched(*sequence);
        matched.updateMatchedPairs();
        const auto labels = midiNoteLabels(matched);
        TrackData track; configureNewTrackType(track, TrackType::utau);
        track.id = makeId("track");
        track.name = file.getFileNameWithoutExtension()
            + (midi.getNumTracks() > 1 ? " " + juce::String(trackIndex + 1) : juce::String());
        track.compose = true;
        ClipData clip;
        clip.id = makeId("clip");
        clip.sourceFile = file;
        clip.startSeconds = 0.0;
        for (int eventIndex = 0; eventIndex < matched.getNumEvents(); ++eventIndex)
        {
            const auto* event = matched.getEventPointer(eventIndex);
            if (event == nullptr || !event->message.isNoteOn()) continue;
            const auto offIndex = matched.getIndexOfMatchingKeyUp(eventIndex);
            const auto start = std::max(0.0, event->message.getTimeStamp());
            const auto end = offIndex >= 0
                ? std::max(start + 0.01, matched.getEventTime(offIndex)) : start + 0.25;
            NoteData note;
            note.id = makeId("note");
            note.label = labels[static_cast<std::size_t>(eventIndex)];
            note.startSeconds = start;
            note.durationSeconds = end - start;
            note.consonantSeconds = 0.0;
            note.midiNote = static_cast<float>(event->message.getNoteNumber());
            note.sourceMidiCenter = note.midiNote;
            note.contour.push_back({ 0.0, 0.0f, 0.0f, true });
            note.contour.push_back({ note.durationSeconds, 0.0f, 0.0f, true });
            clip.durationSeconds = std::max(clip.durationSeconds, end);
            clip.notes.push_back(std::move(note));
        }
        if (clip.notes.empty()) continue;
        clip.sourceDurationSeconds = clip.durationSeconds;
        track.clips.push_back(std::move(clip));
        importedTracks.push_back(std::move(track));
    }
    if (importedTracks.empty())
    {
        error = "MIDI file contains no notes: " + file.getFullPathName();
        return false;
    }
    {
        const juce::ScopedLock guard(lock);
        pushUndoLocked();
        if (project.tracks.empty() && importedBpm)
            project.bpm = juce::jlimit(20.0, 400.0, *importedBpm);
        for (auto& track : importedTracks) project.tracks.push_back(std::move(track));
        if (project.name == "Untitled") project.name = file.getFileNameWithoutExtension();
    }
    sendChangeMessage();
    return true;
}

namespace
{
// A MIDI file as one-track import reads it.
//
// Positions are in quarter notes, the file's own musical time, so the notes
// can be put on the project's beats whatever its tempo.  A file timed in SMPTE
// frames has no beats: its positions are seconds, and say so.
struct MidiPart
{
    int index = 0;
    juce::String name;
    std::vector<NoteData> notes;   // start and duration in quarters, or seconds
};
struct MidiSong
{
    std::vector<MidiPart> parts;   // the tracks with notes, in file order
    std::optional<double> bpm;
    std::vector<TempoChange> tempoChanges;
    std::optional<std::pair<int, int>> meter;
    bool inSeconds = false;
};

juce::MemoryBlock metaEventBytes(const juce::MidiMessage& message)
{
    return juce::MemoryBlock(message.getMetaEventData(),
                             static_cast<size_t>(juce::jmax(0, message.getMetaEventLength())));
}

// A track's name and its lyrics, read in one encoding.  A MIDI file says
// nothing about how its text is written: a Japanese one is usually Shift-JIS,
// a Chinese one GBK, a newer one UTF-8.  Read together they are read the way
// a UST is -- valid UTF-8 as UTF-8, otherwise the reading with the most kana --
// and one lyric cannot come out in a different encoding from the next.
juce::StringArray decodeMidiTexts(const std::vector<juce::MemoryBlock>& texts)
{
    const auto clean = [](const juce::MemoryBlock& bytes)
    {
        juce::MemoryBlock kept;
        const auto* data = static_cast<const char*>(bytes.getData());
        for (size_t index = 0; index < bytes.getSize(); ++index)
            if (data[index] != '\n' && data[index] != '\r' && data[index] != 0)
                kept.append(data + index, 1);
        return kept;
    };
    juce::MemoryBlock joined;
    for (size_t index = 0; index < texts.size(); ++index)
    {
        if (index > 0) joined.append("\n", 1);
        const auto kept = clean(texts[index]);
        joined.append(kept.getData(), kept.getSize());
    }
    juce::String encoding;
    auto lines = juce::StringArray::fromTokens(backend::UstImporter::decode(joined, encoding),
                                               "\n", "");
    // No multi-byte encoding this can meet puts a line feed inside a
    // character, so the lines come back one for one; should they not, each is
    // read on its own rather than handed to the wrong note.
    if (lines.size() != static_cast<int>(texts.size()))
    {
        lines.clear();
        for (const auto& text : texts)
            lines.add(backend::UstImporter::decode(clean(text), encoding));
    }
    for (auto& line : lines) line = line.trim();
    return lines;
}

std::vector<juce::String> midiNoteLabels(const juce::MidiMessageSequence& sequence,
                                         juce::String* trackName)
{
    struct Onset
    {
        int noteCount = 0;
        int lyricCount = 0;
        std::size_t textIndex = 0;
    };
    std::map<double, Onset> onsets;
    std::vector<juce::MemoryBlock> texts(1); // name and all actual Lyric (0x05) events
    auto named = false;
    for (int index = 0; index < sequence.getNumEvents(); ++index)
    {
        const auto& message = sequence.getEventPointer(index)->message;
        if (message.isTrackNameEvent() && !named)
        {
            texts.front() = metaEventBytes(message);
            named = true;
        }
        if (message.isNoteOn()) ++onsets[message.getTimeStamp()].noteCount;
        // Use the explicit meta type: ordinary Text (0x01) is not a lyric.
        // Keep the shared legacy-encoding decoder instead of assuming UTF-8.
        if (message.isMetaEvent() && message.getMetaEventType() == 0x05)
        {
            auto& onset = onsets[message.getTimeStamp()];
            ++onset.lyricCount;
            onset.textIndex = texts.size();
            texts.push_back(metaEventBytes(message));
        }
    }
    const auto decoded = decodeMidiTexts(texts);
    if (trackName != nullptr) *trackName = decoded[0];
    std::vector<juce::String> labels(static_cast<std::size_t>(sequence.getNumEvents()), "-");
    for (int index = 0; index < sequence.getNumEvents(); ++index)
    {
        const auto& message = sequence.getEventPointer(index)->message;
        if (!message.isNoteOn()) continue;
        const auto& onset = onsets.at(message.getTimeStamp());
        // Exact same-track onset only. A chord or competing lyric events has
        // no explicit note identity: never assign one arbitrarily, even if equal.
        if (onset.noteCount != 1 || onset.lyricCount != 1) continue;
        const auto& text = decoded[static_cast<int>(onset.textIndex)];
        if (text.isNotEmpty()) labels[static_cast<std::size_t>(index)] = text;
    }
    return labels;
}

std::optional<MidiSong> readMidiSong(const juce::File& file, juce::String& error)
{
    auto input = file.createInputStream();
    if (input == nullptr)
    {
        error = "Could not open MIDI file: " + file.getFullPathName();
        return std::nullopt;
    }
    juce::MidiFile midi;
    if (!midi.readFrom(*input))
    {
        error = "Invalid MIDI file: " + file.getFullPathName();
        return std::nullopt;
    }
    MidiSong song;
    const auto ticksPerQuarter = static_cast<double>(midi.getTimeFormat());
    song.inSeconds = ticksPerQuarter <= 0.0;
    if (song.inSeconds) midi.convertTimestampTicksToSeconds();
    const auto positionOf = [&song, ticksPerQuarter](double stamp)
    {
        return juce::jmax(0.0, song.inSeconds ? stamp : stamp / ticksPerQuarter);
    };

    // The tempo map, from whichever tracks carry it: a type 1 file keeps it in
    // its conductor track, a type 0 file beside the notes.
    std::vector<std::pair<double, double>> speeds;
    for (int trackIndex = 0; trackIndex < midi.getNumTracks(); ++trackIndex)
        if (const auto* sequence = midi.getTrack(trackIndex))
            for (int eventIndex = 0; eventIndex < sequence->getNumEvents(); ++eventIndex)
            {
                const auto& message = sequence->getEventPointer(eventIndex)->message;
                if (message.isTempoMetaEvent() && message.getTempoSecondsPerQuarterNote() > 1.0e-9)
                    speeds.emplace_back(positionOf(message.getTimeStamp()),
                                        juce::jlimit(20.0, 400.0,
                                                     60.0 / message.getTempoSecondsPerQuarterNote()));
                else if (message.isTimeSignatureMetaEvent() && !song.meter)
                {
                    int numerator = 4, denominator = 4;
                    message.getTimeSignatureInfo(numerator, denominator);
                    song.meter = std::make_pair(numerator, denominator);
                }
            }
    std::stable_sort(speeds.begin(), speeds.end(),
                     [](const auto& left, const auto& right) { return left.first < right.first; });
    if (!song.inSeconds && !speeds.empty())
    {
        // Until the first change a MIDI file runs at 120.  Of two changes at
        // one place the later is the one that holds.
        song.bpm = speeds.front().first <= 1.0e-9 ? speeds.front().second : 120.0;
        for (std::size_t index = 0; index < speeds.size(); ++index)
        {
            if (index + 1 < speeds.size() && speeds[index + 1].first - speeds[index].first < 1.0e-9)
                continue;
            if (speeds[index].first <= 1.0e-9) song.bpm = speeds[index].second;
            else song.tempoChanges.push_back({ speeds[index].first, speeds[index].second });
        }
    }

    for (int trackIndex = 0; trackIndex < midi.getNumTracks(); ++trackIndex)
    {
        const auto* sequence = midi.getTrack(trackIndex);
        if (sequence == nullptr) continue;
        juce::MidiMessageSequence matched(*sequence);
        matched.updateMatchedPairs();
        MidiPart part;
        part.index = trackIndex;
        const auto labels = midiNoteLabels(matched, &part.name);
        for (int eventIndex = 0; eventIndex < matched.getNumEvents(); ++eventIndex)
        {
            const auto& message = matched.getEventPointer(eventIndex)->message;
            if (!message.isNoteOn()) continue;
            const auto offIndex = matched.getIndexOfMatchingKeyUp(eventIndex);
            const auto start = positionOf(message.getTimeStamp());
            const auto shortest = song.inSeconds ? 0.01 : 1.0 / 64.0;
            const auto end = offIndex >= 0
                ? juce::jmax(start + shortest, positionOf(matched.getEventTime(offIndex)))
                : start + (song.inSeconds ? 0.25 : 0.5);
            NoteData note;
            note.startSeconds = start;
            note.durationSeconds = end - start;
            note.consonantSeconds = 0.0;
            note.midiNote = static_cast<float>(message.getNoteNumber());
            note.sourceMidiCenter = note.midiNote;
            note.label = labels[static_cast<std::size_t>(eventIndex)];
            part.notes.push_back(std::move(note));
        }
        if (part.notes.empty()) continue;
        song.parts.push_back(std::move(part));
    }
    if (song.parts.empty())
    {
        error = "MIDI file contains no notes: " + file.getFullPathName();
        return std::nullopt;
    }
    return song;
}
}

std::vector<ProjectModel::MidiTrackChoice> ProjectModel::midiTrackChoices(const juce::File& file,
                                                                          juce::String& error)
{
    std::vector<MidiTrackChoice> choices;
    if (const auto song = readMidiSong(file, error))
        for (const auto& part : song->parts)
            choices.push_back({ part.index, part.name, static_cast<int>(part.notes.size()) });
    return choices;
}

juce::String ProjectModel::addMidiTrack(const juce::File& file, int trackIndex,
                                        juce::String& error)
{
    auto song = readMidiSong(file, error);
    if (!song) return {};
    const auto part = std::find_if(song->parts.begin(), song->parts.end(),
                                   [trackIndex](const MidiPart& each) { return each.index == trackIndex; });
    if (part == song->parts.end())
    {
        error = "MIDI track " + juce::String(trackIndex + 1) + " has no notes: "
            + file.getFullPathName();
        return {};
    }

    TrackData track; configureNewTrackType(track, TrackType::utau);
    track.id = makeId("track");
    track.name = part->name.isNotEmpty() ? part->name
        : file.getFileNameWithoutExtension()
              + (song->parts.size() > 1 ? " " + juce::String(trackIndex + 1) : juce::String());
    track.name = track.name.substring(0, 80);
    track.compose = true;
    ClipData clip;
    clip.id = makeId("clip");
    clip.sourceFile = file;
    clip.startSeconds = 0.0;
    clip.notes = std::move(part->notes);

    const auto id = track.id;
    {
        const juce::ScopedLock guard(lock);
        pushUndoLocked();
        // Adopt the song tempo only when no existing score can disagree.
        if (project.tracks.empty() && !song->inSeconds)
        {
            if (song->bpm) project.bpm = *song->bpm;
            project.tempoChanges = song->tempoChanges;
            if (song->meter)
            {
                project.numerator = juce::jlimit(1, 32, song->meter->first);
                const auto denominator = song->meter->second;
                project.denominator = denominator == 2 || denominator == 8 || denominator == 16
                    ? denominator : 4;
            }
        }
        for (auto& note : clip.notes)
        {
            note.id = makeId("note");
            if (!song->inSeconds)
            {
                const auto startQuarters = note.startSeconds;
                const auto endQuarters = startQuarters + note.durationSeconds;
                note.startSeconds = project.secondsForQuarterPosition(startQuarters);
                note.durationSeconds = std::max(0.01,
                    project.secondsForQuarterPosition(endQuarters) - note.startSeconds);
            }
            note.contour.push_back({ 0.0, 0.0f, 0.0f, true });
            note.contour.push_back({ note.durationSeconds, 0.0f, 0.0f, true });
            clip.durationSeconds = std::max(clip.durationSeconds,
                                            note.startSeconds + note.durationSeconds);
        }
        std::stable_sort(clip.notes.begin(), clip.notes.end(),
            [](const auto& left, const auto& right) { return left.startSeconds < right.startSeconds; });
        clip.sourceDurationSeconds = clip.durationSeconds;
        track.clips.push_back(std::move(clip));
        project.tracks.push_back(std::move(track));
        if (project.name == "Untitled") project.name = file.getFileNameWithoutExtension();
    }
    sendChangeMessage();
    return id;
}

namespace
{
// A UST mode-2 pitch bend as this editor's pitch handles.
//
// Every pitch in a UST bend is in tenths of a semitone and is measured from
// the note's own NoteNum, so a note at 63 whose bend starts at -20 starts two
// semitones down, at 61 -- which is how a portamento out of the preceding
// note is written.  Times are milliseconds: PBS gives the first point's
// offset from the note's start (normally negative, so the bend begins inside
// the note before), and PBW gives the gap to each point after it.
//
// PBY is one short of PBW on purpose: the last point is the note's own pitch.
//
// PBM names the shape of each segment, and is indexed by the segment rather
// than the point -- entry i shapes the run from point i to point i+1, which is
// this editor's "shape of the incoming segment" on point i+1.
// A UST amplitude envelope as this editor's envelope handles.
//
// UTAU measures the shape from the beginning of the rendered output, which
// starts one preutterance before the note; this editor measures from the note
// itself, so time zero here is one preutterance later and the opening ramp
// sits at negative times.  That is the same convention envelopeForNoteAsItIs
// re-anchors at render time, and it is what keeps p1 lined up with the
// crossfade into the previous note.
//
// Volumes are percentages of the note's own level.  Zero is silence, and the
// renderer treats anything at or below -60 dB as silent, so that is the floor
// rather than an infinity.
void applyUstEnvelope(NoteData& note, const backend::UstNote& source,
                      double preutteranceSeconds)
{
    if (!source.hasEnvelope) return;
    const auto gainDb = [](double percent)
    {
        if (percent <= 0.01) return -60.0f;
        return juce::jlimit(-60.0f, 12.0f,
                            static_cast<float>(20.0 * std::log10(percent / 100.0)));
    };
    const auto fromStart = [preutteranceSeconds](double milliseconds)
    {
        return -preutteranceSeconds + milliseconds / 1000.0;
    };
    const auto fromEnd = [&note](double milliseconds)
    {
        return note.durationSeconds - milliseconds / 1000.0;
    };

    std::vector<AmplitudeEnvelopePoint> points;
    points.push_back({ fromStart(0.0), -60.0f });
    points.push_back({ fromStart(source.envelopeP1), gainDb(source.envelopeV1) });
    points.push_back({ fromStart(source.envelopeP1 + source.envelopeP2),
                       gainDb(source.envelopeV2) });
    if (source.hasMiddlePoint)
        points.push_back({ fromStart(source.envelopeP1 + source.envelopeP2
                                     + source.envelopeP5),
                           gainDb(source.envelopeV5) });
    points.push_back({ fromEnd(source.envelopeP3 + source.envelopeP4),
                       gainDb(source.envelopeV3) });
    points.push_back({ fromEnd(source.envelopeP3), gainDb(source.envelopeV4) });
    points.push_back({ fromEnd(0.0), -60.0f });

    // A short note can leave the opening ramp and the closing one overlapping,
    // and an envelope whose times run backwards is not one this editor can
    // draw or the renderer can read.  Push each point up to the one before it
    // rather than dropping any: the shape stays, squeezed.
    for (std::size_t index = 1; index < points.size(); ++index)
        points[index].timeSeconds = std::max(points[index].timeSeconds,
                                             points[index - 1].timeSeconds);
    for(auto& point:points)point.linearToNext=true;
    note.amplitudeEnvelope = std::move(points);
}

void applyUstPitchBend(NoteData& note, const backend::UstNote& source)
{
    if (!source.hasPitchBend) return;
    const auto pitchAt = [&note](double tenths)
    {
        return note.midiNote + static_cast<float>(tenths) * 0.1f;
    };
    const auto shapeFor = [&source](int segment)
    {
        const auto name = segment < source.shapes.size()
            ? source.shapes[segment] : juce::String();
        if (name == "s") return PitchCurveShape::linear;
        // UTAU's R rises fast and flattens; its J waits and then rises.
        if (name == "r") return PitchCurveShape::easeOut;
        if (name == "j") return PitchCurveShape::easeIn;
        // An empty entry is UTAU's default S-curve.
        return PitchCurveShape::smooth;
    };

    std::vector<PitchCurveEditPoint> points;
    points.reserve(source.widthsMs.size() + 1);
    auto time = source.pitchStartMs / 1000.0;
    points.push_back({ time, pitchAt(source.pitchStartTenths) });
    for (std::size_t index = 0; index < source.widthsMs.size(); ++index)
    {
        time += source.widthsMs[index] / 1000.0;
        const auto tenths = index < source.pitchTenths.size()
            ? source.pitchTenths[index] : 0.0;
        PitchCurveEditPoint point { time, pitchAt(tenths) };
        point.shape = shapeFor(static_cast<int>(index));
        points.push_back(point);
    }
    // A bend with one point says nothing the note's own pitch does not.
    if (points.size() < 2) return;
    // The author's own bend, kept separately as offsets from the score pitch.
    // It is the baseline the render limiter must preserve: the limiter then
    // trims only the expression a chosen recording adds on top of it, and a
    // later transpose cannot rewrite what is being limited. Captured HERE, at
    // import, because that is the only moment the author curve certainly exists;
    // material preparation clears the editable curve and replaces it with a
    // measured target.
    note.nativeAuthorPitchBaseline.clear();
    note.nativeAuthorPitchBaseline.reserve(points.size());
    for (const auto& point : points)
        note.nativeAuthorPitchBaseline.push_back(
            {point.timeSeconds, point.targetMidi - note.midiNote, point.shape});
    note.pitchControlPoints = std::move(points);
}
}

bool ProjectModel::addUstFile(const juce::File& file, juce::String& error,
                              juce::StringArray& warnings, UstImportMode mode,
                              juce::String* importedTrackId, int encoding,TrackType destinationType)
{
    const auto parsed = backend::UstImporter::read(file, error, warnings, encoding);
    if (!parsed) return false;

    struct PartView{juce::String name,voiceDirectory,globalFlags;const std::vector<backend::UstNote>* notes;
        double volumeDb=0,panPercent=0;bool muted=false,solo=false;std::optional<double> defaultVelocity;};
    std::vector<PartView> parts;
    if(!parsed->orderedTracks.empty())
        for(const auto& part:parsed->orderedTracks)parts.push_back({part.name,part.voiceDirectory,part.globalFlags,&part.notes,
            part.volumeDb,part.panPercent,part.muted,part.solo,part.defaultVelocity});
    else
    {
        parts.push_back({parsed->name,parsed->voiceDirectory,parsed->globalFlags,&parsed->notes});
        for(const auto& part:parsed->additionalTracks)parts.push_back({part.name,part.voiceDirectory,part.globalFlags,&part.notes});
    }
    struct PreparedPart{TrackData track;ClipData clip;std::vector<const backend::UstNote*> sources;const std::vector<backend::UstNote>* sourceNotes;double quarters;};
    std::vector<PreparedPart> prepared;std::vector<TempoChange> tempoChanges;
    for(const auto& tempo:parsed->tempoChanges)
    {
        if(!std::isfinite(tempo.quarterPosition)||tempo.quarterPosition<0||!std::isfinite(tempo.bpm)||tempo.bpm<20||tempo.bpm>400)
        {error="The score tempo map is outside the supported 20..400 BPM range.";return false;}
        tempoChanges.push_back({tempo.quarterPosition,tempo.bpm});
    }
    if(parsed->sourceFormat=="ustx"&&(!std::isfinite(parsed->tempo)||parsed->tempo<20||parsed->tempo>400))
    {error="The score tempo is outside the supported 20..400 BPM range.";return false;}
    if(parsed->sourceFormat=="ustx"&&(parsed->numerator<1||parsed->numerator>32
        ||(parsed->denominator!=2&&parsed->denominator!=4&&parsed->denominator!=8&&parsed->denominator!=16)))
    {error="The score meter cannot be represented by this project; no notes were imported.";return false;}
    std::stable_sort(tempoChanges.begin(),tempoChanges.end(),[](const auto& x,const auto& y){return x.quarterPosition<y.quarterPosition;});
    for(std::size_t partIndex=0;partIndex<parts.size();++partIndex)
    {
    const auto& part=parts[partIndex];
    // UST/USTX carry their own OTO timing. Keep the existing classic UTAU import choice.
    TrackData track; configureNewTrackType(track, destinationType, UtauMode::classic);
    track.id = makeId("track");
    track.name = part.name.isNotEmpty() ? part.name
                                           : file.getFileNameWithoutExtension();
    track.compose = true;
    // Destination family is an explicit import choice, defaulting to Hachi.
    // Musical/UST metadata below is retained independently of that choice.
    track.utauGlobalFlags = part.globalFlags;
    track.volume=static_cast<float>(std::pow(10.0,part.volumeDb/20.0));
    track.pan=static_cast<float>(part.panPercent/100.0);
    // OpenUtau's effective Muted is !Solo && Mute; retain the exact source
    // flags in the archived USTX while applying its audible native equivalent.
    track.muted=part.muted&&!part.solo;track.solo=part.solo;
    track.ustxDefaultConsonantVelocity=part.defaultVelocity;
    if(part.defaultVelocity)track.utauConsonantVelocity=int(std::lround(*part.defaultVelocity));
    track.ustSourceDocument=parsed->sourceText; track.ustSourceEncoding=parsed->sourceEncoding; track.ustSourceBom=parsed->sourceBom; track.ustSourceBytes=parsed->sourceBytes;

    ClipData clip;
    clip.id = makeId("clip");
    clip.sourceFile = file;
    clip.startSeconds = 0.0;

    // A UST places its notes by accumulating lengths in ticks, so the timeline
    // is built in musical time and turned into seconds through the project's
    // own tempo map afterwards.  Summing seconds as we went would drift the
    // moment a note carried a tempo change.
    std::vector<const backend::UstNote*> sources;
    auto quarters = 0.0;
    auto tempo = parsed->tempo;
    for (const auto& source : *part.notes)
    {
        const auto position=source.positionQuarterNotes.value_or(quarters);
        if(!std::isfinite(position)||position<0){error="Score positions must be finite and nonnegative.";return false;}
        if (partIndex==0 && parsed->tempoChanges.empty() && source.tempo && *source.tempo > 0.0 && *source.tempo != tempo)
        {
            tempo = *source.tempo;
            tempoChanges.push_back({ position, juce::jlimit(20.0, 400.0, tempo) });
        }
        const auto length = source.durationQuarterNotes.value_or(backend::UstImporter::quarterNotes(source.lengthTicks));
        if(!std::isfinite(length)||(source.durationQuarterNotes&&length<=0)){error="Invalid score duration.";return false;}
        // A rest becomes a gap rather than a silent note, which is the shape
        // the rest of this editor already works in.
        if (source.isRest() || length <= 0.0)
        {
            quarters = std::max(quarters,position+length);
            continue;
        }
        NoteData note;
        note.id = makeId("note");
        note.label = source.lyric.trim();
        note.nativeRole = note.label == "_" || note.label.containsChar('_')
            ? NativeSegmentRole::transition
            : note.label == "-" ? NativeSegmentRole::unknown
            : NativeSegmentRole::vowel;
            note.nativeProvenance = "utau";
            note.nativeConfidence = note.nativeRole == NativeSegmentRole::unknown ? 0.0f : 1.0f;
        note.midiNote = static_cast<float>(source.noteNum);
        note.sourceMidiCenter = note.midiNote;
        note.utauFlags = source.flags;
        note.ustSourceSection=source.sourceSection; note.ustSourceSectionIndex=source.sourceSectionIndex;
        note.utauModulationPercent=source.modulation.value_or(0);
        note.utauStpSeconds=source.stpMs.value_or(0)/1000.0;
        // A UST states every note's pitch, bend or no bend.  Without one the
        // note is on its own pitch throughout, and nothing of the editor's is
        // laid over either.
        note.utauAutoPitchTransition = false;
        if(destinationType==TrackType::diffSinger)note.utauFlagCurveEnabled=true;
        // The vibrato as the file writes it; the editor's own vibrato is the
        // same seven numbers, so they are carried across as they stand.
        if (source.mode2 && source.hasVibrato)
        {
            note.vibratoEnabled = true;
            note.vibratoLengthPercent = juce::jlimit(0.0, 100.0, source.vibratoLengthPercent);
            note.vibratoCycleMs = std::max(1.0, source.vibratoCycleMs);
            note.vibratoDepthCents = source.vibratoDepthCents;
            note.vibratoFadeInPercent = juce::jlimit(0.0, 100.0, source.vibratoFadeInPercent);
            note.vibratoFadeOutPercent = juce::jlimit(0.0, 100.0, source.vibratoFadeOutPercent);
            note.vibratoPhasePercent = juce::jlimit(-100.0, 100.0, source.vibratoPhasePercent);
            note.vibratoOffsetPercent = juce::jlimit(-100.0, 100.0, source.vibratoOffsetPercent);
        }
        if (source.velocity&&!source.velocityInherited) note.utauConsonantVelocity = *source.velocity;
        note.importedConsonantVelocity=source.velocityExact;
        note.importedConsonantVelocityAmbiguous=source.velocityAmbiguous;
        // UST intensity is a percentage; this editor keeps gain as a
        // multiplier and the renderer turns it back into a percentage.
        if (source.intensity)
            note.gain = juce::jlimit(0.0f, 2.0f,
                                     static_cast<float>(*source.intensity) / 100.0f);
        // An absent PreUtterance means "whatever the oto says", which is not
        // the same as an override of zero, so only a written value overrides.
        if (source.preutteranceMs)
        {
            note.utauPreutteranceOverrideEnabled = true;
            note.utauPreutteranceSeconds = *source.preutteranceMs / 1000.0;
        }
        if (source.overlapMs)
        {
            note.utauOverlapOverrideEnabled = true;
            note.utauOverlapSeconds = *source.overlapMs / 1000.0;
        }
        // Musical position for now; converted below, once the tempo map is in.
        note.startSeconds = position;
        note.durationSeconds = length;
        quarters = std::max(quarters,position+length);
        clip.notes.push_back(std::move(note));
        sources.push_back(&source);
    }

    if(clip.notes.empty()&&parsed->orderedTracks.empty()){warnings.add("Empty/rest-only voice track omitted: "+part.name);continue;}
    prepared.push_back({std::move(track),std::move(clip),std::move(sources),part.notes,quarters});
    }
    if(prepared.empty()){error="The score contains no sounding notes: "+file.getFullPathName();return false;}
    const auto firstSounding=std::find_if(prepared.begin(),prepared.end(),[](const auto& p){return !p.clip.notes.empty();});
    const auto newTrackId=firstSounding==prepared.end()?prepared.front().track.id:firstSounding->track.id;
    // Resolve one timing context before workers start. Track-local preparation
    // can then run concurrently without touching the live model or its lock.
    ProjectData timing;
    std::uint64_t expectedRevision, expectedDocument;
    bool useImportedTiming = false;
    {
        const juce::ScopedLock guard(lock);
        expectedRevision = revision;
        expectedDocument = documentSerial;
        useImportedTiming = mode == UstImportMode::replaceProject || project.tracks.empty();
        if (mode != UstImportMode::replaceProject) timing.beatOriginSeconds = project.beatOriginSeconds;
        if (!useImportedTiming)
        {
            timing.bpm = project.bpm;
            timing.tempoChanges = project.tempoChanges;
            timing.numerator = project.numerator;
            timing.denominator = project.denominator;
        }
    }
    if (useImportedTiming)
    {
        timing.bpm = juce::jlimit(20.0, 400.0, parsed->tempo);
        timing.tempoChanges = tempoChanges;
        timing.numerator = juce::jlimit(1, 32, parsed->numerator);
        timing.denominator = parsed->denominator == 2 || parsed->denominator == 8 || parsed->denominator == 16
            ? parsed->denominator : 4;
    }
    else if (!tempoChanges.empty()) warnings.add("tempo changes ignored: the project already has tracks");

    const auto prepareTrack = [&](PreparedPart& part)
    {
        auto& track = part.track;
        auto& clip = part.clip;
        const auto& sources = part.sources;
        if (clip.notes.empty()) return;
        for (std::size_t index = 0; index < clip.notes.size(); ++index)
        {
            auto& note = clip.notes[index];
            const auto startQuarters = note.startSeconds;
            const auto endQuarters = startQuarters + note.durationSeconds;
            note.startSeconds = timing.secondsForQuarterPosition(startQuarters);
            const auto seconds=timing.secondsForQuarterPosition(endQuarters)-note.startSeconds;
            note.durationSeconds = sources[index]->durationQuarterNotes ? seconds : std::max(0.01,seconds);
            note.consonantSeconds = 0.0;
            note.nativeSegments = { { "segment_1", note.label.isEmpty() ? "-" : note.label,
                note.nativeRole, 0.0, note.durationSeconds, "utau",
                note.nativeConfidence, note.durationSeconds, note.utauOverlapSeconds,
                note.nativeRole != NativeSegmentRole::consonant, 1.0 } };
            note.contour.push_back({ 0.0, 0.0f, 0.0f, true });
            note.contour.push_back({ note.durationSeconds, 0.0f, 0.0f, true });
            if(parsed->mode2)applyUstPitchBend(note, *sources[index]);
            else backend::ustexchange::applyMode1(note,*sources[index],timing.tempoAtSeconds(note.startSeconds),sources[index]>part.sourceNotes->data()?sources[index]-1:nullptr);
            // The envelope is drawn against the preutterance the UST named.
            // Where it named none the oto's own is not known here -- no
            // voicebank has been chosen yet -- so the shape is anchored at the
            // note and envelopeForNoteAsItIs moves it, ramps intact, once the
            // real preutterance is known at render time.
            applyUstEnvelope(note, *sources[index],
                             note.utauPreutteranceOverrideEnabled
                                 ? note.utauPreutteranceSeconds : 0.0);
            note.ustBaseline=juce::JSON::toString(backend::ustexchange::noteState(note,timing,clip.startSeconds,parsed->mode2),true);
        }
        clip.durationSeconds=timing.secondsForQuarterPosition(part.quarters);
        for(const auto& note:clip.notes)clip.durationSeconds=std::max(clip.durationSeconds,note.startSeconds+note.durationSeconds);
        clip.sourceDurationSeconds = clip.durationSeconds;
        track.clips.push_back(std::move(clip));
        ProjectData originalTempoProject;originalTempoProject.bpm=parsed->tempo;originalTempoProject.tempoChanges=tempoChanges;
        track.ustBaseline=juce::JSON::toString(backend::ustexchange::trackState(track,timing,&originalTempoProject),true);
    };
    const auto availableCores = std::thread::hardware_concurrency();
    const auto workerCount = std::min({prepared.size(), std::size_t(4),
        availableCores > 1 ? std::size_t(availableCores - 1) : std::size_t(1)});
    try
    {
        std::atomic_size_t nextTrack{0};
        const auto prepareTracks = [&]
        {
            for (;;)
            {
                const auto index = nextTrack.fetch_add(1, std::memory_order_relaxed);
                if (index >= prepared.size()) return;
                prepareTrack(prepared[index]);
            }
        };
        std::vector<std::future<void>> workers;
        for (std::size_t i = 1; i < workerCount; ++i)
            workers.push_back(std::async(std::launch::async, prepareTracks));
        prepareTracks();
        for (auto& worker : workers) worker.get();
    }
    catch (const std::exception& failure)
    {
        error = juce::String("Unable to prepare score tracks: ") + failure.what();
        return false;
    }
    {
        const juce::ScopedLock guard(lock);
        if (revision != expectedRevision || documentSerial != expectedDocument)
        {
            error = "The project changed while the score was being prepared. Import the score again.";
            return false;
        }
        pushUndoLocked();
        if (mode == UstImportMode::replaceProject)
        {
            const auto visible = project.assetManagerVisible;
            const auto browser=project.materialBrowserState,session=project.materialBrowserSessionId;
            const auto staging=project.recoveredTtsStagingId;
            project = ProjectData{};
            project.recoveredTtsStagingId=staging;
            project.materialBrowserState=browser;project.materialBrowserSessionId=session;
            project.assetManagerVisible = visible;
        }
        if (useImportedTiming)
        {
            project.bpm = timing.bpm;
            project.tempoChanges = std::move(timing.tempoChanges);
            project.numerator = timing.numerator;
            project.denominator = timing.denominator;
        }
        for (auto& part : prepared) project.tracks.push_back(std::move(part.track));
        const auto& scoreName=parsed->sourceFormat=="ustx"?parsed->ustxProjectName:parsed->name;
        if (project.name == "Untitled" && scoreName.isNotEmpty()) project.name = scoreName;
    }
    if(importedTrackId)*importedTrackId=newTrackId;
    for(const auto& part:parts)if(part.voiceDirectory.isNotEmpty())warnings.add("This score asks for voicebank \""+part.voiceDirectory+"\"; configure it explicitly for the chosen track type.");
    sendChangeMessage();return true;
}

bool ProjectModel::exportUst(const juce::File& file,const juce::String& trackId,juce::String& error,juce::StringArray& warnings,int encoding) const
{
    if(file.hasFileExtension("ustx")){
        error=juce::String::fromUTF8("仅支持导出单轨 UST，不能用 UST 覆盖 USTX。请另存为 .ust。");return false;
    }
    auto data=snapshot();
    for(auto& track:data.tracks)if(track.id==trackId){
        // An archived USTX document is YAML/JSON, not a patchable UST template.
        const bool ustx=std::any_of(track.clips.begin(),track.clips.end(),[](const auto& c){
            return c.sourceFile.hasFileExtension("ustx")||std::any_of(c.notes.begin(),c.notes.end(),[](const auto& n){
                return n.ustSourceSection.startsWith("voice_parts[");});
        });
        if(!ustx)break;
        track.ustSourceDocument.clear();track.ustSourceBytes.clear();track.ustSourceEncoding.clear();track.ustBaseline.clear();
        for(auto& clip:track.clips)for(auto& note:clip.notes){
            note.ustSourceSection.clear();note.ustSourceSectionIndex=-1;note.ustBaseline.clear();
            // UST has no USTX track descriptor. Materialise only the effective
            // integer used by its renderer, leaving the original fractions in HJPX.
            if(note.utauConsonantVelocity==inheritedUtauConsonantVelocity)
                note.utauConsonantVelocity=track.utauConsonantVelocity;
        }
        warnings.addIfNotAlreadyThere(juce::String::fromUTF8("USTX → UST：仅转换当前单轨可表示的内容；原始 USTX 和扩展字段保留在工程中。"));
        break;
    }
    return backend::ustexchange::write(data,trackId,file,error,warnings,encoding);
}

void ProjectModel::setTempo(double bpm, int numerator, int denominator)
{
    {
        const juce::ScopedLock guard(lock);
        pushUndoLocked();
        project.bpm = juce::jlimit(20.0, 400.0, bpm);
        project.numerator = juce::jlimit(1, 32, numerator);
        project.denominator = denominator == 2 || denominator == 8 || denominator == 16
            ? denominator : 4;
    }
    sendChangeMessage();
}

void ProjectModel::setTempoChange(double quarterPosition, double bpm, bool synchronizeNotes)
{
    const auto position = std::max(0.0, quarterPosition);
    const auto tempo = juce::jlimit(20.0, 400.0, bpm);
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        const auto before = project;
        auto existing = std::find_if(project.tempoChanges.begin(),
            project.tempoChanges.end(), [&](const auto& change)
            {
                return std::abs(change.quarterPosition - position) < 1.0e-7;
            });
        if (position <= 1.0e-7)
        {
            if (std::abs(project.bpm - tempo) < 1.0e-7) return;
        }
        else if (existing != project.tempoChanges.end()
                 && std::abs(existing->bpm - tempo) < 1.0e-7)
            return;

        pushUndoLocked();
        if (position <= 1.0e-7)
            project.bpm = tempo;
        else if (existing != project.tempoChanges.end())
            existing->bpm = tempo;
        else
            project.tempoChanges.push_back({ position, tempo });
        std::stable_sort(project.tempoChanges.begin(), project.tempoChanges.end(),
            [](const auto& left, const auto& right)
            {
                return left.quarterPosition < right.quarterPosition;
            });

        const auto remapTime = [&](double oldSeconds)
        {
            return project.secondsForQuarterPosition(
                before.quarterPositionForSeconds(oldSeconds));
        };
        for (std::size_t trackIndex = 0; trackIndex < project.tracks.size(); ++trackIndex)
        {
            auto& track = project.tracks[trackIndex];
            if (!synchronizeNotes || !track.compose || trackIndex >= before.tracks.size()) continue;
            const auto& oldTrack = before.tracks[trackIndex];
            for (std::size_t clipIndex = 0;
                 clipIndex < track.clips.size() && clipIndex < oldTrack.clips.size();
                 ++clipIndex)
            {
                auto& clip = track.clips[clipIndex];
                const auto& oldClip = oldTrack.clips[clipIndex];
                const auto oldClipStart = oldClip.startSeconds;
                const auto oldClipEnd = oldClipStart + oldClip.durationSeconds;
                const auto newClipStart = remapTime(oldClipStart);
                const auto newClipEnd = remapTime(oldClipEnd);
                clip.startSeconds = newClipStart;
                clip.durationSeconds = std::max(0.01, newClipEnd - newClipStart);

                const auto remapClipOffset = [&](double oldOffset)
                {
                    return remapTime(oldClipStart + oldOffset) - newClipStart;
                };
                for (auto& point : clip.sourceTimeMap)
                    point.targetSeconds = remapClipOffset(point.targetSeconds);
                for (auto& point : clip.nativeTrimClock)
                    point.targetSeconds = remapClipOffset(point.targetSeconds);
                const auto oldAudioStart = oldClipStart + oldClip.audioStartSeconds;
                const auto oldAudioEnd = oldAudioStart + oldClip.audioLength();
                const auto newAudioStart = remapTime(oldAudioStart);
                const auto newAudioEnd = remapTime(oldAudioEnd);
                if (oldClip.audioDurationSeconds >= 0.0)
                {
                    clip.audioStartSeconds = newAudioStart - newClipStart;
                    clip.audioDurationSeconds = std::max(0.0, newAudioEnd - newAudioStart);
                }
                clip.fadeInSeconds = juce::jlimit(0.0, clip.audioLength(),
                    remapTime(oldAudioStart + oldClip.fadeInSeconds) - newAudioStart);
                clip.fadeOutSeconds = juce::jlimit(0.0, clip.audioLength(),
                    newAudioEnd - remapTime(oldAudioEnd - oldClip.fadeOutSeconds));

                for(auto& part:clip.parts)
                {
                    const auto oldStart=oldClipStart+part.startSeconds;
                    const auto oldEnd=oldStart+part.durationSeconds;
                    const auto newStart=remapTime(oldStart);
                    const auto audioStart=oldStart+part.audioStartSeconds;
                    const auto audioEnd=audioStart+part.audioLength();
                    part.audioDurationSeconds=remapTime(audioEnd)-remapTime(audioStart);
                    part.audioStartSeconds=remapTime(audioStart)-newStart;
                    part.fadeInSeconds=remapTime(audioStart+part.fadeInSeconds)-remapTime(audioStart);
                    part.fadeOutSeconds=remapTime(audioEnd)-remapTime(audioEnd-part.fadeOutSeconds);
                    for(auto& point:part.sourceTimeMap)point.targetSeconds=remapTime(oldStart+point.targetSeconds)-newStart;
                    for(auto& point:part.nativeTrimClock)point.targetSeconds=remapTime(oldStart+point.targetSeconds)-newStart;
                    part.startSeconds=newStart-newClipStart;part.durationSeconds=remapTime(oldEnd)-newStart;
                }

                for (std::size_t noteIndex = 0;
                     noteIndex < clip.notes.size() && noteIndex < oldClip.notes.size();
                     ++noteIndex)
                {
                    auto& note = clip.notes[noteIndex];
                    const auto& oldNote = oldClip.notes[noteIndex];
                    const auto oldNoteStart = oldClipStart + oldNote.startSeconds;
                    const auto oldNoteEnd = oldNoteStart + oldNote.durationSeconds;
                    const auto newNoteStart = remapTime(oldNoteStart);
                    const auto newNoteEnd = remapTime(oldNoteEnd);
                    note.startSeconds = newNoteStart - newClipStart;
                    note.durationSeconds = std::max(0.001,
                                                    newNoteEnd - newNoteStart);
                    note.consonantSeconds = juce::jlimit(0.0, note.durationSeconds,
                        remapTime(oldNoteStart + oldNote.consonantSeconds)
                            - newNoteStart);
                    for (std::size_t index = 0;
                         index < note.contour.size() && index < oldNote.contour.size(); ++index)
                        note.contour[index].timeSeconds = remapTime(oldNoteStart
                            + oldNote.contour[index].timeSeconds) - newNoteStart;
                    for (std::size_t index = 0;
                         index < note.pitchControlPoints.size()
                            && index < oldNote.pitchControlPoints.size(); ++index)
                        note.pitchControlPoints[index].timeSeconds = remapTime(oldNoteStart
                            + oldNote.pitchControlPoints[index].timeSeconds) - newNoteStart;
                    for (std::size_t index = 0;
                         index < note.diffSingerPitchReference.size()
                            && index < oldNote.diffSingerPitchReference.size(); ++index)
                        note.diffSingerPitchReference[index].timeSeconds = remapTime(oldNoteStart
                            + oldNote.diffSingerPitchReference[index].timeSeconds) - newNoteStart;
                    for (std::size_t index = 0;
                         index < note.diffSingerPitchOffset.size()
                            && index < oldNote.diffSingerPitchOffset.size(); ++index)
                        note.diffSingerPitchOffset[index].timeSeconds = remapTime(oldNoteStart
                            + oldNote.diffSingerPitchOffset[index].timeSeconds) - newNoteStart;
                    mapDiffSingerParameterTimes(note,[&](double time){return remapTime(oldNoteStart+time)-newNoteStart;});
                    for (std::size_t index = 0;
                         index < note.amplitudeEnvelope.size()
                            && index < oldNote.amplitudeEnvelope.size(); ++index)
                        note.amplitudeEnvelope[index].timeSeconds = remapTime(oldNoteStart
                            + oldNote.amplitudeEnvelope[index].timeSeconds) - newNoteStart;
                    for (std::size_t index = 0;
                         index < note.sibilantMarkers.size()
                            && index < oldNote.sibilantMarkers.size(); ++index)
                        note.sibilantMarkers[index] = remapTime(oldNoteStart
                            + oldNote.sibilantMarkers[index]) - newNoteStart;
                    clip.durationSeconds = std::max(clip.durationSeconds,
                        note.startSeconds + note.durationSeconds);
                }
            }
        }
        changed = true;
    }
    if (changed) sendChangeMessage();
}

juce::String ProjectModel::canonicalStateFingerprint(const ProjectData& input)
{
    const auto fpTrace=projectCodecTraceEnabled();
    const auto traceTotalBegin=fpTrace?projectCodecTraceNow():0.;
    ProjectModel serializer;const auto traceCopyBegin=fpTrace?projectCodecTraceNow():0.;
    // HACHI_FP_VIEW=0 restores the historical whole-state copy into a temporary
    // ProjectModel. The default reads the caller's immutable snapshot directly
    // through the codec view: identical serialised bytes, one less full copy of
    // every clip and note, and no second copy inside toValueTree().
    if(projectCodecViewEnabled())serializer.codecStateView=&input;
    else serializer.project=input;
    serializer.clipStartsRelativeToTrackAnchor=projectCodecTrackAnchorEnabled();
    const auto traceTreeBegin=fpTrace?projectCodecTraceNow():0.;
    const auto tree=serializer.toValueTree(juce::File{},true);
    const auto traceWriteBegin=fpTrace?projectCodecTraceNow():0.;
    juce::MemoryOutputStream bytes;tree.writeToStream(bytes);
    const auto traceShaBegin=fpTrace?projectCodecTraceNow():0.;
    auto digest=juce::SHA256(bytes.getData(),bytes.getDataSize()).toHexString();
    if(fpTrace)
        projectCodecTraceLine("fingerprint "+projectCodecShape(input)
            +" assign_ms="+juce::String(traceTreeBegin-traceCopyBegin,3)
            +" tree_ms="+juce::String(traceWriteBegin-traceTreeBegin,3)
            +" write_ms="+juce::String(traceShaBegin-traceWriteBegin,3)
            +" sha_ms="+juce::String(projectCodecTraceNow()-traceShaBegin,3)
            +" bytes="+juce::String(static_cast<juce::int64>(bytes.getDataSize()))
            +" total_ms="+juce::String(projectCodecTraceNow()-traceTotalBegin,3)
            +" tree_children="+juce::String(tree.getNumChildren())
            +" view="+juce::String(projectCodecViewEnabled()?1:0)
            +" clip_anchor="+juce::String(projectCodecTrackAnchorEnabled()?1:0)
            +" sha256="+digest);
    return digest;
}

juce::int64 ProjectModel::contentFingerprint() const
{
    juce::MemoryOutputStream stream;
    toValueTree(juce::File(), false).writeToStream(stream);
    // Hash the raw bytes.  A serialised ValueTree is binary and full of zero
    // bytes, so reading it back as a string would stop at the first one and
    // leave almost the whole project out of the digest.
    const auto* bytes = static_cast<const juce::uint8*>(stream.getData());
    auto hash = 1469598103934665603ull;
    for (std::size_t index = 0; index < stream.getDataSize(); ++index)
    {
        hash ^= bytes[index];
        hash *= 1099511628211ull;
    }
    return static_cast<juce::int64>(hash);
}

void ProjectModel::setGridDivision(const juce::String& division)
{
    {
        const juce::ScopedLock guard(lock);
        pushUndoLocked();
        project.gridDivision = division;
    }
    sendChangeMessage();
}

void ProjectModel::setNoteEditDivision(int division)
{
    const auto value = juce::jlimit(2, 128, division);
    {
        const juce::ScopedLock guard(lock);
        if (project.noteEditDivision == value) return;
        pushUndoLocked();
        project.noteEditDivision = value;
    }
    sendChangeMessage();
}

void ProjectModel::setBaseScale(const juce::String& scale)
{
    {
        const juce::ScopedLock guard(lock);
        pushUndoLocked();
        project.baseScale = scale;
    }
    sendChangeMessage();
}

void ProjectModel::setTrackCompose(const juce::String& trackId, bool enabled)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && !track.scoreReferenceOnly && !track.accompaniment && track.compose != enabled)
            {
                pushUndoLocked(); track.compose = enabled; changed = true; break;
            }
    }
    if (changed) sendChangeMessage();
}

bool ProjectModel::onlyTrackMixSince(std::uint64_t document,std::uint64_t since) const
{
    const juce::ScopedLock guard(lock);
    return documentSerial==document&&mixEnd==revision&&since>=mixStart&&since<revision;
}

void ProjectModel::saveMixLocked(const TrackData& track)
{
    if(suppressNestedUndo)return;
    HistoryState state{{},editIdentity,derivedIdentity};
    state.mix=HistoryState::Mix{track.id,track.volume,track.pan,track.muted,track.solo};
    if(mixEnd!=revision)mixStart=revision;
    recordHistoryLocked(std::move(state));mixEnd=revision;
}

bool ProjectModel::applyTrackMix(const juce::String& trackId,std::uint64_t expectedRevision,
    std::optional<bool> muted,std::optional<bool> solo,std::optional<float> volume,std::optional<float> pan)
{
    if((volume&&!std::isfinite(*volume))||(pan&&!std::isfinite(*pan)))return false;
    {
        const juce::ScopedLock guard(lock);
        if(revision!=expectedRevision)return false;
        auto t=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& item){return item.id==trackId;});
        if(t==project.tracks.end()||t->scoreReferenceOnly)return false;
        const auto v=std::clamp(volume.value_or(t->volume),0.f,2.f),p=std::clamp(pan.value_or(t->pan),-1.f,1.f);
        const auto m=muted.value_or(t->muted),s=solo.value_or(t->solo);
        if(t->muted==m&&t->solo==s&&t->volume==v&&t->pan==p)return true;
        saveMixLocked(*t);t->muted=m;t->solo=s;t->volume=v;t->pan=p;
    }
    sendChangeMessage();return true;
}

void ProjectModel::setTrackMuted(const juce::String& trackId, bool muted)
{
    {
        const juce::ScopedLock guard(lock);
        const auto found = std::find_if(project.tracks.begin(), project.tracks.end(),
            [&](const auto& track) { return track.id == trackId; });
        const auto value = muted;
        if (found == project.tracks.end() || found->scoreReferenceOnly || found->muted == value) return;
        saveMixLocked(*found);
        found->muted = value;
    }
    sendChangeMessage();
}

void ProjectModel::setTrackSolo(const juce::String& trackId, bool solo)
{
    {
        const juce::ScopedLock guard(lock);
        const auto found = std::find_if(project.tracks.begin(), project.tracks.end(),
            [&](const auto& track) { return track.id == trackId; });
        const auto value = solo;
        if (found == project.tracks.end() || found->scoreReferenceOnly || found->solo == value) return;
        saveMixLocked(*found);
        found->solo = value;
    }
    sendChangeMessage();
}

void ProjectModel::setTrackVolume(const juce::String& trackId, float volume)
{
    if(!std::isfinite(volume))return;
    {
        const juce::ScopedLock guard(lock);
        const auto found = std::find_if(project.tracks.begin(), project.tracks.end(),
            [&](const auto& track) { return track.id == trackId; });
        const auto value = juce::jlimit(0.0f, 2.0f, volume);
        if (found == project.tracks.end() || found->scoreReferenceOnly || found->volume == value) return;
        saveMixLocked(*found);
        found->volume = value;
    }
    sendChangeMessage();
}

void ProjectModel::setClipGainEnvelope(const juce::String& clipId, std::vector<GainEnvelopePoint> points)
{
    points = normaliseTrackGainEnvelope(std::move(points));
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks) for (auto& clip : track.clips)
            if (!track.scoreReferenceOnly && clip.id == clipId)
            {
                if (sameTrackGainEnvelope(clip.gainEnvelope, points)) return;
                if(!saveClipFieldLocked(track,clip,ClipDelta::envelope))return;
                clip.gainEnvelope = std::move(points);
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackPan(const juce::String& trackId, float pan)
{
    if(!std::isfinite(pan))return;
    {
        const juce::ScopedLock guard(lock);
        const auto found = std::find_if(project.tracks.begin(), project.tracks.end(),
            [&](const auto& track) { return track.id == trackId; });
        const auto value = juce::jlimit(-1.0f, 1.0f, pan);
        if (found == project.tracks.end() || found->scoreReferenceOnly || found->pan == value) return;
        saveMixLocked(*found);
        found->pan = value;
    }
    sendChangeMessage();
}

void ProjectModel::setTrackSmoothOverlaps(const juce::String& trackId, bool enabled)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && track.smoothOverlaps != enabled)
            {
                pushUndoLocked();
                track.smoothOverlaps = enabled;
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackNormalizeVolume(const juce::String& trackId, bool enabled)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && track.normalizeVolume != enabled)
            {
                pushUndoLocked();
                track.normalizeVolume = enabled;
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackNsfSmoothPitchTransitions(const juce::String& trackId, bool enabled)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && track.nsfSmoothPitchTransitions != enabled)
            {
                pushUndoLocked();
                track.nsfSmoothPitchTransitions = enabled;
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackNsfNoiseProtection(const juce::String& trackId, bool enabled)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && track.nsfNoiseProtection != enabled)
            {
                pushUndoLocked();
                track.nsfNoiseProtection = enabled;
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackNsfHnsepEnabled(const juce::String& trackId, bool enabled)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && track.nsfHnsepEnabled != enabled)
            {
                pushUndoLocked();
                track.nsfHnsepEnabled = enabled;
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackVoicebankDirectory(const juce::String& trackId,
                                               const juce::File& directory)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && !track.accompaniment && track.voicebankDirectory != directory)
            {
                pushUndoLocked();
                if(!track.trackType)track.trackType=effectiveTrackType(track);
                track.voicebankDirectory = directory;
                // Bank contents are configuration, not a track-type conversion.
                // Selecting/moving a dsconfig file must not reinterpret music.
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackUtauConsonantVelocity(const juce::String& trackId,
                                                  int velocity)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && (track.utauConsonantVelocity != velocity
                ||(track.ustxDefaultConsonantVelocity&&*track.ustxDefaultConsonantVelocity!=velocity)))
            {
                pushUndoLocked();
                if(track.ustxDefaultConsonantVelocity){
                    track.ustxDefaultConsonantVelocity=velocity;
                    for(auto& clip:track.clips)for(auto& note:clip.notes)
                        if(note.utauConsonantVelocity==inheritedUtauConsonantVelocity&&!note.importedConsonantVelocityAmbiguous
                            &&(note.importedConsonantVelocity||clip.sourceFile.hasFileExtension("ustx")))
                            note.importedConsonantVelocity=velocity;
                }
                track.utauConsonantVelocity = velocity;
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackPianoPreview(const juce::String& id,bool enabled)
{
    const juce::ScopedLock guard(lock);
    for(auto& track:project.tracks)if(track.id==id&&track.compose&&!track.accompaniment&&!track.scoreReferenceOnly
        &&trackUsesVoicebankSynthesis(track)&&!trackIsDiffSinger(track)&&track.utauPianoPreview!=enabled){
        pushUndoLocked();track.utauPianoPreview=enabled;sendChangeMessage();return;
    }
}

void ProjectModel::setTrackUtauGlobalFlags(const juce::String& trackId,
                                            const juce::String& flags)
{
    const auto normalized = flags.trim();
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && track.utauGlobalFlags != normalized)
            {
                pushUndoLocked();
                track.utauGlobalFlags = normalized;
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackChineseCvvc(const juce::String& trackId, bool enabled)
{
    bool changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && track.chineseCvvc != enabled)
            {
                pushUndoLocked();
                track.chineseCvvc = enabled;
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackCvvcCurveCrossfade(const juce::String& trackId, bool curved)
{
    bool changed=false;
    {
        const juce::ScopedLock guard(lock);
        for(auto& track:project.tracks)if(track.id==trackId&&track.cvvcCurveCrossfade!=curved)
        {pushUndoLocked();track.cvvcCurveCrossfade=curved;changed=true;break;}
    }
    if(changed)sendChangeMessage();
}

void initialiseMld5RenderPolicy(TrackData& track)
{
    if(track.mld5RenderPolicyInitialized)return;
    if(track.pitchAlgorithm!=PitchAlgorithm::mld5&&track.pitchAlgorithm!=PitchAlgorithm::mld3
        &&track.pitchAlgorithm!=PitchAlgorithm::mld3Smooth)return;
    track.renderOrder=RenderOrder::stretchSpliceThenPitch;
    track.mergeContiguousSource=false;
    track.mld5RenderPolicyInitialized=true;
}

void ProjectModel::setPitchAlgorithm(PitchAlgorithm algorithm)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (!track.accompaniment && (!isWcsPitch(algorithm)||(trackShowsAllNativeRegions(track)&&!track.referenceOnly)) && (track.pitchAlgorithm != algorithm
                || (algorithm == PitchAlgorithm::nsfHifigan && !track.nativeNsfAudio)
                || (algorithm==PitchAlgorithm::mld5&&!track.mld5RenderPolicyInitialized)))
            {
                if (!changed) pushUndoLocked();
                const auto previousType=effectiveTrackType(track);
                track.pitchAlgorithm = algorithm;
                initialiseMld5RenderPolicy(track);
                track.trackType=algorithm==PitchAlgorithm::utau?(previousType==TrackType::diffSinger?TrackType::diffSinger:TrackType::utau):TrackType::hachi;
                if (algorithm == PitchAlgorithm::nsfHifigan) track.nativeNsfAudio = true;
                changed = true;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setUtauMode(UtauMode mode)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (!track.accompaniment && track.utauMode != mode)
            {
                if (!changed) pushUndoLocked();
                if(!track.trackType)track.trackType=effectiveTrackType(track);
                track.utauMode = effectiveTrackType(track)==TrackType::diffSinger?UtauMode::mou:mode;
                changed = true;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackOutputEngine(const juce::String& trackId, UtauOutputEngine engine,
    const juce::File& resampler, const juce::File& wavtool)
{
    bool changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track))
            {
                if (track.outputEngine == engine && track.outputResampler == resampler && track.outputWavtool == wavtool) break;
                pushUndoLocked();
                track.outputEngine = engine;
                track.outputResampler = resampler;
                track.outputWavtool = wavtool;
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackEditingType(const juce::String& id,TrackType type,
    std::optional<PitchAlgorithm> algorithm,std::optional<UtauMode> mode,bool preserveScore)
{
    if(type!=TrackType::hachi&&type!=TrackType::utau&&type!=TrackType::diffSinger)return;
    const bool native=type==TrackType::hachi;
    if(algorithm&&((*algorithm==PitchAlgorithm::utau)==native))return;
    const juce::ScopedLock guard(lock);
    for(auto& track:project.tracks)if(track.id==id&&track.compose&&!track.accompaniment&&!track.referenceOnly&&!track.scoreReferenceOnly){
        const auto current=effectiveTrackType(track);
        const bool switching=current!=type;
        if(preserveScore){
            if(current==TrackType::diffSinger&&type==TrackType::utau)
                mode=mode.value_or(track.previousUtauMode);
            else if(current!=TrackType::utau||type!=TrackType::diffSinger)return;
        }
        const auto pitch=algorithm.value_or(switching?(native?defaultPitchAlgorithm():PitchAlgorithm::utau):track.pitchAlgorithm);
        const auto targetMode=type==TrackType::diffSinger?UtauMode::mou:native?track.utauMode:mode.value_or(switching?UtauMode::classic:track.utauMode);
        if(!switching&&track.pitchAlgorithm==pitch&&track.utauMode==targetMode)return;
        pushUndoLocked();
        if(switching){
            if(preserveScore){
                // The two editors share the same clips. Never rebuild notes, bake
                // pitch offsets into their anchors or reset per-note FLAG switches.
                if(current==TrackType::utau)track.previousUtauMode=track.utauMode;
                std::swap(track.voicebankDirectory,track.alternateVoicebankDirectory);
                if(track.scorePitchSource==ScorePitchSource::automatic
                    &&std::any_of(track.clips.begin(),track.clips.end(),[](const auto& c){return !c.notes.empty();}))
                    track.scorePitchSource=current==TrackType::utau?ScorePitchSource::utau:ScorePitchSource::diffSinger;
            }else{
                track.alternateVoicebankDirectory=juce::File{};
                track.previousUtauMode=UtauMode::mou;
                track.scorePitchSource=ScorePitchSource::automatic;
                if(native||(track.voicebankDirectory!=juce::File{}&&track.voicebankDirectory.getChildFile("dsconfig.yaml").existsAsFile()!=(type==TrackType::diffSinger)))
                    track.voicebankDirectory=juce::File{};
                if(type==TrackType::diffSinger)for(auto& c:track.clips)for(auto& n:c.notes)n.utauFlagCurveEnabled=true;
            }
            configureNewTrackType(track,type);
        }
        track.pitchAlgorithm=pitch;track.utauMode=targetMode;initialiseMld5RenderPolicy(track);
        sendChangeMessage();return;
    }
}

void ProjectModel::setTrackUtauMode(const juce::String& trackId, UtauMode mode)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && !track.accompaniment && track.utauMode != mode)
            {
                pushUndoLocked();
                if(!track.trackType)track.trackType=effectiveTrackType(track);
                track.utauMode = effectiveTrackType(track)==TrackType::diffSinger?UtauMode::mou:mode;
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackPitchAlgorithm(const juce::String& trackId,
                                          PitchAlgorithm algorithm)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && !track.accompaniment && (!isWcsPitch(algorithm)||(trackShowsAllNativeRegions(track)&&!track.referenceOnly)) && (track.pitchAlgorithm != algorithm
                || (algorithm == PitchAlgorithm::nsfHifigan && !track.nativeNsfAudio)
                || (algorithm==PitchAlgorithm::mld5&&!track.mld5RenderPolicyInitialized)))
            {
                pushUndoLocked();
                const auto previousType=effectiveTrackType(track);
                track.pitchAlgorithm = algorithm;
                initialiseMld5RenderPolicy(track);
                track.trackType=algorithm==PitchAlgorithm::utau?(previousType==TrackType::diffSinger?TrackType::diffSinger:TrackType::utau):TrackType::hachi;
                if (algorithm == PitchAlgorithm::nsfHifigan) track.nativeNsfAudio = true;
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setStretchAlgorithm(StretchAlgorithm algorithm)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (!track.accompaniment && track.stretchAlgorithm != algorithm)
            {
                if (!changed) pushUndoLocked();
                track.stretchAlgorithm = algorithm;
                changed = true;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackStretchAlgorithm(const juce::String& trackId,
                                            StretchAlgorithm algorithm)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && !track.accompaniment && track.stretchAlgorithm != algorithm)
            {
                pushUndoLocked();
                track.stretchAlgorithm = algorithm;
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setRenderOrder(RenderOrder order)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (!track.accompaniment && track.renderOrder != order)
            {
                if (!changed) pushUndoLocked();
                track.renderOrder = order;
                changed = true;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackRenderOrder(const juce::String& trackId, RenderOrder order,
                                       std::optional<bool> mergeContiguous)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && !track.accompaniment
                && (track.renderOrder != order || (mergeContiguous && track.mergeContiguousSource != *mergeContiguous)
                    || ((track.pitchAlgorithm==PitchAlgorithm::mld5||track.pitchAlgorithm==PitchAlgorithm::mld3||track.pitchAlgorithm==PitchAlgorithm::mld3Smooth)&&!track.mld5RenderPolicyInitialized)))
            {
                pushUndoLocked();
                track.renderOrder = order;
                if(track.pitchAlgorithm==PitchAlgorithm::mld5||track.pitchAlgorithm==PitchAlgorithm::mld3||track.pitchAlgorithm==PitchAlgorithm::mld3Smooth)track.mld5RenderPolicyInitialized=true;
                if (mergeContiguous) track.mergeContiguousSource = *mergeContiguous;
                changed = true;
                break;
            }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setTrackMld5UseNativeGrid(const juce::String& trackId, bool useNativeGrid)
{
    if(trackId.isEmpty())return;
    {
        const juce::ScopedLock guard(lock);
        TrackData* selected=nullptr;
        for(auto& track:project.tracks)if(track.id==trackId)
        {
            if(selected!=nullptr)return;
            selected=&track;
        }
        if(selected==nullptr||!trackAllowsMld5NativeGridChoice(*selected)||selected->mld5UseNativeGrid==useNativeGrid)return;
        pushUndoLocked();
        selected->mld5UseNativeGrid=useNativeGrid;
    }
    sendChangeMessage();
}

void ProjectModel::moveClip(const juce::String& clipId,double startSeconds)
{
    const auto data=snapshot();for(const auto& track:data.tracks)for(const auto& clip:track.clips)
        if(clip.id==clipId){moveClips({clipId},std::max(0.0,startSeconds)-clip.startSeconds);return;}
}

std::optional<double> ProjectModel::clipSplitPositionLocked(
    const juce::String& clipId, double absoluteSeconds) const
{
    if (!std::isfinite(absoluteSeconds)) return {};
    for (const auto& track : project.tracks)
        for (const auto& clip : track.clips)
            if (!track.scoreReferenceOnly && clip.id == clipId)
            {
                const auto cut = absoluteSeconds - clip.startSeconds;
                if (cut < 0.01 || cut > clip.durationSeconds - 0.01) return {};
                if (track.accompaniment || !track.compose || clip.notes.empty())
                    return canSplitClipAt(clipId, absoluteSeconds)
                        ? std::optional<double>(absoluteSeconds) : std::nullopt;
                std::vector<std::pair<double, double>> spans;
                spans.reserve(clip.notes.size());
                for (const auto& note : clip.notes)
                {
                    const auto end = note.startSeconds + note.durationSeconds;
                    if (!std::isfinite(note.startSeconds) || !std::isfinite(end)
                        || note.durationSeconds <= 0.0) return {};
                    spans.emplace_back(note.startSeconds, end);
                }
                std::sort(spans.begin(), spans.end());
                // Keep overlapping notes together: the previous note alone
                // cannot tell us whether a longer note still crosses the gap.
                auto reach = spans.front().second;
                std::optional<double> best;
                auto distance = std::numeric_limits<double>::infinity();
                for (std::size_t i = 1; i < spans.size(); ++i)
                {
                    const auto low = std::max(0.01, reach);
                    const auto high = std::min(clip.durationSeconds - 0.01, spans[i].first);
                    if (low <= high + 1.0e-9)
                    {
                        // Treat sub-nanosecond rounding at touching note boundaries as adjacency.
                        const auto candidate = low <= high ? juce::jlimit(low, high, cut) : high;
                        const auto delta = std::abs(candidate - cut);
                        // At equal distance prefer the earlier boundary.
                        if (delta < distance - 1.0e-9)
                        {
                            best = clip.startSeconds + candidate;
                            distance = delta;
                        }
                    }
                    reach = std::max(reach, spans[i].second);
                }
                return best && canSplitClipAt(clipId, *best) ? best : std::nullopt;
            }
    return {};
}

bool ProjectModel::canSplitClip(const juce::String& clipId, double absoluteSeconds) const
{
    const juce::ScopedLock guard(lock);
    return clipSplitPositionLocked(clipId, absoluteSeconds).has_value();
}

juce::String ProjectModel::splitClip(const juce::String& clipId, double absoluteSeconds)
{
    const juce::ScopedLock guard(lock);
    const auto position = clipSplitPositionLocked(clipId, absoluteSeconds);
    return position ? splitClipAt(clipId, *position) : juce::String{};
}

bool ProjectModel::canSplitClipAt(const juce::String& clipId, double absoluteSeconds) const
{
    if (!std::isfinite(absoluteSeconds)) return false;
    const juce::ScopedLock guard(lock);
    for (const auto& track : project.tracks)
        for (const auto& clip : track.clips)
            if (!track.scoreReferenceOnly && clip.id == clipId)
            {
                const auto cut = absoluteSeconds - clip.startSeconds;
                if (cut < 0.01 || cut > clip.durationSeconds - 0.01) return false;
                for (const auto& note : clip.notes)
                {
                    const auto inside = cut - note.startSeconds;
                    if (inside > 1.0e-8 && inside < note.durationSeconds - 1.0e-8
                        && (inside < 0.01 || note.durationSeconds - inside < 0.01)) return false;
                }
                return true;
            }
    return false;
}

juce::String ProjectModel::splitClipAt(const juce::String& clipId, double absoluteSeconds)
{
    juce::String rightId;
    {
        const juce::ScopedLock guard(lock);
        if (!canSplitClipAt(clipId, absoluteSeconds)) return {};
        for (auto& track : project.tracks)
        {
            const auto found = std::find_if(track.clips.begin(), track.clips.end(),
                [&](const auto& clip) { return clip.id == clipId; });
            if (found == track.clips.end()) continue;
            const auto index = static_cast<std::size_t>(found - track.clips.begin());
            auto original = *found;
            if(trackShowsAllNativeRegions(track))rememberNativeTrimSources(original);
            const auto cut = absoluteSeconds - original.startSeconds;
            const auto audioLength = original.audioLength();
            const auto audioCut = juce::jlimit(0.0, audioLength, cut - original.audioStartSeconds);
            const auto sourceDuration = track.accompaniment ? audioLength
                : (original.sourceDurationSeconds > 1.0e-9 ? original.sourceDurationSeconds : audioLength);
            auto sourceCut = audioLength > 1.0e-9 ? audioCut * sourceDuration / audioLength : 0.0;
            const auto useSourceTimeMap = !track.accompaniment && track.compose
                && !original.notes.empty() && original.sourceTimeMap.size() >= 2;
            if (useSourceTimeMap && audioCut > 0.0 && audioCut < audioLength)
            {
                const auto next = std::upper_bound(original.sourceTimeMap.begin(), original.sourceTimeMap.end(), cut,
                    [](double time, const SourceTimePoint& p) { return time < p.targetSeconds; });
                if (next == original.sourceTimeMap.begin()) sourceCut = next->sourceSeconds;
                else if (next == original.sourceTimeMap.end()) sourceCut = original.sourceTimeMap.back().sourceSeconds;
                else
                {
                    const auto& before = *(next - 1);
                    const auto span = next->targetSeconds - before.targetSeconds;
                    sourceCut = before.sourceSeconds + (next->sourceSeconds - before.sourceSeconds)
                        * (span > 1.0e-9 ? (cut - before.targetSeconds) / span : 0.0);
                }
                sourceCut = juce::jlimit(0.0, sourceDuration, sourceCut);
            }
            pushUndoLocked();
            const juce::ScopedValueSetter<bool> grouping(suppressNestedUndo, true);
            for (const auto& note : original.notes)
            {
                const auto inside = cut - note.startSeconds;
                if (inside > 1.0e-8 && inside < note.durationSeconds - 1.0e-8)
                {
                    const auto newNote = splitNote(note.id, inside);
                    // Classic linear flags are note-local too. The note splitter
                    // already handles DS predictions and offsets separately.
                    if(!trackShowsAllNativeRegions(track))for (auto& part : found->notes)
                        if (part.id == newNote)
                            for (auto& curve : part.utauFlagCurves)
                                if (!isDiffSingerParameter(curve.flag))
                                    for (auto& p : curve.points) p.timeSeconds -= inside;
                }
            }
            auto left = *found, right = *found;
            if(trackShowsAllNativeRegions(track))
            {rememberNativeTrimSources(left);right.nativeTrimClock=left.nativeTrimClock;right.nativeSourcePitch=left.nativeSourcePitch;right.nativeSourcePitchComplete=left.nativeSourcePitchComplete;}
            if (!original.parts.empty())
            {
                left.parts = slicedClipParts(original.parts,0,cut,track.accompaniment,track.compose);
                right.parts = slicedClipParts(original.parts,cut,original.durationSeconds,track.accompaniment,track.compose);
            }
            right.id = rightId = makeId("clip");
            left.durationSeconds = cut;
            right.startSeconds = absoluteSeconds;
            right.durationSeconds = original.durationSeconds - cut;
            for(auto& point:right.nativeTrimClock)point.targetSeconds-=cut;
            shiftClipGainEnvelopes(right,-cut);
            anchorClipGainEnvelope(left);anchorClipGainEnvelope(right);
            left.audioStartSeconds = std::min(original.audioStartSeconds, cut);
            left.audioDurationSeconds = audioCut;
            right.audioStartSeconds = std::max(0.0, original.audioStartSeconds - cut);
            right.audioDurationSeconds = audioLength - audioCut;
            left.sourceDurationSeconds = sourceCut;
            right.sourceOffsetSeconds = original.sourceOffsetSeconds + sourceCut;
            right.sourceDurationSeconds = sourceDuration - sourceCut;
            if (!original.parts.empty())
            {
                if (left.parts.empty()) left.audioDurationSeconds = left.sourceDurationSeconds = 0;
                if (right.parts.empty()) right.audioDurationSeconds = right.sourceDurationSeconds = 0;
            }
            left.sourceTimeMap.clear(); right.sourceTimeMap.clear();
            if (useSourceTimeMap)
            {
                if (left.audioDurationSeconds > 0.0)
                    left.sourceTimeMap.push_back({left.audioStartSeconds, 0.0});
                for (const auto& p : original.sourceTimeMap)
                {
                    if (p.targetSeconds > original.audioStartSeconds && p.targetSeconds < cut
                        && p.targetSeconds < original.audioStartSeconds + audioLength) left.sourceTimeMap.push_back(p);
                    if (p.targetSeconds > cut && p.targetSeconds > original.audioStartSeconds
                        && p.targetSeconds < original.audioStartSeconds + audioLength)
                        right.sourceTimeMap.push_back({p.targetSeconds - cut, p.sourceSeconds - sourceCut, p.userHandle,p.handleRest});
                }
                if (left.audioDurationSeconds > 0.0)
                    left.sourceTimeMap.push_back({left.audioStartSeconds + left.audioDurationSeconds, sourceCut});
                if (right.audioDurationSeconds > 0.0)
                {
                    right.sourceTimeMap.insert(right.sourceTimeMap.begin(), {right.audioStartSeconds, 0.0});
                    right.sourceTimeMap.push_back({right.audioStartSeconds + right.audioDurationSeconds, right.sourceDurationSeconds});
                }
            }
            std::erase_if(left.notes, [&](const auto& note) { return note.startSeconds >= cut - 1.0e-8; });
            std::erase_if(right.notes, [&](const auto& note) { return note.startSeconds < cut - 1.0e-8; });
            for (auto& note : right.notes) note.startSeconds -= cut;
            left.fadeInSeconds = std::min(left.durationSeconds, original.fadeInSeconds);
            right.fadeOutSeconds = std::min(right.durationSeconds, original.fadeOutSeconds);
            left.crossfadeInSeconds = std::min(left.durationSeconds, original.crossfadeInSeconds);
            right.crossfadeOutSeconds = std::min(right.durationSeconds, original.crossfadeOutSeconds);
            left.fadeOutSeconds = audioCut >= audioLength ? original.fadeOutSeconds : 0.0;
            left.crossfadeOutSeconds = audioCut >= audioLength ? original.crossfadeOutSeconds : 0.0;
            right.fadeInSeconds = audioCut <= 0.0 ? original.fadeInSeconds : 0.0;
            right.crossfadeInSeconds = audioCut <= 0.0 ? original.crossfadeInSeconds : 0.0;
            left.glideConnectedToNext = right.glideConnectedFromPrevious = false;
            for(auto* piece:{&left,&right})
                if(piece->parts.size()==1)
                {
                    auto plain=expandedClipParts(*piece,true).front();
                    for(auto& note:plain.notes)note.clipPartId.clear();
                    *piece=std::move(plain);
                }
            track.clips[index] = std::move(left);
            track.clips.insert(track.clips.begin() + static_cast<std::ptrdiff_t>(index + 1), std::move(right));
            break;
        }
    }
    if (rightId.isNotEmpty()) sendChangeMessage();
    return rightId;
}

bool ProjectModel::canMergeClips(const std::vector<juce::String>& clipIds) const
{
    const juce::ScopedLock guard(lock);
    std::vector<juce::String> unique;
    for (const auto& id : clipIds) if (std::find(unique.begin(),unique.end(),id)==unique.end()) unique.push_back(id);
    if (unique.size()<2) return false;
    const TrackData* owner=nullptr;std::size_t found=0;
    for(const auto& track:project.tracks)for(const auto& clip:track.clips)
        if(std::find(unique.begin(),unique.end(),clip.id)!=unique.end())
        { if(owner && owner!=&track)return false;owner=&track;++found; }
    return found==unique.size();
}

juce::String ProjectModel::mergeClips(const std::vector<juce::String>& clipIds)
{
    juce::String mergedId;
    {
        const juce::ScopedLock guard(lock);
        if(!canMergeClips(clipIds))return {};
        for(auto& track:project.tracks)
        {
            std::vector<ClipData> chosen;
            for(const auto& clip:track.clips)
                if(std::find(clipIds.begin(),clipIds.end(),clip.id)!=clipIds.end())chosen.push_back(clip);
            if(chosen.empty())continue;
            std::stable_sort(chosen.begin(),chosen.end(),[](const auto& a,const auto& b){return a.startSeconds<b.startSeconds;});
            ClipData merged;merged.id=mergedId=chosen.front().id;merged.startSeconds=chosen.front().startSeconds;
            merged.sourceFile=chosen.front().sourceFile;merged.durationSeconds=0;
            for(const auto& clip:chosen)
            {
                merged.showNoteHints = merged.showNoteHints || clip.showNoteHints;
                merged.showNormalDisplay = merged.showNormalDisplay || clip.showNormalDisplay;
                merged.durationSeconds=std::max(merged.durationSeconds,clip.startSeconds+clip.durationSeconds-merged.startSeconds);
                for(auto part:expandedClipParts(clip))
                {
                    const auto oldStart=part.startSeconds;
                    part.id=makeId("part");part.startSeconds=oldStart-merged.startSeconds;
                    for(auto note:part.notes)
                    { note.startSeconds+=part.startSeconds;note.clipPartId=part.id;merged.notes.push_back(std::move(note)); }
                    part.notes.clear();merged.parts.push_back(std::move(part));
                }
            }
            std::stable_sort(merged.notes.begin(),merged.notes.end(),[](const auto& a,const auto& b){return a.startSeconds<b.startSeconds;});
            pushUndoLocked();
            const auto insertAt=static_cast<std::size_t>(std::find_if(track.clips.begin(),track.clips.end(),
                [&](const auto& c){return std::find(clipIds.begin(),clipIds.end(),c.id)!=clipIds.end();})-track.clips.begin());
            std::erase_if(track.clips,[&](const auto& c){return std::find(clipIds.begin(),clipIds.end(),c.id)!=clipIds.end();});
            track.clips.insert(track.clips.begin()+static_cast<std::ptrdiff_t>(insertAt),std::move(merged));
            break;
        }
    }
    if(mergedId.isNotEmpty())sendChangeMessage();
    return mergedId;
}

juce::String ProjectModel::duplicateClip(const juce::String& clipId,
                                         double startSeconds,
                                         const juce::String& targetTrackId,
                                         std::map<juce::String,juce::String>* copiedIds)
{
    if(copiedIds)copiedIds->clear();
    if(clipId.isEmpty()||!std::isfinite(startSeconds))return {};
    const juce::ScopedLock guard(lock);
    TrackData *source=nullptr,*destination=nullptr;const ClipData* original=nullptr;
    for(auto& lane:project.tracks){
        if(targetTrackId.isNotEmpty()&&lane.id==targetTrackId){if(destination)return {};destination=&lane;}
        for(const auto& clip:lane.clips)if(clip.id==clipId){if(original)return {};source=&lane;original=&clip;}
    }
    if(targetTrackId.isEmpty())destination=source;
    if(!original||!destination||destination->id.isEmpty()||destination->scoreReferenceOnly||source->scoreReferenceOnly)return {};
    auto at=startSeconds>=0.?startSeconds:std::max(0.,original->startSeconds+original->durationSeconds);
    if(!destination->allowNativeAudioOverlap&&trackShowsAllNativeRegions(*destination)){
        std::vector<ClipData> relative{*original};relative.front().startSeconds=0.;at=nativePasteStart(*destination,relative,at);
    }
    if(!std::isfinite(at))return {};
    const std::vector<ClipData> selection{*original};
    return duplicateGraphLocked(source->id,copiedIds,nullptr,&selection,destination,at-original->startSeconds);
}

std::vector<juce::String> ProjectModel::duplicateClips(const std::vector<juce::String>& ids,double at,
    const juce::String& target,std::map<juce::String,juce::String>& copied)
{
    copied.clear();const juce::ScopedLock guard(lock);
    const std::set<juce::String> wanted(ids.begin(),ids.end());
    if(wanted.empty()||wanted.contains(juce::String{})||wanted.size()!=ids.size()||!std::isfinite(at))return {};
    std::map<size_t,std::vector<ClipData>> lanes;std::set<juce::String> seen,tracks;
    double first=std::numeric_limits<double>::max(),end=0.;size_t row=project.tracks.size();
    for(size_t i=0;i<project.tracks.size();++i){
        const auto& lane=project.tracks[i];if(!tracks.insert(lane.id).second)return {};
        if(lane.id==target)row=i;
        for(const auto& c:lane.clips)if(wanted.contains(c.id)){
            if(lane.scoreReferenceOnly||!seen.insert(c.id).second)return {};
            first=std::min(first,c.startSeconds);end=std::max(end,c.startSeconds+c.durationSeconds);lanes[i].push_back(c);
        }
    }
    if(seen!=wanted)return {};
    const auto top=lanes.begin()->first;if(target.isEmpty())row=top;
    if(row+lanes.rbegin()->first-top>=project.tracks.size())return {};
    if(at<0.)at=end;
    for(const auto& [index,clips]:lanes){
        auto& dest=project.tracks[row+index-top];if(dest.id.isEmpty()||dest.scoreReferenceOnly)return {};
        if(!dest.allowNativeAudioOverlap&&trackShowsAllNativeRegions(dest)){
            auto relative=clips;for(auto& c:relative)c.startSeconds-=first;
            // Do not slide just one row and lose the vertical alignment.
            if(nativePasteStart(dest,relative,at)>at+1.e-9)return {};
        }
    }
    ProjectData pending;std::map<juce::String,juce::String> mapping;
    for(const auto& [index,clips]:lanes){
        auto& dest=project.tracks[row+index-top];std::map<juce::String,juce::String> local;
        if(duplicateGraphLocked(project.tracks[index].id,&local,nullptr,&clips,&dest,at-first,&pending).isEmpty())return {};
        mapping.merge(local);if(!local.empty())return {};
    }
    std::vector<juce::String> result;for(const auto& id:ids)result.push_back(mapping.at(id));
    pushUndoLocked();const auto append=[](auto& into,auto& items){into.insert(into.end(),std::make_move_iterator(items.begin()),std::make_move_iterator(items.end()));};
    size_t i=0;for(const auto& item:lanes)append(project.tracks[row+item.first-top].clips,pending.tracks[i++].clips);
    append(project.nativeConnections,pending.nativeConnections);append(project.nativeVirtualGroups,pending.nativeVirtualGroups);
    append(project.logicalTransitions,pending.logicalTransitions);append(project.consonantMerges,pending.consonantMerges);
    copied.swap(mapping);sendChangeMessage();return result;
}

void ProjectModel::resizeClip(const juce::String& clipId, double startSeconds,
                              double durationSeconds)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                if (!track.scoreReferenceOnly && clip.id == clipId)
                {
                    const auto oldDuration = std::max(0.01, clip.durationSeconds);
                    auto nextDuration = std::max(0.01, durationSeconds);
                    auto nextStart = std::max(0.0, startSeconds);
                    constrainNativeClipResize(track,clipId,nextStart,nextDuration);
                    if (std::abs(clip.startSeconds - nextStart) <= 1.0e-9
                        && std::abs(oldDuration - nextDuration) <= 1.0e-9) return;
                    pushUndoLocked();
                    const auto ratio = nextDuration / oldDuration;
                    const auto native = trackShowsAllNativeRegions(track);
                    if(native && std::abs(ratio-1.0)>1.e-9)
                    {
                        // Freeze the source clock before changing consonant
                        // times/velocity. Its UI velocity range cannot express
                        // arbitrary long stretches without moving source anchors.
                        if(clip.parts.empty())clip.sourceTimeMap=nativeClipClock(clip);
                        else for(const auto& source:expandedClipParts(clip))
                            for(auto& part:clip.parts)if(source.id==clip.id+":"+part.id)
                            {
                                part.sourceTimeMap=nativeClipClock(source);
                                for(auto& point:part.sourceTimeMap)
                                    point.targetSeconds+=source.startSeconds-clip.startSeconds-part.startSeconds;
                            }
                        rememberNativeTrimSources(clip);
                    }
                    const auto scaleGains=[&](ClipData& c)
                    {
                        if(!native)return;
                        for(auto& p:c.gainEnvelope)p.timeSeconds*=ratio;
                        for(auto& layer:c.inheritedGainEnvelopes)for(auto& p:layer)p.timeSeconds*=ratio;
                    };
                    scaleGains(clip);
                    clip.audioStartSeconds *= ratio;
                    if (clip.audioDurationSeconds >= 0.0) clip.audioDurationSeconds *= ratio;
                    for(auto& part:clip.parts)
                    {
                        part.startSeconds*=ratio;part.durationSeconds*=ratio;part.audioStartSeconds*=ratio;
                        if(part.audioDurationSeconds>=0)part.audioDurationSeconds*=ratio;
                        for(auto& point:part.sourceTimeMap)point.targetSeconds*=ratio;
                        for(auto& point:part.nativeTrimClock)point.targetSeconds*=ratio;
                        scaleGains(part);
                        part.fadeInSeconds*=ratio;part.fadeOutSeconds*=ratio;
                        part.crossfadeInSeconds*=ratio;part.crossfadeOutSeconds*=ratio;
                    }
                    for (auto& note : clip.notes)
                    {
                        note.startSeconds *= ratio;
                        note.durationSeconds *= ratio;
                        note.consonantSeconds *= ratio;
                        // attackSpeed is the source-time / element-time slope.
                        // Keep the source Attack boundary fixed while its target
                        // position stretches with the rest of the clip.
                        note.attackSpeed = juce::jlimit(0.05f, 20.0f,
                            note.attackSpeed / static_cast<float>(ratio));
                        for (auto& point : note.contour) point.timeSeconds *= ratio;
                        for (auto& point : note.pitchControlPoints) point.timeSeconds *= ratio;
                        for (auto& point : note.diffSingerPitchReference) point.timeSeconds *= ratio;
                        for (auto& point : note.diffSingerPitchOffset) point.timeSeconds *= ratio;
                        if(native)
                        {
                            for(auto& point:note.amplitudeEnvelope)point.timeSeconds*=ratio;
                            note.vibratoReferenceDurationSeconds*=ratio;
                            note.vibratoTimeOffsetSeconds*=ratio;
                        }
                        mapDiffSingerParameterTimes(note,[&](double time){return time*ratio;});
                        for (auto& marker : note.sibilantMarkers) marker *= ratio;
                    }
                    // The selected source range is unchanged by a timeline
                    // stretch.  Move only the target side of the imported warp
                    // so the original Melodyne Attack/vowel source anchors are
                    // retained exactly.
                    for (auto& point : clip.sourceTimeMap)
                        point.targetSeconds *= ratio;
                    for (auto& point : clip.nativeTrimClock) point.targetSeconds *= ratio;
                    clip.fadeInSeconds = std::min(nextDuration, clip.fadeInSeconds * ratio);
                    clip.fadeOutSeconds = std::min(nextDuration, clip.fadeOutSeconds * ratio);
                    clip.crossfadeInSeconds = std::min(nextDuration, clip.crossfadeInSeconds * ratio);
                    clip.crossfadeOutSeconds = std::min(nextDuration, clip.crossfadeOutSeconds * ratio);
                    clip.startSeconds = nextStart;
                    clip.durationSeconds = nextDuration;
                    changed = true;
                    break;
                }
    }
    if (changed) sendChangeMessage();
}

bool ProjectModel::setClipEditableLength(const juce::String& id,double length,
    std::optional<ClipOutputDraft> output,std::optional<std::uint64_t> expectedRevision)
{
    if(id.isEmpty()||!std::isfinite(length)||length<.01)return false;
    const juce::ScopedLock guard(lock);
    if(expectedRevision&&*expectedRevision!=revision)return false;
    for(auto& track:project.tracks)for(auto& clip:track.clips)if(clip.id==id){
        if(track.scoreReferenceOnly||!std::isfinite(clip.startSeconds+length))return false;
        if(output&&(!trackUsesVoicebankSynthesis(track)||trackIsDiffSinger(track)))return false;
        const bool resize=std::abs(length-clip.durationSeconds)>=1.e-9;
        const bool change=output&&(track.outputEngine!=output->engine||track.outputResampler!=output->resampler||track.outputWavtool!=output->wavtool);
        if(!resize&&!change)return true;
        if(!saveClipFieldLocked(track,clip,ClipDelta::length,change))return false;
        if(resize){
            if(clip.audioDurationSeconds<0&&(clip.sourceFile!=juce::File{}||!clip.parts.empty()))clip.audioDurationSeconds=clip.durationSeconds;
            clip.durationSeconds=length;
        }
        if(change){track.outputEngine=output->engine;track.outputResampler=output->resampler;track.outputWavtool=output->wavtool;}
        sendChangeMessage();return true;
    }
    return false;
}

bool ProjectModel::trimClip(const juce::String& clipId, double startSeconds, double durationSeconds)
{
    if (!std::isfinite(startSeconds) || !std::isfinite(durationSeconds)
        || startSeconds < 0.0 || durationSeconds < 0.01) return false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
        {
            const auto find = [&]() { return std::find_if(track.clips.begin(), track.clips.end(),
                [&](const auto& c) { return c.id == clipId; }); };
            auto found = find();
            if (track.scoreReferenceOnly || found == track.clips.end()) continue;
            const auto oldStart = found->startSeconds;
            const auto oldEnd = oldStart + found->durationSeconds;
            const auto end = startSeconds + durationSeconds;
            if (std::abs(startSeconds - oldStart) < 1.0e-9 && std::abs(end - oldEnd) < 1.0e-9) return false;
            const auto overlaps = std::min(end, oldEnd) - std::max(startSeconds, oldStart) >= 0.01;
            if (overlaps && ((startSeconds > oldStart && !canSplitClipAt(clipId, startSeconds))
                || (end < oldEnd && !canSplitClipAt(clipId, end)))) return false;
            pushUndoLocked();
            const juce::ScopedValueSetter<bool> grouping(suppressNestedUndo, true);
            if (overlaps)
            {
                if (startSeconds > oldStart)
                {
                    const auto right = splitClipAt(clipId, startSeconds);
                    std::erase_if(track.clips, [&](const auto& c) { return c.id == clipId; });
                    for (auto& c : track.clips) if (c.id == right) c.id = clipId;
                }
                if (end < oldEnd)
                {
                    const auto right = splitClipAt(clipId, end);
                    std::erase_if(track.clips, [&](const auto& c) { return c.id == right; });
                }
                found = find();
                const auto shift = found->startSeconds - startSeconds;
                found->audioDurationSeconds = found->audioLength();
                found->audioStartSeconds += shift;
                shiftClipGainEnvelopes(*found,shift);
                for(auto& part:found->parts)part.startSeconds+=shift;
                for (auto& note : found->notes) note.startSeconds += shift;
                for (auto& point : found->sourceTimeMap) point.targetSeconds += shift;
                for (auto& point : found->nativeTrimClock) point.targetSeconds += shift;
            }
            else
            {
                found->notes.clear(); found->sourceTimeMap.clear();
                found->parts.clear();
                found->gainEnvelope.clear();found->inheritedGainEnvelopes.clear();
                found->audioStartSeconds = 0.0; found->audioDurationSeconds = 0.0;
                found->sourceDurationSeconds = 0.0;
                found->fadeInSeconds = found->fadeOutSeconds = 0.0;
                found->crossfadeInSeconds = found->crossfadeOutSeconds = 0.0;
            }
            found->startSeconds = startSeconds;
            found->durationSeconds = durationSeconds;
            anchorClipGainEnvelope(*found);
            found->glideConnectedFromPrevious = found->glideConnectedToNext = false;
            sendChangeMessage();
            return true;
        }
    }
    return false;
}

void ProjectModel::setClipGain(const juce::String& clipId, float gain)
{
    if(!std::isfinite(gain))return;
    const auto next = juce::jlimit(0.0f, 4.0f, gain);
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                if (!track.scoreReferenceOnly && clip.id == clipId)
                {
                    if (clip.gain==next) return;
                    if(!saveClipFieldLocked(track,clip,ClipDelta::gain))return;
                    clip.gain = next;
                    changed = true;
                    break;
                }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setClipFades(const juce::String& clipId, double fadeInSeconds,
                                double fadeOutSeconds)
{
    if(!std::isfinite(fadeInSeconds)||!std::isfinite(fadeOutSeconds))return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                if (!track.scoreReferenceOnly && clip.id == clipId)
                {
                    const auto nextIn = juce::jlimit(0.0, clip.durationSeconds,
                                                     fadeInSeconds);
                    const auto nextOut = juce::jlimit(0.0, clip.durationSeconds,
                                                      fadeOutSeconds);
                    if (std::abs(clip.fadeInSeconds - nextIn) <= 1.0e-9
                        && std::abs(clip.fadeOutSeconds - nextOut) <= 1.0e-9) return;
                    if(!saveClipFieldLocked(track,clip,ClipDelta::fades))return;
                    clip.fadeInSeconds = nextIn;
                    clip.fadeOutSeconds = nextOut;
                    changed = true;
                    break;
                }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setClipMuted(const juce::String& clipId, bool muted)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                if (!track.scoreReferenceOnly && clip.id == clipId)
                {
                    auto& requested=clip.materialSourceAnalysisPending?clip.materialSourceResumeMuted:clip.muted;
                    if(requested==muted||!saveClipFieldLocked(track,clip,ClipDelta::mute))return;
                    requested=muted;
                    changed = true;
                    break;
                }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setClipNoteHints(const juce::String& clipId, bool enabled)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                if (!track.scoreReferenceOnly && clip.id == clipId)
                {
                    if (clip.showNoteHints == enabled || (enabled
                        && (track.accompaniment || !track.compose || clip.notes.empty()))) return;
                    if(!saveClipFieldLocked(track,clip,ClipDelta::hints))return;
                    clip.showNoteHints = enabled;
                    changed = true;
                    break;
                }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setClipNormalDisplay(const juce::String& clipId, bool enabled)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                if (clip.id == clipId)
                {
                    if (clip.showNormalDisplay == enabled || (enabled
                        && (track.accompaniment || !track.compose))) return;
                    if(!saveClipFieldLocked(track,clip,ClipDelta::display))return;
                    clip.showNormalDisplay = enabled;
                    changed = true;
                    break;
                }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::removeClip(const juce::String& clipId)
{
    removeClips({clipId});
}

void ProjectModel::moveClips(const std::vector<juce::String>& clipIds, double deltaSeconds, int trackDelta)
{
    if (!std::isfinite(deltaSeconds)) return;
    {
        const juce::ScopedLock guard(lock);
        double earliest = std::numeric_limits<double>::max();
        auto firstTrack = static_cast<int>(project.tracks.size()), lastTrack = -1;
        const std::set<juce::String> requested(clipIds.begin(),clipIds.end());std::set<juce::String> found;
        if(requested.empty()||requested.contains(juce::String{}))return;
        const auto selected = [&](const ClipData& clip) {return requested.contains(clip.id);};
        for (int row = 0; row < static_cast<int>(project.tracks.size()); ++row)
            for (const auto& clip : project.tracks[static_cast<std::size_t>(row)].clips)
                if (selected(clip)) {
                    if(!found.insert(clip.id).second)return;
                    earliest = std::min(earliest, clip.startSeconds);
                    firstTrack = std::min(firstTrack, row); lastTrack = std::max(lastTrack, row);
                }
        if (lastTrack < 0||found!=requested) return;
        deltaSeconds = std::max(-earliest, deltaSeconds);
        trackDelta = juce::jlimit(-firstTrack, static_cast<int>(project.tracks.size())-1-lastTrack, trackDelta);
        std::map<juce::String,juce::String> destinations;
        deltaSeconds=constrainedNativeClipMoves(project,clipIds,deltaSeconds,trackDelta,&destinations);
        if (std::abs(deltaSeconds) < 1.0e-9 && trackDelta == 0) return;
        pushUndoLocked();
        if (trackDelta == 0) {
            for (auto& track : project.tracks) for (auto& clip : track.clips)
                if (selected(clip)) clip.startSeconds += deltaSeconds;
        } else {
            // Remove the entire selection before inserting anything. Otherwise
            // a clip transferred downwards could be moved a second time.
            for(auto& g:project.nativeVirtualGroups)if(!g.orderedNoteIds.empty())
                if(auto dest=destinations.find(g.orderedNoteIds.front());dest!=destinations.end())g.trackId=dest->second;
            for(auto& record:project.consonantMerges)
                if(auto dest=destinations.find(record.mergedNoteId);dest!=destinations.end())record.trackId=dest->second;
            for(auto& edge:project.nativeConnections)if(destinations.contains(edge.leftNoteId))edge.boundarySeconds+=deltaSeconds;
            std::vector<std::pair<std::size_t, ClipData>> moved;
            for (int row = 0; row < static_cast<int>(project.tracks.size()); ++row) {
                auto& clips = project.tracks[static_cast<std::size_t>(row)].clips;
                for (auto it = clips.begin(); it != clips.end();) {
                    if (!selected(*it)) { ++it; continue; }
                    it->startSeconds += deltaSeconds;
                    moved.emplace_back(static_cast<std::size_t>(row+trackDelta), std::move(*it));
                    it = clips.erase(it);
                }
            }
            for (auto& [row, clip] : moved) project.tracks[row].clips.push_back(std::move(clip));
            for (auto& track : project.tracks)
            {
                if (track.scoreReferenceOnly) continue;
                std::stable_sort(track.clips.begin(), track.clips.end(), [](const auto& a, const auto& b) {
                    return a.startSeconds < b.startSeconds;
                });
            }
        }
    }
    sendChangeMessage();
}

namespace {
void collectRemovedNotes(const ClipData& clip,std::set<juce::String>& removed)
{
    for(const auto& n:clip.notes)if(n.id.isNotEmpty())removed.insert(n.id);
    for(const auto& part:clip.parts)collectRemovedNotes(part,removed);
}

void detachRemovedOwners(ProjectData& data,std::set<juce::String> removed,const juce::String& trackId={})
{
    // Preserve surviving owners even for old documents with repeated part IDs.
    const auto retain=[&](auto&& self,const ClipData& c)->void{
        for(const auto& n:c.notes)removed.erase(n.id);
        for(const auto& part:c.parts)self(self,part);
    };
    for(auto& t:data.tracks){
        if(trackId.isNotEmpty()&&t.referenceTrackId==trackId)t.referenceTrackId.clear();
        for(const auto& c:t.clips)retain(retain,c);
    }
    std::set<juce::String> unlinkLeft,unlinkRight;
    std::erase_if(data.nativeConnections,[&](const auto& edge){
        if(!removed.contains(edge.leftNoteId)&&!removed.contains(edge.rightNoteId))return false;
        unlinkLeft.insert(edge.rightNoteId);unlinkRight.insert(edge.leftNoteId);return true;
    });
    std::erase_if(data.nativeVirtualGroups,[&](const auto& g){
        return (trackId.isNotEmpty()&&g.trackId==trackId)||std::any_of(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),[&](const auto& id){return removed.contains(id);});
    });
    std::erase_if(data.logicalTransitions,[&](const auto& link){return removed.contains(link.evidence.frontNoteId)||removed.contains(link.evidence.backNoteId);});
    std::erase_if(data.consonantMerges,[&](const auto& record){return (trackId.isNotEmpty()&&record.trackId==trackId)||removed.contains(record.mergedNoteId);});
    for(auto& t:data.tracks)for(auto& c:t.clips)for(auto& n:c.notes){
        if(unlinkLeft.contains(n.id)){n.connectedToPrevious=false;c.glideConnectedFromPrevious=false;}
        if(unlinkRight.contains(n.id)){n.connectedToNext=false;c.glideConnectedToNext=false;}
        for(auto* link:{&n.originallySoftPreviousNoteId,&n.originallySoftNextNoteId,&n.melodyneVowelNoteId})if(removed.contains(*link))link->clear();
    }
}
}

void ProjectModel::removeClips(const std::vector<juce::String>& clipIds)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        std::set<juce::String> selected(clipIds.begin(),clipIds.end()),removed,found;
        if(selected.empty()||selected.contains(juce::String{}))return;
        for(const auto& track:project.tracks)for(const auto& clip:track.clips)if(selected.contains(clip.id)){
            if(track.scoreReferenceOnly||!found.insert(clip.id).second)return;
            collectRemovedNotes(clip,removed);
        }
        if(found!=selected)return;
        pushUndoLocked();
        for(auto& track:project.tracks){
            if(std::none_of(track.clips.begin(),track.clips.end(),[&](const auto& c){return selected.contains(c.id);}))continue;
            std::vector<ClipData*> ordered;for(auto& c:track.clips)ordered.push_back(&c);
            std::stable_sort(ordered.begin(),ordered.end(),[](const auto* a,const auto* b){return a->startSeconds<b->startSeconds;});
            for(size_t i=1;i<ordered.size();++i){
                auto& left=*ordered[i-1];auto& right=*ordered[i];
                if(selected.contains(left.id))right.glideConnectedFromPrevious=false;
                if(selected.contains(right.id))left.glideConnectedToNext=false;
            }
            std::erase_if(track.clips,[&](const auto& c){return selected.contains(c.id);});
        }
        detachRemovedOwners(project,std::move(removed));changed=true;
    }
    if (changed) sendChangeMessage();
}

#include "DuplicateTrack.inc"

bool ProjectModel::exchangeTrackOrderLocked(std::vector<juce::String>& order)
{
    auto& tracks=project.tracks;
    if(order.size()!=tracks.size())return false;
    std::vector<juce::String> prior;std::map<juce::String,size_t> index;
    for(const auto& t:tracks){
        if(t.id.isEmpty()||!index.emplace(t.id,prior.size()).second)return false;
        prior.push_back(t.id);
    }
    if(prior==order)return false;
    std::vector<size_t> positions;
    for(const auto& id:order){auto it=index.find(id);if(it==index.end())return false;positions.push_back(it->second);index.erase(it);}
    std::vector<TrackData> next;next.reserve(tracks.size());
    for(auto i:positions)next.push_back(std::move(tracks[i]));
    tracks.swap(next);order.swap(prior);return true;
}

bool ProjectModel::moveTrackBefore(const juce::String& id,const juce::String& before,std::optional<std::uint64_t> expected)
{
    const juce::ScopedLock guard(lock);
    if(id.isEmpty()||id==before||(expected&&revision!=*expected))return false;
    const auto& tracks=project.tracks;
    const auto source=std::find_if(tracks.begin(),tracks.end(),[&](const auto& t){return t.id==id;});
    if(source==tracks.end()||source->scoreReferenceOnly)return false;
    const auto partner=[&](const TrackData& tuning){
        const auto* score=scoreReferenceFor(project,tuning.id);
        return score&&std::count_if(tracks.begin(),tracks.end(),[&](const auto& t){return !t.scoreReferenceOnly&&t.referenceTrackId==score->id;})==1?score->id:juce::String{};
    };
    const auto paired=partner(*source);
    if(before.isNotEmpty()&&before==paired)return false;
    auto anchor=before;
    if(before.isNotEmpty())for(const auto& t:tracks)if(!t.scoreReferenceOnly&&t.referenceTrackId==before&&partner(t)==before){anchor=t.id;break;}
    HistoryState state{{},editIdentity,derivedIdentity};auto& order=state.trackOrder;
    for(const auto& t:tracks)if(t.id!=id&&t.id!=paired)order.push_back(t.id);
    const auto slot=std::find(order.begin(),order.end(),anchor);
    if(anchor.isNotEmpty()&&slot==order.end())return false;
    const auto inserted=order.insert(slot,id);if(paired.isNotEmpty())order.insert(std::next(inserted),paired);
    if(!exchangeTrackOrderLocked(order))return false;
    if(!suppressNestedUndo){recordHistoryLocked(std::move(state));sendChangeMessage();}
    return true;
}

bool ProjectModel::removeTrack(const juce::String& trackId,std::optional<std::uint64_t> expectedRevision)
{
    const auto id=trackId;
    {
        const juce::ScopedLock guard(lock);
        if(id.isEmpty()||(expectedRevision&&*expectedRevision!=revision))return false;
        const auto matches=[&](const auto& t){return t.id==id;};
        if(std::count_if(project.tracks.begin(),project.tracks.end(),matches)!=1)return false;
        const auto found=std::find_if(project.tracks.begin(),project.tracks.end(),matches);
        if(found->scoreReferenceOnly&&std::any_of(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.referenceTrackId==id;}))return false;
        std::set<juce::String> removed;for(const auto& clip:found->clips)collectRemovedNotes(clip,removed);
        pushUndoLocked();project.tracks.erase(found);
        project.trackEditorViews.erase(id);
        if(project.lastActiveTrackId==id)project.lastActiveTrackId.clear();
        detachRemovedOwners(project,std::move(removed),id);
    }
    sendChangeMessage();return true;
}

void ProjectModel::transposeNote(const juce::String& noteId, float semitones)
{
    transposeNotes({ noteId }, semitones);
}

void ProjectModel::transposeNotes(const std::vector<juce::String>& noteIds, float semitones)
{
    updateNotePitchCentres(noteIds, [semitones](const TrackData&, const NoteData& note)
    { return note.midiNote + semitones; });
}

void ProjectModel::quantizeNativeNotesToSemitones(const std::vector<juce::String>& noteIds, bool keepFineOffset)
{
    const auto grid = currentPitchGrid();
    updateNotePitchCentres(noteIds, [grid,keepFineOffset](const TrackData& track, const NoteData& note) -> std::optional<float>
    {
        if (!trackShowsAllNativeRegions(track) || note.nativeUnpitched
            || note.pronunciationKind != PronunciationKind::normal) return {};
        const auto lane = grid.nearestLane(note.midiNote);
        if(!lane)return {};
        // Alt preserves the fractional offset from the old chromatic lane,
        // not the distance between the old note and the new chord tone.
        const auto midi=double(note.midiNote);
        const auto target=keepFineOffset?midi+(*lane-std::round(midi)):*lane;
        if(target<0.||target>127.)return {}; // do not clip away the offset
        return float(target);
    });
}
bool ProjectModel::setPitchGrid(PitchGrid grid)
{
    {
        const juce::ScopedLock guard(lock);
        if (project.pitchGrid.toToken() == grid.toToken()) return false;
        project.pitchGrid = grid;
        publishedRead.reset();
    }
    sendChangeMessage();
    return true;
}
PitchGrid ProjectModel::currentPitchGrid() const
{
    const juce::ScopedLock guard(lock);
    return project.pitchGrid;
}
double ProjectModel::currentReferencePitchHz() const
{
    const juce::ScopedLock guard(lock);
    return project.referencePitchHz;
}
bool ProjectModel::setReferencePitchHz(double hz)
{
    if(!std::isfinite(hz)||hz<300.||hz>600.)return false;
    {
        const juce::ScopedLock guard(lock);
        if(std::abs(project.referencePitchHz-hz)<1.e-9)return false;
        pushUndoLocked();project.referencePitchHz=hz;
        for (auto& track : project.tracks)
            if (!track.scoreReferenceOnly) track.referencePitchHz = hz;
    }
    sendChangeMessage();return true;
}

void ProjectModel::updateNotePitchCentres(const std::vector<juce::String>& noteIds,
    const std::function<std::optional<float>(const TrackData&, const NoteData&)>& target)
{
    const std::set<juce::String> selected(noteIds.begin(), noteIds.end());
    {
        const juce::ScopedLock guard(lock);
        std::vector<std::pair<NoteData*, float>> edits;
        for (auto& track : project.tracks)
        {
            if (track.scoreReferenceOnly) continue;
            const auto inspect = [&](NoteData& note)
            {
                if (!selected.count(note.id)) return;
                const auto midi = target(track, note);
                if (!midi || !std::isfinite(*midi)) return;
                const auto clamped = std::clamp(*midi, 0.f, 127.f);
                if (std::abs(clamped - note.midiNote) > 1.e-6f) edits.emplace_back(&note, clamped);
            };
            for (auto& clip : track.clips)
            {
                for (auto& note : clip.notes) inspect(note);
                for (auto& part : clip.parts) for (auto& note : part.notes) inspect(note);
            }
        }
        if (edits.empty()) return;
        pushUndoLocked();
        for (const auto& [note, midi] : edits)
        {
            const auto applied = midi - note->midiNote;
            note->midiNote = midi;
            for (auto& point : note->pitchControlPoints) point.targetMidi = std::clamp(point.targetMidi + applied, 0.f, 127.f);
            for (auto& point : note->diffSingerPitchReference) point.targetMidi = std::clamp(point.targetMidi + applied, 0.f, 127.f);
        }
    }
    sendChangeMessage();
}

bool ProjectModel::setNativeNoteTransition(const juce::String& id,std::optional<double> middle,juce::String& error)
{
    error.clear();
    {
        const juce::ScopedLock guard(lock);TrackData* track=nullptr;NoteData* note=nullptr;
        for(auto& t:project.tracks)for(auto& parent:t.clips)for(auto& n:parent.notes)if(n.id==id)
        {if(note){error="Ambiguous note identity";return false;}track=&t;note=&n;}
        if(!note||!track||!trackShowsAllNativeRegions(*track)||track->accompaniment){error="Choose one physical native note";return false;}
        const auto half=[&](const NativeSplitTransitionEvidence& evidence){return evidence.frontNoteId==id||evidence.backNoteId==id;};
        for(const auto& annotation:project.logicalTransitions)if(half(annotation.evidence))
        {error="This note is one physical half of a logical transition; edit the complete bridge instead";return false;}
        for(const auto& group:project.nativeVirtualGroups)for(const auto* proof:nativeVirtualSplitProofs(group))if(half(*proof))
        {error="A proven logical bridge cannot be retyped as two independent transitions";return false;}
        if(middle&&note->consonantMergeId.isNotEmpty()){error="Restore the original consonant fragments before changing this merged note's identity";return false;}
        NativeVirtualMember physical;if(!resolveNativeVirtualMember(*track,id,physical,error,false))return false;
        std::optional<NativeTransitionShape> shape;
        if(middle)
        {
            shape=NativeTransitionShape{1,*middle,"manual-note-transition-source-boundary-v1"};
            if(!validateNativeTransitionShape(*shape,physical.sourceFromSeconds,physical.sourceToSeconds,error))return false;
        }
        const auto kind=middle?PronunciationKind::transition:PronunciationKind::normal;
        if(note->pronunciationKind==kind&&((!shape&&!note->nativeTransition)||(shape&&note->nativeTransition&&std::abs(shape->boundarySourceSeconds-note->nativeTransition->boundarySourceSeconds)<1.e-10)))return false;
        auto proposed=*track;
        for(auto& parent:proposed.clips)for(auto& n:parent.notes)if(n.id==id){n.pronunciationKind=kind;n.nativeTransition=shape;}
        for(const auto& group:project.nativeVirtualGroups)if(group.trackId==track->id&&std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),id)!=group.orderedNoteIds.end())
        {
            // A bridge's two ends stay ordinary notes: they are the parts the
            // transition joins. Retyping an end would leave the route pointing
            // at a half that no longer exists, so only interior members may
            // become the single typed bridge.
            if(group.orderedNoteIds.size()>=2
                &&(group.orderedNoteIds.front()==id||group.orderedNoteIds.back()==id))
            {error="This note is an endpoint of an existing virtual route; retype an interior member or dissolve the route first";return false;}
            NativeVirtualConnectionPlan geometry;juce::String issue;
            if(!resolveNativeVirtualGroup(proposed,group,geometry,issue))
            {error="Changing this identity would invalidate an existing virtual route: "+issue+". Extend/dissolve the route or explicitly reset its local curves first.";return false;}
        }
        for(const auto& edge:project.nativeConnections)if(edge.type=="native-overlap"&&(edge.leftNoteId==id||edge.rightNoteId==id))
        {error="This note belongs to a legacy physical overlap assembly; explicitly disconnect it before retyping";return false;}
        pushUndoLocked();note->pronunciationKind=kind;note->nativeTransition=std::move(shape);
    }
    sendChangeMessage();return true;
}

void ProjectModel::installTimingClip(ClipData& destination,ClipData replacement)
{
    if(timingWrites)timingWrites->insert(&destination);
    destination=std::move(replacement);
}

bool ProjectModel::trimNativeNoteEdge(const juce::String& id, double delta, bool left)
{
    if (!std::isfinite(delta) || std::abs(delta) < 1.e-9) return false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks) if (trackShowsAllNativeRegions(track))
            for (auto& clip : track.clips)
                if (auto plan = planNativeOuterNoteTrim(track,project.nativeVirtualGroups,
                    project.nativeConnections,clip,id,delta,left))
                {
                    if (std::abs(plan->delta) < 1.e-9) return false;
                    pushUndoLocked(); installTimingClip(clip,std::move(plan->clip));
                    // A crop never implicitly disconnects either side. The
                    // directed-edge guard above refused any incident cut edge.
                    sendChangeMessage(); return true;
                }
    }
    return false;
}

// Owned by one gesture's serial worker. Reuse only facts derived from the
// immutable physical score; never retain pointers into an individual draft.
struct ProjectModel::TimingWorkspace
{
    std::uint64_t document=0,revision=0;
    std::map<juce::String,SharedPitchLines> lines;
    NativeSharedNaturalMemo memo;
    const SharedPitchLines& authoring(const TrackData& track)
    {
        auto [it,fresh]=lines.try_emplace(track.id);
        if(fresh)it->second=sharedPitchLines(track);
        return it->second;
    }
    NativeSharedNaturalMemo& forOwner(const TrackData& track,const ClipData& clip)
    {
        const auto digest=nativeSharedNaturalDigest(clip);
        if(memo.trackId!=track.id||memo.clipId!=clip.id||memo.digest!=digest||memo.revision!=juce::int64(revision))
            memo.resetKey(revision,track.id,clip.id,digest);
        return memo;
    }
};

bool ProjectModel::projectTimingGesture(ProjectData& data,const TimingGesture& edit,PreparedTiming& prepared,std::uint64_t document,std::uint64_t revision,
                                        std::shared_ptr<TimingWorkspace>* workspace)
{
    prepared={};
    if(edit.ids.empty())return false;
    std::set<const ClipData*> writes;
    ProjectModel draft;
    draft.timingWrites=&writes;
    if(workspace)
    {
        if(!*workspace||(*workspace)->document!=document||(*workspace)->revision!=revision)
        {
            *workspace=std::make_shared<TimingWorkspace>();
            (*workspace)->document=document;(*workspace)->revision=revision;
        }
        draft.timingWorkspace=workspace->get();
    }
    draft.suppressNestedUndo=true;
    draft.project=std::move(data);
    bool accepted=false;
    switch(edit.kind)
    {
        case TimingGesture::move:
            if(std::abs(edit.delta)<1.e-9){draft.transposeNotes(edit.ids,edit.pitch);accepted=true;}
            else accepted=draft.moveNativeNotes(edit.ids,edit.delta,edit.pitch);
            break;
        case TimingGesture::left:case TimingGesture::right:
            accepted=draft.resizeNativeNoteEdge(edit.ids.front(),edit.delta,edit.kind==TimingGesture::left);break;
        case TimingGesture::trimLeft:case TimingGesture::trimRight:
            accepted=draft.trimNativeNoteEdge(edit.ids.front(),edit.delta,edit.kind==TimingGesture::trimLeft);break;
        case TimingGesture::sharedBoundary:
            accepted=edit.ids.size()==2&&draft.stretchNativeNoteBoundary(edit.ids[0],edit.ids[1],edit.delta,draft.revisionNumber());break;
        case TimingGesture::scaleSelection:
            accepted=draft.scaleNativeNotes(edit.ids,edit.ids.front(),edit.delta,draft.revisionNumber());break;
    }
    // Capture the actual write set, not just owners of selected IDs. Coupled
    // stretches may also change neighbours which were never selected.
    if(accepted&&!writes.empty())
    {
        prepared.edit=edit;prepared.document=document;prepared.revision=revision;
        for(size_t i=0;i<draft.project.tracks.size();++i)for(size_t j=0;j<draft.project.tracks[i].clips.size();++j)
        {
            const auto& lane=draft.project.tracks[i];const auto& clip=lane.clips[j];
            if(writes.contains(&clip))prepared.owners.push_back({i,j,lane.id,clip,lane.allowNativeAudioOverlap});
        }
        if(prepared.owners.size()!=writes.size())prepared={};
    }
    data=std::move(draft.project);
    return accepted;
}

bool ProjectModel::commitPreparedTiming(PreparedTiming& prepared,const TimingGesture& edit)
{
    const juce::ScopedLock guard(lock);
    if(prepared.owners.empty()||prepared.revision!=revision||prepared.document!=documentSerial||prepared.edit!=edit)return false;
    for(const auto& owner:prepared.owners)
    {
        if(owner.lane>=project.tracks.size())return false;
        const auto& lane=project.tracks[owner.lane];
        if(lane.id!=owner.laneId||owner.index>=lane.clips.size()||lane.clips[owner.index].id!=owner.clip.id)return false;
    }
    pushUndoLocked();
    for(auto& owner:prepared.owners)
    {
        auto& lane=project.tracks[owner.lane];
        lane.clips[owner.index]=std::move(owner.clip);lane.allowNativeAudioOverlap=owner.overlap;
    }
    prepared.owners.clear();sendChangeMessage();return true;
}

bool ProjectModel::stretchNativeNoteBoundary(const juce::String& leftId,const juce::String& rightId,
    double delta,std::uint64_t expectedRevision)
{
    return stretchSelectedTiming({leftId,rightId},leftId,delta,expectedRevision,true);
}

bool ProjectModel::scaleNativeNotes(const std::vector<juce::String>& ids,const juce::String& handle,
    double delta,std::uint64_t expectedRevision)
{
    return stretchSelectedTiming(ids,handle,delta,expectedRevision,false);
}

bool ProjectModel::stretchSelectedTiming(const std::vector<juce::String>& ids,const juce::String& handle,
    double delta,std::uint64_t expectedRevision,bool pair)
{
    const std::set<juce::String> selected(ids.begin(),ids.end());
    if(ids.size()<2||selected.size()!=ids.size()||!selected.contains(handle)||selected.contains(juce::String{})
        ||!std::isfinite(delta)||std::abs(delta)<1.e-9)return false;
    const juce::ScopedLock guard(lock);
    if(revision!=expectedRevision)return false;
    // Existing coupled and virtual-group gestures retain their own authority.
    for(const auto& group:project.nativeVirtualGroups)
        for(const auto& id:group.orderedNoteIds)if(selected.contains(id))return false;
    for(auto& track:project.tracks){
        if(!trackShowsAllNativeRegions(track)||track.referenceOnly)continue;
        std::vector<size_t> owners;
        double start=std::numeric_limits<double>::infinity(),seam=0,next=0,end=0;
        std::set<juce::String> found;
        for(size_t i=0;i<track.clips.size();++i){
            const auto& clip=track.clips[i];bool affected=false;
            for(const auto& note:clip.notes){
                if(!selected.contains(note.id))continue;
                const auto at=clip.startSeconds+note.startSeconds;
                if(!found.insert(note.id).second||!std::isfinite(at)||!std::isfinite(note.durationSeconds)||note.durationSeconds<=0.)return false;
                affected=true;start=std::min(start,at);
                if(note.id==handle)seam=at+note.durationSeconds;
                if(note.id==ids[1]){next=at;end=next+note.durationSeconds;}
            }
            if(affected){
                if(clip.materialSourceUsageGroupId.isNotEmpty()&&(clip.glideConnectedFromPrevious||clip.glideConnectedToNext))return false;
                owners.push_back(i);
            }
        }
        if(found.empty())continue;
        if(found!=selected||!(seam>start)||(pair&&std::abs(seam-next)>1.e-7))return false;
        if(pair)for(const auto& clip:track.clips)for(const auto& note:clip.notes){
            if(selected.contains(note.id))continue;
            const auto from=clip.startSeconds+note.startSeconds;
            if(std::min(end,from+note.durationSeconds)>std::max(start,from)+1.e-7)return false;
        }
        // Both sides share one delta. Preserve typed source regions, authoring
        // curves and linked children through the same planner as a single edge.
        const NativeSelectionAxis axis{start,seam-start};
        TimingWorkspace local;
        auto& context=timingWorkspace?*timingWorkspace:local;
        const auto& lines=context.authoring(track);
        const auto before=track.allowNativeAudioOverlap?std::vector<NativeAudioWindow>{}:nativeAudioWindows(track);
        const auto exemptions=nativeVirtualOverlapExemptions(track,&project.nativeVirtualGroups);
        for(int attempt=0;attempt<4&&std::abs(delta)>1.e-9;++attempt){
            std::vector<NativeNoteMovePlan> plans;double limited=delta;
            for(auto i:owners){
                auto plan=planNativeNoteMove(track.clips[i],ids,delta,0.f,pair?NativeNoteTimeEdit::sharedBoundary:NativeNoteTimeEdit::scaleSelection,
                    true,&lines,&context.forOwner(track,track.clips[i]),pair?nullptr:&axis);
                if(!plan||!std::isfinite(plan->delta)||plan->delta*delta<=0)return false;
                if(std::abs(plan->delta)<std::abs(limited))limited=plan->delta;
                plans.push_back(std::move(*plan));
            }
            if(std::abs(limited-delta)>1.e-9){delta=limited;continue;}
            if(!track.allowNativeAudioOverlap){
                auto after=before;size_t offset=0;
                for(size_t k=0;k<owners.size();++k){
                    const auto& c=plans[k].clip;
                    const auto update=[&](const ClipData& source,double origin){
                        if(source.sourceFile==juce::File{}||source.audioLength()<=1.e-9)return true;
                        while(offset<after.size()&&after[offset].owner!=c.id)++offset;
                        if(offset==after.size())return false;
                        auto& w=after[offset++];w.start=origin+source.audioStartSeconds;w.end=w.start+source.audioLength();return true;
                    };
                    if(c.parts.empty()){if(!update(c,c.startSeconds))return false;}
                    else for(const auto& part:c.parts)if(!update(part,c.startSeconds+part.startSeconds))return false;
                }
                const auto scale=nativeCollisionScale(before,after,&exemptions);
                if(scale<1.-1.e-9){delta*=scale;continue;}
            }
            pushUndoLocked();
            for(size_t k=0;k<owners.size();++k)installTimingClip(track.clips[owners[k]],std::move(plans[k].clip));
            sendChangeMessage();return true;
        }
        return false;
    }
    return false;
}

namespace splice { static bool isolated(const ProjectData&,const ClipData&); static bool fullSample(const ClipData&);
    static bool retimeOwner(ClipData&,NoteData&,double,double,juce::String&); }
// F6 changes a boundary, not the number of timeline clips. Materialise the
// two independent clocks only on the first edit that needs them. Until then
// switching back to soft is lossless, including legacy projects.
std::optional<bool> ProjectModel::editAcrossHardSeamsLocked(const std::vector<juce::String>& ids,
    double delta,float pitch,std::optional<bool> leftEdge,juce::String* error)
{
    if(std::abs(delta)<1.e-9||ids.empty())return {};
    const auto selected=[&](const NoteData& n){return std::find(ids.begin(),ids.end(),n.id)!=ids.end();};
    std::map<juce::String,std::vector<double>> cuts;
    std::map<juce::String,std::set<juce::String>> nestedCuts;
    for(const auto& track:project.tracks)if(trackShowsAllNativeRegions(track)&&!track.referenceOnly)
        for(const auto& clip:track.clips){
            if(clip.notes.size()<2||std::none_of(clip.notes.begin(),clip.notes.end(),selected))continue;
            for(const auto& a:clip.notes){
                if(a.connectedToNext||a.originallySoftNextNoteId.isEmpty())continue;
                const auto b=std::find_if(clip.notes.begin(),clip.notes.end(),[&](const auto& n){return n.id==a.originallySoftNextNoteId;});
                if(b==clip.notes.end()||b->connectedToPrevious||b->originallySoftPreviousNoteId!=a.id)continue;
                if(!selected(a)&&!selected(*b))continue;
                if(std::abs(a.startSeconds+a.durationSeconds-b->startSeconds)>1.e-7)continue;
                if(!clip.parts.empty()){
                    const auto* child=exactMaterialOwner(clip,&a);
                    if(!child||child!=exactMaterialOwner(clip,&*b))continue;
                    nestedCuts[clip.id].insert(child->id);continue;
                }
                if(std::any_of(clip.notes.begin(),clip.notes.end(),[&](const auto& n){return n.startSeconds<b->startSeconds-1.e-7
                    &&n.startSeconds+n.durationSeconds>b->startSeconds+1.e-7;}))return false;
                cuts[clip.id].push_back(clip.startSeconds+b->startSeconds);
            }
        }
    if(cuts.empty()&&nestedCuts.empty())return {};
    ProjectModel draft;draft.project=project;draft.suppressNestedUndo=true;
    // Isolate only the touched take before cutting its clock. Do not slice
    // other recordings merely because they overlap the same timeline instant.
    if(!nestedCuts.empty())for(auto& lane:draft.project.tracks){
        std::vector<ClipData> extracted;
        for(auto& parent:lane.clips){
            const auto found=nestedCuts.find(parent.id);if(found==nestedCuts.end())continue;
            for(auto& note:parent.notes){
                const auto* child=exactMaterialOwner(parent,&note);if(!child)return false;
                note.clipPartId=child->id;
            }
            const auto sources=expandedClipParts(parent);
            if(sources.size()!=parent.parts.size())return false;
            for(size_t i=0;i<sources.size();++i)if(found->second.contains(parent.parts[i].id)){
                auto& piece=extracted.emplace_back(sources[i]);piece.id=makeId("clip");piece.nativeAudioLinked=false;
                piece.spliceLane=parent.spliceLane;piece.spliceLaneAssigned=parent.spliceLaneAssigned;
                for(auto& note:piece.notes)note.clipPartId.clear();
            }
            std::erase_if(parent.notes,[&](const auto& note){return found->second.contains(note.clipPartId);});
            std::erase_if(parent.parts,[&](const auto& part){return found->second.contains(part.id);});
        }
        if(!extracted.empty()){
            std::erase_if(lane.clips,[&](const auto& c){return nestedCuts.contains(c.id)&&c.parts.empty();});
            for(auto& piece:extracted)lane.clips.push_back(std::move(piece));
        }
    }
    for(auto& track:draft.project.tracks){
        if(std::none_of(track.clips.begin(),track.clips.end(),[&](const auto& c){return cuts.contains(c.id);}))continue;
        const auto envelopes=nativeSharedEnvelopes(track);
        for(auto& clip:track.clips)if(cuts.contains(clip.id)){
            if(clip.parts.empty())clip.sourceTimeMap=nativeClipClock(clip);
            for(auto& note:clip.notes){materializeNativeSharedEnvelope(note,envelopes);note.nativeLocalEnvelope=true;}
        }
    }
    for(auto& [id,times]:cuts){
        std::sort(times.begin(),times.end(),std::greater<double>());
        for(auto at:times)if(draft.splitClipAt(id,at).isEmpty())return false;
    }
    // Never commit a prepared subset after changing the number of owners.
    // The preview uses the draft and release repeats the atomic operation.
    const bool ok=leftEdge?draft.resizeNativeNoteEdge(ids.front(),delta,*leftEdge)
        :draft.moveNativeNotes(ids,delta,pitch,error);
    if(!ok)return false;
    pushUndoLocked();project=std::move(draft.project);sendChangeMessage();return true;
}

bool ProjectModel::resizeNativeNoteEdge(const juce::String& id, double delta, bool left)
{
    if (!std::isfinite(delta) || std::abs(delta)<1.e-9) return false;
    bool changed=false;
    {
        const juce::ScopedLock guard(lock);
        if(auto independent=editAcrossHardSeamsLocked({id},delta,0.f,left,nullptr))return *independent;
        for(auto& track:project.tracks)if(trackShowsAllNativeRegions(track))
        {
            juce::String issue;const auto coupled=planNativeCoupledSelectionMove(track,project.nativeVirtualGroups,{id},delta,0,issue,left?NativeNoteTimeEdit::leftEdge:NativeNoteTimeEdit::rightEdge);
            if(!issue.isEmpty())return false;
            if(coupled.applicable)
            {if(coupled.replacements.empty())return false;pushUndoLocked();for(auto& [index,clip]:coupled.replacements)installTimingClip(track.clips[index],std::move(clip));if(nativeAudioOverlapCount(track)>0)track.allowNativeAudioOverlap=true;sendChangeMessage();return true;}
        }
        for(auto& track:project.tracks) if(trackShowsAllNativeRegions(track))
        {
            const auto owns=[&](const auto& c){return std::any_of(c.notes.begin(),c.notes.end(),[&](const auto& n){return n.id==id;});};
            if(std::none_of(track.clips.begin(),track.clips.end(),owns))continue;
            TimingWorkspace local;
            auto& context=timingWorkspace?*timingWorkspace:local;
            const auto& authoringLines=context.authoring(track);
            for(auto& clip:track.clips)if(owns(clip))
            {
                if(isRawSpliceClip(track,clip))return false;
                if(clip.spliceImported&&splice::isolated(project,clip)&&splice::fullSample(clip)
                    &&clip.notes.front().nativeSegments.empty()&&clip.notes.front().pitchControlPoints.empty()
                    &&!clip.notes.front().pitchUserAuthored&&clip.notes.front().contour.empty()){
                    // The track-wide default line is not an authored spline.
                    // Use the splice planner for this untouched physical sample.
                    double safe=left?std::max(delta,-clip.startSeconds):delta;
                    if(!track.allowNativeAudioOverlap){
                        const auto before=nativeAudioWindows(track);auto after=before;
                        for(auto& w:after)if(w.owner==clip.id){if(left)w.start+=safe;else w.end+=safe;}
                        safe*=nativeCollisionScale(before,after);
                    }
                    const auto duration=clip.durationSeconds+(left?-safe:safe);
                    if(duration<.01||std::abs(safe)<1.e-9)return false;
                    auto next=clip;juce::String error;
                    if(!splice::retimeOwner(next,next.notes.front(),0.,duration,error))return false;
                    if(left)next.startSeconds+=safe;
                    pushUndoLocked();installTimingClip(clip,std::move(next));sendChangeMessage();return true;
                }
                auto& memo=context.forOwner(track,clip);
                const auto edge=left?NativeNoteTimeEdit::leftEdge:NativeNoteTimeEdit::rightEdge;
                const bool seams=nativeSelectionHasConnectedSeams(track,project.nativeVirtualGroups,{id});
                bool ownLines=false;
                const auto planFor=[&](double amount)->std::optional<NativeNoteMovePlan>
                {
                    if(!ownLines)if(auto plan=planNativeNoteMove(clip,{id},amount,0,edge,seams,&authoringLines,&memo))return plan;
                    // One unmeasured or edited sample turns the pitch line across
                    // the track into a shared curve, which cannot be warped for a
                    // single clip. A clip with no tie to another one still has a
                    // complete line of its own.
                    if(!clip.spliceImported||!clip.parts.empty()||seams||clip.nativePitchGroupId.isNotEmpty()
                        ||clip.glideConnectedToNext||clip.glideConnectedFromPrevious)return {};
                    ownLines=true;return planNativeNoteMove(clip,{id},amount,0,edge,false,nullptr,nullptr);
                };
                if(auto plan=planFor(delta))
                {
                    const auto safe=constrainedNativeNoteDelta(track,{id},plan->delta,edge,&project.nativeVirtualGroups,&memo,&authoringLines,&clip,ownLines||plan->delta==delta?&*plan:nullptr);
                    if(safe!=delta)plan=planFor(safe);
                    if(!plan||std::abs(plan->delta)<1.e-9)return false;
                    pushUndoLocked();installTimingClip(clip,std::move(plan->clip));if(nativeAudioOverlapCount(track)>0)track.allowNativeAudioOverlap=true;changed=true;
                    break;
                }
            }
        }
    }
    if(changed) sendChangeMessage();
    return changed;
}

bool ProjectModel::alignNotePreutteranceToGrid(const juce::String& noteId, double quarterStep, juce::String& error)
{
    error.clear();
    if (!std::isfinite(quarterStep) || quarterStep < 1.e-6)
    { error = "Invalid musical grid step"; return false; }
    bool changed = false;
    {
        const juce::ScopedLock guard(lock);
        TrackData* owner = nullptr; ClipData* clip = nullptr; const NoteData* note = nullptr;
        for (auto& track : project.tracks) for (auto& candidate : track.clips)
            for (const auto& value : candidate.notes) if (value.id == noteId)
            { owner = &track; clip = &candidate; note = &value; }
        if (!owner || !clip || !note) { error = "Unknown note"; return false; }
        const auto recording=[](const juce::File& file){return file!=juce::File{}&&!file.hasFileExtension("ust;ustx;mid;midi");};
        bool physical = recording(clip->sourceFile);
        for (const auto& part : clip->parts) if (part.id == note->clipPartId && recording(part.sourceFile)) physical = true;
        const auto originalNote = *note;
        const auto authoringLines=sharedPitchLines(*owner);
        if(physical)if(const auto member=authoringLines.memberFor(noteId);member&&member->line&&member->renderSharedCurve)
        {
            const auto readers=std::count_if(authoringLines.byNote.begin(),authoringLines.byNote.end(),
                [&](const auto& item){return item.second.line==member->line;});
            if(readers>1&&std::any_of(member->line->pieces.begin(),member->line->pieces.end(),
                [](const auto& piece){return nativePitchCurveHasNaturalSegments(piece.points);}))
            {
                error="Preutterance alignment cannot restore a note-local natural curve inside a shared spline; move the closed shared domain instead";
                return false;
            }
        }
        const auto pre = clip->startSeconds + (physical ? nativeNotePreutteranceTarget(*note, *clip) : note->startSeconds);
        double from = clip->startSeconds;
        double to = std::max(project.durationSeconds() + note->durationSeconds + 1.0,
            project.secondsForQuarterPosition(project.quarterPositionForSeconds(pre) + quarterStep * 2));
        if (physical)
        {
            const auto low = planNativeNoteMove(*clip, {noteId}, -1.e6, 0, NativeNoteTimeEdit::move,false,&authoringLines);
            const auto high = planNativeNoteMove(*clip, {noteId}, 1.e6, 0, NativeNoteTimeEdit::move,false,&authoringLines);
            if (!low || !high) { error = "No elastic vowel is available for alignment"; return false; }
            from = std::max(0.0, pre + low->delta); to = std::min(to, pre + high->delta);
        }
        const auto first = static_cast<juce::int64>(std::ceil(project.quarterPositionForSeconds(from) / quarterStep - 1.e-9));
        const auto last = static_cast<juce::int64>(std::floor(project.quarterPositionForSeconds(to) / quarterStep + 1.e-9));
        if (last < first || last - first > 200000)
        { error = "No feasible grid point in the timing range"; return false; }
        std::vector<double> targets;
        for (auto index = first; index <= last; ++index) targets.push_back(project.secondsForQuarterPosition(index * quarterStep));
        std::stable_sort(targets.begin(), targets.end(), [pre](double a, double b) { return std::abs(a - pre) < std::abs(b - pre); });
        for (const auto target : targets)
        {
            const auto delta = target - pre;
            if (std::abs(delta) < 1.e-8) return false; // already aligned, no undo
            if (physical)
            {
                auto plan = planNativeNoteMove(*clip, {noteId}, delta, 0, NativeNoteTimeEdit::move,false,&authoringLines);
                if (!plan || std::abs(plan->delta - delta) > 1.e-7) continue;
                const auto safe = constrainedNativeNoteDelta(*owner, {noteId}, delta, NativeNoteTimeEdit::move);
                if (std::abs(safe - delta) > 1.e-7) continue; // never clamp off-grid
                auto moved = std::find_if(plan->clip.notes.begin(), plan->clip.notes.end(), [&](const auto& value) { return value.id == noteId; });
                if (moved == plan->clip.notes.end()) continue;
                // Alignment translates the complete selected pronunciation.
                // Its local controls (including out-of-body shared handles and
                // vibrato phase) do not undergo an implicit resize.
                const auto movedStart = moved->startSeconds;
                *moved = originalNote; moved->startSeconds = movedStart;
                if (std::abs(plan->clip.startSeconds + nativeNotePreutteranceTarget(*moved, plan->clip) - target) > 1.e-7) continue;
                pushUndoLocked(); *clip = std::move(plan->clip); changed = true; break;
            }
            // Reuse score movement rather than introducing another insertion or
            // collision algorithm. Only the final candidate enters live history.
            ProjectModel draft; draft.resetDocument(project); juce::String moveError;
            if (owner->pitchAlgorithm == PitchAlgorithm::utau)
            {
                if (!draft.moveUtauNotes({noteId}, delta, 0, &moveError)) continue;
            }
            else draft.resizeNote(noteId, originalNote.startSeconds + delta, originalNote.durationSeconds);
            auto proposed = draft.snapshot(); bool exact = false;
            for (auto& track : proposed.tracks) for (auto& candidate : track.clips) for (auto& value : candidate.notes)
                if (value.id == noteId)
                {
                    exact = std::abs(candidate.startSeconds + value.startSeconds - target) < 1.e-7;
                    if (owner->pitchAlgorithm != PitchAlgorithm::utau)
                    {
                        const auto start = value.startSeconds;
                        value = originalNote; value.startSeconds = start; // rigid move: retain all placed curve data
                    }
                }
            if (!exact) continue;
            pushUndoLocked(); project = std::move(proposed); changed = true; break;
        }
        if (!changed) error = "No feasible grid point: protected consonant/preutterance or neighbouring source cannot be compressed";
    }
    if (changed) sendChangeMessage();
    return changed;
}

bool ProjectModel::moveNativeNotes(const std::vector<juce::String>& ids,
                                   double seconds, float semitones, juce::String* error)
{
    if (error) error->clear();
    if (ids.empty() || !std::isfinite(seconds) || !std::isfinite(semitones)) return false;
    bool changed = false;
    {
        const juce::ScopedLock guard(lock);
        if(auto independent=editAcrossHardSeamsLocked(ids,seconds,semitones,std::nullopt,error))return *independent;
        std::vector<ClipData*> owners;
        std::map<const ClipData*,const TrackData*> ownerTracks;
        TimingWorkspace local;
        auto& context=timingWorkspace?*timingWorkspace:local;
        std::size_t count = 0;
        for (auto& track : project.tracks) for (auto& clip : track.clips)
        {
            const auto found = std::count_if(clip.notes.begin(), clip.notes.end(), [&](const auto& note)
                { return std::find(ids.begin(), ids.end(), note.id) != ids.end(); });
            if (!found) continue;
            if (!trackShowsAllNativeRegions(track)) return false;
            owners.push_back(&clip);ownerTracks.emplace(&clip,&track);
            count += found;
        }
        if (count != ids.size()) return false;
        // Imported partial cuts and virtual groups stay joined through moves:
        // one shared editing projection, not independent per-owner shifts.
        for(auto& track:project.tracks)
        {
            juce::String issue;
            const auto coupled=planNativeCoupledSelectionMove(track,project.nativeVirtualGroups,ids,seconds,semitones,issue);
            if(issue.isNotEmpty()){if(error)*error=issue;return false;}
            if(!coupled.applicable)continue;
            if(coupled.replacements.empty())return false; // connected limit is not an independent-move fallback
            pushUndoLocked();
            for(auto& [index,clip]:coupled.replacements)installTimingClip(track.clips[index],std::move(clip));
            if(nativeAudioOverlapCount(track)>0)track.allowNativeAudioOverlap=true;
            sendChangeMessage();return true;
        }
        bool bound=false;for(const auto& track:project.tracks)bound|=nativeSelectionHasConnectedSeams(track,project.nativeVirtualGroups,ids);
        auto delta = seconds; float low = -127, high = 127;
        const bool oneLinked=owners.size()==1&&owners.front()->nativeAudioLinked&&!owners.front()->parts.empty();
        auto* memo=oneLinked?&context.forOwner(*ownerTracks.at(owners.front()),*owners.front()):nullptr;
        std::optional<NativeNoteMovePlan> firstPlan;
        for (const auto* clip : owners)        {
            for (const auto& note : clip->notes) if (std::find(ids.begin(),ids.end(),note.id)!=ids.end())
            { low=std::max(low,-note.midiNote); high=std::min(high,127-note.midiNote); }
            auto plan = planNativeNoteMove(*clip, ids, seconds, 0,NativeNoteTimeEdit::move,bound,&context.authoring(*ownerTracks.at(clip)),memo);
            if (!plan) return false;
            delta = seconds < 0 ? std::max(delta,plan->delta) : std::min(delta,plan->delta);
            if(oneLinked&&delta==seconds&&plan->delta==seconds)firstPlan=std::move(plan);
        }
        for(const auto& track:project.tracks)
        {
            if(std::none_of(ownerTracks.begin(),ownerTracks.end(),[&](const auto& entry){return entry.second==&track;}))continue;
            const auto safe=constrainedNativeNoteDelta(track,ids,delta,NativeNoteTimeEdit::move,&project.nativeVirtualGroups,memo,&context.authoring(track),owners.front(),firstPlan?&*firstPlan:nullptr);
            delta=delta<0?std::max(delta,safe):std::min(delta,safe);
        }
        const auto pitch = juce::jlimit(low,high,semitones);
        if (std::abs(delta)<1.e-9 && std::abs(pitch)<1.e-6) return false;
        std::vector<NativeNoteMovePlan> plans;
        for (const auto* clip : owners)
        {
            auto plan = firstPlan&&delta==seconds&&pitch==0.f?std::move(firstPlan):planNativeNoteMove(*clip,ids,delta,pitch,NativeNoteTimeEdit::move,bound,&context.authoring(*ownerTracks.at(clip)),memo);
            if (!plan) return false;
            plans.push_back(std::move(*plan));
        }
        pushUndoLocked();
        for (std::size_t i=0;i<owners.size();++i)installTimingClip(*owners[i],std::move(plans[i].clip));
        for(auto& track:project.tracks)if(trackShowsAllNativeRegions(track)&&std::any_of(track.clips.begin(),track.clips.end(),[&](const auto& clip){return std::any_of(clip.notes.begin(),clip.notes.end(),[&](const auto& note){return std::find(ids.begin(),ids.end(),note.id)!=ids.end();});})&&nativeAudioOverlapCount(track)>0)track.allowNativeAudioOverlap=true;
        changed=true;
    }
    if (changed) sendChangeMessage();
    return changed;
}

bool ProjectModel::moveUtauNotes(const std::vector<juce::String>& noteIds,
                                 double deltaSeconds, float semitones, juce::String* error)
{
    if (error) error->clear();
    if (!std::isfinite(deltaSeconds) || !std::isfinite(semitones)) return false;
    if (noteIds.empty()) return false;
    const auto includes = [&](const juce::String& id)
    {
        return std::find(noteIds.begin(), noteIds.end(), id) != noteIds.end();
    };

    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        TrackData* ownerTrack = nullptr;
        ClipData* ownerClip = nullptr;
        std::vector<ClipData*> ownerClips;
        std::size_t foundCount = 0;
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
            {
                const auto count = static_cast<std::size_t>(std::count_if(
                    clip.notes.begin(), clip.notes.end(),
                    [&](const auto& note) { return includes(note.id); }));
                if (count == 0) continue;
                if (ownerTrack != nullptr && ownerTrack != &track) return false;
                ownerTrack = &track;
                ownerClip = &clip;
                foundCount += count;
                ownerClips.push_back(&clip);
            }
        if (ownerTrack == nullptr || ownerClip == nullptr
            || ownerTrack->pitchAlgorithm != PitchAlgorithm::utau
            || foundCount != noteIds.size())
            return false;

        if (ownerClips.size()>1)
        {
            auto time=deltaSeconds; float low=-127,high=127;
            for(const auto* clip:ownerClips) for(const auto& note:clip->notes) if(includes(note.id))
            {time=std::max(time,-note.startSeconds);low=std::max(low,-note.midiNote);high=std::min(high,127-note.midiNote);}
            const auto pitch=juce::jlimit(low,high,semitones);
            if(std::abs(time)<1.e-9 && std::abs(pitch)<1.e-6f)return false;
            // A group spanning regions must stay rigid. Do not independently
            // insert/ripple one region, which would silently change the rhythm.
            if(std::abs(time)>1.e-9)
                for(const auto* clip:ownerClips) for(const auto& note:clip->notes) if(includes(note.id))
                    for(const auto& other:clip->notes) if(!includes(other.id)
                        && note.startSeconds+time<other.startSeconds+other.durationSeconds-1.e-9
                        && note.startSeconds+time+note.durationSeconds>other.startSeconds+1.e-9)
                    {
                        if(error)*error=juce::String::fromUTF8("无法整体移动：目标位置与未选音符重叠。选区和音符均已保留。");
                        return false;
                    }
            pushUndoLocked();
            for(auto* clip:ownerClips)
            {
                for(auto& note:clip->notes) if(includes(note.id))
                {
                    note.startSeconds+=time;note.midiNote+=pitch;
                    for(auto& point:note.pitchControlPoints)point.targetMidi=juce::jlimit(0.f,127.f,point.targetMidi+pitch);
                    for(auto& point:note.diffSingerPitchReference)point.targetMidi=juce::jlimit(0.f,127.f,point.targetMidi+pitch);
                    clip->durationSeconds=std::max(clip->durationSeconds,note.startSeconds+note.durationSeconds);
                }
                std::stable_sort(clip->notes.begin(),clip->notes.end(),[](const auto& a,const auto& b){return a.startSeconds<b.startSeconds;});
            }
            sendChangeMessage();return true;
        }

        auto phraseStart = std::numeric_limits<double>::max();
        auto phraseEnd = 0.0;
        auto minimumPitchDelta = -127.0f;
        auto maximumPitchDelta = 127.0f;
        for (const auto& note : ownerClip->notes)
            if (includes(note.id))
            {
                phraseStart = std::min(phraseStart, note.startSeconds);
                phraseEnd = std::max(phraseEnd,
                    note.startSeconds + note.durationSeconds);
                minimumPitchDelta = std::max(minimumPitchDelta, -note.midiNote);
                maximumPitchDelta = std::min(maximumPitchDelta, 127.0f - note.midiNote);
            }
        if (phraseStart == std::numeric_limits<double>::max()) return false;

        const auto phraseDuration = std::max(0.01, phraseEnd - phraseStart);
        auto destination = std::max(0.0, phraseStart + deltaSeconds);
        const auto appliedPitch = juce::jlimit(
            minimumPitchDelta, maximumPitchDelta, semitones);

        // Treat the selected notes as one phrase.  UTAU is monophonic, so a
        // time collision is meaningful regardless of the displayed pitch row.
        auto collisionStart = std::numeric_limits<double>::max();
        const auto destinationEnd = destination + phraseDuration;
        for (const auto& note : ownerClip->notes)
            if (!includes(note.id)
                && note.startSeconds < destinationEnd - 1.0e-9
                && note.startSeconds + note.durationSeconds > destination + 1.0e-9)
                collisionStart = std::min(collisionStart, note.startSeconds);

        const auto insertsAtCollision =
            collisionStart != std::numeric_limits<double>::max();
        if (insertsAtCollision)
        {
            // A move is a cut followed by an insert, not a copy followed by
            // an insert.  When the target lies to the right, removing the
            // phrase first moves that target left by exactly phraseDuration.
            destination = collisionStart >= phraseEnd - 1.0e-9
                ? collisionStart - phraseDuration : collisionStart;
        }
        const auto appliedTime = destination - phraseStart;
        changed = std::abs(appliedTime) > 1.0e-9
            || std::abs(appliedPitch) > 1.0e-6f || insertsAtCollision;
        if (!changed) return false;

        pushUndoLocked();
        if (insertsAtCollision)
        {
            // Close the source slot first, then open an equal-sized slot at
            // the destination.  Notes after both locations therefore keep
            // their original absolute positions and no extra gap accumulates.
            for (auto& note : ownerClip->notes)
                if (!includes(note.id)
                    && note.startSeconds >= phraseEnd - 1.0e-9)
                    note.startSeconds -= phraseDuration;
            for (auto& note : ownerClip->notes)
                if (!includes(note.id)
                    && note.startSeconds >= destination - 1.0e-9)
                    note.startSeconds += phraseDuration;
        }

        for (auto& note : ownerClip->notes)
            if (includes(note.id))
            {
                note.startSeconds += appliedTime;
                note.midiNote = juce::jlimit(0.0f, 127.0f,
                                             note.midiNote + appliedPitch);
                for (auto& point : note.pitchControlPoints)
                    point.targetMidi = juce::jlimit(0.0f, 127.0f,
                        point.targetMidi + appliedPitch);
                for (auto& point : note.diffSingerPitchReference)
                    point.targetMidi = juce::jlimit(0.0f, 127.0f,
                        point.targetMidi + appliedPitch);
            }

        std::stable_sort(ownerClip->notes.begin(), ownerClip->notes.end(),
            [](const auto& left, const auto& right)
            {
                return left.startSeconds < right.startSeconds;
            });
        for (const auto& note : ownerClip->notes)
            ownerClip->durationSeconds = std::max(ownerClip->durationSeconds,
                note.startSeconds + note.durationSeconds);
    }
    if (changed) sendChangeMessage();
    return changed;
}

void ProjectModel::setNotesMidi(const std::vector<juce::String>& noteIds, float midiNote)
{
    const auto target = juce::jlimit(0.0f, 127.0f, midiNote);
    const auto includes = [&](const juce::String& id)
    {
        return std::find(noteIds.begin(), noteIds.end(), id) != noteIds.end();
    };
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (const auto& track : project.tracks)
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    changed = changed || (includes(note.id)
                        && std::abs(note.midiNote - target) > 1.0e-6f);
        if (!changed) return;
        pushUndoLocked();
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (includes(note.id))
                    {
                        const auto applied = target - note.midiNote;
                        note.midiNote = target;
                        for (auto& point : note.pitchControlPoints)
                            point.targetMidi = juce::jlimit(0.0f, 127.0f,
                                point.targetMidi + applied);
                        for (auto& point : note.diffSingerPitchReference)
                            point.targetMidi = juce::jlimit(0.0f, 127.0f,
                                point.targetMidi + applied);
                    }
    }
    sendChangeMessage();
}

void ProjectModel::averageNotesMidi(const std::vector<juce::String>& noteIds)
{
    const auto includes = [&](const juce::String& id)
    {
        return std::find(noteIds.begin(), noteIds.end(), id) != noteIds.end();
    };
    auto sum = 0.0;
    auto count = 0;
    {
        const juce::ScopedLock guard(lock);
        for (const auto& track : project.tracks)
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    if (includes(note.id))
                    {
                        sum += note.midiNote;
                        ++count;
                    }
    }
    if (count > 0) setNotesMidi(noteIds, static_cast<float>(sum / count));
}

void ProjectModel::quantizeNotesMidi(const std::vector<juce::String>& noteIds,
                                     float stepSemitones)
{
    const auto step = juce::jlimit(0.01f, 12.0f, stepSemitones);
    const auto includes = [&](const juce::String& id)
    {
        return std::find(noteIds.begin(), noteIds.end(), id) != noteIds.end();
    };
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (const auto& track : project.tracks)
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    if (includes(note.id))
                    {
                        const auto target = juce::jlimit(0.0f, 127.0f,
                            std::round(note.midiNote / step) * step);
                        changed = changed || std::abs(note.midiNote - target) > 1.0e-6f;
                    }
        if (!changed) return;
        pushUndoLocked();
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (includes(note.id))
                    {
                        const auto target = juce::jlimit(0.0f, 127.0f,
                            std::round(note.midiNote / step) * step);
                        const auto applied = target - note.midiNote;
                        note.midiNote = target;
                        for (auto& point : note.pitchControlPoints)
                            point.targetMidi = juce::jlimit(0.0f, 127.0f,
                                point.targetMidi + applied);
                        for (auto& point : note.diffSingerPitchReference)
                            point.targetMidi = juce::jlimit(0.0f, 127.0f,
                                point.targetMidi + applied);
                    }
    }
    sendChangeMessage();
}

void ProjectModel::removeNotesRippling(const std::vector<juce::String>& noteIds)
{
    if (noteIds.empty()) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
            {
                if (track.scoreReferenceOnly) continue;
                // The stretch the chosen notes take up, from the first start
                // to the last end.  What follows closes up against what came
                // before, whether either of those is a note or a silence.
                auto from = std::numeric_limits<double>::max();
                auto to = -std::numeric_limits<double>::max();
                for (const auto& note : clip.notes)
                    if (std::find(noteIds.begin(), noteIds.end(), note.id) != noteIds.end())
                    {
                        from = std::min(from, note.startSeconds);
                        to = std::max(to, note.startSeconds + note.durationSeconds);
                    }
                if (to <= from) continue;
                const auto span = to - from;
                if (!changed) pushUndoLocked();
                changed = true;
                std::erase_if(clip.notes, [&noteIds](const auto& note)
                {
                    return std::find(noteIds.begin(), noteIds.end(), note.id)
                        != noteIds.end();
                });
                for (auto& note : clip.notes)
                    if (note.startSeconds >= to - 1.0e-9)
                        note.startSeconds = std::max(0.0, note.startSeconds - span);
                auto needed = 0.0;
                for (const auto& note : clip.notes)
                    needed = std::max(needed, note.startSeconds + note.durationSeconds);
                clip.durationSeconds = std::max(0.01,
                    std::max(needed, clip.durationSeconds - span));
            }
        dropEmptyRecordedClipsLocked();
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::insertGapBeforeNote(const juce::String& noteId, double seconds)
{
    if (!std::isfinite(seconds) || seconds <= 0.0) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
        {
            if (track.scoreReferenceOnly) continue;
            // Where in the track the silence opens, in absolute seconds.  Only
            // the track holding the note is touched: a gap is an edit to one
            // part, not to the piece.
            auto at = -1.0;
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    if (note.id == noteId) at = clip.startSeconds + note.startSeconds;
            if (at < 0.0) continue;
            if (!changed) pushUndoLocked();
            changed = true;
            for (auto& clip : track.clips)
            {
                // A clip that begins after the point moves whole; the one the
                // note is in keeps its start and grows, with the notes from
                // there on carried along.
                if (clip.startSeconds >= at - 1.0e-9)
                {
                    clip.startSeconds += seconds;
                    continue;
                }
                const auto local = at - clip.startSeconds;
                auto moved = false;
                for (auto& note : clip.notes)
                    if (note.startSeconds >= local - 1.0e-9)
                    {
                        note.startSeconds += seconds;
                        moved = true;
                    }
                if (!moved) continue;
                auto needed = 0.0;
                for (const auto& note : clip.notes)
                    needed = std::max(needed, note.startSeconds + note.durationSeconds);
                clip.durationSeconds = std::max(needed, clip.durationSeconds + seconds);
            }
        }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::closeGapBeforeNote(const juce::String& noteId, double seconds)
{
    if (!std::isfinite(seconds) || seconds <= 0.0) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
        {
            auto at = -1.0;
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    if (note.id == noteId) at = clip.startSeconds + note.startSeconds;
            if (at < 0.0) continue;
            // Never past the front of the piece: the silence being closed is
            // only as long as there is room to close it into.
            const auto span = std::min(seconds, at);
            if (span <= 0.0) continue;
            if (!changed) pushUndoLocked();
            changed = true;
            for (auto& clip : track.clips)
            {
                if (clip.startSeconds >= at - 1.0e-9)
                {
                    clip.startSeconds = std::max(0.0, clip.startSeconds - span);
                    continue;
                }
                const auto local = at - clip.startSeconds;
                auto moved = false;
                for (auto& note : clip.notes)
                    if (note.startSeconds >= local - 1.0e-9)
                    {
                        note.startSeconds = std::max(0.0, note.startSeconds - span);
                        moved = true;
                    }
                if (!moved) continue;
                auto needed = 0.0;
                for (const auto& note : clip.notes)
                    needed = std::max(needed, note.startSeconds + note.durationSeconds);
                clip.durationSeconds = std::max(0.01,
                    std::max(needed, clip.durationSeconds - span));
            }
        }
    }
    if (changed) sendChangeMessage();
}

std::vector<juce::String> ProjectModel::notesOverlapping(
    const juce::String& clipId, double fromSeconds, double toSeconds) const
{
    std::vector<juce::String> found;
    if (toSeconds <= fromSeconds) return found;
    const juce::ScopedLock guard(lock);
    for (const auto& track : project.tracks)
        for (const auto& clip : track.clips)
        {
            if (clip.id != clipId) continue;
            for (const auto& note : clip.notes)
            {
                // Touching end to end is not overlapping: a phrase pasted
                // against the one before it replaces nothing.
                const auto start = clip.startSeconds + note.startSeconds;
                if (start < toSeconds - 1.0e-9
                    && start + note.durationSeconds > fromSeconds + 1.0e-9)
                    found.push_back(note.id);
            }
        }
    return found;
}

std::vector<juce::String> ProjectModel::insertNotes(
    const juce::String& clipId, const std::vector<NoteData>& noteTemplates,
    double absoluteStartSeconds)
{
    std::vector<juce::String> inserted;
    if (noteTemplates.empty()) return inserted;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                if (clip.id == clipId)
                {
                    if (clip.durationSeconds <= 0.0) return inserted;
                    const auto utauMode = track.pitchAlgorithm == PitchAlgorithm::utau;
                    // A UTAU phrase may extend the clip it lands in, and so
                    // may anything landing in a clip with no recording behind
                    // it -- that is a span of the timeline, not a length of
                    // audio, the same rule drawing a note follows.  A
                    // recording ends where its audio does, so there a note is
                    // still cropped to what can actually sound.
                    const auto mayStretch = utauMode || !clipIsRecording(clip);
                    const auto localOrigin = mayStretch
                        ? std::max(0.0, absoluteStartSeconds - clip.startSeconds)
                        : juce::jlimit(0.0, clip.durationSeconds,
                            absoluteStartSeconds - clip.startSeconds);
                    std::vector<NoteData> candidates;
                    candidates.reserve(noteTemplates.size());
                    for (const auto& noteTemplate : noteTemplates)
                    {
                        auto note = noteTemplate;
                        note.startSeconds = localOrigin
                            + std::max(0.0, noteTemplate.startSeconds);
                        if (mayStretch)
                        {
                            // Copy every musical and UTAU-specific field
                            // verbatim.  Only the new object's id changes.
                            candidates.push_back(std::move(note));
                            continue;
                        }
                        const auto remaining = clip.durationSeconds - note.startSeconds;
                        if (remaining < 0.01) continue;
                        note.durationSeconds = std::min(
                            std::max(0.01, noteTemplate.durationSeconds), remaining);
                        note.consonantSeconds = std::min(note.consonantSeconds,
                                                        note.durationSeconds);
                        for (auto& point : note.contour)
                            point.timeSeconds = juce::jlimit(0.0,
                                note.durationSeconds, point.timeSeconds);
                        for (auto& point : note.pitchControlPoints)
                            point.timeSeconds = juce::jlimit(0.0,
                                note.durationSeconds, point.timeSeconds);
                        for (auto& point : note.diffSingerPitchReference)
                            point.timeSeconds = juce::jlimit(0.0,
                                note.durationSeconds, point.timeSeconds);
                        for (auto& point : note.diffSingerPitchOffset)
                            point.timeSeconds = juce::jlimit(0.0,
                                note.durationSeconds, point.timeSeconds);
                        for (auto& marker : note.sibilantMarkers)
                            marker = juce::jlimit(0.0, note.durationSeconds, marker);
                        candidates.push_back(std::move(note));
                    }
                    if (candidates.empty()) return inserted;
                    pushUndoLocked();
                    if (utauMode)
                    {
                        const auto phraseStart = std::min_element(
                            candidates.begin(), candidates.end(),
                            [](const auto& left, const auto& right)
                            {
                                return left.startSeconds < right.startSeconds;
                            })->startSeconds;
                        auto phraseEnd = phraseStart;
                        for (const auto& note : candidates)
                            phraseEnd = std::max(phraseEnd,
                                note.startSeconds + note.durationSeconds);
                        const auto phraseDuration = std::max(0.01,
                                                            phraseEnd - phraseStart);
                        auto collisionStart = std::numeric_limits<double>::max();
                        for (const auto& existing : clip.notes)
                            if (existing.startSeconds < phraseEnd - 1.0e-9
                                && existing.startSeconds + existing.durationSeconds
                                    > phraseStart + 1.0e-9)
                                collisionStart = std::min(collisionStart,
                                                          existing.startSeconds);
                        if (collisionStart != std::numeric_limits<double>::max())
                        {
                            for (auto& existing : clip.notes)
                                if (existing.startSeconds >= collisionStart - 1.0e-9)
                                    existing.startSeconds += phraseDuration;
                            const auto align = collisionStart - phraseStart;
                            for (auto& note : candidates)
                                note.startSeconds += align;
                        }
                    }
                    else
                    {
                        candidates.front().connectedToPrevious = false;
                        candidates.back().connectedToNext = false;
                    }
                    inserted.reserve(candidates.size());
                    for (auto& note : candidates)
                    {
                        note.id = makeId("note");
                        inserted.push_back(note.id);
                        clip.notes.push_back(std::move(note));
                    }
                    std::stable_sort(clip.notes.begin(), clip.notes.end(),
                        [](const auto& left, const auto& right)
                        {
                            return left.startSeconds < right.startSeconds;
                        });
                    if (utauMode)
                        for (const auto& note : clip.notes)
                            clip.durationSeconds = std::max(clip.durationSeconds,
                                note.startSeconds + note.durationSeconds);
                    break;
                }
    }
    if (!inserted.empty()) sendChangeMessage();
    return inserted;
}

bool ProjectModel::cutNativeAudioNotes(const std::vector<juce::String>& ids,std::uint64_t document,std::uint64_t expectedRevision)
{
    const juce::ScopedLock guard(lock);
    if(documentSerial!=document||revision!=expectedRevision||ids.empty())return false;
    const std::set<juce::String> removed(ids.begin(),ids.end());
    const auto cut=[&](const NoteData& n){return removed.contains(n.id);};
    auto next=project;size_t count=0;
    for(auto& track:next.tracks){
        if(std::none_of(track.clips.begin(),track.clips.end(),[&](const auto& c){return std::any_of(c.notes.begin(),c.notes.end(),cut);}))continue;
        if(!trackShowsAllNativeRegions(track)||track.referenceOnly||track.scoreReferenceOnly)return false;
        const auto envelopes=nativeSharedEnvelopes(track);
        std::vector<ClipData> kept;
        for(auto& clip:track.clips){
            const auto n=std::count_if(clip.notes.begin(),clip.notes.end(),cut);
            if(!n){kept.push_back(std::move(clip));continue;}
            count+=size_t(n);
            for(auto& note:clip.notes){
                if(!exactMaterialOwner(clip,&note))return false;
                materializeNativeSharedEnvelope(note,envelopes);
            }
            // Keep the untouched layers in their original container, including
            // blank recordings and any independent envelopes on the parent.
            if(!clip.parts.empty()){
                std::set<juce::String> touched;
                for(auto& note:clip.notes){
                    note.clipPartId=exactMaterialOwner(clip,&note)->id;
                    if(cut(note))touched.insert(note.clipPartId);
                }
                auto children=expandedClipParts(clip);
                if(children.size()!=clip.parts.size())return false;
                for(size_t k=0;k<children.size();++k)if(touched.contains(clip.parts[k].id)){
                    auto& child=children[k];
                    if(std::all_of(child.notes.begin(),child.notes.end(),cut))continue;
                    auto remains=disconnectedNativeClip(child,ids);if(!remains)return false;
                    for(auto& piece:*remains){
                        if(std::all_of(piece.notes.begin(),piece.notes.end(),cut))continue;
                        if(std::any_of(piece.notes.begin(),piece.notes.end(),cut))return false;
                        piece.id=makeId("clip");piece.spliceLane=clip.spliceLane;piece.spliceLaneAssigned=clip.spliceLaneAssigned;
                        for(auto& n:piece.notes){n.clipPartId.clear();n.nativeLocalEnvelope=true;}
                        kept.push_back(std::move(piece));
                    }
                }
                std::erase_if(clip.notes,[&](const auto& note){return touched.contains(note.clipPartId);});
                std::erase_if(clip.parts,[&](const auto& part){return touched.contains(part.id);});
                if(!clip.parts.empty())kept.push_back(std::move(clip));
                continue;
            }
            // Remove physical source spans as well as note rectangles. Never
            // ripple later notes or change the original recording on disk.
            auto pieces=disconnectedNativeClip(clip,ids);if(!pieces)return false;
            bool first=true;
            for(auto& piece:*pieces){
                if(!piece.notes.empty()&&std::all_of(piece.notes.begin(),piece.notes.end(),cut))continue;
                if(std::any_of(piece.notes.begin(),piece.notes.end(),cut))return false;
                piece.id=first?clip.id:makeId("clip");first=false;
                for(auto& note:piece.notes){note.clipPartId.clear();note.nativeLocalEnvelope=true;}
                kept.push_back(std::move(piece));
            }
        }
        track.clips=std::move(kept);
        for(auto& clip:track.clips)for(auto& note:clip.notes){
            if(removed.contains(note.originallySoftPreviousNoteId)){note.connectedToPrevious=false;clip.glideConnectedFromPrevious=false;}
            if(removed.contains(note.originallySoftNextNoteId)){note.connectedToNext=false;clip.glideConnectedToNext=false;}
        }
    }
    if(count!=ids.size())return false;
    detachRemovedOwners(next,removed);pushUndoLocked();project=std::move(next);sendChangeMessage();return true;
}

std::vector<juce::String> ProjectModel::insertNativeAudioClips(
    const juce::String& trackId, const std::vector<ClipData>& templates,
    const std::vector<NativeConnection>& connections, double atSeconds,
    std::vector<NativeVirtualGroup> groups,std::vector<NativeLogicalTransition> transitions)
{
    std::vector<juce::String> inserted;
    if(templates.empty()||!std::isfinite(atSeconds)||atSeconds<0)return inserted;
    {
        const juce::ScopedLock guard(lock);
        const auto target=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==trackId;});
        if(target==project.tracks.end()||!trackShowsAllNativeRegions(*target)||target->referenceOnly)return inserted;
        std::map<juce::String,juce::String> noteIds,usageIds;
        for(const auto& c:templates){
            if(c.notes.empty()||!std::isfinite(c.durationSeconds)||c.durationSeconds<=0||!std::isfinite(c.startSeconds))return {};
            if(c.parts.empty()&&!c.sourceFile.existsAsFile())return {};
            std::set<juce::String> parts;
            for(const auto& part:c.parts)if(!part.sourceFile.existsAsFile()||part.id.isEmpty()||!parts.insert(part.id).second)return {};
            for(const auto& n:c.notes)if(n.id.isEmpty()||!noteIds.emplace(n.id,makeId("note")).second
                ||(!parts.empty()&&!parts.contains(n.clipPartId)))return {};
        }
        // Remap the entire graph before recording history. No pasted route
        // may refer back to an original endpoint, even on same-track paste.
        std::map<juce::String,juce::String> logicalIds,pitchIds;
        const auto remap=[&](juce::String& id){const auto i=noteIds.find(id);if(i==noteIds.end())return false;id=i->second;return true;};
        const auto remapProof=[&](auto& proof){
            auto& fresh=logicalIds[proof.logicalId];if(fresh.isEmpty())fresh=makeId("logical");proof.logicalId=fresh;
            return remap(proof.frontNoteId)&&remap(proof.backNoteId);
        };
        for(auto& group:groups){
            group.id=makeId("virtual");group.trackId=trackId;
            for(auto& id:group.orderedNoteIds)if(!remap(id))return {};
            for(auto& hop:group.hopPitchCurves)if(!remap(hop.leftNoteId)||!remap(hop.rightNoteId))return {};
            for(auto& win:group.handoverWindows)if(!remap(win.leftNoteId)||!remap(win.rightNoteId))return {};
            if(group.splitTransition&&!remapProof(*group.splitTransition))return {};
            for(auto& proof:group.extraSplitTransitions)if(!remapProof(proof))return {};
        }
        for(auto& item:transitions)if(!remapProof(item.evidence))return {};
        atSeconds=nativePasteStart(*target,templates,atSeconds);
        pushUndoLocked();
        for(auto& group:groups)project.nativeVirtualGroups.push_back(std::move(group));
        for(auto& item:transitions)project.logicalTransitions.push_back(std::move(item));
        const auto detach=[&](ClipData& owner){
            if(owner.nativePitchGroupId.isNotEmpty()){
                auto& fresh=pitchIds[owner.nativePitchGroupId];if(fresh.isEmpty())fresh=makeId("pitch");
                owner.nativePitchGroupId=fresh;
            }
            if(owner.materialSourceUsageGroupId.isNotEmpty()){
                auto& fresh=usageIds[owner.materialSourceUsageGroupId];if(fresh.isEmpty())fresh=makeId("usage");
                owner.materialSourceUsageGroupId=fresh;
            }
        };
        for(auto copy:templates)
        {
            copy.id=makeId("clip");copy.startSeconds+=atSeconds;
            detach(copy);std::map<juce::String,juce::String> parts;
            for(auto& part:copy.parts){detach(part);const auto old=part.id;part.id=makeId("part");parts.emplace(old,part.id);}
            for(auto& note:copy.notes)
            {
                note.id=noteIds.at(note.id);note.clipPartId=parts.empty()?juce::String{}:parts.at(note.clipPartId);
                for(auto* link:{&note.originallySoftNextNoteId,&note.originallySoftPreviousNoteId,&note.melodyneVowelNoteId})
                    *link=noteIds.contains(*link)?noteIds.at(*link):juce::String{};
                inserted.push_back(note.id);
            }
            target->clips.push_back(std::move(copy));
        }
        for(auto connection:connections)
        {
            const auto left=noteIds.find(connection.leftNoteId),right=noteIds.find(connection.rightNoteId);
            if(left==noteIds.end()||right==noteIds.end())continue;
            connection.id=makeId("connection");connection.leftNoteId=left->second;connection.rightNoteId=right->second;
            connection.boundarySeconds+=atSeconds;
            if(!connection.pitchCurveEndpointRelative)for(auto& p:connection.pitchCurve)p.timeSeconds+=atSeconds;
            for(auto& p:connection.amplitudeCurve)p.timeSeconds+=atSeconds;
            project.nativeConnections.push_back(std::move(connection));
        }
    }
    if(!inserted.empty())sendChangeMessage();
    return inserted;
}

std::vector<juce::String> ProjectModel::duplicateNotes(
    const std::vector<juce::String>& noteIds, const juce::String& targetClipId,
    double absoluteStartSeconds)
{
    const auto data = snapshot();
    const auto native = copyNativeAudioNotes(data, noteIds);
    if (!native.clips.empty())
    {
        juce::String targetTrack;
        for (const auto& track : data.tracks) for (const auto& clip : track.clips)
            if (clip.id == targetClipId || (targetClipId.isEmpty()
                && std::any_of(clip.notes.begin(),clip.notes.end(),[&](const auto& n){return n.id==noteIds.front();})))
                targetTrack=track.id;
        return insertNativeAudioClips(targetTrack,native.clips,native.connections,absoluteStartSeconds,native.groups,native.transitions);
    }
    std::vector<std::pair<double, NoteData>> found;
    juce::String destination = targetClipId;
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
                if (std::find(noteIds.begin(), noteIds.end(), note.id) != noteIds.end())
                {
                    if (destination.isEmpty()) destination = clip.id;
                    found.emplace_back(clip.startSeconds + note.startSeconds, note);
                }
    if (found.empty() || destination.isEmpty()) return {};
    std::stable_sort(found.begin(), found.end(), [](const auto& left, const auto& right)
    {
        return left.first < right.first;
    });
    const auto origin = found.front().first;
    std::vector<NoteData> templates;
    templates.reserve(found.size());
    for (auto& [absolute, note] : found)
    {
        note.startSeconds = absolute - origin;
        templates.push_back(std::move(note));
    }
    return insertNotes(destination, templates, absoluteStartSeconds);
}

void ProjectModel::resizeNote(const juce::String& noteId, double newStart, double newDuration)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
        {
            for (auto& clip : track.clips)
            {
                for (auto& note : clip.notes)
                {
                    if (note.id == noteId)
                    {
                        pushUndoLocked();
                        const auto oldStart = note.startSeconds;
                        const auto oldDuration = std::max(0.01, note.durationSeconds);
                        const auto oldEnd = oldStart + oldDuration;
                        auto otherEnd = 0.0;
                        for (const auto& candidate : clip.notes)
                            if (candidate.id != noteId)
                                otherEnd = std::max(otherEnd,
                                    candidate.startSeconds + candidate.durationSeconds);
                        const auto wasTail = oldEnd >= otherEnd - 1.0e-6
                            && oldEnd >= clip.durationSeconds - 0.002;
                        const auto targetDuration = std::max(0.01, newDuration);
                        const auto oldAttack = juce::jlimit(0.0, oldDuration,
                            note.consonantSeconds);
                        const auto newAttack = std::min(oldAttack, targetDuration);
                        const auto remapTime = [&](double time)
                        {
                            // A negative UTAU head anchor belongs to the
                            // preutterance before the nominal note.  Resizing
                            // the note body must not collapse it back to zero.
                            if (time < 0.0) return time;
                            const auto clamped = juce::jlimit(0.0, oldDuration, time);
                            if (clamped <= oldAttack || oldDuration <= oldAttack + 1.0e-9)
                                return oldAttack > 1.0e-9
                                    ? clamped * newAttack / oldAttack : 0.0;
                            return newAttack + (clamped - oldAttack)
                                * (targetDuration - newAttack) / (oldDuration - oldAttack);
                        };
                        for (auto& point : note.contour)
                            point.timeSeconds = remapTime(point.timeSeconds);
                        for (auto& point : note.pitchControlPoints)
                            point.timeSeconds = remapTime(point.timeSeconds);
                        for (auto& point : note.diffSingerPitchReference)
                            point.timeSeconds = remapTime(point.timeSeconds);
                        for (auto& point : note.diffSingerPitchOffset)
                            point.timeSeconds = remapTime(point.timeSeconds);
                        mapDiffSingerParameterTimes(note,remapTime);
                        for (auto& marker : note.sibilantMarkers)
                            marker = remapTime(marker);
                        note.startSeconds = std::max(0.0, newStart);
                        note.durationSeconds = targetDuration;
                        note.consonantSeconds = newAttack;
                        if (wasTail)
                            clip.durationSeconds = std::max(0.01,
                                std::max(otherEnd, note.startSeconds + note.durationSeconds));
                        changed = true;
                        break;
                    }
                }
                if (changed) break;
            }
            if (changed) break;
        }
    }
    if (changed) sendChangeMessage();
}

std::vector<juce::String> ProjectModel::splitNativeNotesAt(
    const std::vector<juce::String>& noteIds, double absoluteSeconds)
{
    if (noteIds.empty() || !std::isfinite(absoluteSeconds)) return {};
    std::vector<juce::String> created;
    {
        const juce::ScopedLock guard(lock);
        std::vector<std::pair<juce::String, double>> cuts;
        const std::set<juce::String> wanted(noteIds.begin(), noteIds.end());
        for (const auto& track : project.tracks) for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
            {
                if (!wanted.contains(note.id)) continue;
                const auto local = absoluteSeconds - clip.startSeconds - note.startSeconds;
                if (!trackShowsAllNativeRegions(track) || track.referenceOnly || note.nativeUnpitched
                    || note.pronunciationKind != PronunciationKind::normal || note.nativeScoreMaterialAligned
                    || note.materialAudioId.isNotEmpty() || note.materialRegionId.isNotEmpty()
                    || (note.connectedToPrevious && note.originallySoftPreviousNoteId.isEmpty())
                    || (note.connectedToNext && note.originallySoftNextNoteId.isEmpty())
                    || !(local > std::max(.01, note.consonantSeconds) && local < note.durationSeconds - .01)) return {};
                if (std::any_of(cuts.begin(), cuts.end(), [&](const auto& cut) { return cut.first == note.id; })) return {};
                cuts.emplace_back(note.id, local);
            }
        if (cuts.size() != wanted.size()) return {};
        for (const auto& edge : project.nativeConnections)
            if (wanted.contains(edge.leftNoteId) || wanted.contains(edge.rightNoteId)) return {};
        for (const auto& group : project.nativeVirtualGroups)
            if (std::any_of(group.orderedNoteIds.begin(), group.orderedNoteIds.end(),
                    [&](const auto& id) { return wanted.contains(id); })) return {};
        ProjectModel draft;
        draft.project = project;
        draft.suppressNestedUndo = true;
        for (const auto& [id, local] : cuts)
        {
            auto right = draft.splitNote(id, local);
            if (right.isEmpty()) return {};
            // F6 cuts a continuous take. Keep the phrase linked until its
            // separation type is explicitly switched; generic score splitting
            // and old documents retain their own defaults.
            for(auto& lane:draft.project.tracks)for(auto& owner:lane.clips)for(auto& n:owner.notes){
                if(n.id==id&&n.originallySoftNextNoteId==right)n.connectedToNext=true;
                if(n.id==right&&n.originallySoftPreviousNoteId==id)n.connectedToPrevious=true;
            }
            created.push_back(std::move(right));
        }
        pushUndoLocked();
        project = std::move(draft.project);
    }
    sendChangeMessage();
    return created;
}

// Find alternating peaks and troughs by their total prominence. Testing each
// adjacent sample's slope would lose normal vibrato on a 5-10 ms pitch grid.
static std::vector<double> sourceTrillCuts(const NoteData& note, const ClipData& source)
{
    struct Sample { double time, cents; };
    std::vector<double> cuts;
    std::vector<Sample> run;
    const auto flush = [&] {
        if (run.size() < 3) { run.clear(); return; }
        constexpr double prominence = 20., minHalfPeriod = .027, maxHalfPeriod = .27;
        Sample hi = run.front(), lo = hi;
        int direction = 0;
        std::vector<Sample> turns;
        for (const auto p : run)
        {
            if (direction >= 0 && p.cents > hi.cents) hi = p;
            if (direction <= 0 && p.cents < lo.cents) lo = p;
            if (direction > 0 && hi.cents - p.cents >= prominence)
            { turns.push_back(hi); lo = p; direction = -1; }
            else if (direction < 0 && p.cents - lo.cents >= prominence)
            { turns.push_back(lo); hi = p; direction = 1; }
            else if (direction == 0 && hi.cents - lo.cents >= prominence)
                direction = hi.time > lo.time ? 1 : -1;
        }
        for (size_t i = 1; i < turns.size(); ++i)
        {
            const auto spacing = turns[i].time - turns[i - 1].time;
            if (spacing < minHalfPeriod || spacing > maxHalfPeriod) continue;
            for (const auto t : {turns[i - 1].time, turns[i].time})
                if (t > std::max(.01, note.consonantSeconds) && t < note.durationSeconds - .01
                    && (cuts.empty() || t - cuts.back() >= minHalfPeriod))
                    cuts.push_back(t);
        }
        run.clear();
    };
    const auto step = [&](double time, double cents, bool voiced) {
        if (!voiced || !std::isfinite(cents)) { flush(); return; }
        run.push_back({time, cents});
    };
    if (source.nativeSourcePitch && !source.nativeSourcePitch->empty())
    {
        const auto map = nativeClipClock(source);
        const auto first = source.sourceOffsetSeconds + nativeSourceTimeAt(map, note.startSeconds);
        const auto last = source.sourceOffsetSeconds + nativeSourceTimeAt(map, note.startSeconds + note.durationSeconds);
        const auto& pitch = *source.nativeSourcePitch;
        auto p = std::lower_bound(pitch.begin(), pitch.end(), first,
            [](const auto& frame, double t) { return frame.sourceSeconds < t; });
        for (; p != pitch.end() && p->sourceSeconds <= last; ++p)
            step(nativeTargetTimeAt(map, p->sourceSeconds - source.sourceOffsetSeconds) - note.startSeconds,
                 p->midi * 100., p->voiced);
    }
    else for (const auto& p : note.contour)
        step(p.timeSeconds, p.relativeCents, p.voiced);
    flush();
    return cuts;
}

std::vector<juce::String> ProjectModel::separateNotesAsTrills(const std::vector<juce::String>& noteIds)
{
    std::vector<juce::String> created;
    const std::set<juce::String> wanted(noteIds.begin(), noteIds.end());
    const auto initialRevision=revisionNumber(),initialDocument=documentIdentity();
    const auto snap = snapshot();
    for(const auto& group:snap.nativeVirtualGroups)for(const auto& id:group.orderedNoteIds)if(wanted.contains(id))return {};
    for(const auto& edge:snap.nativeConnections)if(wanted.contains(edge.leftNoteId)||wanted.contains(edge.rightNoteId))return {};
    ProjectModel draft;
    draft.project = snap;
    draft.suppressNestedUndo = true;
    for (const auto& track : snap.tracks) for (const auto& clip : track.clips) for (const auto& note : clip.notes)
    {
        if (!wanted.contains(note.id) || track.scoreReferenceOnly || track.referenceOnly || !trackShowsAllNativeRegions(track)
            || note.nativeUnpitched || note.pronunciationKind != PronunciationKind::normal
            || note.materialAudioId.isNotEmpty() || note.materialRegionId.isNotEmpty() || note.nativeScoreMaterialAligned) continue;
        std::vector<double> cuts;
        if(clip.parts.empty())cuts=sourceTrillCuts(note,clip);
        else for(const auto& source:expandedClipParts(clip,true))
            if(std::any_of(source.notes.begin(),source.notes.end(),[&](const auto& n){return n.id==note.id;})){
                cuts=sourceTrillCuts(note,source);break;
            }
        std::sort(cuts.begin(), cuts.end(), std::greater<double>());
        for (const auto cut : cuts)
        {
            auto right = draft.splitNote(note.id, cut);
            if (right.isEmpty()) return {};
            created.push_back(right);
        }
    }
    if (created.empty()) return {};
    {
        const juce::ScopedLock guard(lock);
        if(revision!=initialRevision||documentSerial!=initialDocument)return {};
        pushUndoLocked();
        project = std::move(draft.project);
    }
    sendChangeMessage();
    return created;
}

juce::String ProjectModel::splitNote(const juce::String& noteId, double localSeconds)
{
    if (!std::isfinite(localSeconds)) return {};
    juce::String createdId;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
        {
            for (auto& clip : track.clips)
            {
                for (std::size_t noteIndex = 0; noteIndex < clip.notes.size(); ++noteIndex)
                {
                    if (clip.notes[noteIndex].id != noteId) continue;
                    if (track.scoreReferenceOnly) return {};
                    const auto original = clip.notes[noteIndex];
                    const auto split = juce::jlimit(0.01,
                        std::max(0.01, original.durationSeconds - 0.01), localSeconds);
                    if (split <= 0.0099 || split >= original.durationSeconds - 0.0099)
                        return {};

                    const auto evaluate = [&](double time)
                    {
                        PitchPoint result;
                        result.timeSeconds = time;
                        if (original.contour.empty()) return result;
                        const auto right = std::lower_bound(original.contour.begin(),
                            original.contour.end(), time,
                            [](const PitchPoint& point, double value)
                            {
                                return point.timeSeconds < value;
                            });
                        const auto rightIndex = static_cast<std::size_t>(right == original.contour.end()
                            ? original.contour.size() - 1 : right - original.contour.begin());
                        const auto leftIndex = rightIndex > 0
                            && original.contour[rightIndex].timeSeconds > time
                                ? rightIndex - 1 : rightIndex;
                        const auto& left = original.contour[leftIndex];
                        const auto& next = original.contour[rightIndex];
                        const auto amount = next.timeSeconds > left.timeSeconds
                            ? static_cast<float>(juce::jlimit(0.0, 1.0,
                                (time - left.timeSeconds)
                                    / (next.timeSeconds - left.timeSeconds))) : 0.0f;
                        result.relativeCents = left.relativeCents
                            + (next.relativeCents - left.relativeCents) * amount;
                        result.withoutVibratoCents = left.withoutVibratoCents
                            + (next.withoutVibratoCents - left.withoutVibratoCents) * amount;
                        result.voiced = left.voiced && next.voiced;
                        result.manualTargetCents = left.manualTargetCents
                            + (next.manualTargetCents - left.manualTargetCents) * amount;
                        result.hasManualTarget = left.hasManualTarget && next.hasManualTarget;
                        return result;
                    };

                    auto left = original;
                    auto right = original;
                    right.utauPitchAttackOffset.reset();
                    left.durationSeconds = split;
                    const auto cut=split/original.durationSeconds;
                    for(size_t i=0;i<original.wcsTone.lanes.size();++i)
                    {
                        auto lane=original.wcsTone.lanes[i];if(lane.points.empty())continue;
                        lane.enabled=true;const float y=lane.at(cut);
                        auto& a=left.wcsTone.lanes[i].points;auto& b=right.wcsTone.lanes[i].points;
                        a.clear();b.clear();b.emplace_back(0.,y);
                        for(auto [x,v]:lane.points)if(x<cut)a.emplace_back(x/cut,v);else if(x>cut)b.emplace_back((x-cut)/(1.-cut),v);
                        a.emplace_back(1.,y);
                    }
                    left.spliceFadeOut=0.;right.spliceFadeIn=0.;
                    left.consonantSeconds = std::min(original.consonantSeconds, split);
                    left.connectedToNext = false;
                    right.id = makeId("note");
                    createdId = right.id;
                    right.startSeconds = original.startSeconds + split;
                    right.durationSeconds = original.durationSeconds - split;
                    right.consonantSeconds = original.consonantSeconds > split
                        ? original.consonantSeconds - split : 0.0;
                    right.connectedToPrevious = false;

                    std::vector<SourceTimePoint> frozenClock;
                    if (trackShowsAllNativeRegions(track))
                    {
                        // A note split leaves one continuous recording. Record
                        // the exact pair so the separation-type tool can safely
                        // switch it to a reciprocal soft join (and back).
                        right.originallySoftPreviousNoteId=left.id;
                        left.originallySoftNextNoteId=right.id;
                        const auto sources = expandedClipParts(clip, true);
                        const auto source = std::find_if(sources.begin(), sources.end(), [&](const auto& part)
                            { return std::any_of(part.notes.begin(), part.notes.end(),
                                [&](const auto& value) { return value.id == noteId; }); });
                        if (source != sources.end())
                        {
                            if(source->sourceTimeMap.empty()){
                                auto clock=nativeClipClock(*source);
                                if(clock.size()>2&&source->audioLength()>0.){
                                    const auto rate=clock.back().sourceSeconds/source->audioLength();
                                    if(std::any_of(clock.begin(),clock.end(),[&](const auto& p){return std::abs(p.sourceSeconds-(p.targetSeconds-source->audioStartSeconds)*rate)>1.e-8;}))
                                        frozenClock=std::move(clock);
                                }
                            }
                            bindNativeNoteSource(left, *source);
                            bindNativeNoteSource(right, *source);
                        }
                        // Retain interpolation guards outside each fragment instead
                        // of replacing the original eased segment with a chord.
                        for(auto& curve:right.utauFlagCurves)if(!isDiffSingerParameter(curve.flag))
                            for(auto& p:curve.points)p.timeSeconds-=split;
                    }

                    left.contour.clear();
                    right.contour.clear();
                    for (const auto& point : original.contour)
                    {
                        if (point.timeSeconds < split - 1.0e-8)
                            left.contour.push_back(point);
                        if (point.timeSeconds > split + 1.0e-8)
                        {
                            auto shifted = point;
                            shifted.timeSeconds -= split;
                            right.contour.push_back(shifted);
                        }
                    }
                    auto boundary = evaluate(split);
                    boundary.timeSeconds = split;
                    left.contour.push_back(boundary);
                    boundary.timeSeconds = 0.0;
                    right.contour.insert(right.contour.begin(), boundary);

                    left.pitchControlPoints.clear();
                    right.pitchControlPoints.clear();
                    if (!original.pitchControlPoints.empty())
                    {
                        const auto controlPitchAt = [&](double time)
                        {
                            const auto found = std::upper_bound(
                                original.pitchControlPoints.begin(),
                                original.pitchControlPoints.end(), time,
                                [](double value, const PitchCurveEditPoint& point)
                                {
                                    return value < point.timeSeconds;
                                });
                            if (found == original.pitchControlPoints.begin())
                                return found->targetMidi;
                            if (found == original.pitchControlPoints.end())
                                return original.pitchControlPoints.back().targetMidi;
                            const auto& before = *(found - 1);
                            const auto amount = found->timeSeconds > before.timeSeconds
                                ? static_cast<float>((time - before.timeSeconds)
                                    / (found->timeSeconds - before.timeSeconds)) : 0.0f;
                            return before.targetMidi
                                + (found->targetMidi - before.targetMidi) * amount;
                        };
                        for (const auto& point : original.pitchControlPoints)
                        {
                            if (point.timeSeconds < split - 1.0e-8)
                                left.pitchControlPoints.push_back(point);
                            if (point.timeSeconds > split + 1.0e-8)
                            {
                                auto shifted = point;
                                shifted.timeSeconds -= split;
                                right.pitchControlPoints.push_back(shifted);
                            }
                        }
                        const auto boundaryPitch = controlPitchAt(split);
                        left.pitchControlPoints.push_back({ split, boundaryPitch });
                        right.pitchControlPoints.insert(right.pitchControlPoints.begin(),
                            { 0.0, boundaryPitch });
                    }

                    std::erase_if(left.utauFlagCurves,[](const auto& c){return isDiffSingerParameter(c.flag);});
                    std::erase_if(right.utauFlagCurves,[](const auto& c){return isDiffSingerParameter(c.flag);});
                    for(const auto& c:original.utauFlagCurves) if(isDiffSingerParameter(c.flag) && !c.flag.startsWith("DS:PTS:") && !c.points.empty()) {
                        FlagCurve a{c.flag,{}},b{c.flag,{}};
                        for(auto p:c.points) {
                            if(p.timeSeconds<split) a.points.push_back(p);
                            if(p.timeSeconds>split) {p.timeSeconds-=split;b.points.push_back(p);}
                        }
                        const auto value=flagCurveValueAt(c.points,split);
                        a.points.push_back({split,value});b.points.insert(b.points.begin(),{0,value});
                        left.utauFlagCurves.push_back(std::move(a));right.utauFlagCurves.push_back(std::move(b));
                    }
                    left.diffSingerPitchOffset.clear();right.diffSingerPitchOffset.clear();
                    if (!original.diffSingerPitchOffset.empty())
                    {
                        for (const auto& p : original.diffSingerPitchOffset)
                        {
                            if (p.timeSeconds<split) left.diffSingerPitchOffset.push_back(p);
                            if (p.timeSeconds>split) { auto q=p;q.timeSeconds-=split;right.diffSingerPitchOffset.push_back(q); }
                        }
                        const auto value=diffSingerPitchOffsetAt(original,split);
                        left.diffSingerPitchOffset.push_back({split,value,PitchCurveShape::linear});
                        right.diffSingerPitchOffset.insert(right.diffSingerPitchOffset.begin(),{0,value,PitchCurveShape::linear});
                    }
                    left.diffSingerPitchReference.clear();
                    right.diffSingerPitchReference.clear();
                    if (!original.diffSingerPitchReference.empty())
                    {
                        for (const auto& point : original.diffSingerPitchReference)
                        {
                            if (point.timeSeconds < split) left.diffSingerPitchReference.push_back(point);
                            if (point.timeSeconds > split)
                            {
                                auto shifted = point; shifted.timeSeconds -= split;
                                right.diffSingerPitchReference.push_back(shifted);
                            }
                        }
                        const auto midi = evaluatePitchCurve(original.diffSingerPitchReference, split);
                        left.diffSingerPitchReference.push_back({split, midi, PitchCurveShape::linear});
                        right.diffSingerPitchReference.insert(right.diffSingerPitchReference.begin(),
                            {0.0, midi, PitchCurveShape::linear});
                    }

                    left.nativeEnvelope=backend::slicedNativeEnvelope(original.nativeEnvelope,0,split/original.durationSeconds);
                    right.nativeEnvelope=backend::slicedNativeEnvelope(original.nativeEnvelope,split/original.durationSeconds,1);
                    left.amplitudeEnvelope.clear();
                    right.amplitudeEnvelope.clear();
                    if (!original.amplitudeEnvelope.empty())
                    {
                        const auto amplitudeAt = [&](double time)
                        {
                            const auto found = std::upper_bound(
                                original.amplitudeEnvelope.begin(),
                                original.amplitudeEnvelope.end(), time,
                                [](double value, const AmplitudeEnvelopePoint& point)
                                {
                                    return value < point.timeSeconds;
                                });
                            if (found == original.amplitudeEnvelope.begin())
                                return found->gainDb;
                            if (found == original.amplitudeEnvelope.end())
                                return original.amplitudeEnvelope.back().gainDb;
                            const auto& before = *(found - 1);
                            const auto span = found->timeSeconds - before.timeSeconds;
                            const auto amount = span > 1.0e-9
                                ? static_cast<float>(juce::jlimit(0.0, 1.0,
                                    (time - before.timeSeconds) / span)) : 0.0f;
                            return backend::envelopeDbBetween(before.gainDb,
                                found->gainDb, amount, before.linearToNext);
                        };
                        // Whether the stretch the cut lands in runs straight in
                        // amplitude: the half after the cut carries on that way.
                        const auto cutStretchIsLinear = [&]
                        {
                            const auto found = std::upper_bound(
                                original.amplitudeEnvelope.begin(),
                                original.amplitudeEnvelope.end(), split,
                                [](double value, const AmplitudeEnvelopePoint& point)
                                {
                                    return value < point.timeSeconds;
                                });
                            return found != original.amplitudeEnvelope.begin()
                                && found != original.amplitudeEnvelope.end()
                                && (found - 1)->linearToNext;
                        }();
                        for (const auto& point : original.amplitudeEnvelope)
                        {
                            if (point.timeSeconds < split - 1.0e-8)
                                left.amplitudeEnvelope.push_back(point);
                            if (point.timeSeconds > split + 1.0e-8)
                            {
                                auto shifted = point;
                                shifted.timeSeconds -= split;
                                right.amplitudeEnvelope.push_back(shifted);
                            }
                        }
                        const auto boundaryGain = amplitudeAt(split);
                        const auto explicitCut = std::any_of(original.amplitudeEnvelope.begin(), original.amplitudeEnvelope.end(),
                            [split](const auto& p) { return std::abs(p.timeSeconds - split) < 1.e-8; });
                        left.amplitudeEnvelope.push_back({ split, boundaryGain, cutStretchIsLinear, explicitCut });
                        right.amplitudeEnvelope.insert(right.amplitudeEnvelope.begin(),
                            { 0.0, boundaryGain, cutStretchIsLinear, explicitCut });
                    }

                    left.sibilantMarkers.clear();
                    right.sibilantMarkers.clear();
                    for (const auto marker : original.sibilantMarkers)
                        if (marker <= split) left.sibilantMarkers.push_back(marker);
                        else right.sibilantMarkers.push_back(marker - split);

                    pushUndoLocked();
                    if(trackShowsAllNativeRegions(track))rememberNativeTrimSources(clip);
                    if(!frozenClock.empty()){
                        if(clip.parts.empty())clip.sourceTimeMap=std::move(frozenClock);
                        else for(auto& part:clip.parts)if(part.id==original.clipPartId){
                            for(auto& p:frozenClock)p.targetSeconds-=part.startSeconds;
                            part.sourceTimeMap=std::move(frozenClock);break;
                        }
                    }
                    if(trackShowsAllNativeRegions(track)&&right.originallySoftNextNoteId.isNotEmpty())
                        for(auto& sibling:track.clips)for(auto& next:sibling.notes)if(next.id==right.originallySoftNextNoteId&&next.originallySoftPreviousNoteId==original.id)
                            next.originallySoftPreviousNoteId=right.id;
                    clip.notes[noteIndex] = std::move(left);
                    clip.notes.insert(clip.notes.begin()
                        + static_cast<std::ptrdiff_t>(noteIndex + 1), std::move(right));
                    break;
                }
                if (createdId.isNotEmpty()) break;
            }
            if (createdId.isNotEmpty()) break;
        }
    }
    if (createdId.isNotEmpty()) sendChangeMessage();
    return createdId;
}

bool ProjectModel::canJoinNativeNotes(const juce::String& a,const juce::String& b) const
{
    const juce::ScopedLock guard(lock);
    if(nativeFragmentJoin(project,a,b))return true;
    for(const auto& track:project.tracks)for(const auto& clip:track.clips)
        if(planNativeNoteJoin(track,clip,a,b))return true;
    return false;
}

bool ProjectModel::nativeFragmentJoinable(const juce::String& a,const juce::String& b) const
{
    const juce::ScopedLock guard(lock);return nativeFragmentJoin(project,a,b).has_value();
}

juce::String ProjectModel::joinNativeNotes(const juce::String& a,const juce::String& b)
{
    juce::String kept,removed;
    {
        const juce::ScopedLock guard(lock);
        if(const auto fragment=nativeFragmentJoin(project,a,b))
        {
            auto draft=project;juce::String issue;
            if(!applyNativeFragmentJoin(draft,*fragment,issue))return {};
            pushUndoLocked();project=std::move(draft);sendChangeMessage();return fragment->keep;
        }
        for(auto& track:project.tracks)for(auto& clip:track.clips)
            if(kept.isEmpty())if(auto joined=planNativeNoteJoin(track,clip,a,b))
            {
                kept=std::any_of(joined->notes.begin(),joined->notes.end(),[&](const auto& n){return n.id==a;})?a:b;
                removed=kept==a?b:a;pushUndoLocked();clip=std::move(*joined);
            }
        if(kept.isEmpty())return {};
        std::erase_if(project.nativeConnections,[&](const auto& c){return(c.leftNoteId==kept&&c.rightNoteId==removed)||(c.leftNoteId==removed&&c.rightNoteId==kept);});
        for(auto& c:project.nativeConnections){if(c.leftNoteId==removed)c.leftNoteId=kept;if(c.rightNoteId==removed)c.rightNoteId=kept;}
    }
    sendChangeMessage();return kept;
}

std::vector<juce::String> ProjectModel::removeNativeSeparations(
    const juce::String& leftId, const juce::String& rightId,
    const std::vector<juce::String>& selectedNoteIds)
{
    struct Seam { juce::String left, right; double time; };
    std::vector<juce::String> kept;
    {
        const juce::ScopedLock guard(lock);
        const std::set<juce::String> selected(selectedNoteIds.begin(), selectedNoteIds.end());
        const bool batch = selected.contains(leftId);
        std::vector<Seam> seams;
        bool foundAnchor = false;
        const auto protectedNote = [&](const NoteData& n) {
            return n.nativeUnpitched || n.pronunciationKind != PronunciationKind::normal
                || n.nativeScoreMaterialAligned || n.materialAudioId.isNotEmpty() || n.materialRegionId.isNotEmpty()
                || (n.connectedToPrevious&&n.originallySoftPreviousNoteId.isEmpty())
                || (n.connectedToNext&&n.originallySoftNextNoteId.isEmpty())
                || std::any_of(project.nativeConnections.begin(), project.nativeConnections.end(),
                    [&](const auto& edge) { return edge.leftNoteId == n.id || edge.rightNoteId == n.id; })
                || std::any_of(project.nativeVirtualGroups.begin(), project.nativeVirtualGroups.end(),
                    [&](const auto& group) {
                        return std::find(group.orderedNoteIds.begin(), group.orderedNoteIds.end(), n.id) != group.orderedNoteIds.end();
                    });
        };
        for (const auto& track : project.tracks) for (const auto& clip : track.clips)
            for (const auto& left : clip.notes)
            {
                if (left.id != leftId && (!batch || !selected.contains(left.id))) continue;
                if (batch && !selected.contains(left.id)) continue;
                const auto end = left.startSeconds + left.durationSeconds;
                const NoteData* next = nullptr;
                for (const auto& candidate : clip.notes)
                    if (&candidate != &left && std::abs(candidate.startSeconds - end) < 1.e-7)
                    {
                        if (next) return {}; // The boundary must have one successor.
                        next = &candidate;
                    }
                if (!next) continue; // A selected note without a boundary does not participate.
                if (!trackShowsAllNativeRegions(track) || track.referenceOnly
                    || (!nativeFragmentJoin(project,left.id,next->id)&&(protectedNote(left) || protectedNote(*next)))) return {};
                if (left.id == leftId)
                {
                    if (foundAnchor || next->id != rightId) return {};
                    foundAnchor = true;
                }
                seams.push_back({left.id, next->id, clip.startSeconds + end});
            }
        if (!foundAnchor) return {};
        // Join from right to left: each join keeps its left ID, so adjacent
        // selected boundaries still have both endpoints when processed.
        std::stable_sort(seams.begin(), seams.end(), [](const auto& a, const auto& b) { return a.time > b.time; });
        ProjectModel draft;
        draft.project = project;
        draft.suppressNestedUndo = true;
        std::map<juce::String,juce::String> replaced; // a consonant fragment gives way to its syllable
        for (const auto& seam : seams)
        {
            auto right = seam.right;
            if (const auto found = replaced.find(right); found != replaced.end()) right = found->second;
            const bool fragment = nativeFragmentJoin(draft.project, seam.left, right).has_value();
            const auto survivor = draft.joinNativeNotes(seam.left, right);
            if (survivor.isEmpty() || (!fragment && survivor != seam.left)) return {};
            std::erase(kept, survivor == seam.left ? right : seam.left);
            if (survivor != seam.left) replaced[seam.left] = survivor;
            if (std::find(kept.begin(), kept.end(), survivor) == kept.end()) kept.push_back(survivor);
        }
        pushUndoLocked();
        project = std::move(draft.project);
    }
    sendChangeMessage();
    return kept;
}

juce::String ProjectModel::mergeNotes(const std::vector<juce::String>& noteIds)
{
    if (noteIds.size() < 2) return {};
    const auto includes = [&](const juce::String& id)
    {
        return std::find(noteIds.begin(), noteIds.end(), id) != noteIds.end();
    };

    juce::String mergedId;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
        {
            for (auto& clip : track.clips)
            {
                std::vector<std::size_t> selectedIndices;
                for (std::size_t index = 0; index < clip.notes.size(); ++index)
                    if (includes(clip.notes[index].id)) selectedIndices.push_back(index);
                // A merge is deliberately confined to one clip.  This also
                // verifies that every requested note still exists when the
                // asynchronous context-menu command is finally delivered.
                if (selectedIndices.size() != noteIds.size()) continue;

                std::stable_sort(selectedIndices.begin(), selectedIndices.end(),
                    [&](std::size_t left, std::size_t right)
                    {
                        return clip.notes[left].startSeconds
                            < clip.notes[right].startSeconds;
                    });
                const auto firstIndex = selectedIndices.front();
                const auto lastIndex = selectedIndices.back();
                if(track.scoreReferenceOnly)return {};
                if(selectedIndices.size()==2&&!track.accompaniment&&effectiveTrackType(track)==TrackType::utau){
                    const auto prefixIndex=clip.notes[firstIndex].durationSeconds<=1.e-9?firstIndex:lastIndex;
                    const auto& prefix=clip.notes[prefixIndex];
                    auto& body=clip.notes[prefixIndex==firstIndex?lastIndex:firstIndex];
                    if(prefix.durationSeconds<=1.e-9&&body.durationSeconds>1.e-9&&std::abs(prefix.startSeconds-body.startSeconds)<1.e-9){
                        // Keep the vowel as the sole voice. An explicit graph
                        // endpoint cannot be removed without changing its owner.
                        if(std::any_of(project.nativeConnections.begin(),project.nativeConnections.end(),[&](const auto& edge){
                            return edge.leftNoteId==prefix.id||edge.rightNoteId==prefix.id;}))return {};
                        pushUndoLocked();mergedId=body.id;
                        mergeUtauPitch(track,prefix,body);
                        clip.notes.erase(clip.notes.begin()+prefixIndex);break;
                    }
                }
                auto merged = clip.notes[firstIndex];
                auto totalDuration = 0.0;
                for (const auto index : selectedIndices)
                    totalDuration += std::max(0.01, clip.notes[index].durationSeconds);

                merged.startSeconds = clip.notes[firstIndex].startSeconds;
                merged.durationSeconds = std::max(0.01, totalDuration);
                merged.label.clear();
                merged.connectedToPrevious = clip.notes[firstIndex].connectedToPrevious;
                merged.connectedToNext = clip.notes[lastIndex].connectedToNext;
                merged.consonantSeconds = std::min(merged.consonantSeconds,
                                                    merged.durationSeconds);
                // Curves from several independent notes use incompatible
                // local time origins.  Start the merged, lyric-less note as a
                // clean flat note instead of retaining misleading fragments.
                merged.contour.clear();
                merged.contour.push_back({ 0.0, 0.0f, 0.0f, true });
                merged.contour.push_back({ merged.durationSeconds, 0.0f, 0.0f, true });
                merged.pitchControlPoints.clear();
                merged.utauPitchAttackOffset.reset();
                merged.diffSingerPitchReference.clear();
                merged.diffSingerPitchOffset.clear();
                std::erase_if(merged.utauFlagCurves,[](const auto& c){return isDiffSingerParameter(c.flag);});
                merged.diffSingerPitchReferenceFromSavedPitch = false;
                merged.amplitudeEnvelope.clear();
                merged.nativeEnvelope={};
                merged.wcsTone={};
                for(auto i:selectedIndices)if(clip.notes[i].wcsKernel!=merged.wcsKernel)merged.wcsKernel.reset();
                merged.sibilantMarkers.clear();
                mergedId = merged.id;

                pushUndoLocked();
                clip.notes.erase(std::remove_if(clip.notes.begin(), clip.notes.end(),
                    [&](const auto& note) { return includes(note.id); }), clip.notes.end());
                clip.notes.push_back(std::move(merged));
                std::stable_sort(clip.notes.begin(), clip.notes.end(),
                    [](const auto& left, const auto& right)
                    {
                        return left.startSeconds < right.startSeconds;
                    });
                const auto mergedNote = std::find_if(clip.notes.begin(), clip.notes.end(),
                    [&](const auto& note) { return note.id == mergedId; });
                if (mergedNote != clip.notes.end())
                    clip.durationSeconds = std::max(clip.durationSeconds,
                        mergedNote->startSeconds + mergedNote->durationSeconds);
                break;
            }
            if (mergedId.isNotEmpty()) break;
        }
    }
    if (mergedId.isNotEmpty()) sendChangeMessage();
    return mergedId;
}

namespace
{
bool nativeModulationEditable(const TrackData& track,const NoteData& note,juce::String& error)
{
    // A typed transition is INVISIBLE to pitch editing: no pitch line is owned by
    // it and its own controls are never a target. The line is derived from the two
    // ordinary CVs as if they connected directly, and that final line is then
    // APPLIED to the transition's audio at render time. So it is not an editable
    // pitch target, but it also must never veto editing of the CVs beside it.
    if(track.scoreReferenceOnly||!trackShowsAllNativeRegions(track)||note.nativeUnpitched
        ||note.pronunciationKind!=PronunciationKind::normal)
    {error="Pitch modulation requires ordinary native pitched notes";return false;}
    // An authored/frozen absolute curve is still a modulation target: the factor
    // scales its deviation from the note's own pitch centre, which is exactly what
    // the source-derived contour does. Refusing here made the modulation control
    // permanently dead on every automatic-material note (they all carry a frozen
    // curve), so the user could not control how much movement is retained.
    if(note.pitchControlPoints.size()<2
        &&std::none_of(note.contour.begin(),note.contour.end(),[](const auto& p){return p.voiced&&!p.hasManualTarget;}))
    {error="No editable derived source-pitch modulation is currently available";return false;}
    return true;
}
}
bool ProjectModel::canSetNotesModulation(const std::vector<juce::String>& ids,juce::String& error) const
{
    error.clear();std::set<juce::String> requested(ids.begin(),ids.end());
    if(ids.empty()||ids.size()>4096||requested.size()!=ids.size())
    {error="A bounded unique note selection is required for modulation";return false;}
    const juce::ScopedLock guard(lock);std::set<juce::String> found;std::size_t editable=0;juce::String firstReason;
    const auto inspect=[&](const TrackData& track,const NoteData& note)
    {
        if(!requested.count(note.id))return;
        if(!found.insert(note.id).second){error="Ambiguous note identity";return;}
        juce::String noteReason;
        if(nativeModulationEditable(track,note,noteReason))++editable;
        else if(firstReason.isEmpty())firstReason=noteReason;
    };
    for(const auto& track:project.tracks)for(const auto& clip:track.clips)
    {
        for(const auto& note:clip.notes)inspect(track,note);
        for(const auto& part:clip.parts)for(const auto& note:part.notes)inspect(track,note);
    }
    if(found!=requested){error="The modulation selection no longer exists";return false;}
    // A mixed multi-note selection must stay draggable: only the editable notes
    // receive the factor, the rest keep their own controls. Previously ONE
    // non-editable member (a typed VC, a breath) disabled the slider for the
    // whole selection, so a normal phrase could not be adjusted at all.
    if(editable==0){error=firstReason.isEmpty()?juce::String("No selected note accepts modulation"):firstReason;return false;}
    return true;
}
bool ProjectModel::setNotesModulationInternal(const std::vector<juce::String>& ids,float value,
    std::uint64_t expectedRevision,juce::String& error,bool requireEditableSource)
{
    error.clear();if(!std::isfinite(value)){error="Modulation must be finite";return false;}
    std::set<juce::String> requested(ids.begin(),ids.end());
    if(ids.empty()||ids.size()>4096||requested.size()!=ids.size()){error="A bounded unique note selection is required for modulation";return false;}
    const auto clamped=juce::jlimit(0.f,2.f,value);bool changed=false;
    {
        const juce::ScopedLock guard(lock);if(revision!=expectedRevision){error="The project changed while modulation was being edited";return false;}
        std::vector<NoteData*> notes;std::set<juce::String> found;juce::String skippedReason;
        const auto collect=[&](TrackData& track,NoteData& note)
        {
            if(!requested.count(note.id))return;
            if(!found.insert(note.id).second){error="Ambiguous note identity";return;}
            // Mixed selections adjust the editable members only; a typed VC or a
            // breath keeps its own controls instead of vetoing the whole edit.
            if(requireEditableSource&&!nativeModulationEditable(track,note,skippedReason))return;
            notes.push_back(&note);
        };
        for(auto& track:project.tracks)for(auto& clip:track.clips)
        {
            for(auto& note:clip.notes)collect(track,note);
            for(auto& part:clip.parts)for(auto& note:part.notes)collect(track,note);
        }
        if(found!=requested){error="The modulation selection no longer exists";return false;}
        if(notes.empty()){error=skippedReason.isEmpty()?juce::String("No selected note accepts modulation"):skippedReason;return false;}
        changed=std::any_of(notes.begin(),notes.end(),[&](const auto* n){return n->modulation!=clamped;});
        if(changed)
        {
            pushUndoLocked();
            for(auto* note:notes)
            {
                // A frozen/absolute curve is scaled around the note's own pitch
                // centre so the factor really controls how much movement is heard.
                // The stored curve already reflects the previous factor, so divide
                // that out first: repeated edits stay exact and never compound.
                if(note->pitchControlPoints.size()>=2)
                {
                    const auto previous=note->modulation;
                    const auto ratio=previous>1.0e-4f?clamped/previous:0.f;
                    for(auto& p:note->pitchControlPoints)
                        p.targetMidi=note->midiNote+(p.targetMidi-note->midiNote)*ratio;
                }
                note->modulation=clamped;
            }
        }
    }
    if(changed)sendChangeMessage();return true;
}
bool ProjectModel::setNotesModulation(const std::vector<juce::String>& ids,float value,
    std::uint64_t expectedRevision,juce::String& error)
{return setNotesModulationInternal(ids,value,expectedRevision,error,true);}
void ProjectModel::setNoteModulation(const juce::String& id,float value)
{
    // Legacy metadata callers may set an amount before source analysis arrives;
    // both paths still use one atomic writer, range and no-op/undo policy.
    juce::String error;setNotesModulationInternal({id},value,revisionNumber(),error,false);
}

void ProjectModel::setNoteDrift(const juce::String& noteId, float drift)
{
    juce::String error;setNotesDrift({noteId},drift,revisionNumber(),error,false);
}

bool ProjectModel::canSetNotesDrift(const std::vector<juce::String>& ids,juce::String& error) const
{
    error.clear();std::set<juce::String> requested(ids.begin(),ids.end());
    if(ids.empty()||ids.size()>4096||requested.size()!=ids.size())
    {error="A bounded unique note selection is required for drift";return false;}
    const juce::ScopedLock guard(lock);std::set<juce::String> found;std::size_t editable=0;juce::String firstReason;
    // Compound clips own their notes in parts; a part note is still an ordinary
    // selectable note, so selection lookups must not stop at clip.notes.
    const auto inspect=[&](const TrackData& track,const NoteData& note)
    {
        if(!requested.count(note.id))return;
        if(!found.insert(note.id).second){error="Ambiguous note identity";return;}
        juce::String noteReason;
        if(nativeModulationEditable(track,note,noteReason))++editable;
        else if(firstReason.isEmpty())firstReason=noteReason;
    };
    for(const auto& track:project.tracks)for(const auto& clip:track.clips)
    {
        for(const auto& note:clip.notes)inspect(track,note);
        for(const auto& part:clip.parts)for(const auto& note:part.notes)inspect(track,note);
    }
    if(found!=requested){error="The drift selection no longer exists";return false;}
    if(editable==0){error=firstReason.isEmpty()?juce::String("No selected note accepts drift"):firstReason;return false;}
    return true;
}

bool ProjectModel::setNotesDrift(const std::vector<juce::String>& ids,float value,
    std::uint64_t expectedRevision,juce::String& error,bool requireEditableSource)
{
    error.clear();if(!std::isfinite(value)){error="Drift must be finite";return false;}
    std::set<juce::String> requested(ids.begin(),ids.end());
    if(ids.empty()||ids.size()>4096||requested.size()!=ids.size())
    {error="A bounded unique note selection is required for drift";return false;}
    const auto clamped=juce::jlimit(0.f,2.f,value);bool changed=false;
    {
        const juce::ScopedLock guard(lock);
        if(revision!=expectedRevision){error="The project changed while drift was being edited";return false;}
        std::vector<NoteData*> notes;std::set<juce::String> found;juce::String skippedReason;
        const auto collect=[&](TrackData& track,NoteData& note)
        {
            if(!requested.count(note.id))return;
            if(!found.insert(note.id).second){error="Ambiguous note identity";return;}
            if(requireEditableSource&&!nativeModulationEditable(track,note,skippedReason))return;
            notes.push_back(&note);
        };
        for(auto& track:project.tracks)for(auto& clip:track.clips)
        {
            for(auto& note:clip.notes)collect(track,note);
            for(auto& part:clip.parts)for(auto& note:part.notes)collect(track,note);
        }
        if(found!=requested){error="The drift selection no longer exists";return false;}
        if(notes.empty()){error=skippedReason.isEmpty()?juce::String("No selected note accepts drift"):skippedReason;return false;}
        changed=std::any_of(notes.begin(),notes.end(),[&](const auto* n){return n->drift!=clamped;});
        if(changed){pushUndoLocked();for(auto* note:notes)note->drift=clamped;}
    }
    if(changed)sendChangeMessage();
    return changed;
}

bool ProjectModel::setNoteBodyResidualScale(const juce::String& id, float value, juce::String& error)
{
    error.clear();
    if (id.isEmpty() || !NoteData::validBodyResidualScale(value))
    { error = "A note ID and a finite residual scale in [0,1] are required"; return false; }
    {
        const juce::ScopedLock guard(lock);
        NoteData* target = nullptr;
        const TrackData* lane = nullptr;
        for (auto& track : project.tracks) for (auto& clip : track.clips)
        {
            const auto locate = [&](auto& notes)
            {
                for (auto& n : notes) if (n.id == id)
                {
                    if (target) return false;
                    target = &n; lane = &track;
                }
                return true;
            };
            if (!locate(clip.notes)) { error = "Ambiguous note identity"; return false; }
            for (auto& part : clip.parts) if (!locate(part.notes))
            { error = "Ambiguous note identity"; return false; }
        }
        if (!target) { error = "The note no longer exists"; return false; }
        if (!trackShowsAllNativeRegions(*lane) || lane->referenceOnly || target->nativeUnpitched
            || target->pronunciationKind != PronunciationKind::normal || target->pitchUserAuthored)
        { error = "Body residual scaling requires an editable native note with automatic pitch"; return false; }
        if (target->bodyResidualScale == value) return true;
        pushUndoLocked();
        target->bodyResidualScale = value;
    }
    sendChangeMessage();
    return true;
}

bool ProjectModel::applyNativeTuning(const std::vector<NativeTuningPatch>& edits,std::uint64_t document,
                                     std::uint64_t expectedRevision,bool preview,juce::String& error)
{
    error.clear();
    const auto reject=[&](juce::String reason){error=std::move(reason);return false;};
    if(edits.empty()||edits.size()>128)return reject("Expected 1..128 tuning edits");
    const juce::ScopedLock guard(lock);
    if(documentSerial!=document||revision!=expectedRevision)return reject("STALE_REVISION: refresh the selection");
    std::map<juce::String,std::pair<const TrackData*,const NoteData*>> targets;
    for(const auto& e:edits)if(e.id.isEmpty()||!targets.try_emplace(e.id).second)return reject("Missing or duplicate note_id");
    for(const auto& t:project.tracks)for(const auto& c:t.clips)
    {
        for(const auto& n:c.notes)if(auto it=targets.find(n.id);it!=targets.end())
        {
            if(it->second.second)return reject("Ambiguous note_id: "+n.id);
            it->second={&t,&n};
        }
        for(const auto& part:c.parts)for(const auto& n:part.notes)if(targets.contains(n.id))
            return reject("Unsupported nested-only or ambiguous note: "+n.id);
    }
    const auto range=[](const std::optional<float>& v,float lo,float hi){return !v||(std::isfinite(*v)&&*v>=lo&&*v<=hi);};
    for(const auto& e:edits)
    {
        const auto [t,n]=targets.at(e.id);
        if(!n||!trackShowsAllNativeRegions(*t)||t->referenceOnly||t->pitchAlgorithm==PitchAlgorithm::utau
            ||n->pronunciationKind!=PronunciationKind::normal||n->nativeUnpitched)
            return reject("Requires an ordinary native tuning note: "+e.id);
        if(!range(e.gain,0,4)||!range(e.breath,0,1)||!range(e.tension,-1,1)||!range(e.formant,-12,12)
            ||!range(e.modulation,0,2)||!range(e.drift,0,2)||!range(e.residual,0,1))return reject("Parameter out of range: "+e.id);
        if((e.modulation||e.drift||e.residual)&&n->pitchUserAuthored)return reject("Manual pitch protected: "+e.id);
        if((e.modulation||e.drift)&&!nativeModulationEditable(*t,*n,error))return false;
        if(!(e.gain&&*e.gain!=n->gain)&&!(e.breath&&*e.breath!=n->breath)&&!(e.tension&&*e.tension!=n->tension)
            &&!(e.formant&&*e.formant!=n->formantSemitones)&&!(e.modulation&&*e.modulation!=n->modulation)
            &&!(e.drift&&*e.drift!=n->drift)&&!(e.residual&&*e.residual!=n->bodyResidualScale))
            return reject("No effective change: "+e.id);
    }
    if(preview)return true;
    pushUndoLocked();
    const juce::ScopedValueSetter<bool> grouping(suppressNestedUndo,true);
    for(const auto& e:edits)
    {
        const auto* n=targets.at(e.id).second;
        if(e.gain&&*e.gain!=n->gain)setNoteGain(e.id,*e.gain);
        if(e.breath)setNoteBreath(e.id,*e.breath);
        if(e.tension)setNoteTension(e.id,*e.tension);
        if(e.formant)setNoteFormant(e.id,*e.formant);
        if(e.modulation)setNoteModulation(e.id,*e.modulation);
        if(e.drift)setNoteDrift(e.id,*e.drift);
        if(e.residual)setNoteBodyResidualScale(e.id,*e.residual,error);
    }
    sendChangeMessage();return true;
}

void ProjectModel::setNoteTension(const juce::String& noteId, float tension)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (note.id == noteId)
                    {
                        pushUndoLocked();
                        note.tension = juce::jlimit(-1.0f, 1.0f, tension);
                        changed = true;
                        break;
                    }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setNoteBreath(const juce::String& noteId, float breath)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (note.id == noteId)
                    {
                        pushUndoLocked();
                        note.breath = juce::jlimit(0.0f, 1.0f, breath);
                        changed = true;
                        break;
                    }
    }
    if (changed) sendChangeMessage();
}

bool ProjectModel::editWcsLane(const juce::String& trackId,const std::vector<juce::String>& ids,
                               const backend::WcsLane& lane,std::uint64_t expectedRevision)
{
    return editWcsSelection(trackId,ids,lane,false,-1,expectedRevision);
}

bool ProjectModel::editWcsSelection(const juce::String& trackId,const std::vector<juce::String>& ids,
    const std::optional<backend::WcsLane>& lane,bool continuous,int kernelChoice,std::uint64_t expectedRevision)
{
    // -1: leave existing overrides alone. 0: follow the track. A positive
    // picker ID must belong to the native whitelist, never a voicebank mode.
    const auto* choice=wcsPickerChoice(kernelChoice);
    if(ids.empty()||(lane&&!lane->valid())||(kernelChoice!=-1&&kernelChoice!=0&&!choice))return false;
    const std::set<juce::String> selected(ids.begin(),ids.end());bool changed=false;
    {
        const juce::ScopedLock guard(lock);if(revision!=expectedRevision)return false;
        for(auto& t:project.tracks)if(t.id==trackId&&trackShowsAllNativeRegions(t)&&!t.referenceOnly&&isWcsPitch(t.pitchAlgorithm))
        {
            struct Edit {NoteData* note;double start;backend::WcsTone tone;};
            std::vector<Edit> edits;double first=std::numeric_limits<double>::infinity(),last=-first;
            auto collect=[&](NoteData& n,double origin){if(!selected.contains(n.id)||n.nativeUnpitched)return;
                const double start=origin+n.startSeconds;
                first=std::min(first,start);last=std::max(last,start+n.durationSeconds);
                edits.push_back({&n,start,n.wcsTone});};
            for(auto& c:t.clips){for(auto& n:c.notes)collect(n,c.startSeconds);
                for(auto& part:c.parts)for(auto& n:part.notes)collect(n,c.startSeconds+part.startSeconds);}
            if(edits.empty()||!std::isfinite(last-first)||last<=first)return false;
            for(auto& e:edits)if(lane){
                auto local=*lane;
                if(continuous&&edits.size()>1&&!lane->points.empty()){
                    const double a=(e.start-first)/(last-first),b=(e.start+e.note->durationSeconds-first)/(last-first);
                    if(!(b>a))return false;
                    auto shape=*lane;shape.enabled=true;
                    local.points={{0,shape.at(a)}};
                    for(auto [x,y]:shape.points)if(x>a&&x<b)local.points.emplace_back((x-a)/(b-a),y);
                    local.points.emplace_back(1,shape.at(b));if(!local.valid())return false;
                }
                e.tone.set(local);
            }
            for(auto& e:edits){auto& n=*e.note;auto next=n.wcsKernel;
                if(choice)next=choice->algorithm;else if(kernelChoice==0)next.reset();
                if(e.tone==n.wcsTone&&next==n.wcsKernel)continue;
                if(!changed)pushUndoLocked();changed=true;n.wcsTone=std::move(e.tone);n.wcsKernel=next;}
        }
    }
    if(changed)sendChangeMessage();return changed;
}

void ProjectModel::setNoteFormant(const juce::String& noteId, float semitones)
{
    editNoteFormants({noteId}, semitones, false);
}

bool ProjectModel::editNoteFormants(const std::vector<juce::String>& ids, float semitones, bool relative,
                                   std::optional<std::uint64_t> expectedRevision)
{
    if (ids.empty() || !std::isfinite(semitones)) return false;
    const std::set<juce::String> selected(ids.begin(), ids.end());
    {
        const juce::ScopedLock guard(lock);
        if (expectedRevision && *expectedRevision != revision) return false;
        bool changed = false;
        for (auto& track : project.tracks)
        {
            if (track.scoreReferenceOnly) continue;
            if (expectedRevision && (!trackShowsAllNativeRegions(track) || trackUsesVoicebankSynthesis(track))) continue;
            const auto edit = [&](NoteData& note)
            {
                if (!selected.contains(note.id)) return;
                const auto next = std::clamp((relative ? note.formantSemitones : 0.f) + semitones, -12.f, 12.f);
                if (note.formantSemitones == next) return;
                if (!changed) pushUndoLocked();
                note.formantSemitones = next;
                changed = true;
            };
            for (auto& clip : track.clips)
            {
                for (auto& note : clip.notes) edit(note);
                for (auto& part : clip.parts) for (auto& note : part.notes) edit(note);
            }
        }
        if (!changed) return false;
    }
    sendChangeMessage();
    return true;
}

bool ProjectModel::refreshNativeGain(ProjectData& view,std::uint64_t previous) const
{
    const juce::ScopedLock guard(lock);
    if(gainNote.isEmpty()||gainRevision!=revision||previous+1!=revision)return false;
    for(const auto& t:project.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==gainNote)
    {
        if(!trackShowsAllNativeRegions(t))return false;
        for(auto& lane:view.tracks)if(lane.id==t.id)for(auto& clip:lane.clips)if(clip.id==c.id)
            for(auto& note:clip.notes)if(note.id==n.id)
            {note.gain=n.gain;note.gainBeforeAmplitudeMute=n.gainBeforeAmplitudeMute;return true;}
    }
    return false;
}

void ProjectModel::setNoteGain(const juce::String& noteId, float gain)
{
    setNoteGains({{noteId,gain}});
}

bool ProjectModel::setNoteGains(const std::map<juce::String,float>& gains,std::optional<std::uint64_t> expectedRevision)
{
    if(gains.empty())return false;
    {
        const juce::ScopedLock guard(lock);
        if(expectedRevision&&*expectedRevision!=revision)return false;
        std::set<juce::String> found;std::vector<NoteData*> changed;
        for(auto& t:project.tracks)for(auto& c:t.clips)for(auto& n:c.notes)if(const auto it=gains.find(n.id);it!=gains.end()){
            if(t.scoreReferenceOnly||!std::isfinite(it->second)||!found.insert(n.id).second)return false;
            if(n.gain!=std::clamp(it->second,0.f,4.f)||n.gainBeforeAmplitudeMute!=0.f)changed.push_back(&n);
        }
        if(found.size()!=gains.size()||!saveLevelsLocked(changed,LevelDelta::gain))return false;
        for(auto* n:changed){n->gain=std::clamp(gains.at(n->id),0.f,4.f);n->gainBeforeAmplitudeMute=0.f;}
        if(!suppressNestedUndo&&changed.size()==1){gainNote=changed.front()->id;gainRevision=revision;gainUndoAvailable=true;}
    }
    sendChangeMessage();return true;
}

bool ProjectModel::toggleNativeNoteAmplitudeMute(const juce::String& noteId)
{
    const auto toggle = [&]
    {
        const juce::ScopedLock guard(lock);
        const auto apply = [&](NoteData& note)
        {
            if (note.id != noteId || note.pronunciationKind != PronunciationKind::normal
                || !std::isfinite(note.gain) || note.gain < 0.f
                || (note.gain == 0.f && !(note.gainBeforeAmplitudeMute > 0.f))) return false;
            if(!saveLevelsLocked({&note},LevelDelta::gain))return false;
            if (note.gain == 0.f)
            {
                note.gain = note.gainBeforeAmplitudeMute;
                note.gainBeforeAmplitudeMute = 0.f;
            }
            else
            {
                note.gainBeforeAmplitudeMute = note.gain;
                note.gain = 0.f;
            }
            return true;
        };
        for (auto& track : project.tracks)
        {
            if (track.scoreReferenceOnly || !trackShowsAllNativeRegions(track)) continue;
            for (auto& clip : track.clips)
            {
                for (auto& note : clip.notes) if (apply(note)) return true;
                for (auto& part : clip.parts)
                    for (auto& note : part.notes) if (apply(note)) return true;
            }
        }
        return false;
    };
    if (!toggle()) return false;
    sendChangeMessage();
    return true;
}

#include "NativeTimeHandleEdit.inc"

void ProjectModel::setNoteAttack(const juce::String& noteId, double consonantSeconds,
                                 float attackSpeed)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (note.id == noteId)
                    {
                        pushUndoLocked();
                        note.consonantSeconds = juce::jlimit(0.0, note.durationSeconds,
                                                            consonantSeconds);
                        note.attackSpeed = juce::jlimit(0.05f, 20.0f, attackSpeed);
                        changed = true;
                        break;
                    }
    }
    if (changed) sendChangeMessage();
}

bool ProjectModel::setNotesTailFade(const std::vector<juce::String>& ids,int mode)
{
    if(mode<0||mode>2)return false;bool changed=false;
    {const juce::ScopedLock guard(lock);for(auto& track:project.tracks)
        if(track.pitchAlgorithm==PitchAlgorithm::utau&&!trackIsDiffSinger(track))
        for(auto& clip:track.clips)for(auto& note:clip.notes)
            if(std::find(ids.begin(),ids.end(),note.id)!=ids.end()&&note.utauTailFadeMode!=mode)
            {if(!changed)pushUndoLocked();note.utauTailFadeMode=mode;changed=true;}}
    if(changed)sendChangeMessage();return changed;
}

bool ProjectModel::setNotesTailFade(const std::vector<juce::String>& ids,int mode,const backend::TailFadeSettings& settings)
{
    if(mode<0||mode>2||!settings.valid())return false;bool changed=false;
    {const juce::ScopedLock guard(lock);for(auto& track:project.tracks)
        if(track.pitchAlgorithm==PitchAlgorithm::utau&&!trackIsDiffSinger(track))
        for(auto& clip:track.clips)for(auto& note:clip.notes)
            if(std::find(ids.begin(),ids.end(),note.id)!=ids.end()
                &&(note.utauTailFadeMode!=mode||note.utauTailFade!=settings))
            {if(!changed)pushUndoLocked();note.utauTailFadeMode=mode;note.utauTailFade=settings;changed=true;}}
    if(changed)sendChangeMessage();return changed;
}

bool ProjectModel::setNotesNativeEnvelope(const std::vector<juce::String>& ids,const backend::NativeEnvelopeSettings& settings)
{
    if(!settings.valid())return false;bool changed=false;
    {const juce::ScopedLock guard(lock);for(auto& track:project.tracks)if(trackShowsAllNativeRegions(track))
        for(auto& clip:track.clips)for(auto& note:clip.notes)
            if(std::find(ids.begin(),ids.end(),note.id)!=ids.end()&&note.nativeEnvelope!=settings)
            {if(!changed)pushUndoLocked();note.nativeEnvelope=settings;changed=true;}}
    if(changed)sendChangeMessage();return changed;
}

void ProjectModel::setNotesAmplitudeEnvelopeBase(
    const std::vector<juce::String>& noteIds, float basePercent)
{
    if (noteIds.empty()||!std::isfinite(basePercent)) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        const auto next = juce::jlimit(0.0f, 200.0f, basePercent);
        auto targets = noteIds;
        for (const auto& track : project.tracks)
        {
            const auto groups = nativeSharedEnvelopes(track);
            for (const auto& id : noteIds)
                if (const auto p = groups.find(id); p != groups.end())
                    for (const auto& [otherId, other] : groups)
                        if (other.points == p->second.points && std::find(targets.begin(), targets.end(), otherId) == targets.end())
                            targets.push_back(otherId);
        }
        std::vector<NoteData*> pending;
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                {
                    if (std::find(targets.begin(), targets.end(), note.id) == targets.end())
                        continue;
                    if (std::abs(note.amplitudeEnvelopeBasePercent - next) <= 1.0e-6f) continue;
                    pending.push_back(&note);
                }
        if(!saveLevelsLocked(pending,LevelDelta::base))return;
        for(auto* n:pending)n->amplitudeEnvelopeBasePercent=next;
        changed=true;
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setNoteAttackSpeed(const juce::String& noteId, float attackSpeed)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (note.id == noteId)
                    {
                        const auto next = juce::jlimit(0.05f, 20.0f, attackSpeed);
                        if (std::abs(note.attackSpeed - next) <= 1.0e-6f) return;
                        pushUndoLocked();
                        note.attackSpeed = next;
                        changed = true;
                        break;
                    }
    }
    if (changed) sendChangeMessage();
}

namespace
{
// Changing a lyric is an HJPX edit. Material annotations are written only by
// the explicit material editor, never as a hidden side effect of note editing.
// This keeps UTAU OTO libraries read-only during ordinary project editing.
void relabelNote(NoteData& note, const juce::String& trimmed)
{
    if(note.materialAudioId.isNotEmpty()&&note.materialRegionId.isNotEmpty())
    {
        if(note.materialBoundAlias.isEmpty())note.materialBoundAlias=note.label;
        note.label=trimmed.isEmpty()?juce::String("-"):trimmed;
        note.materialLabelFollowsAlias=false;
        return; // explicit source identity survives a free display-label edit
    }
    const auto native = !note.nativeSegments.empty();
    const auto label = trimmed.isEmpty() ? juce::String("-") : trimmed;
    const auto oldLabel = note.label;
    note.label = label;
    note.diffSingerTiming.clear();
    note.diffSingerPronunciation.clear();
    // A local OTO/STP belongs to the previous alias even when the note also
    // carries native HJM segments. Keep the annotation but release the override.
    note.utauOto = {};
    note.utauStpSeconds = 0.0;
    if (native)
    {
        note.nativeRole = label == "_" ? NativeSegmentRole::transition
            : label == "-" ? NativeSegmentRole::unknown : NativeSegmentRole::vowel;
        for (auto& segment : note.nativeSegments)
            if (segment.role != NativeSegmentRole::transition
                && (segment.alias == oldLabel || segment.alias == "-"))
                segment.alias = label;
        return;
    }
    note.utauPreutteranceOverrideEnabled = false;
    note.utauPreutteranceSeconds = 0.0;
    note.utauOverlapOverrideEnabled = false;
    note.utauOverlapSeconds = 0.0;
    // An STP is tied to one recording. Changing the alias returns to the
    // selected voicebank entry instead of carrying the old recording offset.
    note.utauStpSeconds = 0.0;
    // A note's own oto is where things are in one recording too, and goes with
    // the rest.
    note.utauOto = {};
    note.utauJieSplitSet = false;
    note.utauJieSplit1 = 0.0;
    note.utauJieSplit2 = 0.0;
    note.utauJieSplit3 = 0.0;
}

// A note a 拼字 note leads into is sung from its own beat, whatever it is
// called.  Retyping its lyric is the first thing anyone does after putting one
// in front of it -- it becomes the vowel -- and relabelling releases the timing
// a note was pinned to, since another recording has its sound somewhere else.
// That released this pin as well, and the consonant was cut off before the
// beat again: heard to 0.96 instead of 1.04 on the check's entry.
//
// The preutterance goes back to nothing.  The overlap stays released, because
// that one does belong to the recording.
void keepVowelOnItsBeat(const ClipData& clip, NoteData& note)
{
    const auto ledIntoByPrefix = std::any_of(clip.notes.begin(), clip.notes.end(),
        [&note](const NoteData& other)
        {
            return other.id != note.id && other.durationSeconds <= 1.0e-12
                && std::abs(other.startSeconds - note.startSeconds) < 1.0e-9;
        });
    if (!ledIntoByPrefix) return;
    note.utauPreutteranceOverrideEnabled = true;
    note.utauPreutteranceSeconds = 0.0;
}
}

void ProjectModel::setNoteLabels(
    const std::vector<std::pair<juce::String, juce::String>>& labels)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (const auto& [noteId, label] : labels)
        {
            const auto trimmed = label.trim().isEmpty() ? juce::String("-") : label.trim();
            for (auto& track : project.tracks)
                for (auto& clip : track.clips)
                    for (auto& note : clip.notes)
                        if (!track.scoreReferenceOnly && note.id == noteId && note.label != trimmed)
                        {
                            // Once for the whole batch, so it undoes as one.
                            if (!changed) pushUndoLocked();
                            relabelNote(note, trimmed);
                            if(note.materialAudioId.isEmpty()||note.materialRegionId.isEmpty())keepVowelOnItsBeat(clip, note);
                            changed = true;
                        }
        }
    }
    if (changed) sendChangeMessage();
}

int ProjectModel::convertTrackLyricsToPinyin(const juce::String& trackId)
{
    std::vector<std::pair<juce::String, juce::String>> labels;
    {
        const juce::ScopedLock guard(lock);
        for (const auto& track : project.tracks)
        {
            // Pinyin is what a UTAU voicebank's aliases are spelt in; a note
            // of any other kind of track is sung from its pitch, not its lyric.
            if (track.id != trackId) continue;
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                {
                    const auto converted = lyricInPinyin(note.label);
                    if (converted != note.label) labels.emplace_back(note.id, converted);
                }
        }
    }
    // The same path a typed lyric takes, so each note is re-read against its
    // voicebank as if it had been typed -- and the whole lot undoes at once.
    setNoteLabels(labels);
    return static_cast<int>(labels.size());
}

void ProjectModel::setNoteLabel(const juce::String& noteId, const juce::String& label)
{
    const auto trimmed = label.trim().isEmpty() ? juce::String("-") : label.trim();
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (!track.scoreReferenceOnly && note.id == noteId && note.label != trimmed)
                    {
                        pushUndoLocked();
                        relabelNote(note, trimmed);
                        if(note.materialAudioId.isEmpty()||note.materialRegionId.isEmpty())keepVowelOnItsBeat(clip, note);
                        changed = true;
                        break;
                    }
    }
    if (changed) sendChangeMessage();
}


void ProjectModel::setNoteUtauFlags(const juce::String& noteId, const juce::String& flags)
{
    const auto trimmed = flags.trim();
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (note.id == noteId && note.utauFlags != trimmed)
                    {
                        pushUndoLocked();
                        note.utauFlags = trimmed;
                        changed = true;
                        break;
                    }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setNotesUtauFlags(const std::vector<juce::String>& noteIds,
                                     const juce::String& flags)
{
    if (noteIds.empty()) return;
    const auto trimmed = flags.trim();
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (std::find(noteIds.begin(), noteIds.end(), note.id) != noteIds.end()
                        && note.utauFlags != trimmed)
                    {
                        if (!changed) pushUndoLocked();
                        note.utauFlags = trimmed;
                        changed = true;
                    }
    }
    if (changed) sendChangeMessage();
}

// P lives on the source recording, but its project time is the beat. Move
// the attack edge, borrowing only from the preceding vowel, never its P.
// Operates on a staged clip so impossible maps can be rejected atomically.
static bool pinNativeBeat(ClipData& parent,NoteData& target,double beat,juce::String& error)
{
    const auto fail=[&]{error=juce::String::fromUTF8("先行点前后没有足够空间，未改变节奏。");return false;};
    auto* owner=&parent;
    if(!parent.parts.empty()){
        owner=nullptr;for(auto& child:parent.parts)if(child.id==target.clipPartId)owner=&child;
        if(!owner)return fail();
    }
    const double offset=owner==&parent?0.:owner->startSeconds;
    const auto start=target.startSeconds-offset,end=start+target.durationSeconds;
    const auto clock=nativeClipClock(*owner);if(clock.size()<2)return fail();
    const double p=nativeNotePreutteranceTarget(target,parent)-offset;
    const auto fixed=beat-parent.startSeconds-offset,shift=fixed-p;
    if(std::abs(shift)<1.e-9)return true;
    if(fixed>end-1.e-6||parent.startSeconds+offset+start+shift< -1.e-8)return fail();
    double anchor=owner->audioStartSeconds;
    for(const auto& n:parent.notes)if(&n!=&target&&n.clipPartId==target.clipPartId){
        const auto a=n.startSeconds-offset,b=a+n.durationSeconds;
        if(a>=end-1.e-8)continue;
        if(b>start+1.e-8)return fail();
        anchor=std::max(anchor,b<start-1.e-7?b:std::max(a+n.consonantSeconds,nativeNotePreutteranceTarget(n,parent)-offset));
    }
    const bool first=std::abs(start-owner->audioStartSeconds)<1.e-7;
    if(!first&&start+shift<=anchor+1.e-6)return fail();
    const auto warp=[&](double t){
        if(t>=end)return t;
        if(t>=p)return fixed+(t-p)*(end-fixed)/(end-p);
        if(first||t>=start)return t+shift;
        if(t<=anchor)return t;
        return anchor+(t-anchor)*(start+shift-anchor)/(start-anchor);
    };
    const auto origin=first?shift:0.;
    if(parent.startSeconds+offset+origin< -1.e-8||(owner!=&parent&&offset+origin< -1.e-8))return fail();
    std::vector<double> cuts{start,p,end};if(!first)cuts.insert(cuts.begin(),anchor);
    auto map=clock;
    for(double t:cuts)if(t>clock.front().targetSeconds&&t<clock.back().targetSeconds&&std::none_of(map.begin(),map.end(),[&](auto& k){return std::abs(k.targetSeconds-t)<1.e-9;}))map.push_back({t,nativeSourceTimeAt(clock,t)});
    std::sort(map.begin(),map.end(),[](auto& a,auto& b){return a.targetSeconds<b.targetSeconds;});
    for(auto& k:map)k.targetSeconds=warp(k.targetSeconds)-origin;
    for(size_t i=1;i<map.size();++i)if(!(map[i].targetSeconds>map[i-1].targetSeconds))return fail();
    for(auto& n:parent.notes)if(n.clipPartId==target.clipPartId){
        const auto a=n.startSeconds-offset,b=a+n.durationSeconds;
        if(a<end-1.e-8&&(first||b>anchor+1.e-8)){
            const auto local=[&](double t){return warp(a+t)-warp(a);};
            std::vector<double> corners;for(auto t:cuts)corners.push_back(t-a);
            std::vector<PitchPoint> contour;
            if(!warpNativeSourceContourExact(n,corners,local,contour)||!warpNativeAmplitudeEnvelopeExact(n.amplitudeEnvelope,corners,local))return fail();
            n.contour=std::move(contour);
            for(auto* curve:{&n.pitchControlPoints,&n.nativeAuthorPitchBaseline,&n.diffSingerPitchReference,&n.diffSingerPitchOffset}){
                std::vector<PitchCurveEditPoint> out;if(!warpNativePitchCurveExact(*curve,corners,local,out))return fail();*curve=std::move(out);
            }
            for(auto& curve:n.utauFlagCurves)for(auto& k:curve.points)k.timeSeconds=local(k.timeSeconds);
            for(auto& k:n.sibilantMarkers)k=local(k);
            n.consonantSeconds=local(n.consonantSeconds);n.durationSeconds=warp(b)-warp(a);
        }
        n.startSeconds=offset+warp(a)-(owner==&parent?origin:0.);
    }
    for(auto& k:owner->nativeTrimClock)k.targetSeconds=warp(k.targetSeconds)-origin;
    owner->sourceTimeMap=std::move(map);
    owner->startSeconds+=origin;owner->durationSeconds-=origin;
    if(owner->audioDurationSeconds>=0)owner->audioDurationSeconds-=origin;
    shiftClipGainEnvelopes(*owner,-origin);
    return std::abs(parent.startSeconds+nativeNotePreutteranceTarget(target,parent)-beat)<1.e-6||fail();
}

bool ProjectModel::setNotesUtauConsonantVelocity(
    const std::vector<juce::String>& noteIds, int velocity, juce::String* error)
{
    if(error)error->clear();
    const auto reject=[&](const juce::String& why){if(error)*error=why;return false;};
    if(noteIds.empty())return false;
    bool changed=false;
    {
        const juce::ScopedLock guard(lock);
        const auto selected=[&](const auto& n){return std::find(noteIds.begin(),noteIds.end(),n.id)!=noteIds.end()
            &&(n.utauConsonantVelocity!=velocity||n.importedConsonantVelocity||n.importedConsonantVelocityAmbiguous);};
        struct Edit{std::size_t track,clip;ClipData value;};std::vector<Edit> edits;
        for(std::size_t ti=0;ti<project.tracks.size();++ti)
        {
            const auto& track=project.tracks[ti];
            // The shared pitch line is expensive to build and is only consulted for
            // clips that actually contain a selected note. Building it for every
            // track made one velocity step cost the whole project, which is why the
            // control stalled in a large project.
            const auto trackHasSelection=std::any_of(track.clips.begin(),track.clips.end(),[&](const auto& clip)
                {return std::any_of(clip.notes.begin(),clip.notes.end(),selected);});
            if(!trackHasSelection)continue;
            const auto lines=track.pitchAlgorithm==PitchAlgorithm::utau?SharedPitchLines{}:sharedPitchLines(track);
            for(std::size_t ci=0;ci<track.clips.size();++ci)
            {
                const auto& original=track.clips[ci];
                if(std::none_of(original.notes.begin(),original.notes.end(),selected))continue;
                auto clip=original;
                // Natural tangents belong to the effective shared line. Freeze
                // all its in-parent readers together, before changing ANY clock.
                std::map<juce::String,std::vector<PitchCurveEditPoint>> naturalContext;
                if(track.pitchAlgorithm!=PitchAlgorithm::utau&&!prepareNativeSharedNaturalWarp(original,lines,naturalContext))
                    return reject("Consonant speed cannot retime a natural pitch curve shared across parent/graph owners; edit a closed source group first");
                for(auto& note:clip.notes)if(const auto context=naturalContext.find(note.id);context!=naturalContext.end())note.pitchControlPoints=context->second;
                for(auto& note:clip.notes)if(selected(note))
                {
                    if(track.pitchAlgorithm!=PitchAlgorithm::utau)
                    {
                        // A velocity edit retimes only the C->P onset; the musical P,
                        // the note's own start/end and every P-anchored graph window
                        // stay fixed, so virtual routes and connections do not need to
                        // be rejected. The exact shared-handle checks below still run.
                        ClipData* owner=clip.parts.empty()?&clip:nullptr;
                        for(auto& part:clip.parts)if(part.id==note.clipPartId){if(owner)return reject("Ambiguous physical source owner: "+note.id);owner=&part;}
                        if(!owner)return reject("The note has no exact physical source owner: "+note.id);
                        const auto ownerOffset=clip.parts.empty()?0.0:owner->startSeconds;
                        auto physical=*owner;physical.notes.clear();
                        for(auto n:clip.notes)if(clip.parts.empty()||n.clipPartId==owner->id){n.startSeconds-=ownerOffset;physical.notes.push_back(std::move(n));}
                        auto clock=nativeClipClock(physical);
                        double begin=note.startSeconds,boundary=begin+note.consonantSeconds,end=begin+note.durationSeconds;
                        bool score=note.nativeScoreMaterialAligned;
                        bool envelopeOnly=false;
                        if(score)
                        {
                            // C may be wholly BEFORE the nominal score note (C=P).
                            // Read actual physical source markers, not consonantSeconds==0.
                            if(physical.notes.size()!=1)return reject("Consonant speed for a shared multi-note score source requires a closed clock transaction; separate the source owner first: "+note.id);
                            auto local=note;local.startSeconds-=ownerOffset;
                            const auto row=nativeNoteSourceTiming(local,*owner,clock);
                            const auto timing=pronunciationTimingFor(row);
                            if(std::abs(ownerOffset+nativeTargetTimeAt(clock,timing.alignmentSeconds-owner->sourceOffsetSeconds)-note.startSeconds)>1.e-7)
                                return reject("The physical source P no longer aligns with this score note: "+note.id);
                            begin=ownerOffset+nativeTargetTimeAt(clock,timing.sourceStartSeconds-owner->sourceOffsetSeconds);
                            boundary=ownerOffset+nativeTargetTimeAt(clock,timing.consonantEndSeconds-owner->sourceOffsetSeconds);
                            end=ownerOffset+nativeTargetTimeAt(clock,timing.sourceEndSeconds-owner->sourceOffsetSeconds);
                            if(std::abs(begin-(ownerOffset+owner->audioStartSeconds))>1.e-7
                                ||std::abs(end-(ownerOffset+owner->audioStartSeconds+owner->audioLength()))>1.e-7)
                                return reject("Consonant speed cannot reinterpret cropped or shared pre-P source support: "+note.id);
                        }
                        if(boundary-begin<=1.e-6&&trackShowsAllNativeRegions(track)){
                            const auto region=timeHandleRegion(clip,note);
                            if(region.owner){const auto attack=handleAttack(note,region,clock);
                                if(attack.envelopeOnly&&attack.valid()){
                                    envelopeOnly=true;score=false;begin=note.startSeconds+attack.begin;
                                    boundary=note.startSeconds+attack.end;end=note.startSeconds+region.end;
                                }}
                        }
                        if(boundary>begin+1.e-6&&boundary>=end-1.e-6)
                            return reject("The requested consonant speed has no elastic vowel destination: "+note.id);
                        if(boundary>begin+1.e-6&&boundary<end-1.e-6)
                        {
                            for(const auto& other:clip.notes)if(other.id!=note.id
                                &&(clip.parts.empty()||other.clipPartId==owner->id)
                                &&std::min(end,other.startSeconds+other.durationSeconds)>std::max(begin,other.startSeconds)+1.e-8)
                                return reject("Consonant speed would retime an unrelated overlapping note sharing this physical clock: "+other.id);
                            // Long handles belonging to another reader can reach
                            // into this clock edit even when its note rectangle
                            // does not. Do not leave that reader on the old time
                            // axis while publishing new shared cubic handles.
                            const auto member=lines.memberFor(note.id);
                            if(member&&member->line)
                                for(const auto& other:original.notes)if(other.id!=note.id)
                                {
                                    const auto otherMember=lines.memberFor(other.id);
                                    if(!otherMember||otherMember->line!=member->line)continue;
                                    const auto points=ownPitchPoints(other);if(points.empty())continue;
                                    const auto from=other.startSeconds+points.front().timeSeconds;
                                    const auto to=other.startSeconds+points.back().timeSeconds;
                                    if(std::min(end,to)<=std::max(begin,from)+1.e-8)continue;
                                    // An EXPLICIT curve (author draws, frozen host
                                    // target, material-aligned source trend) carries
                                    // absolute values and does not sample this note's
                                    // C boundary, so retiming here cannot leave it on a
                                    // stale time axis. Only auto-derived natural curves
                                    // have that hazard.
                                    const auto frozen=std::find_if(clip.notes.begin(),clip.notes.end(),
                                        [&](const auto& candidate){return candidate.id==other.id;});
                                    if(frozen==clip.notes.end())continue;
                                    // Automatic material routes are generated content:
                                    // both readers were bound by the same automatic
                                    // writer, the crossing curve is its own derived
                                    // target, and preserving exactly what is heard
                                    // now keeps the neighbour intact while this
                                    // syllable's consonant clock moves. Hand-authored
                                    // or plain shared-natural domains keep the
                                    // original refusal below.
                                    if(frozen->nativeScoreMaterialAligned&&note.nativeScoreMaterialAligned)
                                    {
                                        if(frozen->pitchControlPoints.empty())
                                        {
                                            frozen->pitchControlPoints=points;
                                            frozen->nativePitchHandlesPlaced=true;
                                            frozen->pitchSupportAuthored=true;
                                        }
                                        continue;
                                    }
                                    return reject("A shared pitch handle from another note crosses this consonant clock edit; edit the closed shared domain instead: "+other.id);
                                }
                            const auto newVelocity=velocity==inheritedUtauConsonantVelocity?track.utauConsonantVelocity:velocity;
                            const auto sourceC=nativeSourceTimeAt(clock,boundary-ownerOffset)-nativeSourceTimeAt(clock,begin-ownerOffset);
                            double previousDuration=0;
                            if(score&&velocity==inheritedUtauConsonantVelocity&&track.utauConsonantVelocity==100)
                                for(const auto& previousClip:track.clips)for(const auto& previous:previousClip.notes)
                                    if(previous.id!=note.id&&std::abs(previousClip.startSeconds+previous.startSeconds+previous.durationSeconds
                                        -clip.startSeconds-note.startSeconds)<1.e-8)
                                    {if(previousDuration>0)return reject("Automatic consonant timing has ambiguous preceding score notes: "+note.id);previousDuration=previous.durationSeconds;}
                            const auto beat=clip.startSeconds+nativeNotePreutteranceTarget(note,clip);
                            // A velocity-derived C duration in an unannotated
                            // take isn't a source P. Never promote it to one.
                            const bool pin=!score&&!envelopeOnly&&(note.utauPreutteranceOverrideEnabled||!note.nativeSegments.empty())
                                &&beat>clip.startSeconds+note.startSeconds+1.e-7;
                            const auto targetScale=nativeConsonantTargetScale(sourceC,previousDuration,0,newVelocity,
                                velocity!=inheritedUtauConsonantVelocity||track.utauConsonantVelocity!=100||!score);
                            // Existing automatic short-C timing is measured by
                            // the physical clock, NEVER relabelled as velocity 100.
                            const auto scale=sourceC*targetScale/(boundary-begin);
                            const auto pivot=score?std::min(note.startSeconds,boundary):begin; // C<P leaves its post-C/pre-P context at natural speed
                            const auto newBegin=pivot+(begin-pivot)*scale,newBoundary=pivot+(boundary-pivot)*scale;
                            if(!std::isfinite(scale)||newBoundary-newBegin<.001||newBoundary>=end-.001
                                ||clip.startSeconds+newBegin<0)
                                return reject("The explicit consonant speed cannot fit positive C/vowel support inside the project; no speed was clamped: "+note.id);
                            const auto remap=[&](double t)
                            {
                                if(t>=end||(!score&&t<=begin))return t;
                                return t<=boundary?pivot+(t-pivot)*scale:newBoundary+(t-boundary)*(end-newBoundary)/(end-boundary);
                            };
                            const auto remapLocal=[&](double t){return remap(note.startSeconds+t)-note.startSeconds;};
                            std::vector<double> corners{begin-note.startSeconds,boundary-note.startSeconds,end-note.startSeconds};
                            if(score)corners.erase(corners.begin()); // affine extrapolation before C; no discontinuous outer join
                            std::vector<PitchCurveEditPoint> controls,reference,offset;
                            std::vector<PitchPoint> contour;
                            if(!warpNativePitchCurveExact(note.pitchControlPoints,corners,remapLocal,controls)
                                ||!warpNativePitchCurveExact(note.diffSingerPitchReference,corners,remapLocal,reference)
                                ||!warpNativePitchCurveExact(note.diffSingerPitchOffset,corners,remapLocal,offset)
                                ||!warpNativeSourceContourExact(note,corners,remapLocal,contour))
                                return reject("The authored pitch/source contour cannot be composed exactly with this consonant clock: "+note.id);
                            const auto newOwnerOffset=score?remap(ownerOffset):ownerOffset;
                            const auto rewriteClock=[&](std::vector<SourceTimePoint> map)
                            {
                                const auto old=map;
                                for(const auto parentTime:{begin,boundary,end})
                                {
                                    const auto t=parentTime-ownerOffset;
                                    if(!old.empty()&&t>old.front().targetSeconds&&t<old.back().targetSeconds
                                        &&std::none_of(map.begin(),map.end(),[&](const auto& p){return std::abs(p.targetSeconds-t)<1.e-8;}))map.push_back({t,nativeSourceTimeAt(old,t)});
                                }
                                std::stable_sort(map.begin(),map.end(),[](const auto& a,const auto& b){return a.targetSeconds<b.targetSeconds;});
                                for(auto& p:map)p.targetSeconds=remap(ownerOffset+p.targetSeconds)-newOwnerOffset;
                                return map;
                            };
                            owner->sourceTimeMap=rewriteClock(clock);
                            for(size_t i=1;i<owner->sourceTimeMap.size();++i){const auto& a=owner->sourceTimeMap[i-1];const auto& b=owner->sourceTimeMap[i];
                                if((a.userHandle||b.userHandle)&&b.targetSeconds-a.targetSeconds<=1.e-7)
                                    return reject("Cannot edit this source time map.");}
                            owner->nativeTrimClock=rewriteClock(owner->nativeTrimClock);
                            if(score)
                            {
                                const auto audioStart=remap(ownerOffset+owner->audioStartSeconds);
                                const auto audioEnd=remap(ownerOffset+owner->audioStartSeconds+owner->audioLength());
                                owner->durationSeconds=remap(ownerOffset+owner->durationSeconds)-newOwnerOffset;
                                owner->audioStartSeconds=audioStart-newOwnerOffset;owner->audioDurationSeconds=audioEnd-audioStart;
                                if(!clip.parts.empty())owner->startSeconds=newOwnerOffset;
                                else if(std::abs(newOwnerOffset)>1.e-9)return reject("Pre-P consonant speed requires an explicit physical child owner: "+note.id);
                            }
                            note.pitchControlPoints=std::move(controls);note.diffSingerPitchReference=std::move(reference);
                            note.diffSingerPitchOffset=std::move(offset);note.contour=std::move(contour);
                            mapDiffSingerParameterTimes(note,remapLocal);
                            if(!warpNativeAmplitudeEnvelopeExact(note.amplitudeEnvelope,corners,remapLocal))
                                return reject("The amplitude envelope cannot follow this consonant clock exactly: "+note.id);
                            for(auto& curve:note.utauFlagCurves)for(auto& p:curve.points)p.timeSeconds=remapLocal(p.timeSeconds);
                            for(auto& marker:note.sibilantMarkers)marker=remapLocal(marker);
                            note.attackSpeed=static_cast<float>(sourceC/(newBoundary-newBegin));
                            if(!envelopeOnly){
                                note.consonantSeconds=std::max(0.0,newBoundary-note.startSeconds);
                                if(!score&&!pin&&!note.utauPreutteranceOverrideEnabled&&note.nativeSegments.empty())note.utauPreutteranceSeconds=0.;
                                else if(score&&note.utauPreutteranceOverrideEnabled)note.utauPreutteranceSeconds=note.startSeconds-newBegin;
                            }
                            if(pin){juce::String issue;if(!pinNativeBeat(clip,note,beat,issue))return reject(issue);}
                        }
                    }
                    note.utauConsonantVelocity=velocity;note.importedConsonantVelocity.reset();note.importedConsonantVelocityAmbiguous=false;
                }
                edits.push_back({ti,ci,std::move(clip)});
            }
        }
        if(!edits.empty())
        {
            pushUndoLocked();for(auto& edit:edits)project.tracks[edit.track].clips[edit.clip]=std::move(edit.value);changed=true;
        }
    }
    if(changed)sendChangeMessage();
    return changed;
}

VibratoSpan vibratoSpanOf(const NoteData& note)
{
    const auto duration = std::max(0.0, note.vibratoReferenceDurationSeconds > 0
        ? note.vibratoReferenceDurationSeconds : note.durationSeconds);
    VibratoSpan span;
    span.end = duration * juce::jlimit(0.0, 100.0, note.vibratoEndPercent) / 100.0;
    span.start = std::max(0.0, span.end
        - duration * juce::jlimit(0.0, 100.0, note.vibratoLengthPercent) / 100.0);
    span.start = juce::jlimit(0.0, note.durationSeconds, span.start - note.vibratoTimeOffsetSeconds);
    span.end = juce::jlimit(0.0, note.durationSeconds, span.end - note.vibratoTimeOffsetSeconds);
    return span;
}

double vibratoCentsAt(const NoteData& note, double localSeconds)
{
    if (!note.vibratoEnabled) return 0.0;
    const auto duration = note.vibratoReferenceDurationSeconds > 0
        ? note.vibratoReferenceDurationSeconds : note.durationSeconds;
    if (duration <= 1.0e-9 || note.vibratoDepthCents == 0.0) return 0.0;
    localSeconds += note.vibratoTimeOffsetSeconds;
    // UTAU measures the vibrato span back from the end of the note; here from
    // where the vibrato ends, which is the note's end unless it was moved.
    VibratoSpan window;
    window.end = duration * juce::jlimit(0.0,100.0,note.vibratoEndPercent) / 100.0;
    window.start = std::max(0.0,window.end-duration*juce::jlimit(0.0,100.0,note.vibratoLengthPercent)/100.0);
    const auto start = window.start;
    const auto span = window.end - window.start;
    if (span <= 1.0e-9) return 0.0;
    if (localSeconds <= start) return 0.0;
    // Past its end the pitch is the note's own again.  At 100 the end is the
    // note's, and nothing reads past that.
    if (localSeconds > window.end + 1.0e-9) return 0.0;
    const auto position = juce::jlimit(0.0, 1.0, (localSeconds - start) / span);

    const auto fadeIn = juce::jlimit(0.0, 100.0, note.vibratoFadeInPercent) / 100.0;
    const auto fadeOut = juce::jlimit(0.0, 100.0, note.vibratoFadeOutPercent) / 100.0;
    auto envelope = 1.0;
    if (fadeIn > 1.0e-9) envelope = std::min(envelope, position / fadeIn);
    if (fadeOut > 1.0e-9) envelope = std::min(envelope, (1.0 - position) / fadeOut);
    envelope = juce::jlimit(0.0, 1.0, envelope);

    const auto cycleSeconds = std::max(0.01, note.vibratoCycleMs) / 1000.0;
    const auto phase = (localSeconds - start) / cycleSeconds
        + note.vibratoPhasePercent / 100.0;
    const auto swing = std::sin(phase * 2.0 * juce::MathConstants<double>::pi);
    const auto centre = note.vibratoOffsetPercent / 100.0;
    return note.vibratoDepthCents * envelope * (swing + centre);
}

void ProjectModel::setNotesUtauSplice(const std::vector<juce::String>& noteIds,
                                      bool enabled)
{
    if (noteIds.empty()) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (std::find(noteIds.begin(), noteIds.end(), note.id) != noteIds.end()
                        && note.utauSplice != enabled)
                    {
                        if (!changed) pushUndoLocked();
                        note.utauSplice = enabled;
                        changed = true;
                    }
    }
    if (changed) sendChangeMessage();
}

bool ProjectModel::resetCvvcBoundaries(const std::vector<juce::String>& noteIds,
                                       std::uint64_t expectedRevision)
{
    bool changed=false;
    {
        const juce::ScopedLock guard(lock);
        if(revision!=expectedRevision)return false;
        for(auto& track:project.tracks)
            if(track.chineseCvvc && track.utauMode==UtauMode::classic
                && trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track))
                for(auto& clip:track.clips)for(auto& note:clip.notes)
                    if(std::find(noteIds.begin(),noteIds.end(),note.id)!=noteIds.end() && !note.cvvcBoundaries.empty())
                    {
                        if(!changed)pushUndoLocked();
                        note.cvvcBoundaries.clear();
                        note.cvvcPhonemeCache.clear();
                        changed=true;
                    }
    }
    if(changed)sendChangeMessage();
    return changed;
}

bool ProjectModel::setCvvcBoundary(const juce::String& noteId, int rightPart,
                                    double position, std::uint64_t expectedRevision)
{
    if ((rightPart!=2 && rightPart!=3) || !std::isfinite(position)) return false;
    bool changed=false;
    {
        const juce::ScopedLock guard(lock);
        if (revision!=expectedRevision) return false;
        for (auto& track:project.tracks)
            if (track.chineseCvvc && track.utauMode==UtauMode::classic
                && trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track))
                for (auto& clip:track.clips) for (auto& note:clip.notes) if (note.id==noteId)
                {
                    const auto found=note.cvvcBoundaries.find(rightPart);
                    if (found!=note.cvvcBoundaries.end() && found->second==position) return false;
                    pushUndoLocked();
                    note.cvvcBoundaries[rightPart]=position;
                    note.cvvcPhonemeCache.clear();
                    changed=true;
                }
    }
    if (changed) sendChangeMessage();
    return changed;
}

bool ProjectModel::setCvvcEnvelope(const juce::String& noteId, int part, const juce::String& flag,
                                  backend::CvvcEnvelopeCurve points, std::uint64_t expectedRevision)
{
    return setCvvcEnvelopes({{noteId,part,flag,std::move(points)}},expectedRevision);
}

bool ProjectModel::setCvvcEnvelopes(std::vector<CvvcEnvelopeEdit> edits,std::uint64_t expectedRevision)
{
    for(auto& edit:edits)
    {
        if(edit.part<1||edit.part>3||edit.flag.startsWith("DS:"))return false;
        backend::CvvcEnvelopeEdits input;input[edit.part][edit.flag]=std::move(edit.points);
        auto normalized=backend::cvvcEnvelopesFromVar(backend::cvvcEnvelopesToVar(input));
        if(normalized.empty())return false;
        edit.points=std::move(normalized[edit.part][edit.flag]);
        if(edit.flag.isNotEmpty())for(auto& p:edit.points)
        {const auto& kind=flagCurveKindFor(edit.flag);p.value=juce::jlimit(kind.minimum,kind.maximum,p.value);}
    }
    bool changed=false;
    {
        const juce::ScopedLock guard(lock);
        if(revision!=expectedRevision)return false;
        for(auto& track:project.tracks)if(track.chineseCvvc&&track.utauMode==UtauMode::classic&&trackUsesVoicebankSynthesis(track))
            for(auto& clip:track.clips)for(auto& note:clip.notes)for(auto& edit:edits)if(note.id==edit.noteId)
            {
                const auto old=note.cvvcEnvelopes.find(edit.part);
                if(old!=note.cvvcEnvelopes.end())if(const auto found=old->second.find(edit.flag);
                    found!=old->second.end()&&found->second==edit.points&&(edit.flag.isEmpty()||note.utauFlagCurveEnabled))continue;
                if(!changed)pushUndoLocked();
                note.cvvcEnvelopes[edit.part][edit.flag]=std::move(edit.points);
                if(edit.flag.isNotEmpty())note.utauFlagCurveEnabled=true;
                changed=true;
            }
    }
    if(changed)sendChangeMessage();return changed;
}

void ProjectModel::setNotesUtauFlagCurveEnabled(
    const std::vector<juce::String>& noteIds, bool enabled)
{
    if (noteIds.empty()) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
        {
            // 线性flag belongs to 界 and 谋.  Switching one off is allowed
            // anywhere: a track moved to plain UTAU with curves still on has to
            // be able to put them away.
            if (enabled && !trackTakesFlagCurves(track)) continue;
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (std::find(noteIds.begin(), noteIds.end(), note.id) != noteIds.end()
                        && note.utauFlagCurveEnabled != enabled)
                    {
                        if (!changed) pushUndoLocked();
                        note.utauFlagCurveEnabled = enabled;
                        // Nothing is written here.  This used to seed a flat
                        // two-point curve on g so the lane had something to
                        // drag; the lane now draws that starting line itself,
                        // for whichever flag is on show and across the stretch
                        // that flag reaches.  Seeding as well left g -- and
                        // only g -- opening with two handles instead of one,
                        // at the note's own start and end rather than the
                        // stretch it sounds for, and made a note count as
                        // carrying a curve before anything had been drawn.
                        changed = true;
                    }
        }
    }
    if (changed) sendChangeMessage();
}

static bool editableFlagLayer(const TrackData& track,const juce::String& key)
{
    if(track.scoreReferenceOnly||!trackTakesFlagCurves(track)||key.isEmpty())return false;
    if(isNativeWcsPitch(track.pitchAlgorithm))return key.startsWith("WCS:");
    return !key.startsWith("WCS:")&&trackIsDiffSinger(track)==key.startsWith("DS:")&&!isDiffSingerParameter(key);
}

bool ProjectModel::resetNotesUtauFlagCurves(
    const std::vector<juce::String>& noteIds)
{
    if (noteIds.empty()) return false;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (note.utauFlagCurveEnabled
                        && (std::any_of(note.utauFlagCurves.begin(),note.utauFlagCurves.end(),[&](const auto& c){return editableFlagLayer(track,c.flag);})
                            ||(!track.scoreReferenceOnly&&trackUsesVoicebankSynthesis(track)&&!trackIsDiffSinger(track)&&backend::hasCvvcFlagCurve(note.cvvcEnvelopes)))
                        && std::find(noteIds.begin(), noteIds.end(), note.id)
                               != noteIds.end())
                    {
                        if (!changed) pushUndoLocked();
                        std::erase_if(note.utauFlagCurves,[&](const auto& c){return editableFlagLayer(track,c.flag);});
                        if(trackUsesVoicebankSynthesis(track)&&!trackIsDiffSinger(track))
                            for(auto& [part, curves]:note.cvvcEnvelopes)std::erase_if(curves,[&](const auto& c){return editableFlagLayer(track,c.first);});
                        changed = true;
                    }
    }
    if (changed) sendChangeMessage();
    return changed;
}

bool ProjectModel::resetNotesUtauFlagCurve(
    const std::vector<juce::String>& noteIds, const juce::String& flag)
{
    if (noteIds.empty() || flag.isEmpty() || flag.startsWith("DS:REF:") || flag.startsWith("DS:PTS:")) return false;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                {
                    if(!editableFlagLayer(track,flag)&&!(flag.startsWith("DS:ABS:")&&trackIsDiffSinger(track)&&!track.scoreReferenceOnly))continue;
                    if ((!note.utauFlagCurveEnabled && !flag.startsWith("DS:ABS:"))
                        || std::find(noteIds.begin(),noteIds.end(),note.id)==noteIds.end()) continue;
                    // HiFisampler may display a legacy unprefixed curve. Reset
                    // its native view without deleting the other engine's data.
                    if (flag.startsWith("HIFI:")) {
                        if (flagCurvePointsFor(note,flag).empty() && !backend::hasCvvcFlagCurve(note.cvvcEnvelopes,flag)) continue;
                    } else if (std::none_of(note.utauFlagCurves.begin(),note.utauFlagCurves.end(),
                        [&](const auto& curve) {return curve.flag==flag;}) && !backend::hasCvvcFlagCurve(note.cvvcEnvelopes,flag)) continue;
                    const auto keepLegacy = flag.startsWith("HIFI:")
                        && !flagCurvePointsFor(note,flag.substring(5)).empty();
                    if (!changed) pushUndoLocked();
                    std::erase_if(note.utauFlagCurves,[&](const auto& curve) {
                        return curve.flag==flag || (flag.startsWith("DS:ABS:") && curve.flag=="DS:PTS:"+flag.substring(7));
                    });
                    if (keepLegacy) note.utauFlagCurves.push_back({flag,{}});
                    for(auto& [part, curves]:note.cvvcEnvelopes)
                    {
                        curves.erase(flag);
                        if(flag.startsWith("HIFI:")&&curves.contains(flag.substring(5)))curves[flag]={};
                    }
                    changed = true;
                }
    }
    if (changed) sendChangeMessage();
    return changed;
}

bool ProjectModel::rememberDiffSingerParameters(const std::map<juce::String, std::vector<FlagCurve>>& curves)
{
    const juce::ScopedLock guard(lock);
    bool changed = false;
    for (auto& track : project.tracks) if (!track.scoreReferenceOnly&&trackIsDiffSinger(track))
    for (auto& clip : track.clips) for (auto& note : clip.notes)
    {
        const auto found = curves.find(note.id);
        if (found == curves.end()) continue;
        for (const auto& incoming : found->second)
        {
            if (!incoming.flag.startsWith("DS:AUTO:") || incoming.points.empty()) continue;
            const auto code = incoming.flag.substring(8);
            if (std::none_of(diffSingerParameterKinds().begin(), diffSingerParameterKinds().end(),
                [&](const auto& k){return juce::String(k.flag)=="DS:ABS:"+code;})) continue;
            // Explicit predictions and edited bases own their original reference.
            if (std::any_of(note.utauFlagCurves.begin(), note.utauFlagCurves.end(), [&](const auto& c){
                return c.flag=="DS:ABS:"+code || c.flag=="DS:REF:"+code;
            })) continue;
            const auto& kind = flagCurveKindFor(incoming.flag);
            auto previous = -1.e30; bool valid = true;
            for (const auto& p : incoming.points) {
                valid = valid && std::isfinite(p.timeSeconds) && std::isfinite(p.value)
                    && p.timeSeconds>previous && p.timeSeconds>=-5 && p.timeSeconds<=60
                    && p.value>=kind.minimum && p.value<=kind.maximum;
                previous=p.timeSeconds;
            }
            if (!valid) continue;
            auto old=std::find_if(note.utauFlagCurves.begin(),note.utauFlagCurves.end(),
                [&](const auto& c){return c.flag==incoming.flag;});
            if (old!=note.utauFlagCurves.end() && old->points.size()==incoming.points.size()
                && std::equal(old->points.begin(),old->points.end(),incoming.points.begin(),
                    [](const auto& a,const auto& b){return a.timeSeconds==b.timeSeconds && a.value==b.value;})) continue;
            if (old==note.utauFlagCurves.end()) note.utauFlagCurves.push_back(incoming);
            else *old=incoming;
            changed=true;
        }
    }
    // Derived results make the document dirty, but must not consume an undo step.
    if (changed) { derivedIdentity=editIdentity=++revision; sendChangeMessage(); }
    return changed;
}

bool ProjectModel::applyDiffSingerParameters(std::uint64_t expectedRevision,
    const std::map<juce::String,std::vector<FlagCurve>>& curves)
{
    const juce::ScopedLock guard(lock);
    if(revision!=expectedRevision || curves.empty()) return false;
    // Validate the entire target set before taking one undo snapshot. A stale
    // or ambiguous row must not silently commit the rest of a retake.
    std::map<juce::String,NoteData*> targets;
    for(auto& track:project.tracks)for(auto& clip:track.clips)for(auto& note:clip.notes)if(curves.contains(note.id)){
        if(note.id.isEmpty()||track.scoreReferenceOnly||!trackIsDiffSinger(track)||!targets.emplace(note.id,&note).second)return false;
    }
    if(targets.size()!=curves.size())return false;
    std::map<juce::String,std::set<juce::String>> channels;
    for(const auto& [id,items]:curves) for(const auto& c:items) {
        if(!c.flag.startsWith("DS:REF:") || c.points.empty()) return false;
        if(!channels[id].insert(c.flag.substring(7)).second)return false;
        bool known=false;
        for(const auto& k:diffSingerParameterKinds()) known=known || c.flag=="DS:REF:"+juce::String(k.flag).substring(7);
        if(!known) return false;
        const auto& kind=flagCurveKindFor(c.flag);
        double previous=-1e30;
        for(const auto& p:c.points) {
            if(!std::isfinite(p.timeSeconds)||!std::isfinite(p.value)||p.timeSeconds<=previous
                || p.timeSeconds < -5 || p.timeSeconds>60 || p.value<kind.minimum || p.value>kind.maximum) return false;
            previous=p.timeSeconds;
        }
    }
    pushUndoLocked();
    for(const auto& [id,note]:targets){
        const auto& incoming=curves.at(id);
        // An empty list explicitly releases all frozen channels. Otherwise
        // keep offsets and every channel the current bank did not predict.
        std::erase_if(note->utauFlagCurves,[&](const auto& x){return isDiffSingerParameter(x.flag)
            &&(incoming.empty()||channels.at(id).contains(x.flag.fromLastOccurrenceOf(":",false,false)));});
        note->utauFlagCurves.insert(note->utauFlagCurves.end(),incoming.begin(),incoming.end());
    }
    sendChangeMessage();return true;
}

bool ProjectModel::setDiffSingerParameterCurve(const juce::String& id,const juce::String& key,
    std::vector<FlagCurvePoint> points)
{
    const juce::ScopedLock guard(lock);
    if(std::none_of(diffSingerParameterKinds().begin(),diffSingerParameterKinds().end(),[&](const auto& k){return key==k.flag;}))return false;
    for(auto& t:project.tracks) if(!t.scoreReferenceOnly&&trackIsDiffSinger(t)) for(auto& c:t.clips) for(auto& n:c.notes) {
        if(n.id!=id) continue;
        const auto& kind=flagCurveKindFor(key);
        for(auto& p:points) {
            if(!std::isfinite(p.timeSeconds)||!std::isfinite(p.value)) return false;
            if(!std::isfinite(p.bezierX1)||!std::isfinite(p.bezierY1)||!std::isfinite(p.bezierX2)||!std::isfinite(p.bezierY2)) return false;
            p.bezierX1=juce::jlimit(0.0f,1.0f,p.bezierX1);p.bezierX2=juce::jlimit(0.0f,1.0f,p.bezierX2);
            p.bezierY1=juce::jlimit(-2.0f,3.0f,p.bezierY1);p.bezierY2=juce::jlimit(-2.0f,3.0f,p.bezierY2);
            p.timeSeconds=juce::jlimit(-5.0,60.0,p.timeSeconds);
            p.value=juce::jlimit(kind.minimum,kind.maximum,p.value);
        }
        std::stable_sort(points.begin(),points.end(),[](auto& a,auto& b){return a.timeSeconds<b.timeSeconds;});
        points.erase(std::unique(points.begin(),points.end(),[](auto& a,auto& b){return std::abs(a.timeSeconds-b.timeSeconds)<1e-5;}),points.end());
        const auto previous=diffSingerParameterHandles(n,key);
        if(points.size()==previous.size() && std::equal(points.begin(),points.end(),previous.begin(),[](auto& a,auto& b){
            return a.timeSeconds==b.timeSeconds && a.value==b.value && a.shape==b.shape
                && a.bezierX1==b.bezierX1 && a.bezierY1==b.bezierY1 && a.bezierX2==b.bezierX2 && a.bezierY2==b.bezierY2;
        })) return false;
        auto full=spliceDiffSingerParameterHandles(n,key,points);
        pushUndoLocked();
        std::erase_if(n.utauFlagCurves,[&](const auto& x){return x.flag==key||x.flag=="DS:PTS:"+key.substring(7);});
        if(!points.empty()) {
            n.utauFlagCurves.push_back({key,std::move(full)});
            n.utauFlagCurves.push_back({"DS:PTS:"+key.substring(7),std::move(points)});
        }
        sendChangeMessage(); return true;
    }
    return false;
}

bool flagCurveFitsNote(const TrackData& track,const NoteData& note,const juce::String& key)
{
    if(!trackTakesFlagCurves(track))return false;
    const auto known=[&](const auto& kinds){return std::any_of(kinds.begin(),kinds.end(),
        [&](const auto& k){return key==k.flag;});};
    if(isNativeWcsPitch(track.pitchAlgorithm))return key.startsWith("WCS:")&&known(nativeWcsFlagCurveKinds());
    if(key.startsWith("WCS:")||trackIsDiffSinger(track)!=key.startsWith("DS:"))return false;
    if(key.startsWith("RE:"))return known(reFlagCurveKinds())&&backend::wcsKernelControls(note.utauFlags+track.utauGlobalFlags).reActive;
    return true;
}

bool ProjectModel::setNoteUtauFlagCurve(const juce::String& noteId,
                                       const juce::String& flag,
                                       std::vector<FlagCurvePoint> points)
{
    if (noteId.isEmpty()) return false;
    if (flag.startsWith("DS:ABS:")) return setDiffSingerParameterCurve(noteId,flag,std::move(points));
    return setNoteUtauFlagCurves(flag, {{noteId, std::move(points)}}, std::nullopt, false);
}

bool ProjectModel::setNoteUtauFlagCurves(const juce::String& flag,
    const std::map<juce::String, std::vector<FlagCurvePoint>>& edits,
    std::optional<std::uint64_t> expectedRevision, bool enabledOnly)
{
    if (flag.isEmpty() || edits.empty() || flag.startsWith("DS:REF:") || flag.startsWith("DS:PTS:")||flag.startsWith("DS:AUTO:")) return false;
    std::map<juce::String, std::vector<FlagCurvePoint>> prepared;
    for (const auto& [id, input] : edits)
    {
        auto points = input;
        const auto& kind = flagCurveKindFor(flag);
        std::erase_if(points, [](const auto& point) { return !std::isfinite(point.timeSeconds) || !std::isfinite(point.value); });
        std::stable_sort(points.begin(), points.end(),
            [](const auto& left, const auto& right)
            {
                return left.timeSeconds < right.timeSeconds;
            });
        std::vector<FlagCurvePoint> normalized;
        normalized.reserve(points.size());
        for (auto point : points)
        {
            if (!std::isfinite(point.timeSeconds) || !std::isfinite(point.value)) continue;
            // A contour-wide shape means nothing to a single segment; it reads as a
            // straight line, so store it as one rather than leaving a value that
            // says something it cannot do.
            if (point.shape == PitchCurveShape::natural) point.shape = PitchCurveShape::linear;
            point.bezierX1 = juce::jlimit(0.0f, 1.0f, point.bezierX1);
            point.bezierX2 = juce::jlimit(0.0f, 1.0f, point.bezierX2);
            point.bezierY1 = juce::jlimit(-2.0f, 3.0f, point.bezierY1);
            point.bezierY2 = juce::jlimit(-2.0f, 3.0f, point.bezierY2);
            point.timeSeconds = juce::jlimit(-5.0, 60.0, point.timeSeconds);
            // The engine clamps this flag to that range either way; holding the
            // same one here keeps what is drawn and what is heard the same thing.
            point.value = juce::jlimit(kind.minimum, kind.maximum, point.value);
            // Two handles at the same instant would be a step the engine reads as
            // one; the later one wins, as it does there.
            if (!normalized.empty()
                && point.timeSeconds <= normalized.back().timeSeconds + 1.0e-5)
                normalized.back() = point;
            else
                normalized.push_back(point);
        }
        prepared.emplace(id, std::move(normalized));
    }
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        // A project edit arriving during a drag must not be overwritten by its preview.
        if (expectedRevision && revision != *expectedRevision) return false;
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                {
                    const auto found = prepared.find(note.id);
                    if (found == prepared.end() || (enabledOnly && !note.utauFlagCurveEnabled && !flag.startsWith("DS:ABS:"))) continue;
                    const auto& normalized = found->second;
                    if(track.scoreReferenceOnly)continue;
                    if ((!normalized.empty()||flag.startsWith("DS:")||flag.startsWith("WCS:")||isNativeWcsPitch(track.pitchAlgorithm))
                        &&!flagCurveFitsNote(track,note,flag))continue;
                    const auto existing = flagCurvePointsFor(note, flag);
                    const auto same = existing.size() == normalized.size()
                        && std::equal(existing.begin(),
                                      existing.end(), normalized.begin(),
                            [](const auto& left, const auto& right)
                            {
                                return std::abs(left.timeSeconds - right.timeSeconds) < 1.0e-9
                                    && std::abs(left.value - right.value) < 1.0e-6f
                                    && left.shape == right.shape
                                    && std::abs(left.bezierX1 - right.bezierX1) < 1.0e-6f
                                    && std::abs(left.bezierY1 - right.bezierY1) < 1.0e-6f
                                    && std::abs(left.bezierX2 - right.bezierX2) < 1.0e-6f
                                    && std::abs(left.bezierY2 - right.bezierY2) < 1.0e-6f;
                            });
                    if (same) continue;
                    if (!changed) pushUndoLocked();
                    std::erase_if(note.utauFlagCurves,
                        [&flag](const auto& curve) { return curve.flag == flag; });
                    if (flag.startsWith("DS:ABS:")) std::erase_if(note.utauFlagCurves,
                        [&](const auto& c) { return c.flag=="DS:PTS:"+flag.substring(7); });
                    // An empty native entry blocks legacy fallback, so clearing
                    // the lane really restores text/region flags after reopening.
                    if (!normalized.empty() || (flag.startsWith("HIFI:")
                        && !flagCurvePointsFor(note,flag.substring(5)).empty()))
                        note.utauFlagCurves.push_back({flag, normalized});
                    changed = true;
                }
    }
    if (changed) sendChangeMessage();
    return changed;
}

void ProjectModel::setNotesRegionFlags(const std::vector<juce::String>& noteIds,
                                       bool split, const juce::String& first,
                                       const juce::String& second,
                                       const juce::String& third,
                                       const juce::String& fourth)
{
    if (noteIds.empty()) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                {
                    if (std::find(noteIds.begin(), noteIds.end(), note.id) == noteIds.end())
                        continue;
                    if (!changed) pushUndoLocked();
                    note.utauFlagSplit = split;
                    note.utauRegionFlags1 = first.trim();
                    note.utauRegionFlags2 = second.trim();
                    note.utauRegionFlags3 = third.trim();
                    note.utauRegionFlags4 = fourth.trim();
                    changed = true;
                }
    }
    if (changed) sendChangeMessage();
}

static bool stageNativeVirtualPitchTarget(const TrackData&,const NativeVirtualConnectionPlan&,
    const NativeVirtualGroup&,const juce::String&,const std::vector<PitchCurveEditPoint>&,NativeVirtualGroup&,juce::String&);

// Validate the actual dev single-target line, not just the ordinary note PB.
// Both grids matter: baking adds new corners between the old sample times.
static bool stageJoinedVirtualBake(const TrackData& before,TrackData& after,
    const std::vector<NativeConnection>& oldEdges,const std::vector<NativeConnection>& newEdges,
    const JoinedVibrato& group,std::vector<NativeVirtualGroup>& routes)
{
    std::set<juce::String> members(group.notes.begin(),group.notes.end());
    const auto original=overlayNativeVirtualSingleLine(before,sharedPitchLines(before,oldEdges),routes);
    // dev presents a sampled, piecewise linear target. Reuse its actual knots
    // rather than introducing cubic knots between the displayed samples.
    for(auto& clip:after.clips)for(auto& note:clip.notes)if(members.contains(note.id)){
        const auto* entry=original.memberFor(note.id);
        if(!entry||!entry->virtualSinglePitch||!entry->line)continue;
        const auto start=clip.startSeconds+note.startSeconds,end=start+note.durationSeconds;
        auto times=entry->line->cornersBetween(start,end);times.push_back(start);times.push_back(end);
        std::sort(times.begin(),times.end());
        std::vector<PitchCurveEditPoint> knots;
        for(auto t:times){
            if(t<start||t>end)continue;
            if(!knots.empty()&&t-start-knots.back().timeSeconds<1.e-9)continue;
            knots.push_back({t-start,entry->line->midiAt(t),PitchCurveShape::linear});
        }
        if(knots.size()<2||knots.size()>100000)return false;
        note.pitchControlPoints=std::move(knots);
        for(auto& p:note.contour)p.manualTargetCents=(evaluatePitchCurve(note.pitchControlPoints,p.timeSeconds)-note.midiNote)*100;
    }
    auto converted=overlayNativeVirtualSingleLine(after,sharedPitchLines(after,newEdges),routes);
    for(auto& route:routes){
        if(!route.enabled||route.trackId!=before.id||std::none_of(route.orderedNoteIds.begin(),route.orderedNoteIds.end(),
            [&](const auto& id){return members.contains(id);}))continue;
        NativeVirtualConnectionPlan geometry;juce::String error;
        if(!resolveNativeVirtualGroup(before,route,geometry,error)||!nativeVirtualOwnersIndependentlyRenderable(before,geometry,error))return false;
        const auto* originalMember=original.memberFor(route.orderedNoteIds.front());
        if(!originalMember||!originalMember->virtualSinglePitch||!originalMember->line)return false;
        const auto& line=*originalMember->line;
        const auto same=[&]{
            const auto* baked=converted.memberFor(route.orderedNoteIds.front());
            if(!baked||!baked->virtualSinglePitch||!baked->line)return false;
            const auto compare=[&](const SharedPitchLine& grid){
                for(const auto& piece:grid.pieces)for(const auto& point:piece.points){
                    const auto t=point.timeSeconds;
                    const auto delta=std::abs(line.midiAt(t)-baked->line->midiAt(t));
                    if(!std::isfinite(delta)||delta>1.e-4f)return false;
                }
                return true;
            };
            return compare(line)&&compare(*baked->line);
        };
        if(same())continue;
        // The original manual or automatic bridge can override baked note points.
        // Re-encode that window through the normal dev editor, not a second layer.
        const auto plan=planNativeVirtualPitch(before,route,geometry);
        if(!plan.active||plan.conflictingWindows)return false;
        const auto fold=[&](const NativeVirtualPitchPlan& segment){
            if(!segment.active||segment.points.size()<2)return true;
            const auto from=segment.points.front().timeSeconds,to=segment.points.back().timeSeconds;
            if(to<=group.start||from>=group.start+group.duration)return true;
            auto breaks=line.cornersBetween(from,to);breaks.push_back(from);breaks.push_back(to);
            if(breaks.size()>8192)return false;
            std::vector<PitchCurveEditPoint> points;NativeVirtualGroup next;
            if(!fitBakedVibrato([&](double t){return line.midiAt(t);},std::move(breaks),points)
                ||!stageNativeVirtualPitchTarget(after,geometry,route,segment.groupId,points,next,error))return false;
            route=std::move(next);return true;
        };
        if((plan.segments.empty()||plan.includeBaseCurve)&&!fold(plan))return false;
        for(const auto& segment:plan.segments)if(!fold(segment))return false;
        converted=overlayNativeVirtualSingleLine(after,sharedPitchLines(after,newEdges),routes);
        if(!same())return false;
    }
    return true;
}

bool ProjectModel::bakeNoteVibratoIntoPitch(const juce::String& noteId)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for(auto& track:project.tracks)if(!track.scoreReferenceOnly)
            for(const auto& group:joinedVibratos(track))
                if(std::find(group.notes.begin(),group.notes.end(),noteId)!=group.notes.end()){
                    auto candidate=track;auto edges=project.nativeConnections;
                    if(!bakeJoinedVibrato(candidate,edges,group))return false;
                    auto routes=project.nativeVirtualGroups;
                    if(!routes.empty()&&!stageJoinedVirtualBake(track,candidate,project.nativeConnections,edges,group,routes))return false;
                    pushUndoLocked();track=std::move(candidate);project.nativeConnections=std::move(edges);
                    project.nativeVirtualGroups=std::move(routes);
                    sendChangeMessage();return true;
                }
        for (auto& track : project.tracks)
            if(!track.scoreReferenceOnly)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                {
                    if (note.id != noteId || !note.vibratoEnabled) continue;
                    if (note.durationSeconds <= 1.0e-9) continue;

                    // Base pitch under the swing: the edited curve if there is
                    // one, otherwise the note's own contour.
                    const auto targets = usesCleanMaterialPitch(note) && note.pitchControlPoints.empty()
                        ? renderedContourCents(note) : std::vector<float>{};
                    const auto baseAt = [&note,&targets](double time)
                    {
                        if (!note.pitchControlPoints.empty())
                            return evaluatePitchCurve(note.pitchControlPoints, time);
                        if (note.contour.empty()) return note.midiNote;
                        const auto cents = [&note,&targets](const PitchPoint& point)
                        {
                            return targets.empty() ? legacyContourCents(note, point)
                                : targets[static_cast<std::size_t>(&point - note.contour.data())];
                        };
                        if (time <= note.contour.front().timeSeconds)
                            return note.midiNote + cents(note.contour.front()) / 100.0f;
                        if (time >= note.contour.back().timeSeconds)
                            return note.midiNote + cents(note.contour.back()) / 100.0f;
                        for (std::size_t i = 1; i < note.contour.size(); ++i)
                        {
                            const auto& left = note.contour[i - 1];
                            const auto& right = note.contour[i];
                            if (time > right.timeSeconds) continue;
                            const auto width = right.timeSeconds - left.timeSeconds;
                            const auto amount = width > 1.0e-9
                                ? static_cast<float>((time - left.timeSeconds) / width) : 0.0f;
                            return note.midiNote
                                + (cents(left) + (cents(right) - cents(left)) * amount) / 100.0f;
                        }
                        return note.midiNote + cents(note.contour.back()) / 100.0f;
                    };

                    // A vibrato is a sine, and from one crest to the next
                    // trough a sine is a single curve.  Sampling it eight times
                    // a cycle wrote a hundred points where a dozen would do,
                    // and every one of them then has to be dragged by hand.
                    //
                    // One point per crest and trough, joined by the cubic that
                    // fits a half sine, carries the same shape: handles at
                    // 0.36434 leave a worst-case error of 0.00019 of the swing,
                    // against 0.01 for the plain smooth join -- a fiftieth of a
                    // cent on a hundred-cent vibrato.
                    const auto cycle = std::max(0.02, note.vibratoCycleMs / 1000.0);
                    const auto swingSpan = vibratoSpanOf(note);
                    const auto swingStart = swingSpan.start;
                    const auto swingEnd = swingSpan.end;
                    const auto phase = note.vibratoPhasePercent / 100.0;

                    std::vector<double> times;
                    times.push_back(0.0);
                    if (swingStart > 1.0e-6) times.push_back(swingStart);
                    // A sine is at an extreme a quarter turn in, and every half
                    // turn after that; it crosses zero halfway between.
                    std::vector<double> extremes;
                    for (auto index = 0; index < 8000; ++index)
                    {
                        const auto time = swingStart
                            + cycle * (0.25 + index * 0.5 - phase);
                        if (time >= swingEnd) break;
                        if (time > swingStart + 1.0e-9)
                        {
                            times.push_back(time);
                            extremes.push_back(time);
                        }
                    }
                    // Between two extremes a half turn is one curve and needs
                    // nothing in between.  The stretch before the first and
                    // after the last is whatever the phase leaves over, so a
                    // crossing goes in it -- one point, two in all -- cutting
                    // it into quarter turns the fitted curves do cover.
                    const auto firstExtreme = extremes.empty()
                        ? swingEnd : extremes.front();
                    const auto lastExtreme = extremes.empty()
                        ? swingStart : extremes.back();
                    std::vector<double> crossings;
                    for (auto index = -4; index < 8000; ++index)
                    {
                        const auto time = swingStart + cycle * (index * 0.5 - phase);
                        if (time >= swingEnd - 1.0e-9) break;
                        if (time < swingStart - 1.0e-9) continue;
                        if (time < firstExtreme - 1.0e-9 || time > lastExtreme + 1.0e-9)
                        {
                            times.push_back(time);
                            crossings.push_back(time);
                        }
                    }
                    // The swing's own end, and -- when it stops before the
                    // note does -- the note's line straight after it and at
                    // the note's end, so what follows is the note's own pitch.
                    times.push_back(swingEnd);
                    if (swingEnd < note.durationSeconds - 1.0e-6)
                    {
                        times.push_back(std::min(note.durationSeconds, swingEnd + 0.001));
                        times.push_back(note.durationSeconds);
                    }
                    std::sort(times.begin(), times.end());
                    times.erase(std::unique(times.begin(), times.end(),
                        [](double left, double right)
                        {
                            return std::abs(left - right) < 1.0e-6;
                        }), times.end());

                    std::vector<PitchCurveEditPoint> points;
                    points.reserve(times.size());
                    for (const auto time : times)
                    {
                        PitchCurveEditPoint point;
                        point.timeSeconds = time;
                        point.targetMidi = baseAt(time)
                            + static_cast<float>(vibratoCentsAt(note, time) / 100.0);
                        // What the sine does between this point and the one
                        // before decides how they are joined.  Handles fitted
                        // to each arc: worst case 0.0002 of the swing, against
                        // 0.01 for a plain smooth join and 0.21 for a straight
                        // line -- a fiftieth of a cent on a hundred cent
                        // vibrato, against ten.
                        const auto kindOf = [&](double when)
                        {
                            const auto close = [when](double value)
                            {
                                return std::abs(value - when) < 1.0e-9;
                            };
                            if (std::any_of(extremes.begin(), extremes.end(), close))
                                return 1;   // crest or trough, where it is flat
                            if (std::any_of(crossings.begin(), crossings.end(), close))
                                return 2;   // zero crossing, where it is steepest
                            return 0;
                        };
                        const auto here = kindOf(time);
                        const auto before = points.empty()
                            ? 0 : kindOf(points.back().timeSeconds);
                        point.shape = PitchCurveShape::smooth;
                        if (before == 1 && here == 1)          // half a turn
                        {
                            point.shape = PitchCurveShape::customBezier;
                            point.bezierX1 = 0.36434f;
                            point.bezierY1 = 0.0f;
                            point.bezierX2 = 0.63566f;
                            point.bezierY2 = 1.0f;
                        }
                        else if (before == 2 && here == 1)     // rising quarter
                        {
                            point.shape = PitchCurveShape::customBezier;
                            point.bezierX1 = 0.33125f;
                            point.bezierY1 = 0.52033f;
                            point.bezierX2 = 0.64000f;
                            point.bezierY2 = 1.0f;
                        }
                        else if (before == 1 && here == 2)     // falling quarter
                        {
                            point.shape = PitchCurveShape::customBezier;
                            point.bezierX1 = 0.36000f;
                            point.bezierY1 = 0.0f;
                            point.bezierX2 = 0.66875f;
                            point.bezierY2 = 0.47967f;
                        }
                        points.push_back(point);
                    }

                    pushUndoLocked();
                    note.pitchControlPoints = std::move(points);
                    note.vibratoEnabled = false;
                    note.vibratoRealLine = false;
                    changed = true;
                }
    }
    if (changed) sendChangeMessage();
    return changed;
}

void ProjectModel::setNotesVibratoRealLine(const std::vector<juce::String>& noteIds,
                                           bool enabled)
{
    if (noteIds.empty()) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
        {
            if(track.scoreReferenceOnly)continue;
            const auto targets = joinedVibratoTargets(track, noteIds);
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (std::find(targets.begin(), targets.end(), note.id) != targets.end()
                        && note.vibratoRealLine != enabled)
                    {
                        if (!changed) pushUndoLocked();
                        note.vibratoRealLine = enabled;
                        changed = true;
                    }
        }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setNotesVibrato(const std::vector<juce::String>& noteIds,
                                   const NoteData& parameters, bool enabled,
                                   std::optional<bool> realLine)
{
    if (noteIds.empty()) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
        {
            if(track.scoreReferenceOnly)continue;
            const auto targets = joinedVibratoTargets(track, noteIds);
            struct Positioned { NoteData* note; double start, end; bool selected; };
            std::vector<Positioned> ordered;
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    ordered.push_back({&note, clip.startSeconds + note.startSeconds,
                        clip.startSeconds + note.startSeconds + note.durationSeconds,
                        !note.nativeUnpitched && std::find(targets.begin(), targets.end(), note.id) != targets.end()});
            std::stable_sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b){return a.start < b.start;});
            // Keep the existing evaluator, serialization and cache keys: each
            // member reads its slice of one virtual note's vibrato clock.
            std::map<juce::String, std::pair<double, double>> clocks;
            for (size_t first = 0; first < ordered.size();)
            {
                auto last = first;
                while (enabled && ordered[last].selected && last + 1 < ordered.size()
                    && ordered[last+1].selected
                    && std::abs(ordered[last].end - ordered[last+1].start) < 1.e-7
                    && std::abs(ordered[first].note->midiNote - ordered[last+1].note->midiNote) < 1.e-4f
                    && !(trackUsesVoicebankSynthesis(track)
                        && (backend::isRestLyric(ordered[last].note->label) || backend::isRestLyric(ordered[last+1].note->label))))
                {
                    const auto seam = ordered[last].end;
                    if (std::any_of(ordered.begin(), ordered.end(), [&](const auto& other){
                        return other.note != ordered[last].note && other.note != ordered[last+1].note
                            && other.start < seam - 1.e-7 && other.end > seam + 1.e-7;
                    })) break;
                    ++last;
                }
                if (last > first)
                    for (auto i = first; i <= last; ++i)
                        clocks[ordered[i].note->id] = {ordered[last].end - ordered[first].start,
                            ordered[i].start - ordered[first].start};
                first = last + 1;
            }
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                {
                    if (note.nativeUnpitched || std::find(targets.begin(), targets.end(), note.id) == targets.end())
                        continue;
                    if (!changed) pushUndoLocked();
                    note.vibratoEnabled = enabled;
                    if (realLine) note.vibratoRealLine = *realLine;
                    note.vibratoLengthPercent = parameters.vibratoLengthPercent;
                    note.vibratoCycleMs = parameters.vibratoCycleMs;
                    note.vibratoDepthCents = parameters.vibratoDepthCents;
                    note.vibratoFadeInPercent = parameters.vibratoFadeInPercent;
                    note.vibratoFadeOutPercent = parameters.vibratoFadeOutPercent;
                    note.vibratoPhasePercent = parameters.vibratoPhasePercent;
                    note.vibratoOffsetPercent = parameters.vibratoOffsetPercent;
                    note.vibratoEndPercent = juce::jlimit(1.0, 100.0, parameters.vibratoEndPercent);
                    if (const auto clock = clocks.find(note.id); clock != clocks.end())
                    {
                        note.joinedVibratoClock=true;
                        note.vibratoReferenceDurationSeconds = clock->second.first;
                        note.vibratoTimeOffsetSeconds = clock->second.second;
                    }
                    else if(note.joinedVibratoClock){
                        note.joinedVibratoClock=false;note.vibratoTimeOffsetSeconds=0;note.vibratoReferenceDurationSeconds=0;
                    }
                    changed = true;
                }
        }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setNotesUtauJieSplitCleared(const std::vector<juce::String>& noteIds)
{
    if (noteIds.empty()) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (std::find(noteIds.begin(), noteIds.end(), note.id) != noteIds.end()
                        && note.utauJieSplitSet)
                    {
                        if (!changed) pushUndoLocked();
                        note.utauJieSplitSet = false;
                        note.utauJieSplit1 = 0.0;
                        note.utauJieSplit2 = 0.0;
                        note.utauJieSplit3 = 0.0;
                        changed = true;
                    }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setNotesUtauJieSplit(const std::vector<juce::String>& noteIds,
                                        double first, double second, double third)
{
    if (noteIds.empty()) return;
    // Keep the three boundaries ordered inside the note; a drag may collapse a
    // region to nothing but must never invert one.
    const auto third_ = juce::jlimit(0.0, 1.0, third);
    const auto second_ = juce::jlimit(0.0, third_, second);
    const auto first_ = juce::jlimit(0.0, second_, first);
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (std::find(noteIds.begin(), noteIds.end(), note.id) != noteIds.end()
                        && (!note.utauJieSplitSet
                            || note.utauJieSplit1 != first_
                            || note.utauJieSplit2 != second_
                            || note.utauJieSplit3 != third_))
                    {
                        if (!changed) pushUndoLocked();
                        note.utauJieSplitSet = true;
                        note.utauJieSplit1 = first_;
                        note.utauJieSplit2 = second_;
                        note.utauJieSplit3 = third_;
                        changed = true;
                    }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::clearNotesUtauJieSplit(const std::vector<juce::String>& noteIds)
{
    if (noteIds.empty()) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (std::find(noteIds.begin(), noteIds.end(), note.id) != noteIds.end()
                        && note.utauJieSplitSet)
                    {
                        if (!changed) pushUndoLocked();
                        note.utauJieSplitSet = false;
                        changed = true;
                    }
    }
    if (changed) sendChangeMessage();
}

bool ProjectModel::setNoteUtauOtoLocked(const juce::String& noteId,const backend::UtauOtoOverride& oto)
{
    bool changed=false;
    for(auto& track:project.tracks)for(auto& clip:track.clips)for(auto& note:clip.notes)
        if(note.id==noteId&&note.utauOto!=oto)
        {
            if(!changed)pushUndoLocked();
            note.utauOto=oto;changed=true;
        }
    return changed;
}

void ProjectModel::setNoteUtauOto(const juce::String& noteId,const backend::UtauOtoOverride& oto)
{
    bool changed=false;
    {const juce::ScopedLock guard(lock);changed=setNoteUtauOtoLocked(noteId,oto);}
    if(changed)sendChangeMessage();
}

bool ProjectModel::setNoteUtauOtoChecked(const juce::String& noteId,std::uint64_t expectedRevision,
    const backend::UtauOtoOverride& value,std::uint64_t& resultingRevision,juce::String& error)
{
    error.clear();resultingRevision=0;bool changed=false;
    {
        const juce::ScopedLock guard(lock);
        if(revision!=expectedRevision){error="The project changed while the local OTO editor was open.";return false;}
        if(noteId.isEmpty()){error="A stable note identity is required.";return false;}
        const TrackData* owner=nullptr;int matches=0;
        for(const auto& track:project.tracks)for(const auto& clip:track.clips)for(const auto& note:clip.notes)
            if(note.id==noteId){++matches;owner=&track;}
        if(matches!=1){error=matches?"Ambiguous note identity; no local OTO was changed.":"The note no longer exists.";return false;}
        if(owner->accompaniment||!owner->compose||effectiveTrackType(*owner)!=TrackType::utau||owner->utauMode!=UtauMode::classic)
        {error="This callback supports classic UTAU scalar OTO timing only, not native, DiffSinger or regional tracks.";return false;}
        if(value.enabled&&(value.hasRegions||value.classes.isNotEmpty()))
        {error="Classic OTO cannot apply regional source geometry or classes.";return false;}
        for(const auto number:{value.offsetMs,value.consonantMs,value.cutoffMs,value.preutteranceMs,value.overlapMs,value.onsetMs,value.glideMs,value.nucleusMs})
            if(!std::isfinite(number)){error="Local OTO values must be finite.";return false;}
        changed=setNoteUtauOtoLocked(noteId,value);
        resultingRevision=revision;
    }
    if(changed)sendChangeMessage();return true;
}

void ProjectModel::clearNotesUtauOto(const std::vector<juce::String>& noteIds)
{
    if (noteIds.empty()) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (note.utauOto.enabled
                        && std::find(noteIds.begin(), noteIds.end(), note.id) != noteIds.end())
                    {
                        if (!changed) pushUndoLocked();
                        note.utauOto = {};
                        changed = true;
                    }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setNotesUtauStp(const std::vector<juce::String>& noteIds,
                                   double seconds)
{
    if (noteIds.empty() || !std::isfinite(seconds)) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                {
                    if (std::find(noteIds.begin(), noteIds.end(), note.id)
                        == noteIds.end())
                        continue;
                    if (std::abs(note.utauStpSeconds - seconds) <= 1.0e-12) continue;
                    if (!changed) pushUndoLocked();
                    note.utauStpSeconds = seconds;
                    changed = true;
                }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setNoteUtauTimingOverrides(
    const juce::String& noteId, bool enabled,
    double preutteranceSeconds, double overlapSeconds)
{
    if (!std::isfinite(preutteranceSeconds) || !std::isfinite(overlapSeconds))
        return;
    const auto normalizedPreutterance = std::max(0.0, preutteranceSeconds);
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (note.id == noteId
                        && (note.utauPreutteranceOverrideEnabled != enabled
                            || note.utauOverlapOverrideEnabled != enabled
                            || (enabled && (std::abs(note.utauPreutteranceSeconds
                                                    - normalizedPreutterance) > 1.0e-9
                                || std::abs(note.utauOverlapSeconds
                                            - overlapSeconds) > 1.0e-9))))
                    {
                        pushUndoLocked();
                        note.utauPreutteranceOverrideEnabled = enabled;
                        note.utauPreutteranceSeconds = normalizedPreutterance;
                        note.utauOverlapOverrideEnabled = enabled;
                        note.utauOverlapSeconds = overlapSeconds;
                        changed = true;
                        break;
                    }
    }
    if (changed) sendChangeMessage();
}

bool ProjectModel::rememberCvvcPhonemes(const std::vector<std::pair<juce::String,juce::String>>& caches,
                                      std::uint64_t expectedRevision)
{
    const juce::ScopedLock guard(lock);
    if(revision!=expectedRevision)return false;
    bool changed=false;
    for(auto& track:project.tracks)if(track.chineseCvvc&&track.utauMode==UtauMode::classic)
        for(auto& clip:track.clips)for(auto& note:clip.notes)
            for(const auto& [id,text]:caches)if(note.id==id&&note.cvvcPhonemeCache!=text
                &&!backend::readCvvcPhonemeCache(text).spans.empty())
            {note.cvvcPhonemeCache=text;changed=true;}
    if(changed)publishedRead.reset();
    // Rendering is not a user edit: do not advance revision, push undo, or
    // trigger another render. The receiving view refreshes its own snapshot.
    return changed;
}

int ProjectModel::crossfadeNotes(std::vector<CrossfadeSpan> spans, std::uint64_t expectedRevision, bool curved)
{
    const juce::ScopedLock guard(lock);
    if (revision != expectedRevision || spans.size() < 2) return 0;
    struct Owner { NoteData* note; double start; const TrackData* track; };
    std::map<juce::String, Owner> owners;
    for (auto& track : project.tracks) for (auto& clip : track.clips) for (auto& note : clip.notes)
        for (const auto& span : spans) if (span.noteId == note.id)
            owners.emplace(note.id, Owner{&note, clip.startSeconds + note.startSeconds, &track});
    if (owners.size() != 2 || owners.begin()->second.track != owners.rbegin()->second.track) return 0;
    for (const auto& span : spans)
    {
        if (!owners.contains(span.noteId) || !std::isfinite(span.from) || !std::isfinite(span.to)
            || span.to - span.from < 1.e-6 || span.points.size() < 2 || span.part < 0 || span.part > 3) return 0;
        double last = -std::numeric_limits<double>::infinity();
        for (const auto& p : span.points)
        {
            if (!std::isfinite(p.timeSeconds) || !std::isfinite(p.gainDb) || p.timeSeconds < last) return 0;
            last = p.timeSeconds;
        }
    }
    std::stable_sort(spans.begin(), spans.end(), [](const auto& a, const auto& b) { return a.from < b.from; });
    const auto ramp = [curved](CrossfadeSpan& span, double from, double to, bool rising)
    {
        auto& points = span.points;
        const auto side = rising ? backend::AutoFadeSide::head : backend::AutoFadeSide::tail;
        const double innerTime = rising ? to : from;
        float level = nativeEnvelopeDbAt(points, innerTime);
        // Start from the level before the previous fade, even when the new
        // overlap is shorter and its inner end lands part way down the old ramp.
        const AmplitudeEnvelopePoint* inner = nullptr;
        for (const auto& p : points)
            if (p.autoFade == side && (!inner || (rising ? p.timeSeconds >= inner->timeSeconds
                                                          : p.timeSeconds < inner->timeSeconds)))
                inner = &p;
        if (!inner)
        {
            // Existing projects and standard UTAU envelopes have untagged edge
            // ramps. Recognise the linear edge or our 32-interval smoothstep,
            // leaving controls deeper in the note and the opposite edge intact.
            const int step = rising ? 1 : -1;
            int edge = rising ? 0 : static_cast<int>(points.size()) - 1;
            if (!rising && span.part && span.soundingEnd > span.from)
            {
                for (int i = 1; i < static_cast<int>(points.size()); ++i)
                    if (points[i].gainDb <= -59.9f && points[i-1].gainDb > -59.9f
                        && std::abs(points[i].timeSeconds - to) < std::abs(points[edge].timeSeconds - to))
                        edge = i;
            }
            const auto count = rising ? static_cast<int>(points.size()) - edge : edge + 1;
            const auto at = [&](int offset) -> AmplitudeEnvelopePoint& { return points[edge + step * offset]; };
            if (count >= 2 && at(0).autoFade == backend::AutoFadeSide::none && at(0).gainDb <= -59.9f
                && at(1).gainDb > at(0).gainDb && (rising ? at(0) : at(1)).linearToNext)
            {
                int intervals = 1;
                if (count >= 33)
                {
                    backend::UtauMixRamp shape; shape.length = 32; shape.rising = true; shape.smoothCurve = true;
                    const float peak = backend::envelopeGainFromDb(at(32).gainDb);
                    bool matches = peak > 0.f;
                    for (int i = 1; matches && i < 32; ++i)
                        matches = at(i).autoFade == backend::AutoFadeSide::none
                            && std::abs(at(i).gainDb-backend::envelopeDbFromGain(peak*shape.gainAt(i))) < .01f;
                    if (matches) intervals = 32;
                }
                // Note-level fades in older projects already marked their
                // generated points as seam anchors. A manual corner outside
                // the new overlap still belongs to the user's envelope.
                if (span.part || (at(0).nativeSeamAnchor && at(intervals).nativeSeamAnchor))
                    for (int i = 0; i <= intervals; ++i) at(i).autoFade = side;
                inner = &at(intervals);
            }
        }
        if (inner && (rising ? innerTime <= inner->timeSeconds + 1.e-9 : innerTime >= inner->timeSeconds - 1.e-9))
            level = inner->gainDb;
        std::erase_if(points, [&](const auto& p) { return p.autoFade == side
            || (p.timeSeconds >= from - 1.e-9 && p.timeSeconds <= to + 1.e-9); });
        points.push_back({from, rising ? -60.f : level, true, true, side});
        if (curved)
        {
            // Persist in the existing amplitude-point format so every backend,
            // the lane and undo/save consume exactly the same shape. 32 linear
            // intervals approximate CVVC's complementary smoothstep to <0.001
            // in normalized gain, without changing legacy dB interpolation.
            backend::UtauMixRamp shape; shape.length=32;shape.rising=rising;shape.smoothCurve=true;
            const auto peak=backend::envelopeGainFromDb(level);
            for(int i=1;i<shape.length;++i)
                points.push_back({from+(to-from)*i/shape.length,
                    backend::envelopeDbFromGain(peak*shape.gainAt(i)),true,true,side});
        }
        points.push_back({to, rising ? level : -60.f, true, true, side});
        std::stable_sort(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.timeSeconds < b.timeSeconds; });
    };
    std::set<std::size_t> edited;
    int count = 0;
    for (std::size_t a = 0; a < spans.size(); ++a) for (std::size_t b = a + 1; b < spans.size(); ++b)
    {
        auto& left = spans[a]; auto& right = spans[b];
        const auto end = left.soundingEnd > left.from ? std::min(left.to,left.soundingEnd) : left.to;
        const auto rightEnd = right.soundingEnd > right.from ? std::min(right.to,right.soundingEnd) : right.to;
        if (left.noteId == right.noteId || right.from >= end - 1.e-6) continue;
        // A handoff requires a preceding tail and a following head. A fully
        // nested sound is a layer, not a seam; fading it would mute the outer tail.
        if (right.from <= left.from + 1.e-6 || rightEnd <= end + 1.e-6) continue;
        ramp(left, right.from, end, false);
        ramp(right, right.from, end, true);
        edited.insert(a); edited.insert(b); ++count;
    }
    if (!count) return 0;
    bool changed = false;
    for (const auto index : edited)
    {
        const auto& span = spans[index]; auto& owner = owners.at(span.noteId);
        if (span.part)
        {
            backend::CvvcEnvelopeCurve curve;
            for (const auto& p : span.points)
                curve.push_back({(p.timeSeconds-span.from)/(span.to-span.from),p.gainDb,p.linearToNext,{},p.autoFade});
            const auto part = owner.note->cvvcEnvelopes.find(span.part);
            if (part != owner.note->cvvcEnvelopes.end())
                if (const auto old = part->second.find(juce::String()); old != part->second.end())
                {
                    for (auto& p : curve)
                    {
                        const auto at = std::lower_bound(old->second.begin(),old->second.end(),p.position-1.e-9,
                            [](const auto& point, double time){return point.position < time;});
                        if (at != old->second.end() && std::abs(at->position-p.position)<1.e-9
                            && at->value==p.value && at->linear==p.linear && at->autoFade==p.autoFade)
                        {
                            p.position = at->position;
                            if (p.autoFade == backend::AutoFadeSide::none) p.bezier = at->bezier;
                        }
                    }
                    if (old->second == curve) continue;
                }
            if (!changed) pushUndoLocked(); changed = true;
            owner.note->cvvcEnvelopes[span.part][juce::String()] = std::move(curve);
        }
        else
        {
            auto points = span.points;
            for (auto& p : points) p.timeSeconds -= owner.start;
            const auto& old = owner.note->amplitudeEnvelope;
            if (old.size() == points.size() && std::equal(old.begin(),old.end(),points.begin(),[](const auto& a,const auto& b) {
                return std::abs(a.timeSeconds-b.timeSeconds)<1.e-9 && std::abs(a.gainDb-b.gainDb)<1.e-5f
                    && a.linearToNext==b.linearToNext && a.nativeSeamAnchor==b.nativeSeamAnchor && a.autoFade==b.autoFade; })) continue;
            if (!changed) pushUndoLocked(); changed = true;
            owner.note->amplitudeEnvelope = std::move(points);
        }
    }
    if (changed) sendChangeMessage();
    return count;
}

bool ProjectModel::setNoteAmplitudeEnvelope(
    const juce::String& noteId, std::vector<AmplitudeEnvelopePoint> points)
{
    std::vector<std::pair<juce::String, std::vector<AmplitudeEnvelopePoint>>> envelopes;
    envelopes.emplace_back(noteId, std::move(points));
    return setNotesAmplitudeEnvelopes(std::move(envelopes));
}

bool ProjectModel::setNotesAmplitudeEnvelopes(
    std::vector<std::pair<juce::String, std::vector<AmplitudeEnvelopePoint>>> envelopes,
    std::optional<std::uint64_t> expectedRevision,std::optional<std::uint64_t> expectedDocument)
{
    std::set<juce::String> requested;
    for(const auto& [id,points]:envelopes){
        if(id.isEmpty()||!requested.insert(id).second)return false;
        for(const auto& p:points)if(!std::isfinite(p.timeSeconds)||!std::isfinite(p.gainDb))return false;
    }
    std::erase_if(envelopes, [](auto& entry)
    {
        auto& points = entry.second;
        std::stable_sort(points.begin(), points.end(), [](const auto& left, const auto& right)
        {
            return left.timeSeconds < right.timeSeconds;
        });
        std::vector<AmplitudeEnvelopePoint> normalized;
        normalized.reserve(points.size());
        for (auto point : points)
        {
            if (!std::isfinite(point.timeSeconds) || !std::isfinite(point.gainDb)) continue;
            point.timeSeconds = juce::jlimit(-5.0, 60.0, point.timeSeconds);
            point.gainDb = juce::jlimit(-60.0f, 12.0f, point.gainDb);
            if (!normalized.empty()
                && point.timeSeconds <= normalized.back().timeSeconds + 1.0e-5)
                continue;
            normalized.push_back(point);
        }
        points = std::move(normalized);
        return entry.first.isEmpty() || points.size() < 2;
    });
    if (envelopes.empty()||envelopes.size()!=requested.size()) return false;

    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        if((expectedRevision&&revision!=*expectedRevision)||(expectedDocument&&documentSerial!=*expectedDocument))return false;
        std::vector<NoteData*> pending;
        std::vector<std::vector<AmplitudeEnvelopePoint>*> updates;
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (const auto entry = std::find_if(envelopes.begin(), envelopes.end(),
                            [&](const auto& value) { return value.first == note.id; });
                        entry != envelopes.end())
                    {
                        if(track.scoreReferenceOnly||!requested.erase(note.id))return false;
                        const auto& points = entry->second;
                        const auto hasPartEnvelope = std::any_of(note.cvvcEnvelopes.begin(),note.cvvcEnvelopes.end(),
                            [](const auto& part){return part.second.contains(juce::String());});
                        const auto same = !hasPartEnvelope && note.amplitudeEnvelope.size() == points.size()
                            && std::equal(note.amplitudeEnvelope.begin(),
                                          note.amplitudeEnvelope.end(), points.begin(),
                                [](const auto& left, const auto& right)
                                {
                                    return std::abs(left.timeSeconds - right.timeSeconds) <= 1.0e-7
                                        && std::abs(left.gainDb - right.gainDb) <= 1.0e-4f
                                        && left.linearToNext == right.linearToNext
                                        && left.nativeSeamAnchor == right.nativeSeamAnchor && left.autoFade == right.autoFade;
                                });
                        if (same) continue;
                        pending.push_back(&note);updates.push_back(&entry->second);
                    }
        if(!requested.empty()||!saveLevelsLocked(pending,LevelDelta::envelope))return false;
        for(size_t i=0;i<pending.size();++i){
            pending[i]->amplitudeEnvelope=std::move(*updates[i]);
            for(auto& [part,curves]:pending[i]->cvvcEnvelopes)curves.erase(juce::String());
        }
        changed=true;
    }
    if (changed) sendChangeMessage();
    return changed;
}


void ProjectModel::setNoteRobustPitchCurve(const juce::String& noteId, bool enabled)
{
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (note.id == noteId && note.robustPitchCurve != enabled)
                    {
                        pushUndoLocked();
                        note.robustPitchCurve = enabled;
                        changed = true;
                        break;
                    }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::setDiffSingerOptions(const juce::String& trackId,
    const juce::String& language, const juce::String& speaker)
{
    const juce::ScopedLock guard(lock);
    for (auto& track : project.tracks)
        if (track.id == trackId && (track.diffSingerLanguage != language || track.diffSingerSpeaker != speaker))
        {
            pushUndoLocked();
            track.diffSingerLanguage = language;
            track.diffSingerSpeaker = speaker;
            sendChangeMessage();
            break;
        }
}

bool ProjectModel::applyDiffSingerPronunciation(std::uint64_t expectedRevision, const juce::String& trackId,
    const std::vector<std::pair<juce::String, juce::String>>& readings, const juce::String& dictionary)
{
    const juce::ScopedLock guard(lock);
    if (revision != expectedRevision) return false;
    auto track = std::find_if(project.tracks.begin(), project.tracks.end(),
        [&](const auto& item) { return item.id == trackId && trackIsDiffSinger(item); });
    if (track == project.tracks.end()) return false;
    std::vector<std::pair<NoteData*, juce::String>> changes;
    for (const auto& [id, value] : readings)
    {
        NoteData* found = nullptr;
        for (auto& clip : track->clips) for (auto& note : clip.notes) if (note.id == id) found = &note;
        if (found == nullptr) return false;
        if (found->diffSingerPronunciation != value.trim()) changes.emplace_back(found, value.trim());
    }
    if (changes.empty() && track->diffSingerDictionary == dictionary) return true;
    pushUndoLocked();
    if (track->diffSingerDictionary != dictionary)
        for (auto& clip : track->clips) for (auto& note : clip.notes) note.diffSingerTiming.clear();
    track->diffSingerDictionary = dictionary;
    for (const auto& [note, text] : changes)
    { note->diffSingerPronunciation = text; note->diffSingerTiming.clear(); }
    sendChangeMessage();
    return true;
}

bool ProjectModel::applyDiffSingerTiming(std::uint64_t expectedRevision,
    const std::vector<std::pair<juce::String, juce::String>>& timings)
{
    const juce::ScopedLock guard(lock);
    if (revision != expectedRevision || timings.empty()) return false;
    std::vector<std::pair<NoteData*, juce::String>> changes;
    for (const auto& [id, text] : timings)
    {
        if (text.isNotEmpty())
        {
            const auto value = juce::JSON::parse(text);
            if (!value.isObject() || value["context"].toString().isEmpty()
                || !value["tokens"].isArray() || !value["starts"].isArray()
                || value["tokens"].size() != value["starts"].size()) return false;
            for (const auto& at : *value["starts"].getArray())
                if (!at.isVoid() && (!(at.isDouble() || at.isInt() || at.isInt64())
                    || !std::isfinite((double) at))) return false;
        }
        NoteData* found = nullptr;
        for (auto& track : project.tracks) if (trackIsDiffSinger(track))
            for (auto& clip : track.clips) for (auto& note : clip.notes)
                if (note.id == id) found = &note;
        if (found == nullptr) return false;
        if (found->diffSingerTiming != text) changes.emplace_back(found, text);
    }
    if (changes.empty()) return true;
    pushUndoLocked();
    for (const auto& [note, text] : changes) note->diffSingerTiming = text;
    sendChangeMessage();
    return true;
}

bool ProjectModel::restoreDiffSingerPitchPoint(std::uint64_t expectedRevision,
    const juce::String& noteId, const std::vector<PitchCurveEditPoint>& displayedPoints, int index)
{
    const juce::ScopedLock guard(lock);
    if (revision != expectedRevision) return false;
    for (const auto& p : displayedPoints)
        if (!std::isfinite(p.timeSeconds) || !std::isfinite(p.targetMidi)) return false;
    for (auto& track : project.tracks) if (trackIsDiffSinger(track))
        for (auto& clip : track.clips) for (auto& note : clip.notes)
            if (note.id == noteId)
            {
                const auto restored = restoredDiffSingerPitchPoint(note, displayedPoints, index);
                return !restored.empty() && setNotePitchCurve(noteId, restored, true);
            }
    return false;
}

bool ProjectModel::applyDiffSingerPitch(std::uint64_t expectedRevision,
    const std::vector<std::pair<juce::String, std::vector<PitchCurveEditPoint>>>& curves,
    bool preserveOutsideNoteHandles)
{
    const juce::ScopedLock guard(lock);
    if (revision != expectedRevision || curves.empty()) return false;
    for (const auto& [id, points] : curves)
    {
        bool found = false;
        for (const auto& track : project.tracks)
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes) if (note.id == id) found = true;
        if (!found || points.empty()) return false;
        for (const auto& p : points)
            if (!std::isfinite(p.timeSeconds) || !std::isfinite(p.targetMidi)
                || p.targetMidi < 0 || p.targetMidi > 127) return false;
    }
    pushUndoLocked();
    const juce::ScopedValueSetter<bool> grouping(suppressNestedUndo, true);
    for (const auto& [id, points] : curves)
    {
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (note.id == id) { note.vibratoEnabled = false; note.utauAutoPitchTransition = false; }
        setNotePitchCurve(id, points, true);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    if (note.id == id)
                    {
                        note.diffSingerPitchReference = note.pitchControlPoints;
                        note.diffSingerPitchReferenceFromSavedPitch = false;
                        note.pitchControlPoints = compactDiffSingerPitchHandles(note.pitchControlPoints,
                            note.diffSingerPitchReference, note.durationSeconds, preserveOutsideNoteHandles);
                    }
    }
    return true;
}

bool ProjectModel::setDiffSingerPitchOffset(const juce::String& noteId,
                                            std::vector<PitchCurveEditPoint> points)
{
    for (const auto& p : points)
        if (!std::isfinite(p.timeSeconds) || !std::isfinite(p.targetMidi)) return false;
    const juce::ScopedLock guard(lock);
    for (auto& track : project.tracks) if (trackIsDiffSinger(track))
        for (auto& clip : track.clips) for (auto& note : clip.notes) if (note.id == noteId)
        {
            for (auto& p : points)
            {
                p.timeSeconds = juce::jlimit(0.0, note.durationSeconds, p.timeSeconds);
                p.targetMidi = juce::jlimit(-127.0f, 127.0f, p.targetMidi);
                p.shape = PitchCurveShape::linear;
                p.diffSingerRestoreSupport = false;
            }
            std::stable_sort(points.begin(), points.end(), [](const auto& a, const auto& b){return a.timeSeconds<b.timeSeconds;});
            std::vector<PitchCurveEditPoint> clean;
            for (const auto& p : points)
                if (!clean.empty() && std::abs(p.timeSeconds-clean.back().timeSeconds)<1e-7) clean.back()=p;
                else clean.push_back(p);
            if (clean.size()<=2 && std::all_of(clean.begin(),clean.end(),[](const auto& p){return std::abs(p.targetMidi)<1e-6f;})) clean.clear();
            const auto& old=note.diffSingerPitchOffset;
            if (old.size()==clean.size() && std::equal(old.begin(),old.end(),clean.begin(),[](const auto& a,const auto& b){
                return a.timeSeconds==b.timeSeconds && a.targetMidi==b.targetMidi;})) return true;
            pushUndoLocked();note.diffSingerPitchOffset=std::move(clean);sendChangeMessage();return true;
        }
    return false;
}

bool ProjectModel::planPointCurvesLocked(const std::vector<PointCurveEdit>& edits,PointCurvePlanPreview& out,juce::String& error,bool paintOnly,PointCurvePlanPreview* spare) const
{
    out={};error.clear();if(edits.empty()){error="No curve edits";return false;}
    std::set<const TrackData*> affected;
    const auto fail=[&](const juce::String& message){error=message;return false;};
    for(const auto& e:edits)
    {
        const bool graph=e.kind==PointCurveEdit::connectionPitch||e.kind==PointCurveEdit::connectionPitchStroke;
        if(graph)
        {
            const auto virtualTarget=std::find_if(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& group){return nativeVirtualCurveTarget(group,e.connectionId);});
            if(virtualTarget!=project.nativeVirtualGroups.end())
            {
                const auto owner=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& track){return track.id==virtualTarget->trackId;});
                if(owner==project.tracks.end())return fail("Missing virtual curve track");
                affected.insert(&*owner);
                if(e.pitchPoints.size()<2)return fail("A virtual curve needs at least two controls");
                for(const auto& point:e.pitchPoints)if(!finiteGraphPoint(point)||point.targetMidi<0||point.targetMidi>127)return fail("Invalid virtual control");
                continue;
            }
            if(std::count_if(project.nativeConnections.begin(),project.nativeConnections.end(),[&](const auto& c){return c.id==e.connectionId;})!=1)return fail("Unknown or ambiguous graph edit target");
            const auto* track=graphConnectionTrack(project,project.nativeConnections,e.connectionId,error);if(!track)return false;affected.insert(track);
            if(e.kind==PointCurveEdit::connectionPitch&&e.pitchPoints.size()<2)return fail("A graph curve needs at least two controls");
            for(const auto& p:e.pitchPoints)if(!finiteGraphPoint(p)||p.targetMidi<0||p.targetMidi>127)return fail("Invalid graph pitch control");
            continue;
        }
        const TrackData* owner=nullptr;const NoteData* note=nullptr;int count=0;
        for(const auto& t:project.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==e.noteId){owner=&t;note=&n;++count;}
        if(count!=1)return fail("Missing or ambiguous note edit target");affected.insert(owner);
        switch(e.kind)
        {
            case PointCurveEdit::pitch:
                if(note->nativeUnpitched||e.pitchPoints.empty())return fail("Missing pitched-note controls");
                for(const auto& p:e.pitchPoints)if(!finiteGraphPoint(p)||p.targetMidi<0||p.targetMidi>127
                    ||p.timeSeconds<(e.storePitchControlPoints?-30.0:0.0)||p.timeSeconds>note->durationSeconds+(e.storePitchControlPoints?30.0:0.0))return fail("Invalid note pitch controls");
                break;
            case PointCurveEdit::amplitude:
            {
                if(e.amplitudePoints.size()<2)return fail("An envelope needs at least two controls");
                std::vector<double> times;
                for(const auto& p:e.amplitudePoints)
                {if(!std::isfinite(p.timeSeconds)||!std::isfinite(p.gainDb)||p.timeSeconds< -5||p.timeSeconds>60||p.gainDb< -60||p.gainDb>12)return fail("Invalid amplitude controls");times.push_back(p.timeSeconds);}
                std::sort(times.begin(),times.end());int distinct=1;double previous=times.front();for(auto t:times)if(t>previous+1.e-5){++distinct;previous=t;}
                if(distinct<2)return fail("Envelope controls collapse to one time");break;
            }
            case PointCurveEdit::flag:
            {
                if(e.key.isEmpty()||e.key.startsWith("DS:REF:")||e.key.startsWith("DS:PTS:"))return fail("Read-only or missing parameter key");
                if(e.key.startsWith("DS:ABS:")&&!trackIsDiffSinger(*owner))return fail("This track has no DiffSinger parameter adapter");
                if(!e.flagPoints.empty()&&!flagCurveFitsNote(*owner,*note,e.key))return fail("Unsupported parameter curve for this track");
                const auto& kind=flagCurveKindFor(e.key);
                for(const auto& p:e.flagPoints)if(!std::isfinite(p.timeSeconds)||!std::isfinite(p.value)||!std::isfinite(p.bezierX1)||!std::isfinite(p.bezierY1)
                    ||!std::isfinite(p.bezierX2)||!std::isfinite(p.bezierY2)||p.timeSeconds< -5||p.timeSeconds>60||p.value<kind.minimum||p.value>kind.maximum)return fail("Invalid parameter controls");
                break;
            }
            case PointCurveEdit::cvvc:
            {
                if(e.part<1||e.part>3||e.key.startsWith("DS:")||!owner->chineseCvvc||owner->utauMode!=UtauMode::classic||!trackUsesVoicebankSynthesis(*owner))return fail("Unsupported CVVC envelope target");
                backend::CvvcEnvelopeEdits input;input[e.part][e.key]=e.cvvcPoints;
                if(backend::cvvcEnvelopesFromVar(backend::cvvcEnvelopesToVar(input)).empty())return fail("Invalid CVVC envelope controls");
                for(const auto& p:e.cvvcPoints)if(!std::isfinite(p.position)||!std::isfinite(p.value))return fail("Invalid CVVC envelope value");
                break;
            }
            default:return fail("Unknown curve edit kind");
        }
    }
    ProjectModel draft;draft.suppressNestedUndo=true;draft.revision=revision;
    draft.project.bpm=project.bpm;draft.project.beatOriginSeconds=project.beatOriginSeconds;draft.project.tempoChanges=project.tempoChanges;
    draft.project.numerator=project.numerator;draft.project.denominator=project.denominator;draft.project.gridDivision=project.gridDivision;
    draft.project.noteEditDivision=project.noteEditDivision;draft.project.nativeConnections=project.nativeConnections;draft.project.nativeVirtualGroups=project.nativeVirtualGroups;
    const auto pitchDomainOnly=std::all_of(edits.begin(),edits.end(),[](const auto& e){return e.kind==PointCurveEdit::pitch||e.kind==PointCurveEdit::connectionPitch||e.kind==PointCurveEdit::connectionPitchStroke;});
    const bool recycle=paintOnly&&pitchDomainOnly&&spare&&spare->reusable&&spare->paintRevision==revision&&spare->paintDocument==documentSerial;
    for(const auto& track:project.tracks)if(affected.count(&track))
    {
        if(track.id.isEmpty()||std::count_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==track.id;})!=1)return fail("Missing or ambiguous track identity");
        // Only the inactive paint buffer may be consumed. Restore every note
        // touched in that buffer (including ones the stroke no longer covers).
        // Graph payloads above always come from the current model. Commit and
        // external previews never use the paint buffer.
        if(recycle&&trackShowsAllNativeRegions(track))
        {
            const auto it=std::find_if(spare->tracks.begin(),spare->tracks.end(),[&](const auto& t){return t.id==track.id;});
            if(it!=spare->tracks.end()&&it->clips.size()==track.clips.size())
            {
                bool valid=true;
                for(size_t c=0;c<track.clips.size()&&valid;++c)
                {
                    auto& old=it->clips[c];const auto& fresh=track.clips[c];
                    if(old.id!=fresh.id||old.notes.size()!=fresh.notes.size()){valid=false;break;}
                    for(size_t n=0;n<fresh.notes.size();++n)
                    {
                        if(old.notes[n].id!=fresh.notes[n].id){valid=false;break;}
                        if(spare->touchedNotes.contains(fresh.notes[n].id))old.notes[n]=fresh.notes[n];
                    }
                }
                if(valid){draft.project.tracks.push_back(std::move(*it));continue;}
            }
        }
        draft.project.tracks.push_back(track); // real affected tracks, not a whole-project clone
    }
    std::set<juce::String> editedPitchNotes,editedPitchGraphs;
    for(const auto& e:edits)
        if(e.kind==PointCurveEdit::pitch)editedPitchNotes.insert(e.noteId);
        else if(e.kind==PointCurveEdit::connectionPitch||e.kind==PointCurveEdit::connectionPitchStroke)editedPitchGraphs.insert(e.connectionId);
    // These pitch setters mutate only the addressed notes and connection/group
    // payloads. Do not serialize unrelated notes/source contours twice per pointer
    // move. Keep the SAME codec and exact net-no-op comparison on their writable
    // domain; other edit kinds retain the established full-draft comparison.
    const auto changedDomainFingerprint=[&]()
    {
        if(!pitchDomainOnly)return draft.contentFingerprint();
        ProjectModel changed;
        for(const auto& connection:draft.project.nativeConnections)
            if(editedPitchGraphs.count(connection.id))changed.project.nativeConnections.push_back(connection);
        // A hop setter may reshape its owner's other stored windows, so include
        // the WHOLE addressed group payload, but no unrelated groups.
        for(const auto& group:draft.project.nativeVirtualGroups)
            if(std::any_of(editedPitchGraphs.begin(),editedPitchGraphs.end(),[&](const auto& id){return nativeVirtualCurveTarget(group,id);}))
                changed.project.nativeVirtualGroups.push_back(group);
        if(!editedPitchNotes.empty())for(const auto& track:draft.project.tracks)
        {
            TrackData scoped;scoped.id=track.id;scoped.trackType=track.trackType;scoped.pitchAlgorithm=track.pitchAlgorithm;
            for(const auto& clip:track.clips)
            {
                ClipData selected;selected.id=clip.id;
                for(const auto& note:clip.notes)if(editedPitchNotes.count(note.id))selected.notes.push_back(note);
                if(!selected.notes.empty())scoped.clips.push_back(std::move(selected));
            }
            if(!scoped.clips.empty())changed.project.tracks.push_back(std::move(scoped));
        }
        return changed.contentFingerprint();
    };
    // Drawing never consumes `changed`. Only commit and external preview
    // clients require the full persisted before/after no-op test.
    const auto baseline=paintOnly?0:changedDomainFingerprint();
    // NOTE setters are the existing authorities, isolated with undo suppressed
    // and no listeners. Their source-fact/normalization behavior is not copied.
    for(const auto& e:edits)switch(e.kind)
    {
        case PointCurveEdit::pitch:if(!draft.setNotePitchCurve(e.noteId,e.pitchPoints,e.storePitchControlPoints,e.authorPitchSupport,e.userAuthored))return fail("Pitched note edit was rejected");break;
        case PointCurveEdit::amplitude:(void)draft.setNotesAmplitudeEnvelopes({{e.noteId,e.amplitudePoints}});break;
        case PointCurveEdit::flag:(void)draft.setNoteUtauFlagCurve(e.noteId,e.key,e.flagPoints);break;
        case PointCurveEdit::cvvc:(void)draft.setCvvcEnvelope(e.noteId,e.part,e.key,e.cvvcPoints,draft.revision);break;
        default:break;
    }
    // GRAPH commands see the proposed note score, never an old endpoint chord.
    for(const auto& e:edits)if(e.kind==PointCurveEdit::connectionPitch||e.kind==PointCurveEdit::connectionPitchStroke)
    {
        const auto virtualTarget=std::find_if(draft.project.nativeVirtualGroups.begin(),draft.project.nativeVirtualGroups.end(),[&](const auto& group){return nativeVirtualCurveTarget(group,e.connectionId);});
        if(virtualTarget!=draft.project.nativeVirtualGroups.end())
        {
            auto points=e.pitchPoints;
            if(e.kind==PointCurveEdit::connectionPitchStroke)
            {
                const auto owner=std::find_if(draft.project.tracks.begin(),draft.project.tracks.end(),[&](const auto& track){return track.id==virtualTarget->trackId;});
                if(owner==draft.project.tracks.end())return fail("Missing virtual stroke track");
                const auto curves = nativeVirtualPitchCurvesForTrack(*owner,
                    std::span<const NativeVirtualGroup>(&*virtualTarget, 1));
                const auto current=std::find_if(curves.begin(),curves.end(),[&](const auto& curve){return curve.connectionId==e.connectionId;});
                if(current==curves.end())return fail("Unresolved virtual stroke target");
                std::vector<PitchCurveEditPoint> composed;
                if(!composeResolvedConnectionPitchStroke(*current,points,composed,error)){if(error.isNotEmpty())return false;continue;}
                points=std::move(composed);
            }
            if(e.reanchorConnectionEndpoints)
            {
                const auto owner=std::find_if(draft.project.tracks.begin(),draft.project.tracks.end(),[&](const auto& track){return track.id==virtualTarget->trackId;});
                if(owner==draft.project.tracks.end())return fail("Missing proposed virtual track");
                auto left=virtualTarget->orderedNoteIds.front(),right=virtualTarget->orderedNoteIds.back();
                if(virtualTarget->id!=e.connectionId)
                {
                    NativeVirtualConnectionPlan geometry;if(!resolveNativeVirtualGroup(*owner,*virtualTarget,geometry,error))return false;
                    const auto hops=nativeVirtualPitchHops(*virtualTarget,geometry);const auto hop=std::find_if(hops.begin(),hops.end(),[&](const auto& h){return h.group.id==e.connectionId;});
                    if(hop==hops.end())return fail("Stale virtual hop endpoint target");left=hop->group.orderedNoteIds.front();right=hop->group.orderedNoteIds.back();
                }
                // These are score anchors, not preutterance anchors. Avoid
                // deriving every physical source clock for the two score IDs.
                const NativeVirtualEndpointIndex lookup(*owner);
                const auto a=lookup.endpoints.find(left),b=lookup.endpoints.find(right);
                if(a==lookup.endpoints.end()||b==lookup.endpoints.end()||!a->second.note||!b->second.note)return fail("Missing proposed virtual endpoint");
                const auto anchor=[](const auto& endpoint,double t){return evaluatePitchCurve(ownPitchPoints(*endpoint.note),t-(endpoint.parent->startSeconds+endpoint.note->startSeconds));};
                points.front().targetMidi=anchor(a->second,points.front().timeSeconds);
                points.back().targetMidi=anchor(b->second,points.back().timeSeconds);
            }
            (void)draft.setNativeVirtualPitchCurve(e.connectionId,points,error);if(error.isNotEmpty())return false;
            continue;
        }
        const auto* track=graphConnectionTrack(draft.project,draft.project.nativeConnections,e.connectionId,error);if(!track)return false;
        auto points=e.pitchPoints;
        if(e.kind==PointCurveEdit::connectionPitchStroke)
        {
            std::vector<PitchCurveEditPoint> composed;
            if(!composeConnectionPitchStroke(*track,draft.project.nativeConnections,e.connectionId,points,composed,error))
            {if(error.isNotEmpty())return false;continue;}
            points=std::move(composed);
        }
        else if(e.reanchorConnectionEndpoints)
        {
            const auto c=std::find_if(draft.project.nativeConnections.begin(),draft.project.nativeConnections.end(),[&](const auto& c){return c.id==e.connectionId;});
            const auto endpoints=graphPitchEndpoints(*track);const auto a=std::find_if(endpoints.begin(),endpoints.end(),[&](const auto& n){return n.note->id==c->leftNoteId;});
            const auto b=std::find_if(endpoints.begin(),endpoints.end(),[&](const auto& n){return n.note->id==c->rightNoteId;});
            if(a==endpoints.end()||b==endpoints.end())return fail("Missing proposed graph endpoint");
            const auto base=sharedPitchLines(*track);
            points.front().targetMidi=graphBaseMidiAt(base,*a,points.front().timeSeconds,{},nullptr);
            points.back().targetMidi=graphBaseMidiAt(base,*b,points.back().timeSeconds,{},nullptr);
        }
        (void)prepareConnectionPitchEdit(*track,draft.project.nativeConnections,e.connectionId,points,error);if(error.isNotEmpty())return false;
    }
    if(paintOnly&&pitchDomainOnly){out.paintRevision=revision;out.paintDocument=documentSerial;out.reusable=true;out.touchedNotes.insert(editedPitchNotes.begin(),editedPitchNotes.end());}
    out.changed=!paintOnly&&changedDomainFingerprint()!=baseline;out.tracks=std::move(draft.project.tracks);out.connections=std::move(draft.project.nativeConnections);out.virtualGroups=std::move(draft.project.nativeVirtualGroups);return true;
}

bool ProjectModel::previewPointCurves(const std::vector<PointCurveEdit>& edits,std::uint64_t expectedRevision,
    PointCurvePlanPreview& out,juce::String& error,bool paintOnly,PointCurvePlanPreview* spare) const
{
    const juce::ScopedLock guard(lock);out={};error.clear();
    if(revision!=expectedRevision){error="Project changed during the curve gesture";return false;}
    return planPointCurvesLocked(edits,out,error,paintOnly,spare);
}

bool ProjectModel::setPointCurves(std::vector<PointCurveEdit> edits, std::uint64_t expectedRevision,juce::String* diagnostic)
{
    const juce::ScopedLock guard(lock);if(diagnostic)diagnostic->clear();
    if(revision!=expectedRevision||edits.empty()){if(diagnostic)*diagnostic="Stale or empty curve gesture";return false;}
    PointCurvePlanPreview planned;juce::String error;
    if(!planPointCurvesLocked(edits,planned,error)){if(diagnostic)*diagnostic=error;return false;}
    if(!planned.changed)return false;
    // Piano-roll point drags and strokes use the batch planner, not the
    // direct setter. For a single group publish just its validated payload.
    if(std::all_of(edits.begin(),edits.end(),[](const auto& e){
        return e.kind==PointCurveEdit::connectionPitch||e.kind==PointCurveEdit::connectionPitchStroke;
    })){
        auto& groups=project.nativeVirtualGroups;
        const auto owner=std::find_if(groups.begin(),groups.end(),[&](const auto& g){return nativeVirtualCurveTarget(g,edits.front().connectionId);});
        if(owner!=groups.end()&&std::all_of(edits.begin(),edits.end(),[&](const auto& e){
            return nativeVirtualCurveTarget(*owner,e.connectionId)&&std::count_if(groups.begin(),groups.end(),
                [&](const auto& g){return nativeVirtualCurveTarget(g,e.connectionId);})==1;
        })){
            const auto next=std::find_if(planned.virtualGroups.begin(),planned.virtualGroups.end(),[&](const auto& g){return g.id==owner->id;});
            if(next==planned.virtualGroups.end())return false;
            saveVirtualGroupLocked(*owner);*owner=std::move(*next);sendChangeMessage();return true;
        }
    }
    pushUndoLocked();
    for(auto& track:planned.tracks)
    {
        const auto at=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==track.id;});
        *at=std::move(track);
    }
    project.nativeConnections=std::move(planned.connections);project.nativeVirtualGroups=std::move(planned.virtualGroups);sendChangeMessage();return true;
}

bool ProjectModel::setNotePitchCurve(const juce::String& noteId,
                                     std::vector<PitchCurveEditPoint> points,
                                     bool storeControlPoints, bool authorPitchSupport,
                                     bool userAuthored)
{
    if (points.empty()) return false;
    std::stable_sort(points.begin(), points.end(), [](const auto& left, const auto& right)
    {
        return left.timeSeconds < right.timeSeconds;
    });
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                {
                    if (track.scoreReferenceOnly || note.id != noteId || note.nativeUnpitched) continue;
                    for (auto& point : points)
                    {
                        // Handles reach before the note, and a UST bend runs
                        // on past its end.  Held to the note's own span, every
                        // point past the end was pulled back to it whenever any
                        // one point of the note was touched -- moving points
                        // nobody had moved, and reshaping the note's tail.
                        const auto minimumTime = storeControlPoints ? -30.0 : 0.0;
                        const auto maximumTime = storeControlPoints
                            ? note.durationSeconds + 30.0 : note.durationSeconds;
                        point.timeSeconds = juce::jlimit(minimumTime, maximumTime,
                                                         point.timeSeconds);
                        point.targetMidi = juce::jlimit(0.0f, 127.0f, point.targetMidi);
                    }
                    pushUndoLocked();
                    changed = true;
                    if (trackShowsAllNativeRegions(track)) note.nativePitchHandlesPlaced = true;
                    if(authorPitchSupport)note.pitchSupportAuthored=true; // explicit OR; local edits preserve prior intent
                    if(userAuthored)note.pitchUserAuthored=true;
                    if (storeControlPoints) note.pitchControlPoints = points;
                    else note.pitchControlPoints.clear();

                    // User-created notes initially contain only two endpoints.
                    // Densify them before drawing so a freehand edit has the
                    // same 5 ms precision as imported Melodyne/FCPE contours.
                    auto needsDensifying = note.contour.size() < 2;
                    for (std::size_t index = 1; index < note.contour.size(); ++index)
                        needsDensifying = needsDensifying
                            || note.contour[index].timeSeconds
                                - note.contour[index - 1].timeSeconds > 0.0075;
                    if(trackShowsAllNativeRegions(track))
                    {
                        // A local native stroke must not rebuild/erase factual
                        // source knots elsewhere. Union interpolated supports,
                        // retaining every old tuple and its voiced/manual flags.
                        const auto original=note.contour;
                        const auto sourceAt=[&](double t)
                        {
                            PitchPoint p;p.timeSeconds=t;if(original.empty())return p;
                            auto r=std::lower_bound(original.begin(),original.end(),t,[](const auto& p,double v){return p.timeSeconds<v;});
                            if(r==original.end()){p=original.back();p.timeSeconds=t;return p;}
                            if(r==original.begin()||r->timeSeconds==t){p=*r;p.timeSeconds=t;return p;}
                            const auto& a=*std::prev(r);p=a;const auto u=static_cast<float>((t-a.timeSeconds)/(r->timeSeconds-a.timeSeconds));
                            p.timeSeconds=t;p.relativeCents+=(r->relativeCents-a.relativeCents)*u;p.withoutVibratoCents+=(r->withoutVibratoCents-a.withoutVibratoCents)*u;
                            p.voiced=a.voiced&&r->voiced;p.hasManualTarget=a.hasManualTarget&&r->hasManualTarget;
                            if(p.hasManualTarget)p.manualTargetCents+=(r->manualTargetCents-a.manualTargetCents)*u;return p;
                        };
                        std::vector<double> supports;
                        const auto from=storeControlPoints?0.0:points.front().timeSeconds;
                        const auto to=storeControlPoints?note.durationSeconds:points.back().timeSeconds;
                        if(needsDensifying)for(double t=from;t<to;t+=.005)supports.push_back(t);
                        for(const auto& p:points)if(p.timeSeconds>=0&&p.timeSeconds<=note.durationSeconds)supports.push_back(p.timeSeconds);
                        if(original.size()<2){supports.push_back(0);supports.push_back(note.durationSeconds);}
                        std::sort(supports.begin(),supports.end());supports.erase(std::unique(supports.begin(),supports.end()),supports.end());
                        for(auto t:supports)
                        {
                            const auto r=std::lower_bound(original.begin(),original.end(),t,[](const auto& p,double v){return p.timeSeconds<v;});
                            if(r==original.end()||r->timeSeconds!=t)note.contour.push_back(sourceAt(t));
                        }
                        std::stable_sort(note.contour.begin(),note.contour.end(),[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
                    }
                    else if (needsDensifying)
                    {
                        const auto original = note.contour;
                        const auto evaluate = [&](double time)
                        {
                            PitchPoint result;
                            result.timeSeconds = time;
                            if (original.empty()) return result;
                            const auto right = std::lower_bound(original.begin(), original.end(), time,
                                [](const PitchPoint& point, double value)
                                {
                                    return point.timeSeconds < value;
                                });
                            const auto rightIndex = static_cast<std::size_t>(right == original.end()
                                ? original.size() - 1 : right - original.begin());
                            const auto leftIndex = rightIndex > 0
                                && original[rightIndex].timeSeconds > time ? rightIndex - 1 : rightIndex;
                            const auto& left = original[leftIndex];
                            const auto& next = original[rightIndex];
                            const auto amount = next.timeSeconds > left.timeSeconds
                                ? static_cast<float>(juce::jlimit(0.0, 1.0,
                                    (time - left.timeSeconds)
                                        / (next.timeSeconds - left.timeSeconds))) : 0.0f;
                            result.relativeCents = left.relativeCents
                                + (next.relativeCents - left.relativeCents) * amount;
                            result.withoutVibratoCents = left.withoutVibratoCents
                                + (next.withoutVibratoCents - left.withoutVibratoCents) * amount;
                            result.voiced = left.voiced && next.voiced;
                            if (left.hasManualTarget && next.hasManualTarget)
                            {
                                result.hasManualTarget = true;
                                result.manualTargetCents = left.manualTargetCents
                                    + (next.manualTargetCents - left.manualTargetCents) * amount;
                            }
                            return result;
                        };
                        note.contour.clear();
                        for (double time = 0.0; time < note.durationSeconds; time += 0.005)
                            note.contour.push_back(evaluate(time));
                        note.contour.push_back(evaluate(note.durationSeconds));
                    }

                    const auto firstTime = points.front().timeSeconds;
                    const auto lastTime = points.back().timeSeconds;
                    const auto targetAt = [&](double time)
                    {
                        return evaluatePitchCurve(points, time);
                    };
                    if (points.size() == 1 && !note.contour.empty())
                    {
                        auto nearest = std::min_element(note.contour.begin(), note.contour.end(),
                            [&](const auto& left, const auto& right)
                            {
                                return std::abs(left.timeSeconds - firstTime)
                                    < std::abs(right.timeSeconds - firstTime);
                            });
                        nearest->manualTargetCents =
                            (points.front().targetMidi - note.midiNote) * 100.0f;
                        nearest->hasManualTarget = true;
                    }
                    else
                    {
                        // Control points describe the whole note, so they apply
                        // to all of it.  Anchors get trimmed away from the ends
                        // where a note abuts its neighbour, and writing only
                        // between the outermost anchors left the contour holding
                        // its old value beyond them - a step down at the first
                        // anchor and back up at the last, which is what showed
                        // up as a break across the consonant even though the
                        // anchors themselves were continuous.  Outside the
                        // anchor span evaluatePitchCurve holds the end value,
                        // matching what encodePitchbend sends.
                        //
                        // A freehand or line stroke is a local edit and stays
                        // confined to the stretch it covers, so that it cannot
                        // wipe measured pitch elsewhere in the note.
                        // Native UV samples retain the authored guide too, but
                        // keep voiced=false: the guide never creates source F0.
                        for (auto& point : note.contour)
                            if ((point.voiced || trackShowsAllNativeRegions(track))
                                && (storeControlPoints
                                    || (point.timeSeconds >= firstTime - 1.0e-7
                                        && point.timeSeconds <= lastTime + 1.0e-7)))
                            {
                                point.manualTargetCents =
                                    (targetAt(point.timeSeconds) - note.midiNote) * 100.0f;
                                point.hasManualTarget = true;
                            }
                    }
                    break;
                }
    }
    if (changed) sendChangeMessage();
    return changed;
}

ProjectModel::PlannedNote ProjectModel::plannedNoteFor(
    double startSeconds, double requestedSeconds, double clipSeconds,
    const std::vector<NoteSpan>& occupied)
{
    // Anything shorter than this is widened to the model's own floor below,
    // which would put the overlap straight back in.
    constexpr auto shortest = 0.01;
    constexpr auto epsilon = 1.0e-9;

    PlannedNote planned;
    if (startSeconds < -epsilon) return planned;
    // Past the end of the clip there is no room.  Clamping instead is what
    // used to stack notes on the final instant.
    if (startSeconds > clipSeconds - shortest + epsilon) return planned;

    auto room = std::min(requestedSeconds, clipSeconds - startSeconds);
    for (const auto& span : occupied)
    {
        const auto end = span.startSeconds + span.durationSeconds;
        // The moment asked for is inside a note that is already there.
        if (span.startSeconds <= startSeconds + epsilon
            && startSeconds < end - epsilon)
            return planned;
        // A note begins further along: the new one stops where it starts.
        if (span.startSeconds > startSeconds)
            room = std::min(room, span.startSeconds - startSeconds);
    }
    if (room < shortest - epsilon) return planned;

    planned.create = true;
    planned.startSeconds = startSeconds;
    planned.durationSeconds = room;
    return planned;
}

namespace
{
// How far into a clip a note may reach.  A clip with a recording behind it is
// as long as its audio and that is the end of it; one composed here is only a
// span of the timeline, so a note may push it out.
double writableEndOf(const ClipData& clip, double startSeconds, double duration)
{
    if (clip.sourceFile != juce::File()) return clip.durationSeconds;
    return std::max(clip.durationSeconds, startSeconds + std::max(0.0, duration));
}
}

bool ProjectModel::canAddEmptyTuningClip(const juce::String& trackId, double startSeconds) const
{
    if (!std::isfinite(startSeconds) || startSeconds < 0.0) return false;
    const juce::ScopedLock guard(lock);
    for (const auto& track : project.tracks)
        if (track.id == trackId && !track.accompaniment)
            return std::none_of(track.clips.begin(),track.clips.end(),[&](const auto& clip)
            { return startSeconds >= clip.startSeconds && startSeconds < clip.startSeconds+clip.durationSeconds; });
    return false;
}

juce::String ProjectModel::addEmptyTuningClip(const juce::String& trackId, double startSeconds, double durationSeconds)
{
    if (!std::isfinite(durationSeconds) || durationSeconds < 0.01 || !std::isfinite(startSeconds+durationSeconds)) return {};
    juce::String created;
    {
        const juce::ScopedLock guard(lock);
        if (!canAddEmptyTuningClip(trackId,startSeconds)) return {};
        for (auto& track : project.tracks) if (track.id == trackId)
        {
            pushUndoLocked();
            track.compose = true;
            ClipData clip;clip.id=created=makeId("clip");clip.startSeconds=startSeconds;
            clip.durationSeconds=clip.sourceDurationSeconds=durationSeconds;
            track.clips.push_back(std::move(clip));
            std::stable_sort(track.clips.begin(),track.clips.end(),[](const auto& a,const auto& b){return a.startSeconds<b.startSeconds;});
            break;
        }
    }
    if (created.isNotEmpty()) sendChangeMessage();
    return created;
}

juce::String ProjectModel::addClip(const juce::String& trackId,
                                   double startSeconds, double durationSeconds)
{
    juce::String created;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            if (track.id == trackId && track.compose)
            {
                pushUndoLocked();
                ClipData clip;
                clip.id = makeId("clip");
                clip.startSeconds = std::max(0.0, startSeconds);
                clip.durationSeconds = std::max(0.01, durationSeconds);
                clip.sourceDurationSeconds = clip.durationSeconds;
                created = clip.id;
                track.clips.push_back(std::move(clip));
                std::stable_sort(track.clips.begin(), track.clips.end(),
                    [](const auto& left, const auto& right)
                    { return left.startSeconds < right.startSeconds; });
                break;
            }
    }
    if (created.isNotEmpty()) sendChangeMessage();
    return created;
}

juce::String ProjectModel::addNoteLocked(ClipData& destination,
                                         const PlannedNote& planned, float midiNote)
{
    pushUndoLocked();
    NoteData note;
    for (const auto& track : project.tracks) for (const auto& clip : track.clips)
        if (&clip == &destination) note.utauFlagCurveEnabled = trackIsDiffSinger(track);
    note.id = makeId("note");
    note.startSeconds = planned.startSeconds;
    note.durationSeconds = planned.durationSeconds;
    note.consonantSeconds = std::min(0.04, note.durationSeconds * 0.3);
    note.midiNote = juce::jlimit(0.0f, 127.0f, midiNote);
    note.sourceMidiCenter = note.midiNote;
    note.contour.push_back({ 0.0, 0.0f, 0.0f, true });
    note.contour.push_back({ note.durationSeconds, 0.0f, 0.0f, true });
    const auto id = note.id;
    const auto reach = note.startSeconds + note.durationSeconds;
    destination.notes.push_back(std::move(note));
    if (destination.sourceFile == juce::File() && destination.durationSeconds < reach)
    {
        destination.durationSeconds = reach;
        destination.sourceDurationSeconds = reach;
    }
    std::stable_sort(destination.notes.begin(), destination.notes.end(),
        [](const auto& left, const auto& right) { return left.startSeconds < right.startSeconds; });
    return id;
}

juce::String ProjectModel::insertPrefixNote(const juce::String& noteId,
                                           double targetOverlapSeconds)
{
    juce::String created;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
            {
                const auto found = std::find_if(clip.notes.begin(), clip.notes.end(),
                    [&noteId](const auto& note) { return note.id == noteId; });
                if (found == clip.notes.end()) continue;
                if (found->startSeconds <= 1.0e-9||found->durationSeconds<=1.e-9||track.scoreReferenceOnly
                    ||track.accompaniment||effectiveTrackType(track)!=TrackType::utau) return {};
                pushUndoLocked();
                // Its vowel from its own beat, so the consonant is heard up to
                // it.  The overlap it had goes back in with the pin, since the
                // two are pinned together.
                found->utauPitchAttackOffset.reset();
                found->utauPreutteranceOverrideEnabled = true;
                found->utauPreutteranceSeconds = 0.0;
                found->utauOverlapOverrideEnabled = true;
                found->utauOverlapSeconds = std::isfinite(targetOverlapSeconds)
                    ? targetOverlapSeconds : 0.0;
                NoteData prefix;
                prefix.id = makeId("note");
                prefix.startSeconds = found->startSeconds;
                prefix.durationSeconds = 0.0;
                prefix.consonantSeconds = 0.0;
                prefix.midiNote = found->midiNote;
                prefix.sourceMidiCenter = found->midiNote;
                prefix.label = found->label;
                prefix.utauConsonantVelocity=found->utauConsonantVelocity;
                prefix.importedConsonantVelocity=found->importedConsonantVelocity;
                prefix.importedConsonantVelocityAmbiguous=found->importedConsonantVelocityAmbiguous;
                prefix.contour.push_back({ 0.0, 0.0f, 0.0f, true });
                prefix.contour.push_back({ 0.0, 0.0f, 0.0f, true });
                created = prefix.id;
                clip.notes.insert(found, std::move(prefix));
                break;
            }
    }
    if (created.isNotEmpty()) sendChangeMessage();
    return created;
}

void ProjectModel::flattenNotePitch(const std::vector<juce::String>& noteIds, bool snapNativeToSemitone)
{
    if (noteIds.empty()) return;
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                {
                    if (std::find(noteIds.begin(), noteIds.end(), note.id)
                        == noteIds.end())
                        continue;
                    if (note.nativeUnpitched) continue;
                    if (!changed) pushUndoLocked();
                    changed = true;

                    if (snapNativeToSemitone && trackShowsAllNativeRegions(track))
                        note.midiNote = juce::jlimit(0.0f, 127.0f, std::round(note.midiNote));
                    if (trackShowsAllNativeRegions(track))
                    {
                        note.nativeIndependentPitch = true;
                        note.nativePitchHandlesPlaced = false;
                        note.utauAutoPitchTransition = false;
                        note.utauPitchAttackOffset.reset();
                        note.vibratoEnabled = false;
                    }
                    for (auto& point : note.contour)
                    {
                        // Every frame, not only the voiced ones.  Where nothing
                        // was detected the note should move with the rest
                        // rather than keep whatever it was holding.
                        point.manualTargetCents = 0.0f;
                        point.hasManualTarget = true;
                    }
                    // Drift and modulation reshape the measured curve, and
                    // there is no longer a curve to reshape.
                    note.drift = 0.0f;
                    note.modulation = 0.0f;
                    note.pitchControlPoints = {
                        { 0.0, note.midiNote },
                        { note.durationSeconds, note.midiNote },
                    };
                }
    }
    if (changed) sendChangeMessage();
}

bool ProjectModel::restoreNativeSourcePitch(const std::vector<juce::String>& noteIds)
{
    bool changed = false;
    {
        const juce::ScopedLock guard(lock);
        std::vector<NoteData*> targets;
        std::vector<juce::String> restoredIds;
        for (auto& track : project.tracks)
        {
            if (!trackShowsAllNativeRegions(track)) continue;
            for (auto& clip : track.clips) for (auto& note : clip.notes)
                if (std::find(noteIds.begin(), noteIds.end(), note.id) != noteIds.end()
                    && !note.nativeUnpitched && std::isfinite(note.sourceMidiCenter) && note.sourceMidiCenter >= 0.0f
                    && !note.contour.empty())
                { targets.push_back(&note); restoredIds.push_back(note.id); }
        }
        if (targets.empty()) return false;
        const auto includes = [&](const juce::String& id) {
            return std::find(restoredIds.begin(), restoredIds.end(), id) != restoredIds.end();
        };
        const auto edited = [](const NoteData* note) {
            return note->midiNote != note->sourceMidiCenter || note->drift != 1.0f
                || note->modulation != 1.0f || !note->pitchControlPoints.empty()
                || note->vibratoEnabled || note->vibratoRealLine || note->robustPitchCurve
                || note->connectedToPrevious || note->connectedToNext || note->utauAutoPitchTransition
                || std::any_of(note->contour.begin(), note->contour.end(),
                    [](const auto& point) { return point.hasManualTarget; });
        };
        changed = std::any_of(targets.begin(), targets.end(), edited)
            || std::any_of(project.nativeConnections.begin(), project.nativeConnections.end(),
                [&](const auto& connection) { return includes(connection.leftNoteId) || includes(connection.rightNoteId); });
        if (!changed) return false;
        pushUndoLocked();
        // Unlink pitch glides at both endpoints, including older projects with
        // only compatibility flags.  A synthetic glide must not reshape restored F0.
        for (auto& track : project.tracks)
        {
            if (!trackShowsAllNativeRegions(track)) continue;
            struct Placed { NoteData* note; ClipData* clip; double start; };
            std::vector<Placed> ordered;
            for (auto& clip : track.clips) for (auto& note : clip.notes)
                ordered.push_back({&note, &clip, clip.startSeconds + note.startSeconds});
            std::stable_sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
            for (std::size_t i = 0; i < ordered.size(); ++i)
            {
                if (!includes(ordered[i].note->id)) continue;
                auto& note = *ordered[i].note;
                if (note.connectedToPrevious && i > 0)
                { ordered[i-1].note->connectedToNext = false; ordered[i-1].clip->glideConnectedToNext = false; }
                if (note.connectedToNext && i+1 < ordered.size())
                { ordered[i+1].note->connectedToPrevious = false; ordered[i+1].clip->glideConnectedFromPrevious = false; }
                if (note.connectedToPrevious) ordered[i].clip->glideConnectedFromPrevious = false;
                if (note.connectedToNext) ordered[i].clip->glideConnectedToNext = false;
            }
        }
        for (auto& track : project.tracks) for (auto& clip : track.clips) for (auto& note : clip.notes)
            for (const auto& connection : project.nativeConnections)
                if (includes(connection.leftNoteId) || includes(connection.rightNoteId))
                {
                    if (note.id == connection.leftNoteId) { note.connectedToNext = false; clip.glideConnectedToNext = false; }
                    if (note.id == connection.rightNoteId) { note.connectedToPrevious = false; clip.glideConnectedFromPrevious = false; }
                }
        std::erase_if(project.nativeConnections, [&](const auto& connection) {
            return includes(connection.leftNoteId) || includes(connection.rightNoteId);
        });
        for (auto* note : targets)
        {
            note->midiNote = note->sourceMidiCenter;
            note->drift = note->modulation = 1.0f;
            note->pitchControlPoints.clear();
            note->materialTargetPitchLocked=false;
            note->pitchSupportAuthored=false; // explicit restore-source action removes authored target support
            note->vibratoEnabled = note->vibratoRealLine = false;
            note->robustPitchCurve = false;
            note->connectedToPrevious = note->connectedToNext = false;
            note->utauAutoPitchTransition = false;
            for (auto& point : note->contour)
            { point.hasManualTarget = false; point.manualTargetCents = 0.0f; }
        }
    }
    if (changed) sendChangeMessage();
    return changed;
}

double ProjectModel::firstFreeStartFrom(double startSeconds,
                                        const std::vector<NoteSpan>& occupied)
{
    constexpr auto epsilon = 1.0e-9;
    auto start = startSeconds;
    // One pass per note at most: each step lands on the end of a note that
    // covered the last position, and a note cannot be crossed twice.  The
    // bound also keeps a zero-length note from spinning here.
    for (std::size_t step = 0; step <= occupied.size(); ++step)
    {
        auto moved = false;
        for (const auto& span : occupied)
        {
            const auto end = span.startSeconds + span.durationSeconds;
            if (span.startSeconds <= start + epsilon && start < end - epsilon)
            {
                start = end;
                moved = true;
            }
        }
        if (!moved) break;
    }
    return start;
}

juce::String ProjectModel::addNoteFrom(const juce::String& preferredClipId,
                                       double absoluteFromSeconds,
                                       double maximumDuration, float midiNote,
                                       const juce::String& utauTrackId)
{
    juce::String created;
    {
        const juce::ScopedLock guard(lock);
        ClipData* destination = nullptr;
        TrackData* emptyTrack = nullptr;
        std::optional<ClipData> firstClip;
        for (auto& track : project.tracks)
        {
            if (!track.compose) continue;
            if (utauTrackId.isNotEmpty())
            {
                if (track.id != utauTrackId) continue;
                if (!trackAllowsUtauNoteDrawing(track)) return {};
                if (preferredClipId.isEmpty() && track.clips.empty())
                {
                    // addNoteLocked takes the undo snapshot before we attach this clip.
                    emptyTrack = &track;
                    destination = &firstClip.emplace();
                    destination->id = makeId("clip");
                    destination->sourceDurationSeconds = destination->durationSeconds =
                        std::max(0.05, project.secondsForQuarterPosition(
                            4.0 * project.numerator / std::max(1, project.denominator)));
                    break;
                }
            }
            for (auto& clip : track.clips)
            {
                if (clip.id == preferredClipId) destination = &clip;
                if (utauTrackId.isEmpty() && destination == nullptr
                    && absoluteFromSeconds >= clip.startSeconds
                    && absoluteFromSeconds <= clip.startSeconds + clip.durationSeconds)
                    destination = &clip;
            }
        }
        if (destination != nullptr)
        {
            std::vector<NoteSpan> occupied;
            occupied.reserve(destination->notes.size());
            for (const auto& existing : destination->notes)
                occupied.push_back({ existing.startSeconds, existing.durationSeconds });
            const auto from = firstFreeStartFrom(
                absoluteFromSeconds - destination->startSeconds, occupied);
            const auto planned = plannedNoteFor(from, maximumDuration,
                                                writableEndOf(*destination, from,
                                                              maximumDuration),
                                                occupied);
            if (planned.create)
            {
                created = addNoteLocked(*destination, planned, midiNote);
                if (emptyTrack) emptyTrack->clips.push_back(std::move(*firstClip));
            }
        }
    }
    if (created.isNotEmpty()) sendChangeMessage();
    return created;
}

juce::String ProjectModel::addNote(const juce::String& preferredClipId,
                                   double absoluteStart, double duration, float midiNote)
{
    juce::String created;
    {
        const juce::ScopedLock guard(lock);
        ClipData* destination = nullptr;
        for (auto& track : project.tracks)
            if (track.compose)
                for (auto& clip : track.clips)
                {
                    if (clip.id == preferredClipId) destination = &clip;
                    if (destination == nullptr
                        && absoluteStart >= clip.startSeconds
                        && absoluteStart <= clip.startSeconds + clip.durationSeconds)
                        destination = &clip;
                }
        if (destination != nullptr)
        {
            std::vector<NoteSpan> occupied;
            occupied.reserve(destination->notes.size());
            for (const auto& existing : destination->notes)
                occupied.push_back({ existing.startSeconds, existing.durationSeconds });
            const auto local = absoluteStart - destination->startSeconds;
            const auto planned = plannedNoteFor(local, duration,
                                                writableEndOf(*destination, local, duration),
                                                occupied);
            if (!planned.create) return {};
            created = addNoteLocked(*destination, planned, midiNote);
        }
    }
    if (created.isNotEmpty()) sendChangeMessage();
    return created;
}

void ProjectModel::removeNote(const juce::String& noteId)
{
    removeNotes({ noteId });
}

std::vector<std::size_t> ProjectModel::regionsToImport(
    const std::vector<RegionSpan>& regions)
{
    constexpr auto epsilon = 1.0e-9;
    // Longest first, so the row that covers the most of the syllable is the
    // one kept; ties go to whichever came first in the file, which keeps the
    // result stable rather than dependent on the sort.
    std::vector<std::size_t> order(regions.size());
    for (std::size_t index = 0; index < order.size(); ++index) order[index] = index;
    std::stable_sort(order.begin(), order.end(),
        [&regions](std::size_t left, std::size_t right)
        {
            const auto leftLength = regions[left].endSeconds - regions[left].startSeconds;
            const auto rightLength = regions[right].endSeconds - regions[right].startSeconds;
            // Two rows of the same span at different offsets do not subtract
            // to bitwise equal lengths -- 0.3-0.1 and 0.4-0.2 differ in the
            // last bits -- and which alias you get must not hinge on that.
            // Equal within a nanosecond counts as equal, and stable_sort then
            // leaves the earlier row first.
            if (std::abs(leftLength - rightLength) <= epsilon) return false;
            return leftLength > rightLength;
        });

    std::vector<std::size_t> kept;
    for (const auto candidate : order)
    {
        const auto& region = regions[candidate];
        if (region.endSeconds - region.startSeconds < epsilon) continue;
        const auto clashes = std::any_of(kept.begin(), kept.end(),
            [&](std::size_t taken)
            {
                return region.startSeconds < regions[taken].endSeconds - epsilon
                    && regions[taken].startSeconds < region.endSeconds - epsilon;
            });
        if (!clashes) kept.push_back(candidate);
    }
    // Back into the order the file gave them, so the notes read left to right.
    std::sort(kept.begin(), kept.end());
    return kept;
}

bool ProjectModel::clipIsRecording(const ClipData& clip)
{
    if(!clip.parts.empty())return std::any_of(clip.parts.begin(),clip.parts.end(),[](const auto& p){return clipIsRecording(p);});
    if (clip.sourceFile == juce::File()) return false;
    return !clip.sourceFile.hasFileExtension("ust;mid;midi;mpd;hjpx;hspx");
}

void ProjectModel::dropEmptyRecordedClipsLocked()
{
    for (auto& track : project.tracks)
    {
        if (track.scoreReferenceOnly) continue;
        for(auto& clip:track.clips)std::erase_if(clip.parts,[&](const auto& part)
        {
            return part.materialSourceFingerprint.isNotEmpty()
                &&std::none_of(clip.notes.begin(),clip.notes.end(),[&](const auto& n){return n.clipPartId==part.id;});
        });
        std::erase_if(track.clips, [](const ClipData& clip)
        {
            return clip.notes.empty() && clipIsRecording(clip);
        });
    }
}

void ProjectModel::removeNotes(const std::vector<juce::String>& noteIds)
{
    std::set<juce::String> removed;
    const auto includes = [&](const juce::String& id)
    {
        return std::find(noteIds.begin(), noteIds.end(), id) != noteIds.end();
    };
    auto changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (const auto& track : project.tracks)
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    if(!track.scoreReferenceOnly&&includes(note.id)){changed=true;removed.insert(note.id);}
        if (!changed) return;
        pushUndoLocked();
        for (auto& track : project.tracks)
        {
            if (track.scoreReferenceOnly) continue;
            if(trackShowsAllNativeRegions(track))
                for(auto& clip:track.clips)rememberNativeTrimSources(clip);
            struct Positioned { NoteData* note; double start; };
            std::vector<Positioned> ordered;
            // A block in another overlapping recording can sort between two
            // linked notes. Explicit seam identities take priority over order.
            std::set<juce::String> pairedLeft,pairedRight;
            std::map<juce::String,NoteData*> byId;
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                {
                    if(trackShowsAllNativeRegions(track))byId.emplace(note.id,&note);
                    ordered.push_back({ &note, clip.startSeconds + note.startSeconds });
                }
            for(const auto& [id,n]:byId)if(n->originallySoftNextNoteId.isNotEmpty())
                if(auto it=byId.find(n->originallySoftNextNoteId);it!=byId.end()&&it->second->originallySoftPreviousNoteId==id)
                {
                    pairedLeft.insert(id);pairedRight.insert(it->first);
                    if(removed.contains(id))it->second->connectedToPrevious=false;
                    if(removed.contains(it->first))n->connectedToNext=false;
                }
            std::stable_sort(ordered.begin(), ordered.end(),
                [](const auto& left, const auto& right) { return left.start < right.start; });
            for (std::size_t index = 0; index < ordered.size(); ++index)
                if (includes(ordered[index].note->id))
                {
                    if (index > 0 && !includes(ordered[index - 1].note->id) && !pairedLeft.contains(ordered[index - 1].note->id))
                        ordered[index - 1].note->connectedToNext = false;
                    if (index + 1 < ordered.size() && !includes(ordered[index + 1].note->id) && !pairedRight.contains(ordered[index + 1].note->id))
                        ordered[index + 1].note->connectedToPrevious = false;
                }
            if (trackShowsAllNativeRegions(track))
            {
                std::vector<ClipData> retained;
                for (const auto& original : track.clips)
                {
                    auto parts = clipIsRecording(original) ? removeNativeNoteAudio(original, noteIds)
                                                           : std::vector<ClipData>{original};
                    for (std::size_t i = 0; i < parts.size(); ++i)
                    {
                        parts[i].id = i == 0 ? original.id : makeId("clip");
                        retained.push_back(std::move(parts[i]));
                    }
                }
                track.clips = std::move(retained);
            }
            for (auto& clip : track.clips)
                clip.notes.erase(std::remove_if(clip.notes.begin(), clip.notes.end(),
                    [&](const auto& note) { return includes(note.id); }), clip.notes.end());
        }
        dropEmptyRecordedClipsLocked();
        detachRemovedOwners(project,std::move(removed));
    }
    if (changed) sendChangeMessage();
}

namespace
{
struct ConnectionEndpoint
{
    NoteData* note;
    ClipData* clip;
    double start;
};

std::vector<ConnectionEndpoint> orderedConnectionEndpoints(TrackData& track)
{
    std::vector<ConnectionEndpoint> ordered;
    for (auto& clip : track.clips)
        for (auto& note : clip.notes)
            ordered.push_back({ &note, &clip, clip.startSeconds + note.startSeconds });
    std::stable_sort(ordered.begin(), ordered.end(),
        [](const auto& left, const auto& right) { return left.start < right.start; });
    return ordered;
}

bool hasConnectionPair(const std::vector<NativeConnection>& connections,
                       const ConnectionEndpoint& left, const ConnectionEndpoint& right)
{
    return std::any_of(connections.begin(), connections.end(), [&](const auto& connection)
    { return connection.leftNoteId == left.note->id && connection.rightNoteId == right.note->id; });
}

bool validNewConnectionPair(const ConnectionEndpoint& left, const ConnectionEndpoint& right)
{
    // A zero-duration source lead-in is legitimate. Independent overlapping
    // bodies are not a boundary and must not acquire a join by start order alone.
    return left.note != right.note && left.note->id.isNotEmpty() && right.note->id.isNotEmpty()
        && left.note->id != right.note->id && std::isfinite(left.start) && std::isfinite(right.start)
        && std::isfinite(left.note->durationSeconds) && left.note->durationSeconds >= 0.0
        && std::isfinite(right.note->durationSeconds) && right.note->durationSeconds >= 0.0
        && left.start + left.note->durationSeconds <= right.start + 1.0e-7;
}

void appendNativeConnection(std::vector<NativeConnection>& connections,
                            const ConnectionEndpoint& left, const ConnectionEndpoint& right)
{
    connections.push_back({ "connection_" + juce::Uuid().toString().removeCharacters("-"),
        left.note->id, right.note->id, "pitch-and-amplitude", (left.start + right.start) * 0.5, {}, {} });
}

bool materializeLegacyConnectionPairs(std::vector<NativeConnection>& connections,
                                     const std::vector<ConnectionEndpoint>& ordered)
{
    bool changed = false;
    for (std::size_t i = 1; i < ordered.size(); ++i)
    {
        const auto& left = ordered[i - 1]; const auto& right = ordered[i];
        const bool reciprocalNoteJoin = left.note->connectedToNext && right.note->connectedToPrevious;
        // Some importers/renderers encode the legacy join on just one side.
        // Recover that intent only at a non-overlapping adjacent boundary; a
        // reciprocal existing join is retained even when its bodies overlap.
        const bool noteJoin = (left.note->connectedToNext || right.note->connectedToPrevious)
            && (reciprocalNoteJoin || validNewConnectionPair(left, right));
        const bool clipJoin = left.clip != right.clip && (left.clip->glideConnectedToNext
            || right.clip->glideConnectedFromPrevious) && validNewConnectionPair(left, right);
        if ((!noteJoin && !clipJoin) || left.note->id.isEmpty() || right.note->id.isEmpty()
            || left.note->id == right.note->id || hasConnectionPair(connections, left, right)) continue;
        // Explicit directional endpoints are authoritative. Their compatibility
        // flags must not manufacture a second, guessed adjacent partner.
        if (std::any_of(connections.begin(), connections.end(), [&](const auto& connection)
            { return connection.leftNoteId == left.note->id || connection.rightNoteId == right.note->id; })) continue;
        appendNativeConnection(connections, left, right);
        changed = true;
    }
    return changed;
}

bool mutateNativeConnectionPair(std::vector<NativeConnection>& connections,
                                const ConnectionEndpoint& left, const ConnectionEndpoint& right,
                                bool enabled)
{
    const auto count = connections.size();
    const bool existing = hasConnectionPair(connections, left, right);
    std::erase_if(connections, [&](const auto& connection)
    {
        const bool exact = connection.leftNoteId == left.note->id && connection.rightNoteId == right.note->id;
        // Adding B-C can replace B's outgoing edge and C's incoming edge, but
        // never A-B or C-D. Removing a boundary removes only that exact pair.
        return enabled ? !exact && (connection.leftNoteId == left.note->id || connection.rightNoteId == right.note->id)
                       : exact;
    });
    const bool erased = count != connections.size();
    if (enabled && !existing) appendNativeConnection(connections, left, right);
    return erased || (enabled && !existing);
}

bool projectConnectionFlags(const std::vector<NativeConnection>& connections,
                            const std::vector<ConnectionEndpoint>& ordered, bool apply)
{
    std::map<juce::String, const ConnectionEndpoint*> byId;
    std::map<NoteData*, std::pair<bool, bool>> noteFlags;
    std::map<ClipData*, std::pair<bool, bool>> clipFlags;
    for (const auto& endpoint : ordered)
    {
        byId.emplace(endpoint.note->id, &endpoint);
        noteFlags.emplace(endpoint.note, std::pair{ false, false });
        clipFlags.emplace(endpoint.clip, std::pair{ false, false });
    }
    for (const auto& connection : connections)
    {
        if(connection.type=="pitch-portamento")continue; // pitch only: never concatenate/fade sources
        const auto left = byId.find(connection.leftNoteId), right = byId.find(connection.rightNoteId);
        // Unknown, self and cross-track records cannot project flags here.
        if (left == byId.end() || right == byId.end() || left == right) continue;
        noteFlags[left->second->note].second = true;
        noteFlags[right->second->note].first = true;
        if (left->second->clip != right->second->clip)
        {
            clipFlags[left->second->clip].second = true;
            clipFlags[right->second->clip].first = true;
        }
    }
    bool changed = false;
    for (const auto& [note, flags] : noteFlags)
    {
        changed |= note->connectedToPrevious != flags.first || note->connectedToNext != flags.second;
        if (apply) { note->connectedToPrevious = flags.first; note->connectedToNext = flags.second; }
    }
    for (const auto& [clip, flags] : clipFlags)
    {
        changed |= clip->glideConnectedFromPrevious != flags.first || clip->glideConnectedToNext != flags.second;
        if (apply) { clip->glideConnectedFromPrevious = flags.first; clip->glideConnectedToNext = flags.second; }
    }
    return changed;
}
}

static bool selectionNeedsNativeVirtualGroup(const ProjectData& project,const std::vector<juce::String>& ids)
{
    const std::set<juce::String> selected(ids.begin(),ids.end());
    for(const auto& group:project.nativeVirtualGroups)for(const auto& id:group.orderedNoteIds)if(selected.count(id))return true;
    std::vector<NativeVirtualMember> members;
    for(const auto& track:project.tracks)if(trackShowsAllNativeRegions(track))for(const auto& parent:track.clips)for(const auto& note:parent.notes)
    {
        if(!selected.count(note.id))continue;
        NativeVirtualMember member;juce::String issue;
        if(!resolveNativeVirtualMember(track,note.id,member,issue))return true; // fail through the validating virtual authority
        members.push_back(std::move(member));
    }
    if(members.size()!=ids.size()||members.size()<2)return false;
    std::stable_sort(members.begin(),members.end(),[](const auto& a,const auto& b){return a.from==b.from?a.noteId<b.noteId:a.from<b.from;});
    for(std::size_t i=1;i<members.size();++i)
        if(!nativeVirtualMembersSourceContinuous(members[i-1],members[i]))return true;
    return false;
}

void ProjectModel::toggleNoteConnection(const juce::String& noteId)
{
    bool changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks)
        {
            const auto ordered = orderedConnectionEndpoints(track);
            for (std::size_t i = 1; i < ordered.size(); ++i)
                if (ordered[i].note->id == noteId)
                {
                    const std::vector<juce::String> pair{ordered[i-1].note->id,noteId};
                    if(selectionNeedsNativeVirtualGroup(project,pair))
                    {
                        bool enable=true;for(const auto& group:project.nativeVirtualGroups)
                            if(group.orderedNoteIds.size()==2&&std::all_of(pair.begin(),pair.end(),[&](const auto& id){return std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),id)!=group.orderedNoteIds.end();}))enable=!group.enabled;
                        juce::String issue;(void)setNativeVirtualConnectionForNotes(pair,enable,false,issue);return;
                    }
                    auto connections = project.nativeConnections;
                    const bool migrated = materializeLegacyConnectionPairs(connections, ordered);
                    const bool connected = hasConnectionPair(connections, ordered[i - 1], ordered[i]);
                    if (!connected && !validNewConnectionPair(ordered[i - 1], ordered[i])) return;
                    const bool edited = mutateNativeConnectionPair(connections, ordered[i - 1], ordered[i], !connected);
                    if (!migrated && !edited && !projectConnectionFlags(connections, ordered, false)) return;
                    pushUndoLocked();
                    project.nativeConnections = std::move(connections);
                    projectConnectionFlags(project.nativeConnections, ordered, true);
                    changed = true;
                    break;
                }
            if (changed) break;
        }
    }
    if (changed) sendChangeMessage();
}


bool ProjectModel::setNativeAudioOverlap(const juce::String& trackId,bool enabled)
{
    {
        const juce::ScopedLock guard(lock);
        const auto found=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==trackId;});
        if(found==project.tracks.end()||!trackShowsAllNativeRegions(*found))return false;
        auto next=*found;const auto cropped=!enabled&&removeNativeAudioOverlaps(next);
        if(!cropped&&next.allowNativeAudioOverlap==enabled)return false;
        // Cropping an incoming head also removes its old synthetic join.
        // The outgoing endpoint must not retain a compatibility glide flag.
        std::vector<juce::String> cutHeads;
        for(const auto& oldClip:found->clips)for(const auto& oldNote:oldClip.notes)
        {
            bool retained=false;
            for(const auto& newClip:next.clips)for(const auto& newNote:newClip.notes)if(newNote.id==oldNote.id)
            {retained=true;if(newNote.durationSeconds<oldNote.durationSeconds-1.e-9)cutHeads.push_back(oldNote.id);}
            if(!retained)cutHeads.push_back(oldNote.id);
        }
        next.allowNativeAudioOverlap=enabled;pushUndoLocked();*found=std::move(next);
        const auto cut=[&](const auto& id){return std::find(cutHeads.begin(),cutHeads.end(),id)!=cutHeads.end();};
        for(const auto& link:project.nativeConnections)if(cut(link.rightNoteId)||cut(link.leftNoteId))
            for(auto& t:project.tracks)for(auto& c:t.clips)for(auto& n:c.notes)
            {
                if(n.id==link.leftNoteId){n.connectedToNext=false;c.glideConnectedToNext=false;}
                if(n.id==link.rightNoteId){n.connectedToPrevious=false;c.glideConnectedFromPrevious=false;}
            }
        std::erase_if(project.nativeConnections,[&](const auto& c){return cut(c.leftNoteId)||cut(c.rightNoteId);});
    }
    sendChangeMessage();return true;
}

bool ProjectModel::linkNativeAudio(const std::vector<juce::String>& ids)
{
    {
        const juce::ScopedLock guard(lock);
        // Cross-source linking has exactly one persistent authority. Shared
        // pitch is a virtual-group mode, never a parallel compound writer.
        if(selectionNeedsNativeVirtualGroup(project,ids))
        {juce::String error;return setNativeVirtualConnectionForNotes(ids,true,false,error,.1,false,nullptr,true);}
    }
    {
        const juce::ScopedLock guard(lock);
        if(!nativeAudioLinkAvailable(project,ids))return false;
        const auto selected=[&](const auto& n){return std::find(ids.begin(),ids.end(),n.id)!=ids.end();};
        auto owner=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& track)
        {return std::any_of(track.clips.begin(),track.clips.end(),[&](const auto& clip){return std::any_of(clip.notes.begin(),clip.notes.end(),selected);});});
        if(owner==project.tracks.end())return false;
        auto staged=*owner;juce::String error;
        if(!stageNativeAudioLink(staged,ids,error))return false;
        pushUndoLocked();*owner=std::move(staged);
    }
    sendChangeMessage();return true;
}

juce::String ProjectModel::consonantMergeClipFingerprint(const ClipData& clip)
{
    ProjectModel canonical;TrackData track;track.id="consonant-fragment";auto stored=clip;stored.sourceFile=juce::File{};track.clips={std::move(stored)};canonical.project.tracks={std::move(track)};
    juce::MemoryOutputStream bytes;canonical.toValueTree({},true).writeToStream(bytes);return juce::SHA256(bytes.getData(),bytes.getDataSize()).toHexString();
}

juce::String ProjectModel::mergeMelodyneConsonant(const NativeConsonantMergeEvidence& evidence,juce::String& error)
{
    error.clear();juce::String mergedId;
    {
        const juce::ScopedLock guard(lock);NativeConsonantMergePlan plan;
        if(!planNativeConsonantMerge(project,evidence,plan,error))return {};
        const auto track=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==plan.trackId;});
        if(track==project.tracks.end()){error="Missing consonant merge track";return {};}
        if(!plan.merged.sourceFile.existsAsFile()){error="Missing physical recording for consonant archive";return {};}
        for(const auto& edge:project.nativeConnections)
            if(edge.leftNoteId==plan.onsetNoteId||edge.rightNoteId==plan.onsetNoteId||edge.leftNoteId==plan.vowelNoteId||edge.rightNoteId==plan.vowelNoteId)
            {error="Merge before graph editing; keep existing explicit connection curves intact";return {};}
        if(plan.onsetOriginal.notes[0].consonantMergeId.isNotEmpty()||plan.vowelOriginal.notes[0].consonantMergeId.isNotEmpty())
        {error="Split an existing consonant archive before merging again";return {};}
        NativeConsonantMergeRecord record;record.id=makeId("consonant-merge");record.trackId=plan.trackId;record.mergedClipId=plan.vowelClipId;record.mergedNoteId=plan.vowelNoteId;record.onsetClipId=plan.onsetClipId;record.onsetNoteId=plan.onsetNoteId;
        for(std::size_t i=0;i<track->clips.size();++i){if(track->clips[i].id==record.onsetClipId)record.onsetIndex=int(i);if(track->clips[i].id==record.mergedClipId)record.vowelIndex=int(i);}
        record.sourceSha256=juce::SHA256(plan.merged.sourceFile).toHexString();
        ProjectModel original;TrackData fragments;fragments.id=plan.trackId;auto a=plan.onsetOriginal,b=plan.vowelOriginal;
        // One live physical source authority: original owner structures do not
        // retain stale absolute paths when the project registers/relocates WAVs.
        a.sourceFile=juce::File{};b.sourceFile=juce::File{};fragments.clips={std::move(a),std::move(b)};original.project.tracks={std::move(fragments)};
        juce::MemoryOutputStream bytes;original.toValueTree({},true).writeToStream(bytes);record.originalStateBase64=juce::MemoryBlock(bytes.getData(),bytes.getDataSize()).toBase64Encoding();
        plan.merged.notes[0].consonantMergeId=record.id;record.mergedFingerprint=consonantMergeClipFingerprint(plan.merged);
        NativeConsonantMergeRecord checked;if(!nativeConsonantMergeFromTree(nativeConsonantMergeTree(record),checked,error))return {};
        auto clips=track->clips;for(auto& clip:clips)if(clip.id==plan.vowelClipId)clip=std::move(plan.merged);
        std::erase_if(clips,[&](const auto& clip){return clip.id==plan.onsetClipId;});
        mergedId=record.mergedNoteId;pushUndoLocked();track->clips=std::move(clips);project.consonantMerges.push_back(std::move(record));
    }
    sendChangeMessage();return mergedId;
}

bool ProjectModel::restoreMelodyneConsonant(const juce::String& noteId,bool discardMergedEdits,juce::String& error)
{
    error.clear();
    {
        const juce::ScopedLock guard(lock);
        const auto record=std::find_if(project.consonantMerges.begin(),project.consonantMerges.end(),[&](const auto& r){return r.mergedNoteId==noteId;});
        if(record==project.consonantMerges.end()){error="No original consonant fragments for this note";return false;}
        const auto track=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==record->trackId;});
        if(track==project.tracks.end()){error="Original consonant archive track is missing";return false;}
        const auto current=std::find_if(track->clips.begin(),track->clips.end(),[&](const auto& c){return c.id==record->mergedClipId;});
        if(current==track->clips.end()||current->notes.size()!=1||current->notes[0].id!=noteId||current->notes[0].consonantMergeId!=record->id)
        {error="Merged consonant identity changed; original fragments were not substituted";return false;}
        for(const auto& group:project.nativeVirtualGroups)if(std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),noteId)!=group.orderedNoteIds.end())
        {error="Explicitly dissolve the virtual connection before restoring original fragments";return false;}
        if(!discardMergedEdits&&consonantMergeClipFingerprint(*current)!=record->mergedFingerprint)
        {error="Merged note has edits; explicitly confirm restoring the original fragments and discarding merged edits";return false;}
        if(!current->sourceFile.existsAsFile()||juce::SHA256(current->sourceFile).toHexString()!=record->sourceSha256)
        {error="Physical recording differs from the original consonant source proof";return false;}
        juce::MemoryBlock bytes;if(!bytes.fromBase64Encoding(record->originalStateBase64)){error="Corrupt original consonant archive";return false;}
        const auto restored=fromValueTree(juce::ValueTree::readFromData(bytes.getData(),bytes.getSize()),{});
        if(restored.tracks.size()!=1||restored.tracks[0].clips.size()!=2){error="Invalid original consonant fragment count";return false;}
        auto originals=restored.tracks[0].clips;
        if(originals[0].id!=record->onsetClipId||originals[1].id!=record->mergedClipId||originals[0].notes.size()!=1||originals[1].notes.size()!=1
            ||originals[0].notes[0].id!=record->onsetNoteId||originals[1].notes[0].id!=record->mergedNoteId)
        {error="Original consonant fragment identities disagree";return false;}
        for(const auto& t:project.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)
            if(c.id==record->onsetClipId||n.id==record->onsetNoteId){error="Original consonant identity is already in use";return false;}
        for(auto& clip:originals)clip.sourceFile=current->sourceFile;
        auto clips=track->clips;std::erase_if(clips,[&](const auto& c){return c.id==record->mergedClipId;});
        std::vector<std::pair<int,ClipData>> placements;placements.emplace_back(record->onsetIndex,std::move(originals[0]));placements.emplace_back(record->vowelIndex,std::move(originals[1]));
        std::sort(placements.begin(),placements.end(),[](const auto& a,const auto& b){return a.first<b.first;});
        for(auto& [index,clip]:placements)clips.insert(clips.begin()+std::min(std::size_t(index),clips.size()),std::move(clip));
        pushUndoLocked();track->clips=std::move(clips);project.consonantMerges.erase(record);
    }
    sendChangeMessage();return true;
}

bool ProjectModel::forceNativeConnection(const std::vector<juce::String>& ids,bool enabled,juce::String& error,double durationSeconds)
{
    // Compatibility spelling only. No legacy native-overlap producer remains:
    // every newly requested physical assembly is a virtual group transaction.
    return setNativeVirtualConnectionForNotes(ids,enabled,true,error,durationSeconds);
}

juce::String ProjectModel::createNativeVirtualConnection(const std::vector<juce::String>& ids,bool automaticPitch,juce::String& error,double durationSeconds,bool automaticallyCreated,const NativeSplitTransitionEvidence* splitTransition,bool sharedPitch)
{
    error.clear();juce::String created;
    if(!std::isfinite(durationSeconds)||durationSeconds<.002||durationSeconds>30){error="Virtual glide duration must be between 2ms and 30 seconds";return {};}
    {
        const juce::ScopedLock guard(lock);
        const TrackData* owner=nullptr;
        for(const auto& track:project.tracks)for(const auto& clip:track.clips)for(const auto& note:clip.notes)
            if(std::find(ids.begin(),ids.end(),note.id)!=ids.end())
            {if(owner&&owner!=&track){error="Virtual endpoints must belong to one native track";return {};}owner=&track;}
        if(!owner){error="No virtual endpoints selected";return {};}
        NativeVirtualGroup proposed;proposed.orderedNoteIds=ids;if(splitTransition)proposed.splitTransition=*splitTransition;
        NativeVirtualConnectionPlan plan;if(!resolveNativeVirtualGroup(*owner,proposed,plan,error,NativeVirtualResolveMode::newSelection)||!nativeVirtualOwnersIndependentlyRenderable(*owner,plan,error))return {};
        for(const auto& group:project.nativeVirtualGroups)
            for(const auto& id:ids)if(std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),id)!=group.orderedNoteIds.end())
            {error="An endpoint already belongs to a virtual group; edit or dissolve that group first";return {};}
        const auto selected=[&](const juce::String& id){return std::find(ids.begin(),ids.end(),id)!=ids.end();};
        for(const auto& edge:project.nativeConnections)
            if(selected(edge.leftNoteId)!=selected(edge.rightNoteId))
            {error="An external connection branches from this group; choose the intended endpoints explicitly";return {};}
        NativeVirtualGroup group;group.id=makeId("virtual");group.trackId=owner->id;group.orderedNoteIds=ids;group.automaticPitch=automaticPitch;group.pitchDurationSeconds=durationSeconds;group.automaticallyCreated=automaticallyCreated;
        group.splitTransition=proposed.splitTransition;group.sharedPitch=sharedPitch;
        created=group.id;pushUndoLocked();project.nativeVirtualGroups.push_back(std::move(group));
    }
    sendChangeMessage();return created;
}

bool ProjectModel::setNativeVirtualConnectionForNotes(const std::vector<juce::String>& ids,bool enabled,bool automaticPitch,juce::String& error,double durationSeconds,bool automaticallyCreated,const NativeSplitTransitionEvidence* splitTransition,bool sharedPitch)
{
    error.clear();const std::set<juce::String> selected(ids.begin(),ids.end());
    if(ids.size()<2||selected.size()!=ids.size()||selected.count(juce::String{}))
    {error="Select two virtual endpoints, optionally with their identified transition";return false;}
    if(!std::isfinite(durationSeconds)||durationSeconds<.002||durationSeconds>30)
    {error="Virtual glide duration must be between 2ms and 30 seconds";return false;}
    const juce::ScopedLock guard(lock);
    for(auto& group:project.nativeVirtualGroups)
    {
        const std::set<juce::String> members(group.orderedNoteIds.begin(),group.orderedNoteIds.end());
        if(members!=selected)continue;
        if(!enabled)return setNativeVirtualConnectionEnabled(group.id,false,error);
        const auto track=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==group.trackId;});
        if(track==project.tracks.end()){error="Virtual group track no longer exists";return false;}
        NativeVirtualConnectionPlan plan;if(!resolveNativeVirtualGroup(*track,group,plan,error)||!nativeVirtualOwnersIndependentlyRenderable(*track,plan,error))return false;
        const bool pitch=group.automaticPitch||automaticPitch;
        const auto duration=automaticPitch?durationSeconds:group.pitchDurationSeconds;
        const bool shared=group.sharedPitch||sharedPitch;
        if(group.enabled&&group.automaticPitch==pitch&&group.pitchDurationSeconds==duration&&group.sharedPitch==shared)return false;
        pushUndoLocked();group.enabled=true;group.automaticPitch=pitch;group.pitchDurationSeconds=duration;group.sharedPitch=shared;sendChangeMessage();return true;
    }
    if(!enabled)return false;
    std::vector<std::pair<double,juce::String>> order;
    for(const auto& track:project.tracks)for(const auto& parent:track.clips)for(const auto& note:parent.notes)
        if(selected.count(note.id))order.emplace_back(parent.startSeconds+note.startSeconds,note.id);
    if(order.size()!=ids.size()){error="Unknown or ambiguous virtual endpoint selection";return false;}
    std::sort(order.begin(),order.end());std::vector<juce::String> ordered;
    for(const auto& [time,id]:order){juce::ignoreUnused(time);ordered.push_back(id);}
    // A typed automatic CV->VC->CV path is semantically directed. Its right
    // CV preutterance may begin before the VC, so sorting by playback onset
    // reverses the caller's real source route and can branch an existing path.
    // Preserve ONLY this explicitly typed triple; the canonical group resolver
    // still validates all support/handovers and ordinary score order.
    if(automaticallyCreated&&ids.size()==3&&!splitTransition)
    {
        bool leftOrdinary=false,middleTyped=false,rightOrdinary=false;double leftScore=0,rightScore=0;
        for(const auto& t:project.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)
        {
            if(n.id==ids.front()){leftOrdinary=n.pronunciationKind!=PronunciationKind::transition;leftScore=p.startSeconds+n.startSeconds;}
            if(n.id==ids[1])middleTyped=n.pronunciationKind==PronunciationKind::transition&&n.nativeTransition.has_value();
            if(n.id==ids.back()){rightOrdinary=n.pronunciationKind!=PronunciationKind::transition;rightScore=p.startSeconds+n.startSeconds;}
        }
        if(leftOrdinary&&middleTyped&&rightOrdinary&&rightScore>leftScore)ordered=ids;
    }
    if(splitTransition)
    {
        if(ids.size()!=4||!selected.count(splitTransition->frontNoteId)||!selected.count(splitTransition->backNoteId))
        {error="Split bridge identities do not match the selection";return false;}
        std::vector<juce::String> outer;for(const auto& id:ordered)if(id!=splitTransition->frontNoteId&&id!=splitTransition->backNoteId)outer.push_back(id);
        if(outer.size()!=2){error="Split bridge needs exactly two outer endpoints";return false;}
        ordered={outer[0],splitTransition->frontNoteId,splitTransition->backNoteId,outer[1]};
    }
    const bool touchesExisting=std::any_of(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& group)
    {return std::any_of(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),[&](const auto& id){return selected.count(id)>0;});});
    if(touchesExisting)
    {
        NativeVirtualChainExtension extension;if(!planNativeVirtualChainExtension(project,ordered,extension,error,splitTransition))return false;
        auto& candidate=extension.group;candidate.automaticPitch|=automaticPitch;candidate.sharedPitch|=sharedPitch;
        if(automaticPitch)candidate.pitchDurationSeconds=durationSeconds;
        const auto keep=extension.consumedGroups.front();const auto& old=project.nativeVirtualGroups[keep];
        const bool changed=extension.consumedGroups.size()>1||candidate.orderedNoteIds!=old.orderedNoteIds||candidate.extraSplitTransitions.size()!=old.extraSplitTransitions.size()||candidate.splitTransition.has_value()!=old.splitTransition.has_value()
            ||candidate.enabled!=old.enabled||candidate.automaticPitch!=old.automaticPitch||candidate.sharedPitch!=old.sharedPitch||candidate.pitchDurationSeconds!=old.pitchDurationSeconds;
        if(!changed)return false;
        pushUndoLocked();
        for(auto i=extension.consumedGroups.rbegin();i!=extension.consumedGroups.rend();++i)if(*i!=keep)
            project.nativeVirtualGroups.erase(project.nativeVirtualGroups.begin()+std::ptrdiff_t(*i));
        project.nativeVirtualGroups[keep]=std::move(candidate);sendChangeMessage();return true;
    }
    return createNativeVirtualConnection(ordered,automaticPitch,error,durationSeconds,automaticallyCreated,splitTransition,sharedPitch).isNotEmpty();
}

bool ProjectModel::setNativeVirtualMovementCoupled(const juce::String& id,bool coupled,juce::String& error)
{
    error.clear();
    {
        const juce::ScopedLock guard(lock);const auto group=std::find_if(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& value){return value.id==id;});
        if(group==project.nativeVirtualGroups.end()){error="Unknown virtual group";return false;}
        if(!coupled){error="Connected notes keep shared boundaries; disconnect explicitly before independent editing";return false;}
        if(group->coupledMovement==coupled)return false;saveVirtualGroupLocked(*group);group->coupledMovement=coupled;
    }
    sendChangeMessage();return true;
}

bool ProjectModel::setNativeVirtualConnectionEnabled(const juce::String& id,bool enabled,juce::String& error)
{
    error.clear();
    {
        const juce::ScopedLock guard(lock);
        auto found=std::find_if(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& group){return group.id==id;});
        if(found==project.nativeVirtualGroups.end()){error="Unknown virtual connection group";return false;}
        if(found->enabled==enabled)return false;
        if(enabled)
        {
            const auto track=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==found->trackId;});
            if(track==project.tracks.end()){error="Virtual group track no longer exists";return false;}
            NativeVirtualConnectionPlan plan;if(!resolveNativeVirtualGroup(*track,*found,plan,error)||!nativeVirtualOwnersIndependentlyRenderable(*track,plan,error))return false;
        }
        saveVirtualGroupLocked(*found);found->enabled=enabled;
    }
    sendChangeMessage();return true;
}

bool ProjectModel::setNativeVirtualHandoverWindow(const juce::String& id,const juce::String& left,const juce::String& right,
    double absoluteFrom,double absoluteTo,juce::String& error)
{
    error.clear();
    {
        const juce::ScopedLock guard(lock);
        const auto group=std::find_if(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& g){return g.id==id;});
        if(group==project.nativeVirtualGroups.end()){error="Unknown virtual handover group";return false;}
        const auto track=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==group->trackId;});
        if(track==project.tracks.end()){error="Missing virtual handover track";return false;}
        NativeVirtualGroup candidate;
        if(!prepareNativeVirtualHandoverWindow(*track,*group,left,right,absoluteFrom,absoluteTo,candidate,error))return false;
        const auto old=std::find_if(group->handoverWindows.begin(),group->handoverWindows.end(),[&](const auto& w){return w.leftNoteId==left&&w.rightNoteId==right;});
        const auto edited=std::find_if(candidate.handoverWindows.begin(),candidate.handoverWindows.end(),[&](const auto& w){return w.leftNoteId==left&&w.rightNoteId==right;});
        if(old!=group->handoverWindows.end()&&old->fromOffsetSeconds==edited->fromOffsetSeconds&&old->toOffsetSeconds==edited->toOffsetSeconds)return false;
        saveVirtualGroupLocked(*group);*group=std::move(candidate);
    }
    sendChangeMessage();return true;
}
bool ProjectModel::resetNativeVirtualHandoverWindow(const juce::String& id,const juce::String& left,const juce::String& right,juce::String& error)
{
    error.clear();
    {
        const juce::ScopedLock guard(lock);
        const auto group=std::find_if(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& g){return g.id==id;});
        if(group==project.nativeVirtualGroups.end()){error="Unknown virtual handover group";return false;}
        const auto window=std::find_if(group->handoverWindows.begin(),group->handoverWindows.end(),[&](const auto& w){return w.leftNoteId==left&&w.rightNoteId==right;});
        if(window==group->handoverWindows.end())return false;
        saveVirtualGroupLocked(*group);group->handoverWindows.erase(window);
    }
    sendChangeMessage();return true;
}

// Candidate-only shared staging for manual edits AND explicit generation. The
// existing V2 prepare/decoder remains the only normalized curve authority.
static bool stageNativeVirtualPitchTarget(const TrackData& track,const NativeVirtualConnectionPlan& geometry,
    const NativeVirtualGroup& original,const juce::String& id,const std::vector<PitchCurveEditPoint>& points,
    NativeVirtualGroup& candidate,juce::String& error)
{
    if(original.id==id)return prepareNativeVirtualPitchCurve(track,original,geometry,points,candidate,error);
    if(!original.pitchCurve.empty()){error="Reset the explicit whole-group curve before editing a local hop";return false;}
    const auto hops=nativeVirtualPitchHops(original,geometry);
    const auto hop=std::find_if(hops.begin(),hops.end(),[&](const auto& h){return h.group.id==id;});
    if(hop==hops.end()){error="Unknown or stale virtual hop identity";return false;}
    NativeVirtualGroup encoded;if(!prepareNativeVirtualPitchCurve(track,hop->group,hop->geometry,points,encoded,error))return false;
    NativeVirtualHopPitchCurve value;value.leftNoteId=encoded.orderedNoteIds.front();value.rightNoteId=encoded.orderedNoteIds.back();
    value.pitchCurve=std::move(encoded.pitchCurve);value.pitchCurveEncoding=encoded.pitchCurveEncoding;
    value.pitchFromOffsetSeconds=encoded.pitchFromOffsetSeconds;value.pitchToOffsetSeconds=encoded.pitchToOffsetSeconds;
    candidate=original;
    auto old=std::find_if(candidate.hopPitchCurves.begin(),candidate.hopPitchCurves.end(),[&](const auto& h){return h.leftNoteId==value.leftNoteId&&h.rightNoteId==value.rightNoteId;});
    if(old==candidate.hopPitchCurves.end())candidate.hopPitchCurves.push_back(std::move(value));else *old=std::move(value);
    const auto planned=planNativeVirtualPitch(track,candidate,geometry);
    if(!planned.active||planned.conflictingWindows){error=planned.issue;return false;}
    return true;
}
static bool sameNativeVirtualPitchPayload(const NativeVirtualGroup& a,const NativeVirtualGroup& b)
{
    if(!sameNativeVirtualPitchControls(a,b)||a.hopPitchCurves.size()!=b.hopPitchCurves.size())return false;
    for(std::size_t i=0;i<a.hopPitchCurves.size();++i)
    {
        const auto& x=a.hopPitchCurves[i];const auto& y=b.hopPitchCurves[i];
        if(x.leftNoteId!=y.leftNoteId||x.rightNoteId!=y.rightNoteId||!sameNativeVirtualPitchControls(x,y))return false;
    }
    return true;
}
bool ProjectModel::setNativeVirtualPitchCurve(const juce::String& id,const std::vector<PitchCurveEditPoint>& points,juce::String& error)
{
    error.clear();
    {
        const juce::ScopedLock guard(lock);
        auto owner=std::find_if(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& group){return nativeVirtualCurveTarget(group,id);});
        if(owner==project.nativeVirtualGroups.end()){error="Unknown virtual pitch group";return false;}
        const auto track=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==owner->trackId;});
        if(track==project.tracks.end()){error="Missing virtual pitch track";return false;}
        NativeVirtualConnectionPlan geometry;if(!resolveNativeVirtualGroup(*track,*owner,geometry,error))return false;
        NativeVirtualGroup candidate;if(!stageNativeVirtualPitchTarget(*track,geometry,*owner,id,points,candidate,error))return false;
        if(sameNativeVirtualPitchPayload(*owner,candidate))return false;
        saveVirtualGroupLocked(*owner);*owner=std::move(candidate);
    }
    sendChangeMessage();return true;
}
bool ProjectModel::generateNativeVirtualPitch(const juce::String& id,juce::String& error,bool replaceExplicitControls,juce::String* diagnostic,double automaticGlideAmplitude)
{
    error.clear();if(diagnostic)diagnostic->clear();
    if(!std::isfinite(automaticGlideAmplitude)||automaticGlideAmplitude<0||automaticGlideAmplitude>1)
    {error="Automatic glide amplitude must be within 0..1";return false;}
    if(automaticGlideAmplitude==0)
    {if(diagnostic)*diagnostic="Automatic glide amplitude is zero; original targets retained";return false;}
    {
        const juce::ScopedLock guard(lock);
        auto owner=std::find_if(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& group){return nativeVirtualCurveTarget(group,id);});
        if(owner==project.nativeVirtualGroups.end()){error="Unknown virtual pitch group";return false;}
        const bool local=owner->id!=id;
        if(local&&(!owner->enabled||!owner->pitchCurve.empty())){error="Local regeneration requires an enabled group without a whole-group curve";return false;}
        const auto targeted=[&](const auto& h){return nativeVirtualHopPitchId(owner->id,h.leftNoteId,h.rightNoteId)==id;};
        if((!owner->pitchCurve.empty()||(!local?!owner->hopPitchCurves.empty():std::any_of(owner->hopPitchCurves.begin(),owner->hopPitchCurves.end(),targeted)))&&!replaceExplicitControls)
        {error="Existing connection pitch controls require explicit confirmation before regeneration";return false;}
        const auto track=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==owner->trackId;});
        if(track==project.tracks.end()){error="Missing virtual pitch track";return false;}
        NativeVirtualConnectionPlan geometry;
        if(!resolveNativeVirtualGroup(*track,*owner,geometry,error)||!nativeVirtualOwnersIndependentlyRenderable(*track,geometry,error))return false;
        // Plan with the complete chain's dwell budget. For a local request only
        // stage the exact endpoint pair onto the original, never onto this scratch copy.
        auto automatic=*owner;automatic.enabled=true;automatic.automaticPitch=true;
        automatic.pitchCurve.clear();automatic.hopPitchCurves.clear();automatic.pitchCurveEncoding=1;
        automatic.pitchFromOffsetSeconds=automatic.pitchToOffsetSeconds=0;
        auto candidate=local?*owner:automatic;
        automatic.sharedPitch=false;
        bool any=false,sourceMode=true;
        for(const auto& noteId:owner->orderedNoteIds)for(const auto& parent:track->clips)for(const auto& note:parent.notes)if(note.id==noteId)
        {
            if(note.pronunciationKind==PronunciationKind::transition||note.nativeUnpitched)continue;
            const ClipData* anchorOwner=parent.parts.empty()?&parent:nullptr;
            for(const auto& part:parent.parts)if(part.id==note.clipPartId)anchorOwner=&part;
            if(!anchorOwner||anchorOwner->nativeSourcePitchPending||anchorOwner->materialSourceAnalysisPending)
            {error="Source pitch analysis is pending or lacks complete reference support";return false;}
            if(note.nativeSourceTrendTranspose)
            {
                const auto clock=nativeClipClock(*anchorOwner);const auto& reference=anchorOwner->nativeSourcePitch;
                if(!note.sourcePitchMeasured||!anchorOwner->nativeSourcePitchComplete||!reference||reference->size()<2||clock.empty()
                    ||!std::isfinite(reference->front().sourceSeconds)||!std::isfinite(reference->back().sourceSeconds)
                    ||reference->front().sourceSeconds>anchorOwner->sourceOffsetSeconds+clock.front().sourceSeconds+1.e-7
                    ||reference->back().sourceSeconds<anchorOwner->sourceOffsetSeconds+clock.back().sourceSeconds-1.e-7)
                {error="Source pitch analysis is pending or lacks complete reference support";return false;}
            }
            any=true;sourceMode&=note.nativeSourceTrendTranspose&&note.materialTargetPitchLocked&&note.sourcePitchMeasured;
            // Existing per-note PB is intentionally NOT cleared. The canonical
            // local planner protects its incident hops, even in a source group.
        }
        sourceMode&=any;
        const auto planned=planNativeVirtualPitch(*track,automatic,geometry,-std::numeric_limits<double>::infinity(),
            std::numeric_limits<double>::infinity(),sourceMode,sourceMode?&nativeVirtualDefaultAutomaticBodyPolicy():nullptr,automaticGlideAmplitude);
        if(diagnostic)*diagnostic=planned.issue;
        int staged=0;
        const auto stage=[&](const NativeVirtualPitchPlan& segment)
        {
            if(!segment.active||segment.points.size()<2||(local&&segment.groupId!=id))return true;
            NativeVirtualGroup next;
            if(!stageNativeVirtualPitchTarget(*track,geometry,candidate,segment.groupId,segment.points,next,error))return false;
            candidate=std::move(next);++staged;return true;
        };
        if(planned.segments.empty()){if(!stage(planned))return false;}
        else for(const auto& segment:planned.segments)if(!stage(segment))return false;
        if(staged==0){error="No supported automatic portamento could be generated";if(planned.issue.isNotEmpty())error+=": "+planned.issue;return false;}
        const auto combined=planNativeVirtualPitch(*track,candidate,geometry);
        if(!combined.active||combined.conflictingWindows){error=combined.issue;return false;}
        if(owner->enabled==candidate.enabled&&owner->automaticPitch==candidate.automaticPitch&&sameNativeVirtualPitchPayload(*owner,candidate))return false;
        saveVirtualGroupLocked(*owner);*owner=std::move(candidate);
    }
    sendChangeMessage();return true;
}
bool ProjectModel::resetNativeVirtualPitchCurve(const juce::String& id,juce::String& error)
{
    error.clear();
    {
        const juce::ScopedLock guard(lock);const auto group=std::find_if(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& g){return nativeVirtualCurveTarget(g,id);});
        if(group==project.nativeVirtualGroups.end()){error="Unknown virtual pitch group";return false;}
        if(group->id!=id)
        {
            const auto hop=std::find_if(group->hopPitchCurves.begin(),group->hopPitchCurves.end(),[&](const auto& value){return nativeVirtualHopPitchId(group->id,value.leftNoteId,value.rightNoteId)==id;});
            if(hop==group->hopPitchCurves.end())return false;saveVirtualGroupLocked(*group);group->hopPitchCurves.erase(hop);
        }
        else
        {
            if(group->pitchCurve.empty()&&group->hopPitchCurves.empty()&&group->automaticPitch)return false;
            saveVirtualGroupLocked(*group);group->pitchCurve.clear();group->hopPitchCurves.clear();group->pitchCurveEncoding=1;group->automaticPitch=true;group->pitchFromOffsetSeconds=group->pitchToOffsetSeconds=0;
        }
    }
    sendChangeMessage();return true;
}

bool ProjectModel::removeNativeVirtualConnection(const juce::String& id,juce::String& error)
{
    error.clear();
    {
        const juce::ScopedLock guard(lock);
        const auto found=std::find_if(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& group){return group.id==id;});
        if(found==project.nativeVirtualGroups.end()){error="Unknown virtual connection group";return false;}
        pushUndoLocked();project.nativeVirtualGroups.erase(found);
    }
    sendChangeMessage();return true;
}

bool ProjectModel::disconnectNativeAudio(const std::vector<juce::String>& ids)
{
    {
        const juce::ScopedLock guard(lock);
        if (!nativeAudioDisconnectAvailable(project,ids)) return false;
        // Prepare the whole edit before touching live data: one undo step, and
        // an invalid source/cut cannot leave half a selection disconnected.
        auto updated=project;
        const auto selected=[&](const auto& id){return std::find(ids.begin(),ids.end(),id)!=ids.end();};
        for (auto& track : updated.tracks)
        {
            if (!trackShowsAllNativeRegions(track)) continue;
            const auto envelopes = nativeSharedEnvelopes(track);
            for (auto& clip : track.clips)
                if (std::any_of(clip.notes.begin(), clip.notes.end(), [&](const auto& n) { return selected(n.id); }))
                    for (auto& note : clip.notes) materializeNativeSharedEnvelope(note, envelopes);
            struct Placed { NoteData* note; ClipData* clip; double start; };
            std::vector<Placed> ordered;
            for (auto& clip : track.clips) for (auto& note : clip.notes)
                ordered.push_back({&note,&clip,clip.startSeconds+note.startSeconds});
            std::stable_sort(ordered.begin(),ordered.end(),[](const auto& a,const auto& b){return a.start<b.start;});
            for (std::size_t i=1;i<ordered.size();++i)
                if (selected(ordered[i-1].note->id) || selected(ordered[i].note->id))
                {
                    ordered[i-1].note->connectedToNext=false;
                    ordered[i].note->connectedToPrevious=false;
                    ordered[i-1].clip->glideConnectedToNext=false;
                    ordered[i].clip->glideConnectedFromPrevious=false;
                }
            for (auto& item : ordered) if (selected(item.note->id))
            {
                item.note->connectedToPrevious=item.note->connectedToNext=false;
                item.note->utauAutoPitchTransition=false;
                item.clip->glideConnectedFromPrevious=item.clip->glideConnectedToNext=false;
            }
        }
        for (auto& track : updated.tracks) for (auto& clip : track.clips) for (auto& note : clip.notes)
            for (const auto& link : updated.nativeConnections)
                if (selected(link.leftNoteId) || selected(link.rightNoteId))
                {
                    if (note.id==link.leftNoteId) {note.connectedToNext=false;clip.glideConnectedToNext=false;}
                    if (note.id==link.rightNoteId) {note.connectedToPrevious=false;clip.glideConnectedFromPrevious=false;}
                }
        std::erase_if(updated.nativeConnections,[&](const auto& link)
            {return selected(link.leftNoteId)||selected(link.rightNoteId);});
        for (auto& track : updated.tracks)
        {
            if (!trackShowsAllNativeRegions(track)) continue;
            std::vector<ClipData> clips;
            for (const auto& clip : track.clips)
            {
                if (std::none_of(clip.notes.begin(),clip.notes.end(),[&](const auto& n){return selected(n.id);}))
                {clips.push_back(clip);continue;}
                auto parts=disconnectedNativeClip(clip,ids);if (!parts) return false;
                for (std::size_t i=0;i<parts->size();++i)
                {
                    auto part=std::move((*parts)[i]);part.id=i==0?clip.id:makeId("clip");
                    for (auto& note : part.notes){note.clipPartId.clear();note.nativeLocalEnvelope=true;}
                    clips.push_back(std::move(part));
                }
            }
            track.clips=std::move(clips);
        }
        pushUndoLocked();project=std::move(updated);
    }
    sendChangeMessage();return true;
}

void ProjectModel::setNotesConnection(const std::vector<juce::String>& noteIds,
                                       bool enabled)
{
    if (noteIds.size() < 2) return;
    {
        const juce::ScopedLock guard(lock);
        if(selectionNeedsNativeVirtualGroup(project,noteIds))
        {juce::String error;(void)setNativeVirtualConnectionForNotes(noteIds,enabled,false,error);return;}
    }
    const auto includes = [&](const juce::String& id)
    { return std::find(noteIds.begin(), noteIds.end(), id) != noteIds.end(); };
    bool changed = false;
    {
        const juce::ScopedLock guard(lock);
        struct Group
        {
            std::vector<ConnectionEndpoint> ordered, selected;
        };
        std::vector<Group> groups;
        std::vector<juce::String> foundIds;
        for (auto& track : project.tracks)
        {
            Group group; group.ordered = orderedConnectionEndpoints(track);
            for (const auto& endpoint : group.ordered)
                if (includes(endpoint.note->id))
                {
                    group.selected.push_back(endpoint);
                    foundIds.push_back(endpoint.note->id);
                }
            if (group.selected.size() >= 2) groups.push_back(std::move(group));
        }
        // Invalid requests are atomic no-ops, not partial edits of the IDs that
        // happened to resolve. A pair spanning tracks never enters a group.
        if (groups.empty() || std::any_of(noteIds.begin(), noteIds.end(), [&](const auto& id)
            { return id.isEmpty() || std::find(foundIds.begin(), foundIds.end(), id) == foundIds.end(); })) return;
        auto connections = project.nativeConnections;
        for (const auto& group : groups)
        {
            changed |= materializeLegacyConnectionPairs(connections, group.ordered);
            for (std::size_t i = 1; i < group.selected.size(); ++i)
            {
                const auto& left = group.selected[i - 1]; const auto& right = group.selected[i];
                if (enabled && !hasConnectionPair(connections, left, right) && !validNewConnectionPair(left, right)) return;
                changed |= mutateNativeConnectionPair(connections, left, right, enabled);
            }
            changed |= projectConnectionFlags(connections, group.ordered, false);
        }
        if (!changed) return;
        pushUndoLocked();
        project.nativeConnections = std::move(connections);
        for (const auto& group : groups) projectConnectionFlags(project.nativeConnections, group.ordered, true);
    }
    if (changed) sendChangeMessage();
}

bool ProjectModel::setNotesPortamento(const std::vector<juce::String>& ids,bool enabled,juce::String& error,double durationSeconds)
{
    {
        const juce::ScopedLock guard(lock);
        // A score-only pair has no PCM ownership to assemble. Keep its
        // pitch-only graph; never use this fallback for mixed or missing WAVs.
        bool scoreOnly=true;
        for(const auto& track:project.tracks)for(const auto& clip:track.clips)for(const auto& n:clip.notes){
            if(std::find(ids.begin(),ids.end(),n.id)==ids.end())continue;
            const auto* owner=exactMaterialOwner(clip,&n);
            if(!owner||(owner->sourceFile!=juce::File{}&&!owner->sourceFile.hasFileExtension("ust;ustx;mid;midi;mpd;hjpx;hspx")))scoreOnly=false;
        }
        if(!scoreOnly&&selectionNeedsNativeVirtualGroup(project,ids))
            return setNativeVirtualConnectionForNotes(ids,enabled,true,error,durationSeconds);
    }
    error.clear();if(ids.size()<2){error="Select at least two adjacent notes";return false;}
    std::set<juce::String> selected(ids.begin(),ids.end());
    if(selected.size()!=ids.size()||selected.count(juce::String{})){error="Duplicate or empty note identity";return false;}
    if(enabled&&(!std::isfinite(durationSeconds)||durationSeconds<.002||durationSeconds>30))
    {error="Portamento duration must be between 2ms and 30 seconds";return false;}
    bool changed=false;
    {
        const juce::ScopedLock guard(lock);TrackData* owner=nullptr;std::size_t count=0;
        for(auto& t:project.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(selected.count(n.id))
        {
            if(owner&&owner!=&t){error="Portamento endpoints must be on the same track";return false;}
            owner=&t;++count;
        }
        if(!owner||count!=ids.size()){error="Missing or ambiguous note identity";return false;}
        auto graph=project.nativeConnections;
        if(!enabled)
        {
            for(auto it=graph.begin();it!=graph.end();)
            {
                if(!selected.count(it->leftNoteId)||!selected.count(it->rightNoteId)||it->pitchCurve.empty()){++it;continue;}
                changed=true;
                if(it->type=="pitch-portamento")it=graph.erase(it);
                else{it->pitchCurve.clear();it->pitchCurveEndpointRelative=false;++it;} // retain prior physical/source intent
            }
        }
        else
        {
            const auto endpoints=graphPitchEndpoints(*owner);std::vector<std::size_t> order;
            for(std::size_t i=0;i<endpoints.size();++i)if(selected.count(endpoints[i].note->id))order.push_back(i);
            if(order.size()!=ids.size()){error="Ambiguous pitch endpoint";return false;}
            // Existing legacy source joins remain exactly as they were. Capture
            // their graph identity, but never project new pitch-only edges back
            // into concatenation, note splice or amplitude compatibility flags.
            changed|=materializeLegacyConnectionPairs(graph,orderedConnectionEndpoints(*owner));
            std::vector<juce::String> touched;
            for(std::size_t i=1;i<order.size();++i)
            {
                const auto a=order[i-1],b=order[i];error=graphPitchPairIssue(*owner,endpoints,a,b);if(error.isNotEmpty())return false;
                const auto& left=endpoints[a];const auto& right=endpoints[b];
                if(std::any_of(graph.begin(),graph.end(),[&](const auto& c)
                    {return (c.leftNoteId==left.note->id&&c.rightNoteId!=right.note->id)||(c.rightNoteId==right.note->id&&c.leftNoteId!=left.note->id);}))
                {error="A directional endpoint already has another connection; disconnect it explicitly first";return false;}
                auto edge=std::find_if(graph.begin(),graph.end(),[&](const auto& c){return c.leftNoteId==left.note->id&&c.rightNoteId==right.note->id;});
                if(edge==graph.end())
                {
                    ConnectionEndpoint l{const_cast<NoteData*>(left.note),const_cast<ClipData*>(left.parent),left.start};
                    ConnectionEndpoint r{const_cast<NoteData*>(right.note),const_cast<ClipData*>(right.parent),right.start};
                    mutateNativeConnectionPair(graph,l,r,true);edge=std::prev(graph.end());edge->type="pitch-portamento";edge->boundarySeconds=0;changed=true;
                }
                if(edge->pitchCurve.empty())
                {
                    edge->pitchCurveEndpointRelative=true;
                    edge->pitchStartOffsetSeconds=-std::min(durationSeconds*.5,(left.end-left.start)*.25);
                    edge->pitchEndOffsetSeconds=std::min(durationSeconds*.5,(right.end-right.start)*.25);
                    edge->pitchCurve={{0,0,PitchCurveShape::linear},{1,0,PitchCurveShape::smooth}};changed=true;
                }
                touched.push_back(edge->id);
            }
            const auto resolved=resolvedConnectionPitchCurves(*owner,graph);
            for(const auto& id:touched)
            {
                const auto c=std::find_if(resolved.begin(),resolved.end(),[&](const auto& c){return c.connectionId==id;});
                if(c==resolved.end()||!c->active){error=c==resolved.end()?juce::String("Unresolvable portamento"):c->issue;return false;}
            }
        }
        if(!changed)return false;
        pushUndoLocked();project.nativeConnections=std::move(graph);
    }
    sendChangeMessage();return true;
}

bool ProjectModel::setConnectionPitchCurve(const juce::String& id,std::vector<PitchCurveEditPoint> points,juce::String& error)
{
    error.clear();bool changed=false;
    {
        const juce::ScopedLock guard(lock);
        if(std::any_of(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& group){return nativeVirtualCurveTarget(group,id);}))
            return setNativeVirtualPitchCurve(id,points,error);
        auto graph=project.nativeConnections;
        const auto* track=graphConnectionTrack(project,graph,id,error);if(!track)return false;
        changed=prepareConnectionPitchEdit(*track,graph,id,points,error);
        if(changed){pushUndoLocked();project.nativeConnections=std::move(graph);}
    }
    if(changed)sendChangeMessage();return changed;
}

bool ProjectModel::setConnectionPitchPoint(const juce::String& id,int index,PitchCurveEditPoint point,juce::String& error)
{
    error.clear();const juce::ScopedLock guard(lock);
    const auto group=std::find_if(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& g){return nativeVirtualCurveTarget(g,id);});
    if(group!=project.nativeVirtualGroups.end())
    {
        const auto track=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==group->trackId;});
        if(track==project.tracks.end()){error="Missing virtual pitch track";return false;}
        const auto curves=nativeVirtualPitchCurvesForTrack(*track,project.nativeVirtualGroups);
        const auto resolved=std::find_if(curves.begin(),curves.end(),[&](const auto& curve){return curve.connectionId==id;});
        if(resolved==curves.end()||!resolved->active||index<0||index>=int(resolved->points.size())){error="Unavailable virtual pitch control";return false;}
        auto points=resolved->points;points[std::size_t(index)]=point;return setNativeVirtualPitchCurve(id,points,error);
    }
    const auto* track=graphConnectionTrack(project,project.nativeConnections,id,error);if(!track)return false;
    const auto curves=resolvedConnectionPitchCurves(*track,project.nativeConnections);
    const auto c=std::find_if(curves.begin(),curves.end(),[&](const auto& c){return c.connectionId==id;});
    if(c==curves.end()||!c->active||index<0||index>=static_cast<int>(c->points.size()))
    {error="The editable connection point is unavailable";return false;}
    auto points=c->points;points[static_cast<std::size_t>(index)]=point;
    return setConnectionPitchCurve(id,std::move(points),error);
}

namespace
{
struct LocalMaterialView
{
    const TrackData* track=nullptr;const ClipData* parent=nullptr;const ClipData* owner=nullptr;const NoteData* note=nullptr;
    double noteOffset=0;
};
bool localMaterialView(const ProjectData& project,const juce::String& id,LocalMaterialView& view,juce::String& error)
{
    int matches=0;
    for(const auto& track:project.tracks)for(const auto& clip:track.clips)for(const auto& note:clip.notes)if(note.id==id)
    {++matches;view.track=&track;view.parent=&clip;view.note=&note;}
    if(matches!=1){error=matches?"Ambiguous note identity":"Note no longer exists";return false;}
    if(view.parent->parts.empty())view.owner=view.parent;
    else for(const auto& part:view.parent->parts)if(part.id==view.note->clipPartId)
    {if(view.owner){error="Ambiguous source-child ownership";return false;}view.owner=&part;view.noteOffset=part.startSeconds;}
    if(!view.owner){error="Missing explicit source-child ownership";return false;}return true;
}
SampleRegionSetting localMaterialRow(const NoteData& note,const ClipData& owner,double offset)
{
    auto local=note;local.startSeconds-=offset;
    auto row=nativeNoteSourceTiming(local,owner,nativeClipClock(owner));
    row.name=note.materialBoundAlias.isNotEmpty()?note.materialBoundAlias:note.label;
    row.role=note.nativeRole;row.nativeUnpitched=note.nativeUnpitched;row.provenance=note.nativeProvenance;row.confidence=note.nativeConfidence;
    row.materialAudioId=note.materialAudioId;row.materialRegionId=note.materialRegionId;row.additionalAliases=note.materialAdditionalAliases;
    row.connectedNextRegionId=note.materialConnectedNextRegionId;
    row.nativePronunciationEdges=note.nativePronunciationEdges;row.nativeTransition=note.nativeTransition;
    if(!note.nativeScoreMaterialAligned)row.overlapSeconds=note.utauOverlapOverrideEnabled||std::abs(note.utauOverlapSeconds)>1.e-12?note.utauOverlapSeconds
        :note.nativeSegments.empty()?0:note.nativeSegments.front().overlapSeconds;
    row.melodynePitchCenterCents=note.midiNote*100;row.melodyneOriginalPitchCenterCents=note.sourceMidiCenter>=0?note.sourceMidiCenter*100:0;
    row.relativePitchCents=note.sourceMidiCenter>=0?(note.midiNote-note.sourceMidiCenter)*100:0;
    row.melodynePitchDrift=note.drift;row.melodynePitchModulation=note.modulation;row.melodyneFormantCents=note.formantSemitones*100;
    row.melodyneAmplitude=note.gain;row.melodyneSibilantBalance=note.breath;row.amplitudeEnvelope=note.amplitudeEnvelope;
    return row;
}
bool localMaterialMusicUnchanged(const SampleRegionSetting& a,const SampleRegionSetting& b)
{
    if(a.relativePitchCents!=b.relativePitchCents||a.melodyneData!=b.melodyneData||a.melodynePitchCenterCents!=b.melodynePitchCenterCents
        ||a.melodyneOriginalPitchCenterCents!=b.melodyneOriginalPitchCenterCents||a.melodynePitchDrift!=b.melodynePitchDrift
        ||a.melodynePitchModulation!=b.melodynePitchModulation||a.melodyneTransitionSeconds!=b.melodyneTransitionSeconds
        ||a.melodyneFormantCents!=b.melodyneFormantCents||a.melodyneAmplitude!=b.melodyneAmplitude
        ||a.melodyneSibilantBalance!=b.melodyneSibilantBalance||a.melodyneAttackSeconds!=b.melodyneAttackSeconds
        ||a.melodyneDecayElongation!=b.melodyneDecayElongation||a.amplitudeEnvelope.size()!=b.amplitudeEnvelope.size())return false;
    for(std::size_t i=0;i<a.amplitudeEnvelope.size();++i)
    {const auto& x=a.amplitudeEnvelope[i];const auto& y=b.amplitudeEnvelope[i];if(x.timeSeconds!=y.timeSeconds||x.gainDb!=y.gainDb||x.linearToNext!=y.linearToNext||x.nativeSeamAnchor!=y.nativeSeamAnchor)return false;}
    return true;
}
bool localMaterialIntact(const NoteData& note,const SampleRegionSetting& row)
{
    const auto start=note.materialSourceStartSeconds>=0?note.materialSourceStartSeconds:note.nativeSourceStartSeconds;
    const auto end=note.materialSourceEndSeconds>=0?note.materialSourceEndSeconds:note.nativeSourceEndSeconds;
    return (start<0||std::abs(start-row.regionStartSeconds)<=1.e-8)&&(end<0||std::abs(end-row.regionEndSeconds)<=1.e-8);
}
}

bool ProjectModel::getNoteMaterialLocalBinding(const juce::String& noteId,
    NoteMaterialLocalBinding& binding,SampleRegionSetting& row,juce::String& error) const
{
    error.clear();binding=NoteMaterialLocalBinding{};row=SampleRegionSetting{};
    {
        const juce::ScopedLock guard(lock);LocalMaterialView view;
        if(!localMaterialView(project,noteId,view,error))return false;
        binding.noteId=noteId;binding.parentClipId=view.parent->id;binding.sourcePartId=view.parent->parts.empty()?juce::String{}:view.owner->id;
        binding.audioId=view.note->materialAudioId;binding.regionId=view.note->materialRegionId;binding.projectRevision=revision;
        row=localMaterialRow(*view.note,*view.owner,view.noteOffset);
        if(trackUsesVoicebankSynthesis(*view.track))
        {
            binding.utauScalarTiming=!trackIsDiffSinger(*view.track)&&view.track->utauMode==UtauMode::classic;
            binding.diagnostic=binding.utauScalarTiming?"Classic scalar OTO timing is supported, but this note needs an authoritative catalog audio/region binding; no alias guess was made."
                :"This renderer has no full native row annotation adapter.";
            return true;
        }
        binding.sourceFile=view.owner->sourceFile;
        binding.bindingResolved=trackShowsAllNativeRegions(*view.track)&&binding.sourceFile!=juce::File{}&&binding.audioId.isNotEmpty()&&binding.regionId.isNotEmpty();
        binding.nativeFullRow=binding.bindingResolved&&localMaterialIntact(*view.note,row);
        if(!binding.bindingResolved)binding.diagnostic="A stable native audio/region binding is required; legacy rows are not guessed by alias or order.";
        else if(!binding.nativeFullRow)binding.diagnostic="The note is a cropped source slice; full-row timing cannot expand or replace its protected source ownership.";
    }
    if(!binding.bindingResolved)return true;
    if(!binding.sourceFile.existsAsFile())
    {binding.bindingResolved=binding.nativeFullRow=false;binding.diagnostic="The bound source audio is missing.";return true;}
    const auto sourceSize=binding.sourceFile.getSize();const auto sourceModified=binding.sourceFile.getLastModificationTime();
    binding.sourceFingerprint=juce::SHA256(binding.sourceFile).toHexString();
    if(binding.sourceFile.getSize()!=sourceSize||binding.sourceFile.getLastModificationTime()!=sourceModified)
    {error="Source audio changed while opening its local annotation.";return false;}
    {
        const juce::ScopedLock guard(lock);LocalMaterialView view;
        if(revision!=binding.projectRevision||!localMaterialView(project,noteId,view,error)
            ||view.parent->id!=binding.parentClipId||view.owner->sourceFile!=binding.sourceFile
            ||view.note->materialAudioId!=binding.audioId||view.note->materialRegionId!=binding.regionId)
        {error="The note binding changed while opening its local annotation.";return false;}
        if(view.owner->materialSourceFingerprint.isNotEmpty()&&view.owner->materialSourceFingerprint!=binding.sourceFingerprint)
        {error="The bound source audio changed; refresh its acoustic facts before local editing.";return false;}
    }
    return true;
}

bool ProjectModel::makeClassicNoteMaterialOto(const SampleRegionSetting& input,backend::UtauOtoOverride& result,juce::String& error)
{
    error.clear();
    if(input.pronunciationKind!=PronunciationKind::normal||input.simplifiedConsonant||input.vowelSplitsExplicit)
    {error="Classic OTO supports scalar P/C/overlap timing only, not native kind/link intent or named/weighted vowel subdivisions.";return false;}
    if(!std::isfinite(input.regionStartSeconds)||!std::isfinite(input.regionEndSeconds)||!std::isfinite(input.alignmentSeconds)
        ||!std::isfinite(input.fixedDurationSeconds)||!std::isfinite(input.overlapSeconds)||input.regionStartSeconds<0
        ||input.regionEndSeconds<=input.regionStartSeconds||input.alignmentSeconds<input.regionStartSeconds||input.alignmentSeconds>input.regionEndSeconds
        ||input.fixedDurationSeconds<0||input.fixedDurationSeconds>input.regionEndSeconds-input.regionStartSeconds)
    {error="Invalid scalar source timing.";return false;}
    VoicebankOtoEntry entry;entry.offsetMs=input.regionStartSeconds*1000;entry.consonantMs=input.fixedDurationSeconds*1000;
    entry.cutoffMs=-(input.regionEndSeconds-input.regionStartSeconds)*1000;entry.preutteranceMs=(input.alignmentSeconds-input.regionStartSeconds)*1000;
    entry.overlapMs=input.overlapSeconds*1000;result=SampleSettings::noteOtoFromEntry(entry,false);return true;
}

bool ProjectModel::applyNoteMaterialLocalRow(const NoteMaterialLocalBinding& binding,const SampleRegionSetting& row,
    std::uint64_t& resultingRevision,juce::String& error)
{
    return applyNoteMaterialLocalRowInternal(binding,row,false,resultingRevision,error);
}

bool ProjectModel::restoreNoteMaterialLocalRow(const NoteMaterialLocalBinding& binding,SampleRegionSetting& restored,
    std::uint64_t& resultingRevision,juce::String& error)
{
    error.clear();resultingRevision=0;
    if(!binding.bindingResolved||!binding.nativeFullRow){error="A resolved intact native binding is required to restore a full row.";return false;}
    const auto manifest=SampleSettings::annotationFor(binding.sourceFile);
    if(!manifest.existsAsFile()){error="The latest native source annotation is missing; local data was retained.";return false;}
    std::vector<SampleRegionSetting> latest;
    if(!OttoMaterialIO::loadAudio(manifest,binding.sourceFile,latest,error,nullptr,binding.audioId))return false;
    const SampleRegionSetting* match=nullptr;
    for(const auto& row:latest)if(row.materialAudioId==binding.audioId&&row.materialRegionId==binding.regionId)
    {if(match){error="Ambiguous source audio/region identity; local data was retained.";return false;}match=&row;}
    if(!match){error="The source pronunciation was deleted; local data was retained.";return false;}
    // Return the row from the SAME committed candidate. A second fallible
    // getter after publication could report false despite a completed undo.
    return applyNoteMaterialLocalRowInternal(binding,*match,true,resultingRevision,error,&restored);
}

bool ProjectModel::applyNoteMaterialLocalRowInternal(const NoteMaterialLocalBinding& binding,const SampleRegionSetting& input,
    bool restoringSource,std::uint64_t& resultingRevision,juce::String& error,SampleRegionSetting* committedRow)
{
    error.clear();resultingRevision=0;
    const auto reject=[&](const juce::String& problem){error=problem;return false;};
    if(!binding.bindingResolved||!binding.nativeFullRow||binding.audioId.isEmpty()||binding.regionId.isEmpty()||binding.sourceFingerprint.isEmpty())
        return reject("Full-row local editing requires an intact, authoritative native source binding. Classic OTO remains a separate scalar capability.");
    if(input.materialAudioId!=binding.audioId||input.materialRegionId!=binding.regionId)return reject("Local edits cannot replace source identity.");
    if(!binding.sourceFile.existsAsFile())return reject("The bound source audio is missing.");
    const auto sourceBytes=binding.sourceFile.getSize();const auto sourceTime=binding.sourceFile.getLastModificationTime();
    if(juce::SHA256(binding.sourceFile).toHexString()!=binding.sourceFingerprint)
        return reject("Source audio changed while the local annotation was open.");
    double mediaDuration=0;
    {
        juce::AudioFormatManager formats;formats.registerBasicFormats();std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(binding.sourceFile));
        if(!reader||reader->sampleRate<=0)return reject("The bound source is not readable audio.");
        mediaDuration=reader->lengthInSamples/reader->sampleRate;
    }
    auto row=input;
    if(!std::isfinite(row.regionStartSeconds)||!std::isfinite(row.regionEndSeconds)||!std::isfinite(row.alignmentSeconds)
        ||!std::isfinite(row.fixedDurationSeconds)||!std::isfinite(row.overlapSeconds)||!std::isfinite(row.confidence)
        ||row.regionStartSeconds<0||row.regionEndSeconds<=row.regionStartSeconds||row.regionEndSeconds>mediaDuration+1.e-8
        ||row.alignmentSeconds<row.regionStartSeconds||row.alignmentSeconds>row.regionEndSeconds
        ||row.fixedDurationSeconds<0||row.fixedDurationSeconds>row.regionEndSeconds-row.regionStartSeconds
        ||(row.simplifiedConsonant&&row.regionStartSeconds+row.fixedDurationSeconds<row.alignmentSeconds-1.e-8))
        return reject("Invalid source pronunciation timing.");
    if(row.vowelSplitsExplicit)
    {
        std::set<juce::String> ids;
        for(const auto& segment:row.segments)
        {
            if(segment.id.isNotEmpty()&&!ids.insert(segment.id).second)return reject("Duplicate manual segment identity.");
            if(segment.role==NativeSegmentRole::vowel&&(segment.alias.trim().isEmpty()||segment.alias.trim()=="-"))return reject("Manual vowel subdivisions must be named.");
        }
    }
    if(!applyPronunciationTiming(row,pronunciationTimingFor(row),error))return false;
    {
        const juce::ScopedLock guard(lock);LocalMaterialView view;
        if(revision!=binding.projectRevision)return reject("The project changed while the local annotation was open.");
        if(!localMaterialView(project,binding.noteId,view,error))return false;
        if(view.parent->id!=binding.parentClipId||(view.parent->parts.empty()?juce::String{}:view.owner->id)!=binding.sourcePartId
            ||view.owner->sourceFile!=binding.sourceFile||view.note->materialAudioId!=binding.audioId||view.note->materialRegionId!=binding.regionId
            ||!trackShowsAllNativeRegions(*view.track)||trackUsesVoicebankSynthesis(*view.track))return reject("The physical note binding changed.");
        if(binding.sourceFile.getSize()!=sourceBytes||binding.sourceFile.getLastModificationTime()!=sourceTime)return reject("Source audio changed during validation.");
        if(view.owner->materialSourceFingerprint.isNotEmpty()&&view.owner->materialSourceFingerprint!=binding.sourceFingerprint)
            return reject("Source acoustic facts refer to a different recording fingerprint.");
        const auto current=localMaterialRow(*view.note,*view.owner,view.noteOffset);
        if(!localMaterialIntact(*view.note,current))return reject("A cropped pronunciation cannot be expanded or rebound by local full-row editing.");
        if(!restoringSource&&!localMaterialMusicUnchanged(input,current))return reject("Use the musical editors to change pitch, gain, formant or automation; local annotation cannot reset them.");
        if(!restoringSource&&!view.note->materialAliasFollowsPrimary&&row.name!=current.name)return reject("The selected secondary alias is pinned; local annotation cannot silently replace it.");
        auto candidate=*view.parent;NoteData* selected=nullptr;
        for(auto& note:candidate.notes)if(note.id==binding.noteId)selected=&note;
        auto* owner=&candidate;
        if(!candidate.parts.empty())
        {owner=nullptr;for(auto& part:candidate.parts)if(part.id==binding.sourcePartId)owner=&part;}
        if(!selected||!owner)return reject("Source ownership changed.");
        const auto oldClock=nativeClipClock(*owner);const auto oldOffset=owner->sourceOffsetSeconds;
        if(oldClock.size()<2)return reject("Missing source clock.");
        for(std::size_t i=0;i<oldClock.size();++i)
            if(!std::isfinite(oldClock[i].targetSeconds)||!std::isfinite(oldClock[i].sourceSeconds)
                ||(i&&(oldClock[i].targetSeconds<=oldClock[i-1].targetSeconds||oldClock[i].sourceSeconds<=oldClock[i-1].sourceSeconds)))
                return reject("A non-monotonic source clock cannot be locally retimed.");
        const auto start=selected->startSeconds-view.noteOffset,end=start+selected->durationSeconds;
        if(start<oldClock.front().targetSeconds-1.e-8||end>oldClock.back().targetSeconds+1.e-8)return reject("The note extends outside its audible source owner.");
        const auto zones=pronunciationSegmentsFor(row),oldZones=pronunciationSegmentsFor(current);
        bool retime=row.regionStartSeconds!=current.regionStartSeconds||row.regionEndSeconds!=current.regionEndSeconds
            ||row.alignmentSeconds!=current.alignmentSeconds||row.fixedDurationSeconds!=current.fixedDurationSeconds||zones.size()!=oldZones.size();
        if(!retime)for(std::size_t i=0;i<zones.size();++i)
            retime|=zones[i].sourceStartSeconds!=oldZones[i].sourceStartSeconds||zones[i].sourceEndSeconds!=oldZones[i].sourceEndSeconds
                ||zones[i].role!=oldZones[i].role||zones[i].stretchable!=oldZones[i].stretchable||zones[i].stretchWeight!=oldZones[i].stretchWeight;
        if(retime)
        {
            for(const auto& zone:zones)if(!zone.stretchable)for(const auto& oldZone:oldZones)if(!oldZone.stretchable)
            {
                // Protect the source that was AND remains fixed. A deliberate C
                // edit may newly protect part of the old vowel; its old elastic
                // ratio must not be mistaken for an already-stretched consonant.
                const auto a=std::max(row.regionStartSeconds+zone.sourceStartSeconds,current.regionStartSeconds+oldZone.sourceStartSeconds);
                const auto b=std::min(row.regionStartSeconds+zone.sourceEndSeconds,current.regionStartSeconds+oldZone.sourceEndSeconds);
                if(b>a+1.e-9)
                {
                    const auto heard=nativeTargetTimeAt(oldClock,b-oldOffset)-nativeTargetTimeAt(oldClock,a-oldOffset);
                    if(std::abs(heard-(b-a))>1.e-6)return reject("Existing protected source timing is non-unit; local retiming would stretch a fixed consonant/source zone.");
                }
            }
            std::vector<SourceTimePoint> localMap;
            if(!makePronunciationStretchMap(row,selected->durationSeconds,localMap,error))return false;
            std::vector<SourceTimePoint> absolute;
            for(auto point:oldClock)if(point.targetSeconds<start-1.e-9||point.targetSeconds>end+1.e-9)
            {point.sourceSeconds+=oldOffset;absolute.push_back(point);}
            for(auto point:localMap){point.targetSeconds+=start;absolute.push_back(point);}
            for(const auto& other:candidate.notes)
            {
                if(other.id==selected->id||(!candidate.parts.empty()&&other.clipPartId!=binding.sourcePartId))continue;
                const auto a=other.startSeconds-view.noteOffset,b=a+other.durationSeconds;
                if(std::min(end,b)>std::max(start,a)+1.e-8)return reject("Overlapping notes cannot independently own one shared source clock.");
                for(const auto t:{a,b})if(t>=oldClock.front().targetSeconds&&t<=oldClock.back().targetSeconds)
                    absolute.push_back({t,oldOffset+nativeSourceTimeAt(oldClock,t)});
            }
            std::stable_sort(absolute.begin(),absolute.end(),[](const auto& a,const auto& b){return a.targetSeconds<b.targetSeconds;});
            std::vector<SourceTimePoint> unique;
            for(const auto& point:absolute)
            {
                if(!unique.empty()&&std::abs(point.targetSeconds-unique.back().targetSeconds)<1.e-9)
                {if(std::abs(point.sourceSeconds-unique.back().sourceSeconds)>1.e-8)return reject("Local boundaries conflict with a pinned neighbouring note.");}
                else unique.push_back(point);
            }
            for(std::size_t i=1;i<unique.size();++i)if(unique[i].sourceSeconds<=unique[i-1].sourceSeconds+1.e-9)return reject("Local source boundaries overlap or reverse.");
            if(unique.size()<2||unique.front().sourceSeconds<0||unique.back().sourceSeconds>mediaDuration+1.e-8)return reject("Local timing leaves the source recording.");
            if(selected->sourcePitchMeasured&&(!owner->nativeSourcePitch||owner->nativeSourcePitch->empty()))
            {
                std::vector<NoteData> measured;
                for(auto note:candidate.notes)if(note.sourcePitchMeasured&&(candidate.parts.empty()||note.clipPartId==binding.sourcePartId))
                {note.startSeconds-=view.noteOffset;measured.push_back(std::move(note));}
                owner->nativeSourcePitch=nativeSourcePitchReference(measured,[&](double t){return oldOffset+nativeSourceTimeAt(oldClock,t);});
            }
            if(selected->sourcePitchMeasured&&(!nativeReferencePitchAt(*owner,row.regionStartSeconds)||!nativeReferencePitchAt(*owner,row.regionEndSeconds)))
                return reject("The changed interval lacks measured source pitch coverage; analyze the source before expanding it.");
            const auto first=unique.front().sourceSeconds,last=unique.back().sourceSeconds;
            for(auto& point:unique)point.sourceSeconds-=first;
            if(!publishMaterialSourceClock(*owner,oldClock,std::move(unique),first,last,error))return false;
            if(selected->sourcePitchMeasured)
            {
                auto local=*selected;local.startSeconds-=view.noteOffset;refreshNativeTrimPitch(local,*owner);
                selected->contour=std::move(local.contour);selected->sourceMidiCenter=local.sourceMidiCenter;selected->sourcePitchMeasured=local.sourcePitchMeasured;
            }
        }
        const auto newClock=nativeClipClock(*owner);const auto unresolved=selected->materialReferenceUnresolved;
        applyMaterialAnnotationSnapshot(*selected,row,true,SampleSettings::nativeSegmentsFor(row));
        selected->nativeUnpitched=row.nativeUnpitched;selected->materialLocalOverride=!restoringSource;
        if(!restoringSource)selected->materialReferenceUnresolved=unresolved;
        selected->consonantSeconds=nativeTargetTimeAt(newClock,row.regionStartSeconds+row.fixedDurationSeconds-owner->sourceOffsetSeconds)-start;
        selected->utauPreutteranceOverrideEnabled=true;selected->utauPreutteranceSeconds=row.alignmentSeconds-row.regionStartSeconds;
        selected->utauOverlapOverrideEnabled=true;selected->utauOverlapSeconds=row.overlapSeconds;
        owner->materialSourceFingerprint=binding.sourceFingerprint;
        if(committedRow)*committedRow=localMaterialRow(*selected,*owner,view.noteOffset);
        pushUndoLocked();*const_cast<ClipData*>(view.parent)=std::move(candidate);resultingRevision=revision;
    }
    sendChangeMessage();return true;
}

void ProjectModel::setNoteMaterialLocalOverride(const juce::String& noteId, bool enabled)
{
    bool changed = false;
    {
        const juce::ScopedLock guard(lock);
        for (auto& track : project.tracks) for (auto& clip : track.clips)
            for (auto& note : clip.notes)
                if (note.id == noteId && note.materialLocalOverride != enabled)
                {
                    if (!changed) pushUndoLocked();
                    note.materialLocalOverride = enabled;
                    changed = true;
                }
    }
    if (changed) sendChangeMessage();
}

void ProjectModel::applySourceSettings(const juce::File& source,
                                      const std::vector<SampleRegionSetting>& rows)
{
    (void) applySourceSettingsWithReport(source, rows);
}

// Exact cubic crop: unlike splitNote's historical linear cut, this retains
// shaped pitch segments. Each fragment owns only its local handles; existing
// native shared-line endpoint deduplication gives each seam ONE authority.
bool sliceNativePitchCurve(const std::vector<PitchCurveEditPoint>& points, double from, double to,
                        std::vector<PitchCurveEditPoint>& result)
{
    result.clear();
    if (points.empty() || to <= from) return false;
    struct P { double x, y; };
    struct Cubic { P a, b, c, d; };
    const auto lerp = [](P a, P b, double t) { return P{a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t}; };
    const auto split = [&](Cubic s, double t)
    {
        const auto ab=lerp(s.a,s.b,t),bc=lerp(s.b,s.c,t),cd=lerp(s.c,s.d,t);
        const auto abc=lerp(ab,bc,t),bcd=lerp(bc,cd,t),m=lerp(abc,bcd,t);
        return std::pair{Cubic{s.a,ab,abc,m},Cubic{m,bcd,cd,s.d}};
    };
    const auto parameter = [&](const Cubic& s, double x)
    {
        double lo=0,hi=1;
        for(int i=0;i<52;++i){const auto t=(lo+hi)*.5;if(split(s,t).first.d.x<x)lo=t;else hi=t;}
        return (lo+hi)*.5;
    };
    std::vector<double> intervals(points.size()>1?points.size()-1:0);
    std::vector<float> secants(intervals.size()), tangents(points.size(),0);
    for(std::size_t i=0;i<intervals.size();++i)
    {
        const auto dx=points[i+1].timeSeconds-points[i].timeSeconds;
        if(!std::isfinite(dx)||dx<0)return false;
        // Match evaluatePitchCurve's natural tangent context. Repeated-X
        // controls are directed steps, not invalid/reversed cubic segments.
        intervals[i]=std::max(1.e-9,dx);
        secants[i]=(points[i+1].targetMidi-points[i].targetMidi)/static_cast<float>(intervals[i]);
    }
    for(std::size_t i=1;i+1<points.size();++i)
        if(secants[i-1]!=0 && secants[i]!=0 && std::signbit(secants[i-1])==std::signbit(secants[i]))
        {
            const auto w1=2*intervals[i]+intervals[i-1],w2=intervals[i]+2*intervals[i-1];
            tangents[i]=static_cast<float>((w1+w2)/(w1/secants[i-1]+w2/secants[i]));
        }
    const auto emit = [&](Cubic s) -> bool
    {
        if(s.d.x<=from || s.a.x>=to)return true;
        if(s.d.x>to)s=split(s,parameter(s,to)).first;
        if(s.a.x<from)s=split(s,parameter(s,from)).second;
        const auto dx=s.d.x-s.a.x,dy=s.d.y-s.a.y;
        if(dx<=1.e-10)return false;
        if(result.empty())result.push_back({s.a.x-from,static_cast<float>(s.a.y),PitchCurveShape::linear});
        PitchCurveEditPoint end{s.d.x-from,static_cast<float>(s.d.y),PitchCurveShape::customBezier};
        if(std::abs(dy)<1.e-8)
        {
            // Equal-valued ends with an interior excursion cannot be encoded by
            // normalized endpoint-relative controls. Reject rather than flatten.
            if(std::abs(s.b.y-s.a.y)>1.e-7 || std::abs(s.c.y-s.a.y)>1.e-7)return false;
            end.shape=PitchCurveShape::linear;
        }
        else
        {
            end.bezierX1=static_cast<float>(std::clamp((s.b.x-s.a.x)/dx,0.0,1.0));
            end.bezierX2=static_cast<float>(std::clamp((s.c.x-s.a.x)/dx,0.0,1.0));
            end.bezierY1=static_cast<float>((s.b.y-s.a.y)/dy);
            end.bezierY2=static_cast<float>((s.c.y-s.a.y)/dy);
            if(!std::isfinite(end.bezierY1)||!std::isfinite(end.bezierY2))return false;
        }
        end.highPrecisionBezier=end.shape==PitchCurveShape::customBezier;
        result.push_back(end);return true;
    };
    const auto flat = [&](double a,double b,double y)
    {return emit({{a,y},{a+(b-a)/3,y},{a+2*(b-a)/3,y},{b,y}});};
    if(from<points.front().timeSeconds && !flat(from,std::min(to,points.front().timeSeconds),points.front().targetMidi))return false;
    for(std::size_t i=1;i<points.size();++i)
    {
        const auto& a=points[i-1];const auto& d=points[i];const auto dx=d.timeSeconds-a.timeSeconds;
        if(dx==0)
        {
            // Preserve BOTH sides at the EXACT cut coordinate, including a
            // jump at either crop boundary. upper_bound keeps the result
            // right-continuous just like the authoritative input evaluator.
            if(a.timeSeconds>=from&&a.timeSeconds<=to)
            {
                if(result.empty()){auto first=a;first.timeSeconds-=from;result.push_back(first);}
                auto end=d;end.timeSeconds-=from;result.push_back(end);
            }
            continue;
        }
        if(dx<=1.e-9&&d.timeSeconds>from&&a.timeSeconds<to
            &&(a.timeSeconds<from||d.timeSeconds>to))return false; // do not approximate a cropped ULP step
        if(a.timeSeconds>=from&&d.timeSeconds<=to&&(d.shape!=PitchCurveShape::natural||dx<=1.e-9))
        {
            // Uncut context-free segments retain their original handles and
            // legacy float evaluator exactly; only actual crops need new cubics.
            if(result.empty()){auto first=a;first.timeSeconds-=from;result.push_back(first);}
            auto end=d;end.timeSeconds-=from;result.push_back(end);continue;
        }
        const auto dy=static_cast<double>(d.targetMidi-a.targetMidi);
        double x1=1.0/3,x2=2.0/3,y1=1.0/3,y2=2.0/3;
        switch(d.shape)
        {
            case PitchCurveShape::smooth:y1=0;y2=1;break;
            case PitchCurveShape::easeIn:y1=0;y2=1.0/3;break;
            case PitchCurveShape::easeOut:y1=2.0/3;y2=1;break;
            case PitchCurveShape::customBezier:x1=std::clamp<double>(d.bezierX1,0,1);x2=std::clamp<double>(d.bezierX2,0,1);y1=d.bezierY1;y2=d.bezierY2;break;
            case PitchCurveShape::natural:
                if(std::abs(dy)>1.e-12){y1=tangents[i-1]*dx/(3*dy);y2=1-tangents[i]*dx/(3*dy);}break;
            default:break;
        }
        if(!emit({{a.timeSeconds,a.targetMidi},{a.timeSeconds+x1*dx,a.targetMidi+y1*dy},
            {a.timeSeconds+x2*dx,a.targetMidi+y2*dy},{d.timeSeconds,d.targetMidi}}))return false;
    }
    if(to>points.back().timeSeconds && !flat(std::max(from,points.back().timeSeconds),to,points.back().targetMidi))return false;
    return result.size()>=2;
}

namespace
{
// One curve-vector splice authority for both note-local and absolute graph
// editing. The wrappers only supply domains/ownership, never fake NoteData.
bool composePitchStrokeCurve(const std::vector<PitchCurveEditPoint>& original,
    const std::vector<PitchCurveEditPoint>& inputStroke,double minimum,double maximum,bool keepOutside,
    std::vector<PitchCurveEditPoint>& out,juce::String& error,bool preserveLeft,bool preserveRight)
{
    out.clear();error.clear();
    if(original.empty()||inputStroke.size()<2){error="A pitched stroke requires an original curve and at least two controls";return false;}
    auto stroke=inputStroke;
    std::stable_sort(stroke.begin(),stroke.end(),[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
    for(std::size_t i=0;i<stroke.size();++i)
    {
        if(!finiteGraphPoint(stroke[i])||stroke[i].targetMidi<0||stroke[i].targetMidi>127
            ||(i&&stroke[i].timeSeconds<=stroke[i-1].timeSeconds))
        {error="Invalid or duplicate stroke controls";return false;}
    }
    // UI / JSON times may differ from generated 1 ms knots by a few ULPs.
    // Snap ONLY the gesture edge, never collapse the original directed steps.
    const auto exactEdge=[&](double t){
        const auto it=std::lower_bound(original.begin(),original.end(),t,[](const auto& p,double x){return p.timeSeconds<x;});
        if(it!=original.end()&&it->timeSeconds==t)return t;
        const auto eps=16.*std::numeric_limits<double>::epsilon()*std::max(1.,std::abs(t));
        if(it!=original.begin()&&t-std::prev(it)->timeSeconds<=eps)return std::prev(it)->timeSeconds;
        return it!=original.end()&&it->timeSeconds-t<=eps?it->timeSeconds:t;
    };
    const auto from=exactEdge(stroke.front().timeSeconds),to=exactEdge(stroke.back().timeSeconds);
    if(!std::isfinite(minimum)||!std::isfinite(maximum)||to-from<1.e-6||from<minimum-1.e-10||to>maximum+1.e-10)
    {error="Stroke is outside the existing authored/body union domain";return false;}
    // A free edge is allowed only at an artificial union-domain clip. Never
    // destroy real old authored controls outside the overall user's gesture.
    if((!preserveLeft&&original.front().timeSeconds<from-1.e-10)
        ||(!preserveRight&&original.back().timeSeconds>to+1.e-10))
    {error="A free clipped edge would discard old outside authored support";return false;}
    // Stroke samples define a polyline. Guards must sample that NEW line at
    // their actual time, not shift endpoint Y horizontally by 1ms (which
    // changes every interior sample's slope).
    for(auto& p:stroke)p.shape=PitchCurveShape::linear;
    const auto guard=std::min(.001,(to-from)*.25);
    const auto innerLeft=from+(preserveLeft?guard:0),innerRight=to-(preserveRight?guard:0);
    std::vector<PitchCurveEditPoint> replacement;
    if(preserveLeft)replacement.push_back({from,evaluatePitchCurve(original,from),PitchCurveShape::linear});
    replacement.push_back({innerLeft,evaluatePitchCurve(stroke,innerLeft),PitchCurveShape::linear});
    for(auto p:stroke)if(p.timeSeconds>innerLeft&&p.timeSeconds<innerRight){p.shape=PitchCurveShape::linear;replacement.push_back(p);}
    replacement.push_back({innerRight,evaluatePitchCurve(stroke,innerRight),PitchCurveShape::linear});
    if(preserveRight)replacement.push_back({to,evaluatePitchCurve(original,to),PitchCurveShape::linear});
    if(!keepOutside){out=std::move(replacement);return true;}
    const auto append=[&](const std::vector<PitchCurveEditPoint>& points)
    {
        bool first=true;
        for(const auto& p:points)
        {
            // The already composed incoming descriptor owns a same-time seam.
            // Prefix incoming survives stroke-start, stroke incoming survives
            // suffix-start; replacing it with a first-point default linearizes.
            const bool seam=first&&!out.empty()&&std::abs(out.back().timeSeconds-p.timeSeconds)<1.e-10;
            first=false;if(seam)continue;
            out.push_back(p);
        }
    };
    if(preserveLeft&&original.front().timeSeconds<from)
    {
        std::vector<PitchCurveEditPoint> prefix;
        if(!sliceNativePitchCurve(original,original.front().timeSeconds,from,prefix)){error="Original cubic prefix cannot be cropped exactly";return false;}
        for(auto& p:prefix)p.timeSeconds+=original.front().timeSeconds;append(prefix);
    }
    append(replacement);
    if(preserveRight&&original.back().timeSeconds>to)
    {
        std::vector<PitchCurveEditPoint> suffix;
        if(!sliceNativePitchCurve(original,to,original.back().timeSeconds,suffix)){error="Original cubic suffix cannot be cropped exactly";out.clear();return false;}
        for(auto& p:suffix)p.timeSeconds+=to;append(suffix);
    }
    for(const auto& p:out)if(!finiteGraphPoint(p)||p.targetMidi<0||p.targetMidi>127)
    {error="Existing curve cannot remain exact inside the editable MIDI range";out.clear();return false;}
    return true;
}

} // curve-vector splice implementation

bool composeNativePitchStroke(const NoteData& note,const std::vector<PitchCurveEditPoint>& stroke,
    std::vector<PitchCurveEditPoint>& out,bool& storePitchControlPoints,juce::String& error,bool preserveLeft,bool preserveRight)
{
    out.clear();error.clear();storePitchControlPoints=!note.pitchControlPoints.empty();
    if(note.nativeUnpitched||!std::isfinite(note.durationSeconds)){error="Missing pitched note domain";return false;}
    const auto original=ownPitchPoints(note);if(original.empty()){error="Missing original target curve";return false;}
    const auto minimum=storePitchControlPoints?std::min(0.0,original.front().timeSeconds):0.0;
    const auto maximum=storePitchControlPoints?std::max(note.durationSeconds,original.back().timeSeconds):note.durationSeconds;
    return composePitchStrokeCurve(original,stroke,minimum,maximum,storePitchControlPoints,out,error,preserveLeft,preserveRight);
}

bool composeResolvedConnectionPitchStroke(const ResolvedConnectionPitchCurve& current,const std::vector<PitchCurveEditPoint>& absoluteStroke,std::vector<PitchCurveEditPoint>& out,juce::String& error)
{
    out.clear();error.clear();if(!current.active){error=current.issue;return false;}
    if(absoluteStroke.size()<2)return false;
    auto stroke=absoluteStroke;std::stable_sort(stroke.begin(),stroke.end(),[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
    for(std::size_t i=0;i<stroke.size();++i)
    {
        if(!finiteGraphPoint(stroke[i])||stroke[i].targetMidi<0||stroke[i].targetMidi>127||(i&&stroke[i].timeSeconds<=stroke[i-1].timeSeconds))
        {error="Invalid absolute graph stroke controls";return false;}
        stroke[i].shape=PitchCurveShape::linear;
    }
    const auto from=std::max(current.fromSeconds,stroke.front().timeSeconds),to=std::min(current.toSeconds,stroke.back().timeSeconds);
    if(to-from<1.e-6)return false;
    std::vector<PitchCurveEditPoint> clipped{{from,evaluatePitchCurve(stroke,from),PitchCurveShape::linear}};
    for(const auto& p:stroke)if(p.timeSeconds>from&&p.timeSeconds<to)clipped.push_back(p);
    clipped.push_back({to,evaluatePitchCurve(stroke,to),PitchCurveShape::linear});
    // Even an artificially clipped graph edge remains attached to its proposed
    // live note score. If note+graph painting agrees there, the guard has no bump.
    return composePitchStrokeCurve(current.points,clipped,current.fromSeconds,current.toSeconds,true,out,error,true,true);
}
bool composeConnectionPitchStroke(const TrackData& track,const std::vector<NativeConnection>& connections,
    const juce::String& id,const std::vector<PitchCurveEditPoint>& absoluteStroke,std::vector<PitchCurveEditPoint>& out,juce::String& error)
{
    out.clear();error.clear();
    if(std::count_if(connections.begin(),connections.end(),[&](const auto& c){return c.id==id;})!=1)
    {error="Unknown or ambiguous graph stroke target";return false;}
    const auto curves=resolvedConnectionPitchCurves(track,connections);
    const auto current=std::find_if(curves.begin(),curves.end(),[&](const auto& c){return c.connectionId==id;});
    if(current==curves.end()||!current->active){error=current==curves.end()?juce::String("Unresolved graph stroke target"):current->issue;return false;}
    return composeResolvedConnectionPitchStroke(*current,absoluteStroke,out,error);
}

namespace
{
std::vector<PitchPoint> sliceMaterialContour(const NoteData& original,double from,double to,bool preserveTarget)
{
    const auto& points=original.contour;if(points.empty())return {};
    const auto exact = [&](PitchPoint p,double t)
    {
        if(preserveTarget){p.manualTargetCents=renderedPitchCents(original,p);p.hasManualTarget=true;}
        p.timeSeconds=t;return p;
    };
    const auto at = [&](double t)
    {
        auto right=std::upper_bound(points.begin(),points.end(),t,[](double v,const auto& p){return v<p.timeSeconds;});
        if(right==points.begin())return exact(*right,t);
        const auto left=std::prev(right);
        // A detector knot's own voicing is authoritative. Looking ahead at an
        // unvoiced NEXT point here would erase the preceding voiced interval.
        if(left->timeSeconds==t||right==points.end())return exact(*left,t);
        auto p=*left;const auto span=right->timeSeconds-p.timeSeconds;
        const auto u=span>1.e-12?static_cast<float>((t-p.timeSeconds)/span):0.f;
        const auto target=renderedPitchCents(original,*left)
            +(renderedPitchCents(original,*right)-renderedPitchCents(original,*left))*u;
        p.relativeCents+=(right->relativeCents-p.relativeCents)*u;
        p.withoutVibratoCents+=(right->withoutVibratoCents-p.withoutVibratoCents)*u;
        p.manualTargetCents=preserveTarget?target:p.manualTargetCents+(right->manualTargetCents-p.manualTargetCents)*u;
        p.voiced=p.voiced&&right->voiced;p.hasManualTarget=preserveTarget||(p.hasManualTarget&&right->hasManualTarget);
        p.timeSeconds=t;return p;
    };
    std::vector<PitchPoint> result{at(from)};
    // Never drop a nearby real voiced support point merely because a cut is
    // within an epsilon: AND-voicing interpolation makes that acoustically real.
    for(auto p:points)if(p.timeSeconds>from&&p.timeSeconds<to)result.push_back(p);
    result.push_back(at(to));for(auto& p:result)p.timeSeconds-=from;return result;
}
}

ProjectModel::MaterialSourceReplacementReport ProjectModel::replaceNoteMaterialSource(
    const juce::String& noteId,const juce::File& audio,const std::vector<SampleRegionSetting>& completeRows,
    const juce::String& audioId,const juce::String& regionId,const juce::String& chosenAlias,
    juce::String& error,bool apply,bool preserveLabel,bool followNewSourcePitch)
{
    MaterialSourceReplacementReport report;error.clear();
    bool scoreAdapter=false;std::uint64_t scoreRevision=0;
    {
        const juce::ScopedLock guard(lock);int count=0;
        for(const auto& track:project.tracks)for(const auto& parent:track.clips)for(const auto& note:parent.notes)if(note.id==noteId)
        {
            ++count;const ClipData* owner=&parent;if(!parent.parts.empty()){owner=nullptr;for(const auto& part:parent.parts)if(part.id==note.clipPartId){if(owner){owner=nullptr;break;}owner=&part;}}
            scoreAdapter=owner&&trackShowsAllNativeRegions(track)&&track.pitchAlgorithm!=PitchAlgorithm::utau
                &&(note.nativeScoreMaterialAligned||owner->sourceFile==juce::File{}||owner->sourceFile.hasFileExtension("ust;ustx;mid;midi"));
        }
        if(count!=1)scoreAdapter=false;scoreRevision=revision;
    }
    if(scoreAdapter)
    {
        auto rows=std::make_shared<const std::vector<SampleRegionSetting>>(completeRows);
        ProjectModel::MaterialSourceChoice choice{noteId,audio,std::move(rows),audioId,regionId,chosenAlias};
        choice.followNewSourcePitch=followNewSourcePitch;
        return replaceNotesMaterialSources({std::move(choice)},scoreRevision,error,apply);
    }
    const auto reject=[&](const juce::String& why)
    {report.rejected=true;report.changed=false;error=why;report.diagnostics.add(why);return report;};
    if(noteId.isEmpty()||audioId.isEmpty()||regionId.isEmpty()||completeRows.empty())return reject("A stable note/audio/pronunciation identity is required.");
    OttoMaterialIO::Document annotation;annotation.audio.push_back({audioId,audio.getFileName(),completeRows});
    if(!OttoMaterialIO::validate(annotation,error))return reject(error);
    const auto rowIt=std::find_if(completeRows.begin(),completeRows.end(),[&](const auto& r){return r.materialAudioId==audioId&&r.materialRegionId==regionId;});
    if(rowIt==completeRows.end())return reject("The chosen source pronunciation no longer exists.");
    const auto& row=*rowIt;const auto alias=chosenAlias.isEmpty()?row.name:chosenAlias;
    if(alias!=row.name&&!row.additionalAliases.contains(alias))return reject("The selected alias does not belong to this pronunciation identity.");
    juce::AudioFormatManager formats;formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(audio));
    if(!reader||reader->sampleRate<=0)return reject("The selected physical source audio cannot be read.");
    const auto duration=reader->lengthInSamples/reader->sampleRate;
    for(const auto& r:completeRows)if(r.regionEndSeconds>duration+1.e-8)return reject("A source pronunciation lies beyond the actual recording.");
    const auto fingerprint=juce::SHA256(audio).toHexString();
    constexpr double epsilon=1.e-8;
    const auto near=[](double a,double b){return std::abs(a-b)<=epsilon;};
    bool changed=false;
    {
        const juce::ScopedLock guard(lock);
        TrackData* track=nullptr;ClipData* original=nullptr;NoteData* selected=nullptr;int matches=0;
        for(auto& t:project.tracks)for(auto& c:t.clips)for(auto& n:c.notes)if(n.id==noteId)
        {track=&t;original=&c;selected=&n;++matches;}
        if(matches!=1)return reject("The target note is missing or ambiguous; no source was changed.");
        // Capability, never import history: native physical-file renderers only.
        if(!trackShowsAllNativeRegions(*track)||track->pitchAlgorithm==PitchAlgorithm::utau)
            return reject("This renderer has no explicit physical-recording adapter. Its engine and voicebank were left unchanged.");
        if(selected->materialLocalOverride)return reject("The selected note has a private material override; clear it explicitly before replacing its source.");
        if(selected->durationSeconds<.001)return reject("A source assignment requires a target note at least 1ms long.");
        ClipData* owner=original;
        if(!original->parts.empty())
        {
            owner=nullptr;
            for(auto& part:original->parts)if(part.id==selected->clipPartId){if(owner)return reject("Ambiguous source-child ownership.");owner=&part;}
            if(!owner)return reject("The note has no explicit source-child owner.");
            for(const auto& p:original->parts)if(!p.parts.empty())return reject("Nested physical source owners are unsupported.");
        }
        const auto ownerOffset=original->parts.empty()?0.0:owner->startSeconds;
        auto clockOwner=*owner;
        if(!original->parts.empty())
        {
            clockOwner.notes.clear();
            for(auto n:original->notes)if(n.clipPartId==owner->id){n.startSeconds-=ownerOffset;clockOwner.notes.push_back(std::move(n));}
        }
        const auto actualClock=nativeClipClock(clockOwner);
        const bool sameMappedEdges=!actualClock.empty()
            &&near(owner->sourceOffsetSeconds+nativeSourceTimeAt(actualClock,selected->startSeconds-ownerOffset),row.regionStartSeconds)
            &&near(owner->sourceOffsetSeconds+nativeSourceTimeAt(actualClock,selected->startSeconds-ownerOffset+selected->durationSeconds),row.regionEndSeconds);
        report.clipId=original->id;report.sourcePartId=owner->id;
        const bool samePhysical=sameMappedEdges&&owner->sourceFile==audio&&selected->materialAudioId==audioId&&selected->materialRegionId==regionId
            &&near(selected->nativeSourceStartSeconds,row.regionStartSeconds)&&near(selected->nativeSourceEndSeconds,row.regionEndSeconds)
            &&selected->nativeUnpitched==row.nativeUnpitched
            &&(owner->materialSourceFingerprint.isEmpty()||owner->materialSourceFingerprint==fingerprint);
        // A same-pronunciation picker changes the source identity, not lyrics.
        // Other explicit alias-edit callers retain their historical opt-in.
        const bool followLabel=preserveLabel?selected->materialLabelFollowsAlias&&selected->label==alias
            :chosenAlias.isNotEmpty()||selected->materialLabelFollowsAlias;
        const auto display=preserveLabel?selected->label:followLabel?alias:selected->label;
        const bool aliasChanges=display!=selected->label||alias!=(selected->materialBoundAlias.isEmpty()?selected->label:selected->materialBoundAlias)
            ||selected->materialAliasFollowsPrimary!=(alias==row.name)||selected->materialLabelFollowsAlias!=followLabel||selected->materialReferenceUnresolved
            ||selected->pronunciationKind!=row.pronunciationKind||selected->simplifiedConsonant!=row.simplifiedConsonant
            ||selected->vowelSplitsExplicit!=row.vowelSplitsExplicit||selected->nativePronunciationEdges!=row.nativePronunciationEdges||selected->nativeTransition!=row.nativeTransition;
        if(samePhysical)
        {
            report.pendingAnalysis=owner->materialSourceAnalysisPending;
            if(report.pendingAnalysis)report.ticket={noteId,original->id,owner->id,audio,owner->materialSourceFingerprint};
            report.changed=aliasChanges;
            if(apply&&aliasChanges)
            {
                pushUndoLocked();selected->label=display;selected->materialBoundAlias=alias;
                selected->materialAliasFollowsPrimary=alias==row.name;selected->materialLabelFollowsAlias=followLabel;
                selected->materialReferenceUnresolved=false;selected->pronunciationKind=row.pronunciationKind;
                selected->simplifiedConsonant=row.simplifiedConsonant;selected->vowelSplitsExplicit=row.vowelSplitsExplicit;selected->nativePronunciationEdges=row.nativePronunciationEdges;selected->nativeTransition=row.nativeTransition;changed=true;
            }
        }
        else
        {
            if(original->glideConnectedFromPrevious||original->glideConnectedToNext)
                return reject("An external physical glide requires a larger score snapshot before source replacement.");
            const auto begin=selected->startSeconds-ownerOffset,end=begin+selected->durationSeconds;
            if(begin<owner->audioStartSeconds-epsilon||end>owner->audioStartSeconds+owner->audioLength()+epsilon)
                return reject("The target note extends outside its physical source-owner domain.");
            auto candidate=*original;
            const auto affected=[&](const NoteData& n){return original->parts.empty()||original->nativeAudioLinked||n.clipPartId==owner->id;};
            bool authored=false,derived=false,neutral=false,nonNeutral=false;
            for(const auto& n:original->notes)if(affected(n))
            {
                authored|=!n.pitchControlPoints.empty();derived|=n.pitchControlPoints.empty();
                neutral|=nativePendingPitchIsNeutral(n);nonNeutral|=!nativePendingPitchIsNeutral(n);
                if(n.robustPitchCurve)return reject("Robust pitch needs a larger exact source partition.");
            }
            if(authored&&derived)return reject("Mixed authored and derived score authorities require an explicit shared partition.");
            if(neutral&&nonNeutral)return reject("Mixed pending-neutral and expressive source notes must finish analysis first.");
            const auto lines=sharedPitchLines(*track);const auto envelopes=nativeSharedEnvelopes(*track);
            for(auto& n:candidate.notes)if(affected(n))
            {
                const auto old=std::find_if(original->notes.begin(),original->notes.end(),[&](const auto& p){return p.id==n.id;});
                const auto absolute=original->startSeconds+n.startSeconds;
                auto score=ownPitchPoints(*old);for(auto& p:score)p.timeSeconds+=absolute;
                if(const auto* member=lines.memberFor(n.id))
                {
                    if(member->line->pieces.size()==1)score=member->line->pieces.front().points;
                    else
                    {
                        // Imported pronunciation runs normally have one piece
                        // per body/join. Slice each effective piece with the
                        // existing exact cubic slicer, not a sampled new curve.
                        score.clear();const auto& pieces=member->line->pieces;
                        for(std::size_t i=0;i<pieces.size();++i)
                        {
                            const auto from=std::max(absolute,i==0?absolute:pieces[i].from);
                            const auto to=std::min(absolute+n.durationSeconds,i+1<pieces.size()?pieces[i+1].from:absolute+n.durationSeconds);
                            if(to<=from)continue;std::vector<PitchCurveEditPoint> part;
                            if(!sliceNativePitchCurve(pieces[i].points,from,to,part))return reject("A shared pitch piece cannot be preserved exactly during source replacement.");
                            for(auto& p:part)p.timeSeconds+=from; // slicer returns local coordinates
                            if(!score.empty()&&!part.empty()&&std::abs(score.back().timeSeconds-part.front().timeSeconds)<epsilon)
                            {
                                if(std::abs(score.back().targetMidi-part.front().targetMidi)>1.e-5f)return reject("A discontinuous shared pitch boundary requires an explicit source partition.");
                                // Shape belongs to the END point of a segment;
                                // keep the previous piece's endpoint/Bezier.
                                part.erase(part.begin());
                            }
                            score.insert(score.end(),part.begin(),part.end());
                        }
                    }
                }
                if(score.empty()||!std::isfinite(n.startSeconds)||!std::isfinite(n.durationSeconds))return reject("Invalid target score geometry.");
                if(!old->pitchControlPoints.empty())
                {
                    // Keep real authored controls local; do not clone an entire
                    // old shared line into every independently owned source.
                    if(!preserveLabel&&!sliceNativePitchCurve(score,absolute,absolute+n.durationSeconds,n.pitchControlPoints))
                        return reject("A target cubic cannot be represented exactly after source partition.");
                    // Same-pronunciation browsing must retain even authored
                    // handles outside the nominal note (shared/native support).
                    if(preserveLabel)n.pitchControlPoints=old->pitchControlPoints;
                }
                else n.pitchControlPoints.clear();
                std::vector<double> times{0,n.durationSeconds};
                for(const auto& p:old->contour)if(p.timeSeconds>0&&p.timeSeconds<n.durationSeconds)times.push_back(p.timeSeconds);
                if(n.id==noteId)for(double t=0;t<n.durationSeconds;t+=.005)times.push_back(t);
                for(const auto& p:score)if(p.timeSeconds>absolute&&p.timeSeconds<absolute+n.durationSeconds)times.push_back(p.timeSeconds-absolute);
                std::sort(times.begin(),times.end());times.erase(std::unique(times.begin(),times.end()),times.end());
                auto facts=sliceMaterialContour(*old,0,n.durationSeconds,false);
                if(facts.empty())facts={{0,0,0,true},{n.durationSeconds,0,0,true}};
                const auto factAt=[&](double t)
                {
                    auto right=std::lower_bound(facts.begin(),facts.end(),t,[](const auto& p,double time){return p.timeSeconds<time;});
                    if(right==facts.end())return facts.back();
                    if(right==facts.begin()||right->timeSeconds==t)return *right;
                    auto p=*std::prev(right);const auto u=static_cast<float>((t-p.timeSeconds)/(right->timeSeconds-p.timeSeconds));
                    p.relativeCents+=(right->relativeCents-p.relativeCents)*u;p.withoutVibratoCents+=(right->withoutVibratoCents-p.withoutVibratoCents)*u;
                    p.voiced=p.voiced&&right->voiced;return p;
                };
                // Derived acoustic samples stay read-only target supports. For
                // untouched all-neutral notes, retain their PCM-neutral predicate.
                if(n.id==noteId||!nativePendingPitchIsNeutral(*old))
                {
                    std::vector<PitchPoint> frozen;
                    for(auto t:times)
                    {
                        auto p=factAt(t);p.timeSeconds=t;p.hasManualTarget=true;
                        p.manualTargetCents=(evaluatePitchCurve(score,absolute+t)-n.midiNote)*100;
                        if(n.id==noteId){p.relativeCents=p.withoutVibratoCents=0;p.voiced=false;}
                        frozen.push_back(p);
                    }
                    n.contour=std::move(frozen);
                }
                n.materialTargetPitchLocked=true;
                if(const auto e=envelopes.find(n.id);e!=envelopes.end())
                {
                    const auto audible=sliceNativeSharedEnvelope(*e->second.points,absolute,absolute+n.durationSeconds);
                    auto plain=unscaledAmplitudeEnvelope(audible,n.amplitudeEnvelopeBasePercent);
                    const auto check=scaledAmplitudeEnvelope(plain,n.amplitudeEnvelopeBasePercent);
                    for(std::size_t i=0;i<check.size();++i)if(std::abs(check[i].gainDb-audible[i].gainDb)>1.e-5f)
                        return reject("The shared gain would saturate with the unchanged per-note base percent.");
                    n.amplitudeEnvelope=std::move(plain);
                }
            }
            auto newSelected=std::find_if(candidate.notes.begin(),candidate.notes.end(),[&](const auto& n){return n.id==noteId;});
            auto base=*owner;base.parts.clear();base.notes.clear();
            for(auto n:original->notes)if(original->parts.empty()||n.clipPartId==owner->id)
            {
                n.startSeconds-=ownerOffset;
                if(n.id!=noteId&&n.startSeconds<end-epsilon&&n.startSeconds+n.durationSeconds>begin+epsilon)
                    return reject("An overlapping note makes the requested physical source domain ambiguous.");
                base.notes.push_back(std::move(n));
            }
            const auto oldClock=nativeClipClock(base);
            if(oldClock.size()<2)return reject("The original source clock is unavailable.");
            for(std::size_t i=1;i<oldClock.size();++i)if(oldClock[i].targetSeconds<=oldClock[i-1].targetSeconds||oldClock[i].sourceSeconds<=oldClock[i-1].sourceSeconds)
                return reject("The original source clock is not monotonic.");
            base.sourceTimeMap=oldClock;base.startSeconds=0;base.nativeAudioLinked=false;base.nativePitchGroupId.clear();
            if(original->parts.empty())
            {
                // The parent retains these master layers; never bake them into
                // children and then multiply them a second time during expansion.
                base.gain=1;base.muted=owner->materialSourceAnalysisPending;base.materialSourceResumeMuted=false;
                base.gainEnvelope.clear();base.inheritedGainEnvelopes.clear();
                base.fadeInSeconds=base.fadeOutSeconds=base.crossfadeInSeconds=base.crossfadeOutSeconds=0;
            }
            const auto sourceA=nativeSourceTimeAt(oldClock,begin),sourceB=nativeSourceTimeAt(oldClock,end);
            if(sourceB<=sourceA+epsilon)return reject("The selected note has no invertible source interval.");
            std::vector<ClipData> partition;
            const auto crop=[&](double from,double to,const juce::String& id)->bool
            {
                if(to-from<=epsilon)return true;
                auto pieces=slicedClipParts({base},from,to,false,true);if(pieces.size()!=1)return false;
                auto p=std::move(pieces.front());p.id=id;p.startSeconds=ownerOffset+from;p.notes.clear();p.nativeAudioLinked=false;p.nativePitchGroupId.clear();
                if(!clipIsRecording(base))p.sourceFile=juce::File{}; // score/MIDI provenance is not PCM
                partition.push_back(std::move(p));return true;
            };
            const auto leftId=begin>epsilon?(original->parts.empty()?makeId("source-left"):owner->id):juce::String{};
            const auto rightId=end<base.durationSeconds-epsilon?makeId("source-right"):juce::String{};
            if(!crop(0,begin,leftId))return reject("The original left source domain cannot be preserved.");
            const auto selectedId=makeId("source-binding");
            if(!crop(begin,end,selectedId))return reject("The new source domain cannot be represented.");
            auto& replacement=partition.back();replacement.sourceFile=audio;replacement.sourceOffsetSeconds=row.regionStartSeconds;
            replacement.sourceDurationSeconds=row.regionEndSeconds-row.regionStartSeconds;
            replacement.audioStartSeconds=0;replacement.audioDurationSeconds=-1;replacement.durationSeconds=end-begin;
            replacement.sourceTimeMap={{0,0}};
            for(const auto& p:oldClock)if(p.targetSeconds>begin+epsilon&&p.targetSeconds<end-epsilon)
                replacement.sourceTimeMap.push_back({p.targetSeconds-begin,(p.sourceSeconds-sourceA)/(sourceB-sourceA)*replacement.sourceDurationSeconds});
            replacement.sourceTimeMap.push_back({end-begin,replacement.sourceDurationSeconds});
            replacement.nativeSourcePitch.reset();replacement.nativeSourcePitchComplete=false;replacement.nativeSourcePitchPending=true;
            replacement.nativeTrimClock.clear();replacement.materialSourceFingerprint=fingerprint;
            replacement.materialSourceAnalysisPending=true;
            replacement.materialSourceResumeMuted=original->parts.empty()?false
                :owner->materialSourceAnalysisPending?owner->materialSourceResumeMuted:owner->muted;
            replacement.muted=true; // model-only pending render gate, not a fake C4 source
            if(!crop(end,base.durationSeconds,rightId))return reject("The original right source domain cannot be preserved.");
            for(auto& n:candidate.notes)if(original->parts.empty()||n.clipPartId==owner->id)
            {
                if(n.id==noteId)n.clipPartId=selectedId;
                else if(n.startSeconds+n.durationSeconds<=ownerOffset+begin+epsilon)n.clipPartId=leftId;
                else if(n.startSeconds>=ownerOffset+end-epsilon)n.clipPartId=rightId;
                else return reject("A note crosses the exact replacement source cut.");
                if(n.clipPartId.isEmpty())return reject("A retained note lost its explicit source owner.");
            }
            if(original->parts.empty())
            {
                candidate.parts=std::move(partition);
                if(candidate.materialSourceAnalysisPending)candidate.muted=candidate.materialSourceResumeMuted;
                candidate.materialSourceFingerprint.clear();candidate.materialSourceAnalysisPending=false;
                candidate.nativeSourcePitch.reset();candidate.nativeSourcePitchComplete=false;candidate.nativeSourcePitchPending=false;candidate.nativeTrimClock.clear();
            }
            else
            {
                const auto at=std::find_if(candidate.parts.begin(),candidate.parts.end(),[&](const auto& p){return p.id==owner->id;});
                const auto index=static_cast<std::size_t>(at-candidate.parts.begin());candidate.parts.erase(at);
                candidate.parts.insert(candidate.parts.begin()+static_cast<std::ptrdiff_t>(index),partition.begin(),partition.end());
            }
            candidate.nativeAudioLinked=false;
            newSelected=std::find_if(candidate.notes.begin(),candidate.notes.end(),[&](const auto& n){return n.id==noteId;});
            newSelected->sourceMidiCenter=-1;newSelected->sourcePitchMeasured=false;newSelected->nativeUnpitched=row.nativeUnpitched;
            newSelected->label=display;newSelected->materialBoundAlias=alias;newSelected->materialAliasFollowsPrimary=alias==row.name;
            newSelected->materialLabelFollowsAlias=followLabel;newSelected->materialReferenceUnresolved=false;
            newSelected->materialAudioId=audioId;newSelected->materialRegionId=regionId;
            newSelected->materialSourceStartSeconds=newSelected->nativeSourceStartSeconds=row.regionStartSeconds;
            newSelected->materialSourceEndSeconds=newSelected->nativeSourceEndSeconds=row.regionEndSeconds;
            newSelected->materialAdditionalAliases=row.additionalAliases;newSelected->materialConnectedNextRegionId=row.connectedNextRegionId;
            newSelected->pronunciationKind=row.pronunciationKind;newSelected->simplifiedConsonant=row.simplifiedConsonant;newSelected->vowelSplitsExplicit=row.vowelSplitsExplicit;newSelected->nativeRole=row.role;
            newSelected->nativePronunciationEdges=row.nativePronunciationEdges;newSelected->nativeTransition=row.nativeTransition;
            newSelected->nativeProvenance=row.provenance;newSelected->nativeConfidence=row.confidence;
            newSelected->nativeSegments=SampleSettings::nativeSegmentsFor(row);
            if(preserveLabel&&authored)
            {
                // Keeping authored handles is not enough when a shared natural
                // spline loses neighbouring tangent context after repartition.
                // Prove its effective cubic geometry unchanged, or reject before
                // the live transaction. No grouping/audio semantics are changed.
                TrackData projected;projected.trackType=TrackType::hachi;projected.compose=true;projected.clips={candidate};
                const auto afterLines=sharedPitchLines(projected);
                const auto lineFor=[&](const NoteData& n,const SharedPitchLines& pool)
                {if(const auto* m=pool.memberFor(n.id))return *m->line;SharedPitchLine l;auto p=ownPitchPoints(n);for(auto& v:p)v.timeSeconds+=original->startSeconds+n.startSeconds;l.pieces.push_back({-std::numeric_limits<double>::infinity(),std::move(p)});return l;};
                const auto pieceAt=[](const SharedPitchLine& l,double t)->const std::vector<PitchCurveEditPoint>&
                {auto i=l.pieces.begin();for(auto next=std::next(i);next!=l.pieces.end()&&next->from<=t;++next)i=next;return i->points;};
                // Compare the HEARD curve of THIS note, not the piece of the line
                // it currently belongs to. With one line per track both sides
                // would otherwise resolve to the same line and the guard could
                // never fire. Sampling the note's own absolute span keeps the
                // original protection intact under any grouping.
                const auto noteCurve=[&](const NoteData& n,const SharedPitchLines& pool,double from,double to,
                                         std::vector<double>& sampleTimes)
                {
                    sampleTimes.clear();
                    const auto* member=pool.memberFor(n.id);
                    std::vector<double> cuts;
                    if(member&&member->line){cuts=member->line->cornersBetween(from,to);}
                    else {const auto p=ownPitchPoints(n);for(const auto& v:p){const auto t=original->startSeconds+n.startSeconds+v.timeSeconds;if(t>=from&&t<=to)cuts.push_back(t);}}
                    cuts.push_back(from);cuts.push_back(to);
                    std::sort(cuts.begin(),cuts.end());
                    cuts.erase(std::unique(cuts.begin(),cuts.end(),[](double a,double b){return std::abs(a-b)<1.e-9;}),cuts.end());
                    for(std::size_t i=1;i<cuts.size();++i)if(cuts[i]-cuts[i-1]>1.e-9)
                        for(const auto u:{.0,.25,.5,.75})sampleTimes.push_back(cuts[i-1]+(cuts[i]-cuts[i-1])*u);
                    sampleTimes.push_back(to);
                    return member!=nullptr;
                };
                const auto naturalAt=[](const std::vector<PitchCurveEditPoint>& p,double t)
                {const auto i=std::upper_bound(p.begin(),p.end(),t,[](double x,const auto& v){return x<v.timeSeconds;});return i!=p.begin()&&i!=p.end()&&i->shape==PitchCurveShape::natural;};
                const auto cubic=[&](const std::vector<PitchCurveEditPoint>& p,double from,double to,std::vector<double>& geometry)
                {
                    std::vector<PitchCurveEditPoint> crop;if(!sliceNativePitchCurve(p,from,to,crop))return false;
                    // The caller split at every actual corner. Ignore only the
                    // zero-duration directed limits at the two crop boundaries.
                    const PitchCurveEditPoint* a=nullptr;const PitchCurveEditPoint* b=nullptr;
                    for(std::size_t i=1;i<crop.size();++i)if(crop[i].timeSeconds>crop[i-1].timeSeconds)
                    {if(a)return false;a=&crop[i-1];b=&crop[i];}
                    if(!a||!b)return false;double x1=1./3,x2=2./3,y1=1./3,y2=2./3;
                    switch(b->shape)
                    {
                        case PitchCurveShape::smooth:y1=0;y2=1;break;
                        case PitchCurveShape::easeIn:y1=0;y2=1./3;break;
                        case PitchCurveShape::easeOut:y1=2./3;y2=1;break;
                        case PitchCurveShape::customBezier:x1=b->bezierX1;x2=b->bezierX2;y1=b->bezierY1;y2=b->bezierY2;break;
                        case PitchCurveShape::natural:return false; // slicer must have encoded this cubic
                        default:break;
                    }
                    const auto dx=b->timeSeconds-a->timeSeconds;const auto dy=double(b->targetMidi)-a->targetMidi;
                    geometry={a->timeSeconds,a->targetMidi,a->timeSeconds+x1*dx,a->targetMidi+y1*dy,a->timeSeconds+x2*dx,a->targetMidi+y2*dy,b->timeSeconds,b->targetMidi};return true;
                };
                for(const auto& old:original->notes)if(affected(old))
                {
                    const auto now=std::find_if(candidate.notes.begin(),candidate.notes.end(),[&](const auto& n){return n.id==old.id;});
                    if(now==candidate.notes.end())continue;
                    const auto from=original->startSeconds+old.startSeconds,to=from+old.durationSeconds;
                    std::vector<double> sampleTimes;noteCurve(old,lines,from,to,sampleTimes);
                    const auto naturalGuardTrace=juce::SystemStats::getEnvironmentVariable("HACHI_NATURAL_GUARD_TRACE",{});
                    double worst=0.;
                    for(const auto t:sampleTimes)
                    {
                        const auto before=lineFor(old,lines),after=lineFor(*now,afterLines);
                        const auto& a=pieceAt(before,t);const auto& b=pieceAt(after,t);
                        if(!naturalAt(a,t)&&!naturalAt(b,t))continue;
                        const auto delta=std::abs(before.midiAt(t)-after.midiAt(t));
                        worst=std::max(worst,double(delta));
                        // Evaluate both lines at the same instant: the heard curve
                        // must be identical for THIS note's span.
                        if(delta>1.e-4)
                            return reject("Source replacement would change shared natural pitch context; separate or explicitly resolve that pitch layout first. No source was changed.");
                    }
                    if(naturalGuardTrace.isNotEmpty())
                        juce::File(naturalGuardTrace).appendText("natural-guard note="+old.id+" samples="
                            +juce::String(static_cast<int>(sampleTimes.size()))+" worstMidiDelta="+juce::String(worst,9)+"\n");
                }
            }
            report.changed=true;report.pendingAnalysis=true;report.sourcePartId=selectedId;
            report.ticket={noteId,original->id,selectedId,audio,fingerprint};
            if(apply){pushUndoLocked();*original=std::move(candidate);changed=true;}
        }
    }
    if(changed)sendChangeMessage();return report;
}

#include "NativeScoreMaterialReplacement.inc"
#include "NativeAutoMaterialApply.inc"
#include "SpliceModel.inc"

// Direct recordings have no region IDs before their first save. Work only on
// the originating placement, never infer a project-wide binding by file name.
bool ProjectModel::applyWrenchRegions(const juce::String& clipId,std::uint64_t document,std::uint64_t expectedRevision,
    const juce::File& recording,const juce::String& sha,const std::vector<SampleRegionSetting>& rows,
    bool preview,juce::String& error,bool projectOnly,const WrenchPlacement* placement)
{
    const juce::ScopedLock guard(lock);error.clear();
    const auto reject=[&](juce::String message){error=message;return false;};
    if(document!=documentSerial||expectedRevision!=revision)return reject("The project changed. Reopen registration before saving.");
    if(rows.empty()||sha.isEmpty()||!recording.existsAsFile()||juce::SHA256(recording).toHexString()!=sha)
        return reject("Missing regions or changed recording. No placement updated.");
    constexpr double eps=1.e-6;
    const auto noteFor=[&](const SampleRegionSetting& row)->juce::String{
        if(!placement)return {};
        const auto found=placement->notes.find(row.materialRegionId);return found==placement->notes.end()?juce::String{}:found->second;
    };
    const auto untouched=[&](const SampleRegionSetting& row){
        if(noteFor(row).isEmpty())return false;
        const auto old=std::find_if(placement->baseline.begin(),placement->baseline.end(),[&](const auto& r){return r.materialRegionId==row.materialRegionId;});
        return old!=placement->baseline.end()&&old->name==row.name&&old->regionStartSeconds==row.regionStartSeconds&&old->regionEndSeconds==row.regionEndSeconds
            &&old->alignmentSeconds==row.alignmentSeconds&&old->fixedDurationSeconds==row.fixedDurationSeconds&&old->overlapSeconds==row.overlapSeconds;
    };
    for(auto& track:project.tracks)for(auto& clip:track.clips)if(clip.id==clipId)
    {
        if(!trackShowsAllNativeRegions(track)||track.referenceOnly||track.scoreReferenceOnly||!clip.parts.empty()
            ||clip.nativeAudioLinked||clip.mld5OriginalAnalysis||!clip.sourceFile.existsAsFile()
            ||(clip.sourceFile!=recording&&juce::SHA256(clip.sourceFile).toHexString()!=sha))return reject("The recording or placement changed.");
        const auto clock=nativeClipClock(clip);
        if(clock.size()<2)return reject("Missing recording clock");
        const auto local=[&](double sec){return nativeTargetTimeAt(clock,sec-clip.sourceOffsetSeconds);};
        auto next=clip;
        if(!projectOnly){next.sourceFile=recording;next.followsWrenchRegions=true;}
        if(next.sourceTimeMap.empty())next.sourceTimeMap=clock;
        std::vector<const SampleRegionSetting*> ordered;
        for(const auto& row:rows)
        {
            if(row.materialAudioId!=rows.front().materialAudioId||row.materialAudioId.isEmpty()||row.materialRegionId.isEmpty())return reject("Invalid registration identity");
            if(row.regionEndSeconds<=clip.sourceOffsetSeconds+clock.front().sourceSeconds+eps||row.regionStartSeconds>=clip.sourceOffsetSeconds+clock.back().sourceSeconds-eps)continue;
            ordered.push_back(&row);
        }
        std::stable_sort(ordered.begin(),ordered.end(),[](auto a,auto b){return a->regionStartSeconds<b->regionStartSeconds;});
        if(ordered.empty())return reject("No pronunciation inside this recording");
        for(size_t i=1;i<ordered.size();++i)if(ordered[i]->regionStartSeconds<ordered[i-1]->regionEndSeconds-eps&&!(untouched(*ordered[i])&&untouched(*ordered[i-1])))
            return reject("Overlapping alternatives cannot replace one piano-roll line");
        std::vector<juce::String> used;std::vector<NoteData> notes;
        for(const auto& n:clip.notes)
        {
            if(n.materialLocalOverride||n.nativeScoreMaterialAligned||(n.materialAudioId.isNotEmpty()&&n.materialAudioId!=rows.front().materialAudioId))
                return reject("This placement contains another registration or a local override");
            // An unpitched piece shown as a row is handled with the rows.
            const bool shown=placement&&std::any_of(placement->notes.begin(),placement->notes.end(),[&](const auto& known){return known.second==n.id;});
            if((n.nativeUnpitched||n.pronunciationKind!=PronunciationKind::normal)&&!shown)notes.push_back(n);
        }
        for(const auto* row:ordered)
        {
            const double a=local(row->regionStartSeconds),b=local(row->regionEndSeconds);
            if(!std::isfinite(a)||!std::isfinite(b)||b-a<.001-eps)return reject("Invalid registration time range");
            const NoteData* owner=nullptr;double best=eps;
            if(const auto id=noteFor(*row);id.isNotEmpty())
            {
                const auto known=std::find_if(clip.notes.begin(),clip.notes.end(),[&](const auto& n){return n.id==id;});
                if(known==clip.notes.end())return reject("The project notes changed. Reopen the wrench.");
                if(untouched(*row)&&projectOnly){used.push_back(id);notes.push_back(*known);continue;}
                owner=&*known;
            }
            if(!owner)for(const auto& n:clip.notes)
            {
                if(n.nativeUnpitched||n.pronunciationKind!=PronunciationKind::normal)continue;
                if(n.materialRegionId==row->materialRegionId){owner=&n;break;}
                const auto overlap=std::min(b,n.startSeconds+n.durationSeconds)-std::max(a,n.startSeconds);
                if(overlap>best){owner=&n;best=overlap;}
            }
            NoteData n;
            if(owner)n=*owner;
            const bool repeated=owner&&std::find(used.begin(),used.end(),owner->id)!=used.end();
            if(!owner||repeated)n.id=makeId("note");
            if(placement&&repeated)
            {
                // A new piece of a shown note: it starts unlinked.
                n.connectedToPrevious=n.connectedToNext=false;
                n.originallySoftPreviousNoteId.clear();n.originallySoftNextNoteId.clear();
            }
            if(owner)used.push_back(owner->id);
            const bool resized=!owner||std::abs(a-owner->startSeconds)>eps||std::abs(b-owner->startSeconds-owner->durationSeconds)>eps;
            n.startSeconds=a;n.durationSeconds=b-a;
            if(!owner)
            {
                initialiseMaterialNote(n,*row);
                if(next.nativeSourcePitch&&!next.nativeSourcePitch->empty())
                {
                    n.contour.clear();std::vector<float> voiced;
                    for(double t=0;t<n.durationSeconds-1.e-8;t+=.005)
                    {
                        PitchPoint p;p.timeSeconds=t;n.contour.push_back(p);
                        const auto ref=nativeReferencePitchAt(next,next.sourceOffsetSeconds+nativeSourceTimeAt(clock,a+t));
                        if(ref&&ref->voiced)voiced.push_back(ref->midi);
                    }
                    PitchPoint last;last.timeSeconds=n.durationSeconds;n.contour.push_back(last);
                    if(!voiced.empty()){std::sort(voiced.begin(),voiced.end());n.midiNote=n.sourceMidiCenter=voiced[voiced.size()/2];}
                    refreshNativeTrimPitch(n,next);
                }
            }
            else if(resized)
            {
                const auto from=a-owner->startSeconds,to=b-owner->startSeconds;
                if((!placement&&(n.connectedToNext||n.connectedToPrevious))||n.nativeTransition||n.wcsKernel||!n.wcsTone.lanes.empty()||n.nativeEnvelope.mode!=0||!n.utauFlagCurves.empty()
                    ||std::any_of(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& g){return std::find(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),owner->id)!=g.orderedNoteIds.end();}))
                    return reject("Cannot safely repartition a linked or automated note");
                if(placement&&std::any_of(project.nativeConnections.begin(),project.nativeConnections.end(),[&](const auto& edge){return edge.leftNoteId==owner->id||edge.rightNoteId==owner->id;}))
                    return reject("Cannot safely repartition a linked or automated note");
                n.contour=sliceMaterialContour(*owner,from,to,false);
                if(!owner->pitchControlPoints.empty())
                {
                    // Growing past the authored curve holds its end value.
                    const auto a0=placement?std::max(0.,from):from,b0=placement?std::min(owner->durationSeconds,to):to;
                    if(!sliceNativePitchCurve(owner->pitchControlPoints,a0,b0,n.pitchControlPoints))return reject("Cannot preserve the edited pitch curve");
                    if(a0!=from)for(auto& p:n.pitchControlPoints)p.timeSeconds+=a0-from;
                }
                if(!owner->amplitudeEnvelope.empty())n.amplitudeEnvelope=sliceNativeSharedEnvelope(owner->amplitudeEnvelope,from,to);
                n.vibratoReferenceDurationSeconds=owner->vibratoReferenceDurationSeconds>0?owner->vibratoReferenceDurationSeconds:owner->durationSeconds;
                n.vibratoTimeOffsetSeconds=owner->vibratoTimeOffsetSeconds+from;
                n.sibilantMarkers.clear();for(auto t:owner->sibilantMarkers)if(t>=from&&t<=to)n.sibilantMarkers.push_back(t-from);
                if((from< -eps||to>owner->durationSeconds+eps)&&next.nativeSourcePitch)
                {
                    for(double t=0;t<n.durationSeconds;t+=.005)if(t+from<0||t+from>owner->durationSeconds){PitchPoint p;p.timeSeconds=t;n.contour.push_back(p);}
                    std::stable_sort(n.contour.begin(),n.contour.end(),[](const auto& x,const auto& y){return x.timeSeconds<y.timeSeconds;});refreshNativeTrimPitch(n,next);
                }
            }
            if(!owner||owner->materialAudioId.isEmpty()||repeated){n.materialAliasFollowsPrimary=true;n.materialLabelFollowsAlias=true;}
            applyMaterialAnnotationSnapshot(n,*row,true,SampleSettings::nativeSegmentsFor(*row));
            n.utauPreutteranceOverrideEnabled=true;n.utauPreutteranceSeconds=row->alignmentSeconds-row->regionStartSeconds;
            n.utauOverlapOverrideEnabled=std::abs(row->overlapSeconds)>1.e-9;n.utauOverlapSeconds=row->overlapSeconds;
            n.consonantSeconds=std::clamp(local(row->regionStartSeconds+row->fixedDurationSeconds)-a,0.,b-a);
            if(projectOnly)
            {
                // Project-only regions carry timing and labels, not imaginary
                // material references. Reopen from the saved note snapshot.
                n.materialAudioId.clear();n.materialRegionId.clear();n.materialConnectedNextRegionId.clear();
                n.materialBoundAlias.clear();n.materialSourceStartSeconds=n.materialSourceEndSeconds=-1.;
                n.nativeProvenance="project-wrench";
                if(owner&&owner->nativeUnpitched){n.label=owner->label;n.nativeRole=owner->nativeRole;n.nativeProvenance=owner->nativeProvenance;n.utauPreutteranceOverrideEnabled=owner->utauPreutteranceOverrideEnabled;}
            }
            notes.push_back(std::move(n));
        }
        for(const auto& n:clip.notes)if(!n.nativeUnpitched&&n.pronunciationKind==PronunciationKind::normal&&std::find(used.begin(),used.end(),n.id)==used.end())
        {
            if(placement&&std::none_of(placement->notes.begin(),placement->notes.end(),[&](const auto& known){return known.second==n.id;}))
            {notes.push_back(n);continue;}
            if(n.pitchUserAuthored||!n.pitchControlPoints.empty()||!n.amplitudeEnvelope.empty()||n.vibratoEnabled||n.connectedToNext||n.connectedToPrevious
                ||(n.sourcePitchMeasured&&!nativePitchIsUnedited(n))||n.wcsKernel||!n.wcsTone.lanes.empty()||n.nativeEnvelope.mode!=0||n.robustPitchCurve
                ||n.gain!=1.f||n.tension!=0.f||n.breath!=0.f||n.formantSemitones!=0.f||n.materialLocalOverride
                ||std::any_of(project.nativeConnections.begin(),project.nativeConnections.end(),[&](const auto& edge){return edge.leftNoteId==n.id||edge.rightNoteId==n.id;})
                ||std::any_of(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& g){return std::find(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),n.id)!=g.orderedNoteIds.end();}))
                return reject("Merging or deleting this note would discard tuning or connections");
        }
        std::stable_sort(notes.begin(),notes.end(),[](const auto& a,const auto& b){return a.startSeconds<b.startSeconds;});
        if(placement)for(auto& n:notes)
        {
            // Soft links survive only while both notes still meet.
            const auto meets=[&](const juce::String& id,bool after){return std::any_of(notes.begin(),notes.end(),[&](const auto& o){
                return o.id==id&&std::abs(after?o.startSeconds-n.startSeconds-n.durationSeconds:n.startSeconds-o.startSeconds-o.durationSeconds)<1.e-5;});};
            if(n.connectedToNext&&n.originallySoftNextNoteId.isNotEmpty()&&!meets(n.originallySoftNextNoteId,true))n.connectedToNext=false;
            if(n.connectedToPrevious&&n.originallySoftPreviousNoteId.isNotEmpty()&&!meets(n.originallySoftPreviousNoteId,false))n.connectedToPrevious=false;
        }
        next.notes=std::move(notes);
        for(auto& n:next.notes)if(!n.nativeUnpitched&&n.utauPreutteranceOverrideEnabled){
            const auto old=std::find_if(clip.notes.begin(),clip.notes.end(),[&](const auto& other){return n.id==other.id;});
            if(old==clip.notes.end()||old->nativeUnpitched||old->nativeScoreMaterialAligned)continue;
            const auto oldP=nativeNotePreutteranceTarget(*old,clip);
            if(oldP<=old->startSeconds+1.e-7&&!old->utauPreutteranceOverrideEnabled)continue;
            if(std::abs(old->startSeconds-n.startSeconds)>1.e-7&&oldP<=old->startSeconds+1.e-7)continue;
            const auto anchor=oldP;
            if(anchor>=old->startSeconds+old->durationSeconds-1.e-7)continue;
            if(!pinNativeBeat(next,n,clip.startSeconds+anchor,error))return false;
        }
        if(!preview){pushUndoLocked();clip=std::move(next);sendChangeMessage();}
        return true;
    }
    return reject("Original recording placement is no longer available");
}

bool ProjectModel::applyWrenchRegions(const std::vector<juce::String>& clipIds,std::uint64_t document,std::uint64_t expectedRevision,
    const juce::File& recording,const juce::String& sha,const std::vector<SampleRegionSetting>& rows,
    bool preview,juce::String& error,bool projectOnly,const WrenchPlacement* placement)
{
    if(clipIds.size()==1)return applyWrenchRegions(clipIds.front(),document,expectedRevision,recording,sha,rows,preview,error,projectOnly,placement);
    {
        const juce::ScopedLock guard(lock);error.clear();
        if(clipIds.empty()||document!=documentSerial||expectedRevision!=revision){error="The project changed. Reopen registration before saving.";return false;}
        ProjectModel draft;draft.project=project;draft.suppressNestedUndo=true;
        for(const auto& id:clipIds)
        {
            const ClipData* clip=nullptr;for(const auto& t:draft.project.tracks)for(const auto& c:t.clips)if(c.id==id)clip=&c;
            if(!clip){error="Original recording placement is no longer available";return false;}
            const auto clock=nativeClipClock(*clip);if(clock.size()<2){error="Missing recording clock";return false;}
            const auto from=clip->sourceOffsetSeconds+clock.front().sourceSeconds,to=clip->sourceOffsetSeconds+clock.back().sourceSeconds;
            // Each row belongs to the clip which holds most of it.
            std::vector<SampleRegionSetting> own;
            for(const auto& row:rows)
            {
                const auto known=placement?placement->notes.find(row.materialRegionId):std::map<juce::String,juce::String>::const_iterator{};
                if(placement&&known!=placement->notes.end())
                {if(std::any_of(clip->notes.begin(),clip->notes.end(),[&](const auto& n){return n.id==known->second;}))own.push_back(row);continue;}
                if(std::min(to,row.regionEndSeconds)-std::max(from,row.regionStartSeconds)>.5*(row.regionEndSeconds-row.regionStartSeconds))own.push_back(row);
            }
            if(own.empty())continue;
            WrenchPlacement part;
            if(placement){part.baseline=placement->baseline;for(const auto& [row,note]:placement->notes)
                if(std::any_of(clip->notes.begin(),clip->notes.end(),[&](const auto& n){return n.id==note;}))part.notes.emplace(row,note);}
            if(!draft.applyWrenchRegions(id,draft.documentSerial,draft.revision,recording,sha,own,false,error,projectOnly,placement?&part:nullptr))return false;
        }
        if(preview)return true;
        pushUndoLocked();project=std::move(draft.project);
    }
    sendChangeMessage();return true;
}

bool ProjectModel::editWrenchPieces(const std::vector<juce::String>& clipIds,std::uint64_t document,std::uint64_t expectedRevision,
    const juce::File& recording,const juce::String& sha,const std::vector<SampleRegionSetting>& rows,
    const WrenchPlacement& placement,juce::String& error)
{
    {
        const juce::ScopedLock guard(lock);error.clear();
        const auto reject=[&](const char* why){error=why;return false;};
        if(document!=documentSerial||expectedRevision!=revision)return reject("The project changed. Reopen registration before saving.");
        ProjectModel draft;draft.project=project;draft.suppressNestedUndo=true;
        const auto find=[&](const juce::String& id)->std::pair<ClipData*,NoteData*>{
            for(auto& t:draft.project.tracks)for(auto& c:t.clips)if(std::find(clipIds.begin(),clipIds.end(),c.id)!=clipIds.end())
                for(auto& n:c.notes)if(n.id==id)return {&c,&n};
            return {};
        };
        const auto rowIn=[](const auto& list,const juce::String& id)->const SampleRegionSetting*{for(const auto& r:list)if(r.materialRegionId==id)return &r;return nullptr;};
        struct Edge{juce::String note,row;bool left;double from,to;};
        std::vector<Edge> edges;auto adjusted=placement;std::vector<juce::String> removed;bool grows=false;
        constexpr double eps=1.e-6;
        for(const auto& [rowId,noteId]:placement.notes)
        {
            const auto* old=rowIn(placement.baseline,rowId);const auto* now=rowIn(rows,rowId);const auto [clip,note]=find(noteId);
            if(!old||!note)return reject("The project notes changed. Reopen the wrench.");
            if(!now){removed.push_back(noteId);continue;}
            // Only an edge which is also the edge of its clip needs a crop.
            const bool only=clip->notes.size()==1;
            if(only&&std::abs(now->regionStartSeconds-old->regionStartSeconds)>eps){edges.push_back({noteId,rowId,true,old->regionStartSeconds,now->regionStartSeconds});grows|=now->regionStartSeconds<old->regionStartSeconds;}
            if(only&&std::abs(now->regionEndSeconds-old->regionEndSeconds)>eps){edges.push_back({noteId,rowId,false,old->regionEndSeconds,now->regionEndSeconds});grows|=now->regionEndSeconds>old->regionEndSeconds;}
        }
        if(!removed.empty())
        {
            for(const auto& id:removed)
            {
                const auto [clip,n]=find(id);juce::ignoreUnused(clip);
                if(grows&&(n->pitchUserAuthored||!n->pitchControlPoints.empty()||!n->amplitudeEnvelope.empty()||n->vibratoEnabled||n->wcsKernel||!n->wcsTone.lanes.empty()
                    ||n->nativeEnvelope.mode!=0||n->robustPitchCurve||n->gain!=1.f||n->tension!=0.f||n->breath!=0.f||n->formantSemitones!=0.f
                    ||std::any_of(project.nativeConnections.begin(),project.nativeConnections.end(),[&](const auto& edge){return edge.leftNoteId==n->id||edge.rightNoteId==n->id;})
                    ||std::any_of(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[&](const auto& g){return std::find(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),n->id)!=g.orderedNoteIds.end();})))
                    return reject("Merging or deleting this note would discard tuning or connections");
                // Keep the remaining pieces of the cut in one chain.
                const auto before=n->originallySoftPreviousNoteId,after=n->originallySoftNextNoteId;
                if(auto* left=find(before).second)left->originallySoftNextNoteId=after;
                if(auto* right=find(after).second)right->originallySoftPreviousNoteId=before;
            }
            draft.removeNotes(removed);
            for(const auto& id:removed)for(auto it=adjusted.notes.begin();it!=adjusted.notes.end();)it=it->second==id?adjusted.notes.erase(it):std::next(it);
        }
        // Make room before taking it.
        const auto growth=[](const Edge& e){return e.left?e.from-e.to:e.to-e.from;};
        std::stable_sort(edges.begin(),edges.end(),[&](const auto& a,const auto& b){return growth(a)<growth(b);});
        for(const auto& e:edges)
        {
            const auto [clip,note]=find(e.note);if(!note)return reject("The project notes changed. Reopen the wrench.");
            const auto clock=nativeClipClock(*clip);if(clock.size()<2)return reject("Missing recording clock");
            const auto& p=e.left?clock[0]:clock[clock.size()-2];const auto& q=e.left?clock[1]:clock.back();
            const auto slope=(q.targetSeconds-p.targetSeconds)/std::max(1.e-9,q.sourceSeconds-p.sourceSeconds);
            if(!draft.trimNativeNoteEdge(e.note,(e.to-e.from)*slope,e.left))return reject("registration.edgeBlocked");
            const auto [owner,moved]=find(e.note);if(!moved)return reject("registration.edgeBlocked");
            const auto after=nativeClipClock(*owner);
            const auto reached=owner->sourceOffsetSeconds+nativeSourceTimeAt(after,moved->startSeconds+(e.left?0.:moved->durationSeconds));
            if(std::abs(reached-e.to)>.002)return reject("registration.edgeBlocked");
            for(auto& row:adjusted.baseline)if(row.materialRegionId==e.row)(e.left?row.regionStartSeconds:row.regionEndSeconds)=e.to;
        }
        // A crop moves only the edge: the onset mark follows the new start.
        for(auto& row:adjusted.baseline)if(const auto* now=rowIn(rows,row.materialRegionId);now&&std::any_of(edges.begin(),edges.end(),[&](const auto& e){return e.row==row.materialRegionId;}))
        {row.alignmentSeconds=now->alignmentSeconds;row.fixedDurationSeconds=now->fixedDurationSeconds;}
        const bool more=std::any_of(rows.begin(),rows.end(),[&](const auto& row){const auto* old=rowIn(adjusted.baseline,row.materialRegionId);
            return !old||old->name!=row.name||old->regionStartSeconds!=row.regionStartSeconds||old->regionEndSeconds!=row.regionEndSeconds
                ||old->alignmentSeconds!=row.alignmentSeconds||old->fixedDurationSeconds!=row.fixedDurationSeconds||old->overlapSeconds!=row.overlapSeconds;});
        if(more)
        {
            std::vector<juce::String> left;for(const auto& t:draft.project.tracks)for(const auto& c:t.clips)if(std::find(clipIds.begin(),clipIds.end(),c.id)!=clipIds.end())left.push_back(c.id);
            if(left.empty()||!draft.applyWrenchRegions(left,draft.documentSerial,draft.revision,recording,sha,rows,false,error,true,&adjusted))return false;
        }
        pushUndoLocked();project=std::move(draft.project);
    }
    sendChangeMessage();return true;
}

ProjectModel::MaterialUpdateReport ProjectModel::applySourceSettingsWithReport(
    const juce::File& source, const std::vector<SampleRegionSetting>& rows, bool apply,
    const juce::String& audioVariantScope)
{
    MaterialUpdateReport report;
    constexpr double edgeTolerance = 1.0e-5; // seconds; legacy matching only
    constexpr double epsilon = 1.0e-8;
    const auto near = [](double a, double b) { return std::abs(a - b) <= epsilon; };
    const auto reject = [&](const juce::String& reason)
    {
        report.rejected = true;
        report.updatedNotes = report.boundLegacyNotes = 0;
        report.diagnostics.add(reason);
    };
    if (source == juce::File{})
    { reject("Material updates require an owning source audio file."); return report; }
    // Duplicate composite IDs are malformed, not a reason to choose the first.
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const auto& row = rows[i];
        if(audioVariantScope.isNotEmpty()&&row.materialAudioId!=audioVariantScope)
        {reject("Scoped source publication contains a foreign or missing annotation audio ID.");return report;}
        if (!std::isfinite(row.regionStartSeconds) || !std::isfinite(row.regionEndSeconds)
            || row.regionStartSeconds < 0 || row.regionEndSeconds <= row.regionStartSeconds
            || !std::isfinite(row.confidence))
        { reject("Invalid material source interval."); return report; }
        for (std::size_t j = 0; j < i; ++j)
            if (row.materialAudioId.isNotEmpty() && row.materialRegionId.isNotEmpty()
                && row.materialAudioId == rows[j].materialAudioId
                && row.materialRegionId == rows[j].materialRegionId)
            { reject("Duplicate material audio/region identity."); return report; }
    }
    const auto segmentsEqual = [](const auto& a, const auto& b)
    {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i)
        {
            const auto& x = a[i]; const auto& y = b[i];
            if (x.id != y.id || x.alias != y.alias || x.role != y.role
                || x.sourceStartSeconds != y.sourceStartSeconds || x.sourceEndSeconds != y.sourceEndSeconds
                || x.provenance != y.provenance || x.confidence != y.confidence
                || x.alignmentSeconds != y.alignmentSeconds || x.overlapSeconds != y.overlapSeconds
                || x.stretchable != y.stretchable || x.stretchWeight != y.stretchWeight) return false;
        }
        return true;
    };
    bool changed = false;
    {
        const juce::ScopedLock guard(lock);
        struct Plan { ClipData* destination; ClipData replacement; };
        std::vector<Plan> plans;
        auto candidateConnections = project.nativeConnections;
        bool topologyGraphChanged = false;
        std::vector<TrackData*> topologyTracks;
        double mediaDuration = -1.0;
        juce::String observedSourceFingerprint;
        // Work on only touched clips, not an additional full-project snapshot.
        for (auto& track : project.tracks) for (auto& original : track.clips)
        {
            if (track.accompaniment) continue;
            if(audioVariantScope.isNotEmpty()&&!trackShowsAllNativeRegions(track))continue;
            bool relevant = original.parts.empty() ? original.sourceFile == source
                : std::any_of(original.parts.begin(), original.parts.end(),
                    [&](const auto& part) { return part.sourceFile == source; });
            if (!relevant) continue;
            if(audioVariantScope.isNotEmpty()&&std::none_of(original.notes.begin(),original.notes.end(),[&](const auto& note)
                {return note.materialAudioId==audioVariantScope&&(original.parts.empty()||std::any_of(original.parts.begin(),original.parts.end(),[&](const auto& part){return part.id==note.clipPartId&&part.sourceFile==source;}));}))continue;
            auto candidate = original;
            bool clipChanged = false;
            const auto updateOwner = [&](ClipData& owner, double noteOffset,
                                          const juce::String& partId) -> bool
            {
                struct Binding { NoteData* note; const SampleRegionSetting* row; double start, end; bool edgesChanged, intact; };
                std::vector<Binding> bindings;
                auto clockOwner = owner;
                if (!candidate.parts.empty())
                {
                    clockOwner.notes.clear();
                    for (auto note : candidate.notes) if (note.clipPartId == partId)
                    { note.startSeconds -= noteOffset; clockOwner.notes.push_back(std::move(note)); }
                }
                const auto clock = nativeClipClock(clockOwner);
                const bool mixedVariantOwner=audioVariantScope.isNotEmpty()&&std::any_of(candidate.notes.begin(),candidate.notes.end(),[&](const auto& note)
                    {return (candidate.parts.empty()||note.clipPartId==partId)&&note.materialAudioId!=audioVariantScope;});
                // Detect new-identity topology before ordinary boundary retargeting
                // and before local-override skipping. It needs an exact partition of
                // the OLD target/source coverage, not a stretch onto the retained ID.
                struct Topology { std::size_t index; std::vector<const SampleRegionSetting*> chain; };
                std::vector<Topology> topology;
                const auto placed = [&](const SampleRegionSetting& row)
                {
                    return std::any_of(candidate.notes.begin(),candidate.notes.end(),[&](const auto& n)
                    { return (candidate.parts.empty()||n.clipPartId==partId)
                        &&n.materialAudioId==row.materialAudioId&&n.materialRegionId==row.materialRegionId; });
                };
                const auto topologyFailure = [&](const juce::String& detail)
                { reject("Unsupported material topology: " + detail + ". Publication cancelled; original coverage and musical edits retained."); return false; };
                for(std::size_t ni=0;ni<candidate.notes.size();++ni)
                {
                    const auto& note=candidate.notes[ni];
                    if(!candidate.parts.empty()&&note.clipPartId!=partId)continue;
                    if(audioVariantScope.isNotEmpty()&&note.materialAudioId!=audioVariantScope)continue;
                    if(note.materialAudioId.isEmpty()||note.materialRegionId.isEmpty())continue;
                    auto retained=std::find_if(rows.begin(),rows.end(),[&](const auto& r)
                    {return r.materialAudioId==note.materialAudioId&&r.materialRegionId==note.materialRegionId;});
                    if(retained==rows.end())continue; // deleted/merged IDs retain unresolved snapshots
                    const auto first=note.materialSourceStartSeconds>=0?note.materialSourceStartSeconds:note.nativeSourceStartSeconds;
                    const auto last=note.materialSourceEndSeconds>=0?note.materialSourceEndSeconds:note.nativeSourceEndSeconds;
                    if(first<0||last<=first)continue;
                    if(retained->regionStartSeconds<=first+epsilon&&retained->regionEndSeconds>=last-epsilon)continue;
                    const bool newCoverage=std::any_of(rows.begin(),rows.end(),[&](const auto& r)
                    {
                        const auto a=std::max(first,r.regionStartSeconds),b=std::min(last,r.regionEndSeconds);
                        return r.materialAudioId==note.materialAudioId&&r.materialRegionId!=note.materialRegionId
                            &&b>a+epsilon&&(a<retained->regionStartSeconds-epsilon||b>retained->regionEndSeconds+epsilon)&&!placed(r);
                    });
                    if(!newCoverage)continue;
                    if(mixedVariantOwner)return topologyFailure("scoped topology cannot retime a source owner shared with foreign or unbound notes");
                    if(!candidate.parts.empty()||candidate.nativeAudioLinked||!trackShowsAllNativeRegions(track))
                        return topologyFailure("only an intact single-source native owner can be partitioned");
                    if(note.materialLocalOverride)return topologyFailure("local material override at "+note.id);
                    if(!near(retained->regionStartSeconds,first))return topologyFailure("retained ID must be the first chain member");
                    if(!near(owner.sourceOffsetSeconds+nativeSourceTimeAt(clock,note.startSeconds),first)
                        ||!near(owner.sourceOffsetSeconds+nativeSourceTimeAt(clock,note.startSeconds+note.durationSeconds),last))
                        return topologyFailure("cropped or independently retimed pronunciation "+note.id);
                    Topology expansion{ni,{&*retained}};
                    while(expansion.chain.back()->regionEndSeconds<last-epsilon)
                    {
                        const auto* previous=expansion.chain.back();
                        auto next=std::find_if(rows.begin(),rows.end(),[&](const auto& r)
                        {return r.materialAudioId==note.materialAudioId&&r.materialRegionId==previous->connectedNextRegionId;});
                        if(next==rows.end()||next->materialRegionId.isEmpty()||placed(*next)
                            ||!near(next->regionStartSeconds,previous->regionEndSeconds)||next->regionEndSeconds>last+epsilon
                            ||std::find(expansion.chain.begin(),expansion.chain.end(),&*next)!=expansion.chain.end())
                            return topologyFailure("new IDs must form an explicit contiguous chain filling the previous source interval");
                        expansion.chain.push_back(&*next);
                    }
                    if(expansion.chain.size()<2||!near(expansion.chain.back()->regionEndSeconds,last))
                        return topologyFailure("chain does not preserve the complete previous source interval");
                    for(const auto& r:rows)
                        if(r.materialAudioId==note.materialAudioId&&r.regionStartSeconds<last-epsilon&&r.regionEndSeconds>first+epsilon
                            &&!placed(r)&&std::find(expansion.chain.begin(),expansion.chain.end(),&r)==expansion.chain.end())
                            return topologyFailure("ambiguous overlapping new pronunciation IDs");
                    topology.push_back(std::move(expansion));
                }
                if(!topology.empty())
                {
                    if(clock.size()<2)return topologyFailure("missing source clock");
                    for(std::size_t i=1;i<clock.size();++i)
                        if(clock[i].targetSeconds<=clock[i-1].targetSeconds+epsilon||clock[i].sourceSeconds<=clock[i-1].sourceSeconds+epsilon)
                            return topologyFailure("non-monotonic source clock");
                    for(std::size_t i=0;i<owner.sourceTimeMap.size();++i)
                    {
                        const auto& p=owner.sourceTimeMap[i];
                        if(!std::isfinite(p.targetSeconds)||!std::isfinite(p.sourceSeconds)
                            ||p.targetSeconds<owner.audioStartSeconds-epsilon||p.targetSeconds>owner.audioStartSeconds+owner.audioLength()+epsilon
                            ||p.sourceSeconds<0||p.sourceSeconds>owner.sourceDurationSeconds+epsilon
                            ||(i&&(p.targetSeconds<=owner.sourceTimeMap[i-1].targetSeconds+epsilon||p.sourceSeconds<=owner.sourceTimeMap[i-1].sourceSeconds+epsilon)))
                            return topologyFailure("existing warp would require clamping");
                    }
                    if(mediaDuration<0)
                    {
                        juce::AudioFormatManager formats;formats.registerBasicFormats();
                        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(source));
                        if(!reader||reader->sampleRate<=0)return topologyFailure("cannot validate source media");
                        mediaDuration=reader->lengthInSamples/reader->sampleRate;
                    }
                    if(owner.sourceOffsetSeconds<0||owner.sourceOffsetSeconds+clock.back().sourceSeconds>mediaDuration+epsilon)
                        return topologyFailure("source interval outside recording");
                    std::vector<std::size_t> ordered;
                    for(std::size_t i=0;i<candidate.notes.size();++i)ordered.push_back(i);
                    std::stable_sort(ordered.begin(),ordered.end(),[&](auto a,auto b){return candidate.notes[a].startSeconds<candidate.notes[b].startSeconds;});
                    const bool automaticOwner=std::all_of(candidate.notes.begin(),candidate.notes.end(),[](const auto& n){return n.pitchControlPoints.empty();});
                    if(!automaticOwner&&std::any_of(candidate.notes.begin(),candidate.notes.end(),[](const auto& n){return n.pitchControlPoints.empty();}))
                        return topologyFailure("mixed authored and derived pitch requires a larger shared automation partition");
                    if(automaticOwner&&std::any_of(candidate.notes.begin(),candidate.notes.end(),[](const auto& n){return n.contour.size()<2;}))
                        return topologyFailure("derived pitch requires its acoustic contour before partition");
                    const bool neutralOwner=std::all_of(candidate.notes.begin(),candidate.notes.end(),nativePendingPitchIsNeutral);
                    if(!neutralOwner&&std::any_of(candidate.notes.begin(),candidate.notes.end(),nativePendingPitchIsNeutral))
                        return topologyFailure("mixed pending-neutral source and expressive members must finish acoustic analysis first");
                    double cursor=owner.audioStartSeconds;
                    for(auto index:ordered)
                    {
                        const auto& n=candidate.notes[index];
                        if(n.materialLocalOverride||n.nativeIndependentPitch||n.nativeUnpitched||n.robustPitchCurve||!near(n.startSeconds,cursor)
                            ||n.wcsKernel||!n.wcsTone.lanes.empty()||n.nativeEnvelope.mode!=0||n.utauTailFadeMode!=0||!n.utauFlagCurves.empty()
                            ||!n.diffSingerPitchOffset.empty()||!n.diffSingerPitchReference.empty()||!n.cvvcEnvelopes.empty())
                            return topologyFailure("requires contiguous voiced shared notes without local/independent/advanced automation layers");
                        cursor=n.startSeconds+n.durationSeconds;
                        const bool expanded=std::any_of(topology.begin(),topology.end(),[&](const auto& t){return t.index==index;});
                        if(!expanded)
                        {
                            auto r=std::find_if(rows.begin(),rows.end(),[&](const auto& r){return r.materialAudioId==n.materialAudioId&&r.materialRegionId==n.materialRegionId;});
                            if(r!=rows.end()&&(!near(r->regionStartSeconds,n.materialSourceStartSeconds)||!near(r->regionEndSeconds,n.materialSourceEndSeconds)))
                                return topologyFailure("simultaneous neighbor boundary changes need a separate transaction");
                        }
                    }
                    if(!near(cursor,owner.audioStartSeconds+owner.audioLength()))return topologyFailure("notes do not cover the complete audible owner");
                    // The editor shares one line across a track, including
                    // distant repetitions. Partition only this placement's
                    // handles; external handles authored ON it still fail below.
                    TrackData isolated;isolated.id=track.id;isolated.trackType=track.trackType;
                    isolated.pitchAlgorithm=track.pitchAlgorithm;isolated.nativeNsfAudio=track.nativeNsfAudio;
                    isolated.compose=track.compose;isolated.clips.push_back(original);
                    const auto lines=sharedPitchLines(isolated);
                    const auto envelopes=nativeSharedEnvelopes(isolated);
                    const auto& firstNote=candidate.notes[ordered.front()];
                    std::vector<PitchCurveEditPoint> pitch;
                    if(const auto* member=lines.memberFor(firstNote.id))
                    {
                        if(member->line->pieces.size()!=1)return topologyFailure("piecewise independent pitch authority");
                        pitch=member->line->pieces.front().points;
                    }
                    else
                    {
                        if(ordered.size()!=1)return topologyFailure("missing shared pitch authority");
                        pitch=ownPitchPoints(firstNote);for(auto& p:pitch)p.timeSeconds+=candidate.startSeconds+firstNote.startSeconds;
                    }
                    std::vector<AmplitudeEnvelopePoint> envelope;
                    if(const auto found=envelopes.find(firstNote.id);found!=envelopes.end())envelope=*found->second.points;
                    else
                    {
                        if(ordered.size()!=1)return topologyFailure("missing shared gain authority");
                        envelope=scaledAmplitudeEnvelope(firstNote.amplitudeEnvelope,firstNote.amplitudeEnvelopeBasePercent);
                        if(envelope.empty())envelope={{0,scaledEnvelopeGainDb(0,firstNote.amplitudeEnvelopeBasePercent/100.0f)},
                            {firstNote.durationSeconds,scaledEnvelopeGainDb(0,firstNote.amplitudeEnvelopeBasePercent/100.0f)}};
                        for(auto& p:envelope)p.timeSeconds+=candidate.startSeconds+firstNote.startSeconds;
                    }
                    const auto groupStart=candidate.startSeconds+owner.audioStartSeconds;
                    const auto groupEnd=groupStart+owner.audioLength();
                    if(pitch.empty()||pitch.front().timeSeconds<groupStart-epsilon||pitch.back().timeSeconds>groupEnd+epsilon
                        ||envelope.empty()||envelope.front().timeSeconds<groupStart-epsilon||envelope.back().timeSeconds>groupEnd+epsilon)
                        return topologyFailure("external support handles outside the owner require a larger shared partition");
                    // Cropping the isolated envelope would introduce new seam
                    // anchors at both ends of every repeated placement. Slice
                    // the actual audible track envelope after local validation.
                    const auto audibleEnvelopes=nativeSharedEnvelopes(track);
                    if(const auto at=audibleEnvelopes.find(firstNote.id);at!=audibleEnvelopes.end())envelope=*at->second.points;
                    std::vector<NoteData> members;
                    std::vector<std::pair<juce::String,std::vector<juce::String>>> chains;
                    for(auto index:ordered)
                    {
                        const auto originalNote=candidate.notes[index];
                        const auto expansion=std::find_if(topology.begin(),topology.end(),[&](const auto& t){return t.index==index;});
                        std::vector<const SampleRegionSetting*> chain;
                        if(expansion!=topology.end())chain=expansion->chain;else chain={nullptr};
                        std::vector<juce::String> ids;
                        for(std::size_t ci=0;ci<chain.size();++ci)
                        {
                            const auto* row=chain[ci];auto n=originalNote;
                            const auto start=row?nativeTargetTimeAt(clock,row->regionStartSeconds-owner.sourceOffsetSeconds):originalNote.startSeconds;
                            const auto end=row?nativeTargetTimeAt(clock,row->regionEndSeconds-owner.sourceOffsetSeconds):originalNote.startSeconds+originalNote.durationSeconds;
                            if(end-start<.001)return topologyFailure("new member shorter than 1ms on the target clock");
                            const auto crop=start-originalNote.startSeconds;
                            n.id=ci==0?originalNote.id:makeId("note");n.startSeconds=start;n.durationSeconds=end-start;
                            n.consonantSeconds=std::max(0.0,std::min(originalNote.consonantSeconds-crop,n.durationSeconds));
                            n.contour=sliceMaterialContour(originalNote,crop,crop+n.durationSeconds,automaticOwner&&!neutralOwner);
                            if(!sliceNativePitchCurve(pitch,candidate.startSeconds+start,candidate.startSeconds+end,n.pitchControlPoints))
                                return topologyFailure("singular or invalid cubic pitch crop");
                            // Derived 5ms acoustic data stays a contour, not hundreds
                            // of newly writable pitch handles. All derived target
                            // segments are linear; cropped target-cents supports keep
                            // drift/modulation exact without promoting source samples.
                            // Neutral stubs additionally retain their PCM predicate.
                            if(automaticOwner)n.pitchControlPoints.clear();
                            n.nativePitchHandlesPlaced=automaticOwner?originalNote.nativePitchHandlesPlaced:true;
                            const auto audibleEnvelope=sliceNativeSharedEnvelope(envelope,candidate.startSeconds+start,candidate.startSeconds+end);
                            n.amplitudeEnvelope=unscaledAmplitudeEnvelope(audibleEnvelope,n.amplitudeEnvelopeBasePercent);
                            const auto roundTripEnvelope=scaledAmplitudeEnvelope(n.amplitudeEnvelope,n.amplitudeEnvelopeBasePercent);
                            for(std::size_t ei=0;ei<audibleEnvelope.size();++ei)
                                if(std::abs(roundTripEnvelope[ei].gainDb-audibleEnvelope[ei].gainDb)>1.e-5f)
                                    return topologyFailure("shared gain cannot be represented with the unchanged per-note base percent without saturation");
                            n.vibratoReferenceDurationSeconds=originalNote.vibratoReferenceDurationSeconds>0?originalNote.vibratoReferenceDurationSeconds:originalNote.durationSeconds;
                            n.vibratoTimeOffsetSeconds=originalNote.vibratoTimeOffsetSeconds+crop;
                            n.sibilantMarkers.clear();for(auto t:originalNote.sibilantMarkers)if(t>=crop&&t<=crop+n.durationSeconds)n.sibilantMarkers.push_back(t-crop);
                            if(row)
                            {
                                if(row->nativeUnpitched)return topologyFailure("split changes voicing classification");
                                const auto alias=materialAliasProjection(n,*row);n.label=alias.label;n.materialBoundAlias=alias.bound;
                                if(alias.missing)report.diagnostics.add("Selected material alias was removed; snapshot retained: "+n.id+" / "+alias.bound);
                                n.nativeRole=row->role;
                                n.nativeProvenance=row->provenance;n.nativeConfidence=row->confidence;
                                n.materialAudioId=row->materialAudioId;n.materialRegionId=row->materialRegionId;
                                n.materialSourceStartSeconds=n.nativeSourceStartSeconds=row->regionStartSeconds;
                                n.materialSourceEndSeconds=n.nativeSourceEndSeconds=row->regionEndSeconds;
                                n.materialAdditionalAliases=row->additionalAliases;n.materialConnectedNextRegionId=row->connectedNextRegionId;
                                n.pronunciationKind=row->pronunciationKind;n.simplifiedConsonant=row->simplifiedConsonant;n.vowelSplitsExplicit=row->vowelSplitsExplicit;n.nativePronunciationEdges=row->nativePronunciationEdges;n.nativeTransition=row->nativeTransition;n.materialReferenceUnresolved=false;
                                n.nativeSegments=SampleSettings::nativeSegmentsFor(*row);
                            }
                            ids.push_back(n.id);members.push_back(std::move(n));
                        }
                        if(expansion!=topology.end())chains.push_back({originalNote.id,std::move(ids)});
                    }
                    // Shared-line deduplication takes the RIGHT seam handle. Its
                    // incoming cubic must be the LEFT slice's outgoing descriptor.
                    for(std::size_t i=1;i<members.size();++i)
                    {
                        if(members[i-1].pitchControlPoints.empty()||members[i].pitchControlPoints.empty())continue;
                        const auto incoming=members[i-1].pitchControlPoints.back();auto& seam=members[i].pitchControlPoints.front();
                        seam.shape=incoming.shape;seam.bezierX1=incoming.bezierX1;seam.bezierY1=incoming.bezierY1;
                        seam.bezierX2=incoming.bezierX2;seam.bezierY2=incoming.bezierY2;seam.highPrecisionBezier=incoming.highPrecisionBezier;
                    }
                    materializeLegacyConnectionPairs(candidateConnections,orderedConnectionEndpoints(track));
                    for(const auto& chain:chains)for(auto& c:candidateConnections)
                        if(c.leftNoteId==chain.first)c.leftNoteId=chain.second.back(); // incoming remains original first ID
                    candidate.notes=std::move(members);
                    for(const auto& chain:chains)for(std::size_t i=1;i<chain.second.size();++i)
                    {
                        auto left=std::find_if(candidate.notes.begin(),candidate.notes.end(),[&](const auto& n){return n.id==chain.second[i-1];});
                        auto right=std::find_if(candidate.notes.begin(),candidate.notes.end(),[&](const auto& n){return n.id==chain.second[i];});
                        ConnectionEndpoint a{&*left,&candidate,candidate.startSeconds+left->startSeconds};
                        ConnectionEndpoint b{&*right,&candidate,candidate.startSeconds+right->startSeconds};
                        mutateNativeConnectionPair(candidateConnections,a,b,true);
                        for(auto& c:candidateConnections)if(c.leftNoteId==left->id&&c.rightNoteId==right->id)c.boundarySeconds=b.start;
                    }
                    // Freeze an implicit consonant clock before note topology can
                    // alter it. Explicit maps remain byte-for-byte unchanged.
                    if(owner.sourceTimeMap.empty())owner.sourceTimeMap=clock;
                    topologyGraphChanged=true;clipChanged=true;report.updatedNotes+=static_cast<int>(candidate.notes.size());
                    if(std::find(topologyTracks.begin(),topologyTracks.end(),&track)==topologyTracks.end())topologyTracks.push_back(&track);
                }
                bool boundaryChanged = false;
                for (auto& note : candidate.notes)
                {
                    if (candidate.parts.size() && note.clipPartId != partId) continue;
                    if(audioVariantScope.isNotEmpty()&&note.materialAudioId!=audioVariantScope)continue;
                    const auto start = owner.sourceOffsetSeconds + nativeSourceTimeAt(clock, note.startSeconds - noteOffset);
                    const auto end = owner.sourceOffsetSeconds + nativeSourceTimeAt(clock, note.startSeconds - noteOffset + note.durationSeconds);
                    const SampleRegionSetting* match = nullptr;
                    if (note.materialLocalOverride)
                    {
                        ++report.skippedLocalOverrides;
                        // A local timing/tuning snapshot does not pin its display
                        // alias. Refresh identity text only, using exact variant IDs.
                        for (const auto& row : rows)
                            if (note.materialAudioId.isNotEmpty()&&note.materialRegionId.isNotEmpty()
                                &&row.materialAudioId==note.materialAudioId&&row.materialRegionId==note.materialRegionId)
                            {
                                const auto alias=materialAliasProjection(note,row);
                                if (note.label!=alias.label||note.materialBoundAlias!=alias.bound
                                    ||note.materialLabelFollowsAlias!=alias.labelFollowsAlias
                                    ||note.materialAdditionalAliases!=row.additionalAliases)
                                {
                                    note.label=alias.label;note.materialBoundAlias=alias.bound;
                                    note.materialLabelFollowsAlias=alias.labelFollowsAlias;
                                    note.materialAdditionalAliases=row.additionalAliases;
                                    clipChanged=true;++report.updatedNotes;
                                }
                                break;
                            }
                    }
                    else if (note.materialAudioId.isNotEmpty() || note.materialRegionId.isNotEmpty())
                    {
                        for (const auto& row : rows)
                            if (row.materialAudioId.isNotEmpty() && row.materialRegionId.isNotEmpty()
                                && row.materialAudioId == note.materialAudioId && row.materialRegionId == note.materialRegionId)
                                match = &row;
                        if (!match)
                        {
                            ++report.unresolvedNotes;
                            report.diagnostics.add("Unresolved material reference retained: " + note.id);
                            if (!note.materialReferenceUnresolved)
                            { note.materialReferenceUnresolved = true; clipChanged = true; ++report.updatedNotes; }
                        }
                    }
                    else if (note.materialAudioId.isEmpty() && note.materialRegionId.isEmpty())
                    {
                        int matches = 0;
                        const auto oldStart = note.nativeSourceStartSeconds >= 0 ? note.nativeSourceStartSeconds : start;
                        const auto oldEnd = note.nativeSourceEndSeconds >= 0 ? note.nativeSourceEndSeconds : end;
                        for (const auto& row : rows)
                            if (std::abs(row.regionStartSeconds - oldStart) <= edgeTolerance
                                && std::abs(row.regionEndSeconds - oldEnd) <= edgeTolerance)
                            { ++matches; match = &row; }
                        if (matches != 1)
                        {
                            match = nullptr;
                            if (matches > 1)
                            {
                                ++report.ambiguousLegacyNotes;
                                report.diagnostics.add("Ambiguous legacy source edges; note left unbound: " + note.id);
                            }
                        }
                        if (match && (match->materialAudioId.isEmpty() || match->materialRegionId.isEmpty())) match = nullptr;
                        if (match) ++report.boundLegacyNotes;
                    }
                    const auto baselineStart = note.materialSourceStartSeconds >= 0 ? note.materialSourceStartSeconds
                        : note.nativeSourceStartSeconds >= 0 ? note.nativeSourceStartSeconds : start;
                    const auto baselineEnd = note.materialSourceEndSeconds >= 0 ? note.materialSourceEndSeconds
                        : note.nativeSourceEndSeconds >= 0 ? note.nativeSourceEndSeconds : end;
                    const bool intact = near(start, baselineStart) && near(end, baselineEnd);
                    const bool edgesChanged = match && (!near(baselineStart, match->regionStartSeconds)
                        || !near(baselineEnd, match->regionEndSeconds));
                    // A split/cropped placement still references the pronunciation,
                    // but its subrange cannot be expanded to the whole row safely.
                    if (edgesChanged && !intact)
                    { reject("Boundary update requires an intact source-region placement: " + note.id); return false; }
                    boundaryChanged |= edgesChanged;
                    bindings.push_back({ &note, match, start, end, edgesChanged, intact });
                }
                if (boundaryChanged)
                {
                    if(mixedVariantOwner){reject("Scoped boundary editing cannot retime a source owner shared with foreign or unbound notes.");return false;}
                    if (clock.size() < 2) { reject("Missing source clock."); return false; }
                    for (std::size_t i = 0; i < owner.sourceTimeMap.size(); ++i)
                    {
                        const auto& point = owner.sourceTimeMap[i];
                        const auto sourceLength = owner.sourceDurationSeconds > epsilon
                            ? owner.sourceDurationSeconds : owner.audioLength();
                        if (!std::isfinite(point.targetSeconds) || !std::isfinite(point.sourceSeconds)
                            || point.targetSeconds < owner.audioStartSeconds - epsilon
                            || point.targetSeconds > owner.audioStartSeconds + owner.audioLength() + epsilon
                            || point.sourceSeconds < -epsilon || point.sourceSeconds > sourceLength + epsilon
                            || (i && (point.targetSeconds <= owner.sourceTimeMap[i-1].targetSeconds + epsilon
                                || point.sourceSeconds <= owner.sourceTimeMap[i-1].sourceSeconds + epsilon)))
                        { reject("Existing non-monotonic source clock cannot be updated safely."); return false; }
                    }
                    if(owner.materialSourceFingerprint.isNotEmpty())
                    {
                        if(observedSourceFingerprint.isEmpty())observedSourceFingerprint=juce::SHA256(source).toHexString();
                        if(observedSourceFingerprint!=owner.materialSourceFingerprint)
                        {reject("The explicitly bound recording changed; reselect it before publishing new source boundaries.");return false;}
                    }
                    // Source knots describe ONE coherent transform for this owner.
                    // Local/unresolved/unbound notes pin their actual source edges.
                    std::vector<SourceTimePoint> knots;
                    for (const auto& binding : bindings)
                    {
                        const auto* row = binding.row;
                        const bool rowEdgesChanged = binding.edgesChanged;
                        knots.push_back({ binding.start, rowEdgesChanged ? row->regionStartSeconds : binding.start });
                        knots.push_back({ binding.end, rowEdgesChanged ? row->regionEndSeconds : binding.end });
                    }
                    const auto oldFirst = owner.sourceOffsetSeconds + clock.front().sourceSeconds;
                    const auto oldLast = owner.sourceOffsetSeconds + clock.back().sourceSeconds;
                    const auto pinOuter = [&](double value)
                    {
                        if (std::none_of(knots.begin(), knots.end(), [&](const auto& p) { return near(p.targetSeconds, value); }))
                            knots.push_back({value, value});
                    };
                    pinOuter(oldFirst); pinOuter(oldLast);
                    std::stable_sort(knots.begin(), knots.end(), [](const auto& a, const auto& b) { return a.targetSeconds < b.targetSeconds; });
                    std::vector<SourceTimePoint> unique;
                    for (const auto& knot : knots)
                    {
                        if (!unique.empty() && near(knot.targetSeconds, unique.back().targetSeconds))
                        {
                            if (!near(knot.sourceSeconds, unique.back().sourceSeconds))
                            { reject("Conflicting shared source boundary (including local overrides)."); return false; }
                        }
                        else unique.push_back(knot);
                    }
                    for (std::size_t i = 1; i < unique.size(); ++i)
                        if (unique[i].sourceSeconds <= unique[i-1].sourceSeconds + epsilon)
                        { reject("Source boundaries overlap or reverse; no placements updated."); return false; }
                    // Overlapping target notes cannot independently own one shared clock.
                    for (std::size_t i = 0; i < bindings.size(); ++i)
                        for (std::size_t j = 0; j < i; ++j)
                            if (std::min(bindings[i].end, bindings[j].end)
                                > std::max(bindings[i].start, bindings[j].start) + epsilon)
                            { reject("Boundary edits of overlapping placements in one source owner are unsupported."); return false; }
                    const auto transform = [&](double s) { return nativeSourceTimeAt(unique, s); };
                    const auto newFirst = transform(oldFirst), newLast = transform(oldLast);
                    if (mediaDuration < 0)
                    {
                        juce::AudioFormatManager formats; formats.registerBasicFormats();
                        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(source));
                        if (!reader || reader->sampleRate <= 0)
                        { reject("Cannot validate source media length for boundary edit."); return false; }
                        mediaDuration = reader->lengthInSamples / reader->sampleRate;
                    }
                    if (newFirst < 0 || newLast > mediaDuration + epsilon)
                    { reject("Boundary outside source media."); return false; }
                    auto mapped = clock;
                    for (const auto& knot : unique)
                        if (knot.targetSeconds > oldFirst + epsilon && knot.targetSeconds < oldLast - epsilon)
                            mapped.push_back({nativeTargetTimeAt(clock, knot.targetSeconds - owner.sourceOffsetSeconds),
                                              knot.targetSeconds - owner.sourceOffsetSeconds});
                    std::stable_sort(mapped.begin(), mapped.end(), [](const auto& a, const auto& b) { return a.targetSeconds < b.targetSeconds; });
                    std::vector<SourceTimePoint> newClock;
                    for (auto point : mapped)
                    {
                        point.sourceSeconds = transform(owner.sourceOffsetSeconds + point.sourceSeconds) - newFirst;
                        if (newClock.empty() || point.targetSeconds > newClock.back().targetSeconds + epsilon)
                            newClock.push_back(point);
                    }
                    juce::String clockError;
                    if(!publishMaterialSourceClock(owner,clock,std::move(newClock),newFirst,newLast,clockError))
                    {reject(clockError);return false;}
                    // Explicitly rebound notes have an independent locked score.
                    // Their measured SOURCE F0 must follow the new source anchors,
                    // not remain sampled from the previous pronunciation edges.
                    if(owner.nativeSourcePitch&&owner.nativeSourcePitchComplete&&!owner.materialSourceAnalysisPending)
                        for(const auto& binding:bindings)if(binding.note->materialTargetPitchLocked)
                        {
                            auto local=*binding.note;local.startSeconds-=noteOffset;refreshNativeTrimPitch(local,owner);
                            binding.note->contour=std::move(local.contour);binding.note->sourceMidiCenter=local.sourceMidiCenter;
                            binding.note->sourcePitchMeasured=local.sourcePitchMeasured;
                        }
                    clipChanged = true;
                }
                for (const auto& binding : bindings)
                {
                    if (!binding.row) continue;
                    auto& note = *binding.note; const auto& row = *binding.row;
                    const auto alias=materialAliasProjection(note,row);
                    const auto& label=alias.label;
                    if(alias.missing)report.diagnostics.add("Selected material alias was removed; source and display snapshot retained: "+note.id+" / "+alias.bound);
                    const auto segments = binding.intact ? SampleSettings::nativeSegmentsFor(row) : note.nativeSegments;
                    // A scoped publication changes full author SUPPORT metadata,
                    // not the directional relation of retained/cropped bodies in
                    // the current actual-use selection (e.g. overlapping CVVC).
                    const bool retainActualNext=audioVariantScope.isNotEmpty()&&!binding.intact;
                    const auto nextRegion=retainActualNext?note.materialConnectedNextRegionId:row.connectedNextRegionId;
                    const bool refreshP=binding.intact&&!note.nativeScoreMaterialAligned&&note.utauPreutteranceOverrideEnabled
                        &&row.pronunciationKind==PronunciationKind::normal;
                    const auto lead=row.alignmentSeconds-row.regionStartSeconds;
                    // All target-side musical edits remain untouched, even for a
                    // freshly bound legacy note. These are source snapshots only.
                    const bool different = note.label != label || alias.bound!=alias.previousEffective || note.nativeRole != row.role
                        || note.nativeProvenance != row.provenance || note.nativeConfidence != row.confidence
                        || note.materialAudioId != row.materialAudioId || note.materialRegionId != row.materialRegionId
                        || note.materialAdditionalAliases != row.additionalAliases
                        || note.materialConnectedNextRegionId != nextRegion
                        || note.pronunciationKind!=row.pronunciationKind || note.simplifiedConsonant!=row.simplifiedConsonant
                        || note.vowelSplitsExplicit!=row.vowelSplitsExplicit
                         || note.nativePronunciationEdges!=row.nativePronunciationEdges || note.nativeTransition!=row.nativeTransition
                        || note.materialReferenceUnresolved || !near(note.materialSourceStartSeconds, row.regionStartSeconds)
                        || !near(note.materialSourceEndSeconds, row.regionEndSeconds)
                        || (binding.intact && (!near(note.nativeSourceStartSeconds, row.regionStartSeconds)
                            || !near(note.nativeSourceEndSeconds, row.regionEndSeconds)))
                        || (refreshP&&!near(note.utauPreutteranceSeconds,lead))|| !segmentsEqual(note.nativeSegments, segments);
                    if (!different) continue;
                    applyMaterialAnnotationSnapshot(note,row,binding.intact,segments);
                    if(refreshP)note.utauPreutteranceSeconds=lead;
                    if(retainActualNext)note.materialConnectedNextRegionId=nextRegion;
                    ++report.updatedNotes; clipChanged = true;
                }
                if(mixedVariantOwner&&clipChanged)
                {
                    auto after=owner;
                    if(!candidate.parts.empty()){after.notes.clear();for(auto note:candidate.notes)if(note.clipPartId==partId){note.startSeconds-=noteOffset;after.notes.push_back(std::move(note));}}
                    const auto afterClock=nativeClipClock(after);
                    if(clock.size()!=afterClock.size()||!std::equal(clock.begin(),clock.end(),afterClock.begin(),[](const auto& a,const auto& b){return a.targetSeconds==b.targetSeconds&&a.sourceSeconds==b.sourceSeconds;}))
                    {reject("Scoped annotation editing would change the shared source clock of foreign or unbound notes.");return false;}
                }
                return true;
            };
            if (candidate.parts.empty())
            { if (!updateOwner(candidate, 0, {})) return report; }
            else
            {
                // No nearest-child fallback: explicit ownership is mandatory.
                for (const auto& note : candidate.notes)
                    if ((audioVariantScope.isEmpty()||note.materialAudioId==audioVariantScope)&&std::none_of(candidate.parts.begin(), candidate.parts.end(),
                        [&](const auto& part) { return part.id == note.clipPartId; }))
                    { reject("Merged placement lacks explicit source ownership."); return report; }
                for (auto& part : candidate.parts) if (part.sourceFile == source)
                {
                    if (!part.parts.empty()) { reject("Nested source owners are unsupported."); return report; }
                    if (!updateOwner(part, part.startSeconds, part.id)) return report;
                }
            }
            if (clipChanged) plans.push_back({ &original, std::move(candidate) });
        }
        if(topologyGraphChanged)
        {
            // Project the directional authority on a shadow track containing ALL
            // prepared placements. Never mutate live neighbor flags in preview.
            for(auto& track:project.tracks)
            {
                if(std::find(topologyTracks.begin(),topologyTracks.end(),&track)==topologyTracks.end())continue;
                bool affected=false;
                auto shadow=track;
                for(std::size_t i=0;i<track.clips.size();++i)
                    if(const auto p=std::find_if(plans.begin(),plans.end(),[&](const auto& p){return p.destination==&track.clips[i];});p!=plans.end())
                    {shadow.clips[i]=p->replacement;affected=true;}
                if(!affected)continue;
                projectConnectionFlags(candidateConnections,orderedConnectionEndpoints(shadow),true);
                for(std::size_t i=0;i<track.clips.size();++i)
                {
                    auto p=std::find_if(plans.begin(),plans.end(),[&](const auto& p){return p.destination==&track.clips[i];});
                    if(p!=plans.end()){p->replacement=std::move(shadow.clips[i]);continue;}
                    const auto& a=track.clips[i];const auto& b=shadow.clips[i];
                    bool flags=a.glideConnectedToNext!=b.glideConnectedToNext||a.glideConnectedFromPrevious!=b.glideConnectedFromPrevious;
                    for(std::size_t n=0;n<a.notes.size();++n)flags|=a.notes[n].connectedToNext!=b.notes[n].connectedToNext||a.notes[n].connectedToPrevious!=b.notes[n].connectedToPrevious;
                    if(flags)plans.push_back({&track.clips[i],std::move(shadow.clips[i])});
                }
            }
        }
        if (apply && !plans.empty())
        {
            pushUndoLocked();
            for (auto& plan : plans) *plan.destination = std::move(plan.replacement);
            if(topologyGraphChanged)project.nativeConnections=std::move(candidateConnections);
            changed = true;
        }
    }
    if (changed) sendChangeMessage();
    return report;
}

juce::ValueTree ProjectModel::toValueTree(const juce::File& projectFile, bool includeDerived) const
{
    // HACHI_FP_TRACE=1 attribution for the state codec. Only the outermost call
    // prints; per-clip part sub-trees are folded into parts_subtrees/parts_ms.
    const auto codecTrace=projectCodecTraceEnabled();
    const auto myDepth=codecTrace?projectCodecTraceDepth():0;
    if(codecTrace)++projectCodecTraceDepth();
    const auto snapshotBegin=codecTrace?projectCodecTraceNow():0.;
    // One codec, two ways to reach its input. The historical path takes one
    // atomic copy of the model state under the lock; the fingerprint path hands
    // in the caller's immutable snapshot (codecStateView) and copies nothing.
    // Both serialise exactly the same ProjectData, so the bytes are identical.
    ProjectData copyStorage;
    const ProjectData* source=codecStateView;
    if(source==nullptr){copyStorage=snapshot();source=&copyStorage;}
    const auto& data=*source;
    const auto bodyBegin=codecTrace?projectCodecTraceNow():0.;
    double partsMs=0.;int partsSubtrees=0;
    juce::ValueTree root("HachiShifterProject");
    root.setProperty("version", 19, nullptr);
    if(data.hamoodState.isNotEmpty())root.setProperty("hamoodState",data.hamoodState,nullptr);
    root.setProperty("nativeSchemaVersion", 2, nullptr);
    root.setProperty("wcsFlagDialect",3,nullptr);
    if(includeDerived)root.setProperty("explicitJoinedVibrato",true,nullptr);
    root.setProperty("materialAnnotationVersion", 1, nullptr);
    root.setProperty("diffSingerPitchReferenceVersion", 1, nullptr);
    root.setProperty("cvvcEnvelopeVersion", 1, nullptr);
    root.setProperty("name", data.name, nullptr);
    root.setProperty("bpm", data.bpm, nullptr);
    root.setProperty("beatOriginSeconds", data.beatOriginSeconds, nullptr);
    root.setProperty("numerator", data.numerator, nullptr);
    root.setProperty("denominator", data.denominator, nullptr);
    root.setProperty("gridDivision", data.gridDivision, nullptr);
    root.setProperty("noteEditDivision", data.noteEditDivision, nullptr);
    root.setProperty("baseScale", data.baseScale, nullptr);
        root.setProperty("pitchGrid", data.pitchGrid.toToken(), nullptr);
    root.setProperty("referencePitchHz", data.referencePitchHz, nullptr);
    root.setProperty("assetManagerVisible", data.assetManagerVisible, nullptr);
    if(data.materialBrowserState.isNotEmpty())root.setProperty("materialBrowserState",data.materialBrowserState,nullptr);
    if(includeDerived)for(const auto& t:data.tracks){
        if(t.id==data.lastActiveTrackId&&t.id.isNotEmpty())root.setProperty("lastActiveTrackId",t.id,nullptr);
        const auto found=data.trackEditorViews.find(t.id);if(found==data.trackEditorViews.end())continue;
        const auto view=validatedTrackEditorView(found->second);if(!view)continue;
        juce::ValueTree state("TrackEditorView");state.setProperty("trackId",t.id,nullptr);
        state.setProperty("horizontalZoom",view->horizontalZoom,nullptr);state.setProperty("verticalZoom",view->verticalZoom,nullptr);
        state.setProperty("leftSeconds",view->leftSeconds,nullptr);state.setProperty("topMidi",view->topMidi,nullptr);
        root.addChild(state,-1,nullptr);
    }

    for (const auto& change : data.tempoChanges)
    {
        juce::ValueTree tempoTree("TempoChange");
        tempoTree.setProperty("quarterPosition", change.quarterPosition, nullptr);
        tempoTree.setProperty("bpm", change.bpm, nullptr);
        root.addChild(tempoTree, -1, nullptr);
    }

    for(const auto& record:data.consonantMerges)root.addChild(nativeConsonantMergeTree(record),-1,nullptr);
    for(const auto& annotation:data.logicalTransitions)root.addChild(nativeLogicalTransitionTree(annotation),-1,nullptr);
    for(const auto& group:data.nativeVirtualGroups)root.addChild(nativeVirtualGroupTree(group),-1,nullptr);
    for (const auto& connection : data.nativeConnections)
    {
        juce::ValueTree connectionTree("NativeConnection");
        connectionTree.setProperty("id", connection.id, nullptr);
        connectionTree.setProperty("leftNoteId", connection.leftNoteId, nullptr);
        connectionTree.setProperty("rightNoteId", connection.rightNoteId, nullptr);
        connectionTree.setProperty("type", connection.type, nullptr);
        connectionTree.setProperty("boundarySeconds", connection.boundarySeconds, nullptr);
        if(connection.pitchCurveEndpointRelative)
        {
            connectionTree.setProperty("pitchCurveEndpointRelative",true,nullptr);
            connectionTree.setProperty("pitchStartOffsetSeconds",connection.pitchStartOffsetSeconds,nullptr);
            connectionTree.setProperty("pitchEndOffsetSeconds",connection.pitchEndOffsetSeconds,nullptr);
        }
        for (const auto& point : connection.pitchCurve)
        {
            juce::ValueTree pointTree("PitchCurvePoint");
            if(point.highPrecisionBezier)pointTree.setProperty("highPrecisionBezier",true,nullptr);
            pointTree.setProperty("timeSeconds", point.timeSeconds, nullptr);
            pointTree.setProperty("targetMidi", point.targetMidi, nullptr);
            pointTree.setProperty("shape", pitchCurveShapeName(point.shape), nullptr);
            pointTree.setProperty("bezierX1", point.bezierX1, nullptr);
            pointTree.setProperty("bezierY1", point.bezierY1, nullptr);
            pointTree.setProperty("bezierX2", point.bezierX2, nullptr);
            pointTree.setProperty("bezierY2", point.bezierY2, nullptr);
            connectionTree.addChild(pointTree, -1, nullptr);
        }
        for (const auto& point : connection.amplitudeCurve)
        {
            juce::ValueTree pointTree("AmplitudeCurvePoint");
            pointTree.setProperty("timeSeconds", point.timeSeconds, nullptr);
            pointTree.setProperty("gainDb", point.gainDb, nullptr);
            connectionTree.addChild(pointTree, -1, nullptr);
        }
        root.addChild(connectionTree, -1, nullptr);
    }

    for (const auto& track : data.tracks)
    {
        juce::ValueTree trackTree("Track");
        trackTree.setProperty("id", track.id, nullptr);
        trackTree.setProperty("name", track.name, nullptr);
        trackTree.setProperty("compose", track.compose && !track.accompaniment, nullptr);
        trackTree.setProperty("accompaniment", track.accompaniment, nullptr);
        trackTree.setProperty("muted", track.muted, nullptr);
        trackTree.setProperty("solo", track.solo, nullptr);
        trackTree.setProperty("referenceOnly", track.referenceOnly, nullptr);
        trackTree.setProperty("scoreReferenceOnly", track.scoreReferenceOnly, nullptr);
        trackTree.setProperty("referenceTrackId", track.referenceTrackId, nullptr);
        trackTree.setProperty("volume", track.volume, nullptr);
        trackTree.setProperty("pan", track.pan, nullptr);
        trackTree.setProperty("smoothOverlaps", track.smoothOverlaps, nullptr);
        trackTree.setProperty("allowNativeAudioOverlap",track.allowNativeAudioOverlap,nullptr);
        trackTree.setProperty("normalizeVolume", track.normalizeVolume, nullptr);
        trackTree.setProperty("nsfSmoothPitchTransitions", track.nsfSmoothPitchTransitions, nullptr);
        trackTree.setProperty("nsfNoiseProtection", track.nsfNoiseProtection, nullptr);
        trackTree.setProperty("nsfHnsepEnabled", track.nsfHnsepEnabled, nullptr);
        trackTree.setProperty("nativeNsfAudio", track.nativeNsfAudio, nullptr);
        trackTree.setProperty("voicebankDirectory",
                              track.voicebankDirectory.getFullPathName(), nullptr);
        trackTree.setProperty("utauConsonantVelocity", track.utauConsonantVelocity, nullptr);
        if(track.ustxDefaultConsonantVelocity)trackTree.setProperty("ustxDefaultVelocity",*track.ustxDefaultConsonantVelocity,nullptr);
        trackTree.setProperty("diffSingerLanguage", track.diffSingerLanguage, nullptr);
        trackTree.setProperty("diffSingerSpeaker", track.diffSingerSpeaker, nullptr);
        trackTree.setProperty("diffSingerDictionary", track.diffSingerDictionary, nullptr);
        trackTree.setProperty("utauGlobalFlags", track.utauGlobalFlags, nullptr);
        trackTree.setProperty("utauPianoPreview",track.utauPianoPreview,nullptr);
        trackTree.setProperty("ustSourceDocument",track.ustSourceDocument,nullptr);
        trackTree.setProperty("ustSourceBytes",track.ustSourceBytes,nullptr);
        trackTree.setProperty("ustSourceEncoding",track.ustSourceEncoding,nullptr);
        trackTree.setProperty("ustSourceBom",track.ustSourceBom,nullptr);
        trackTree.setProperty("ustBaseline",track.ustBaseline,nullptr);
        trackTree.setProperty("utauMode", utauModeKey(track.utauMode), nullptr);
        if(trackIsDiffSinger(track)&&track.previousUtauMode!=UtauMode::mou)
            trackTree.setProperty("previousUtauMode",utauModeKey(track.previousUtauMode),nullptr);
        if(track.scorePitchSource!=ScorePitchSource::automatic)
            trackTree.setProperty("scorePitchSource",track.scorePitchSource==ScorePitchSource::utau?"utau":"diffsinger",nullptr);
        if(track.alternateVoicebankDirectory!=juce::File{}){
            trackTree.setProperty("alternateVoicebankDirectory",track.alternateVoicebankDirectory.getFullPathName(),nullptr);
            if(projectFile!=juce::File{}){
                const auto relative=track.alternateVoicebankDirectory.getRelativePathFrom(projectFile.getParentDirectory());
                if(relative.isNotEmpty()&&!juce::File::isAbsolutePath(relative))
                    trackTree.setProperty("alternateVoicebankDirectoryRelative",relative,nullptr);
            }
        }
        trackTree.setProperty("utauPhonemizer", track.chineseCvvc ? "zh-cvvc" : "manual", nullptr);
        trackTree.setProperty("cvvcCrossfade",track.cvvcCurveCrossfade?"curve":"linear",nullptr);
        trackTree.setProperty("outputEngine", utauOutputEngineKey(track.outputEngine), nullptr);
        trackTree.setProperty("outputResampler", track.outputResampler.getFullPathName(), nullptr);
        trackTree.setProperty("outputWavtool", track.outputWavtool.getFullPathName(), nullptr);
        if (projectFile != juce::File{})
            for (const auto& entry : { std::make_pair("outputResampler", track.outputResampler),
                                     std::make_pair("outputWavtool", track.outputWavtool) })
                if (entry.second != juce::File{})
                    trackTree.setProperty(juce::String(entry.first) + "Relative",
                        entry.second.getRelativePathFrom(projectFile.getParentDirectory()), nullptr);
        // Still written so a build from before 谋 opens the project in the
        // nearest mode it has rather than dropping to plain UTAU.
        trackTree.setProperty("utauFourRegion",
                              utauModeUsesRegions(track.utauMode), nullptr);
        if (projectFile != juce::File{} && track.voicebankDirectory != juce::File{})
        {
            const auto relative = track.voicebankDirectory.getRelativePathFrom(
                projectFile.getParentDirectory());
            if (relative.isNotEmpty() && !juce::File::isAbsolutePath(relative))
                trackTree.setProperty("voicebankDirectoryRelative", relative, nullptr);
        }
        trackTree.setProperty("pitchAlgorithm", pitchAlgorithmName(track.pitchAlgorithm), nullptr);
        trackTree.setProperty("trackType",trackTypeName(effectiveTrackType(track)),nullptr);
        trackTree.setProperty("stretchAlgorithm", stretchAlgorithmName(track.stretchAlgorithm), nullptr);
        trackTree.setProperty("renderOrder", renderOrderName(track.renderOrder), nullptr);
        trackTree.setProperty("mergeContiguousSource", track.mergeContiguousSource, nullptr);
        trackTree.setProperty("mld5RenderPolicyInitialized",track.mld5RenderPolicyInitialized,nullptr);
        if (track.spliceLayoutExplicit || track.spliceLanes!=defaultSpliceLanes)
        {
            juce::StringArray kinds;
            for (const auto kind : track.spliceLanes)
                kinds.add(kind == SpliceKind::raw ? "raw" : kind == SpliceKind::transition ? "transition" : "normal");
            trackTree.setProperty("spliceLanes", kinds.joinIntoString(","), nullptr);
        }
         if (std::abs(track.referencePitchHz - 440.0) > 1.e-9
             || (track.scoreReferenceOnly && std::abs(data.referencePitchHz - track.referencePitchHz) > 1.e-9))
             trackTree.setProperty("referencePitchHz", track.referencePitchHz, nullptr);
        if(track.mld5UseNativeGrid)trackTree.setProperty("mld5UseNativeGrid",true,nullptr);

        // NOTE (measured, 2026-12-12): building these sub-trees on workers was
        // tried and reverted. The codec is bound by JUCE's global StringPool lock
        // (every setProperty(const char*, ...) re-interns its Identifier) and by
        // heap contention, so 8 workers on 1192 clips changed nothing
        // (repeat prepare 2167.7 ms serial vs 2199.9 ms parallel, 3-run medians).
        // Fingerprint only: clip positions are written relative to this track's
        // anchor (its earliest clip start, which is itself never written). The
        // parts sub-tree keeps the same flag unset, because a part's start is
        // already relative to its parent clip and must stay distinguishable.
        const auto anchorRelativeClips = clipStartsRelativeToTrackAnchor
            && projectCodecTrackAnchorEnabled();
        const auto trackClipAnchor = anchorRelativeClips ? projectCodecTrackClipAnchor(track) : 0.0;
        for (const auto& clip : track.clips)
        {
            juce::ValueTree clipTree("Clip");
            clipTree.setProperty("id", clip.id, nullptr);
            clipTree.setProperty("sourceFile", clip.sourceFile.getFullPathName(), nullptr);
            clipTree.setProperty("materialSourceFingerprint",clip.materialSourceFingerprint,nullptr);
            if(clip.followsWrenchRegions)clipTree.setProperty("followsWrenchRegions",true,nullptr);
            // Absence means legacy. An intentionally disconnected modern use
            // must remain disconnected after a save and cold reopen.
            clipTree.setProperty("materialSourceUsageGroupId",clip.materialSourceUsageGroupId,nullptr);
            clipTree.setProperty("materialSourceAnalysisPending",clip.materialSourceAnalysisPending,nullptr);
            clipTree.setProperty("materialSourceResumeMuted",clip.materialSourceResumeMuted,nullptr);
            if (projectFile != juce::File{} && clip.sourceFile != juce::File{})
            {
                const auto relative = clip.sourceFile.getRelativePathFrom(
                    projectFile.getParentDirectory());
                if (relative.isNotEmpty() && !juce::File::isAbsolutePath(relative))
                    clipTree.setProperty("sourceFileRelative", relative, nullptr);
            }
            clipTree.setProperty("startSeconds", anchorRelativeClips
                ? projectCodecAnchorRelativeSeconds(clip.startSeconds,trackClipAnchor)
                : clip.startSeconds, nullptr);
            clipTree.setProperty("sourceOffsetSeconds", clip.sourceOffsetSeconds, nullptr);
            clipTree.setProperty("sourceDurationSeconds", clip.sourceDurationSeconds, nullptr);
            clipTree.setProperty("durationSeconds", clip.durationSeconds, nullptr);
            clipTree.setProperty("audioStartSeconds", clip.audioStartSeconds, nullptr);
            clipTree.setProperty("audioDurationSeconds", clip.audioDurationSeconds, nullptr);
            clipTree.setProperty("fadeInSeconds", clip.fadeInSeconds, nullptr);
            clipTree.setProperty("fadeOutSeconds", clip.fadeOutSeconds, nullptr);
            clipTree.setProperty("crossfadeInSeconds", clip.crossfadeInSeconds, nullptr);
            clipTree.setProperty("crossfadeOutSeconds", clip.crossfadeOutSeconds, nullptr);
            clipTree.setProperty("gain", clip.gain, nullptr);
            writeClipGainEnvelope(clipTree,clip);
            clipTree.setProperty("muted", clip.muted, nullptr);
            clipTree.setProperty("showNoteHints", clip.showNoteHints, nullptr);
            clipTree.setProperty("showNormalDisplay", clip.showNormalDisplay, nullptr);
            clipTree.setProperty("nativeAudioLinked", clip.nativeAudioLinked, nullptr);
            if (clip.spliceLaneAssigned||clip.spliceLane!=0) clipTree.setProperty("spliceLane", clip.spliceLane, nullptr);
            if (clip.spliceImported) clipTree.setProperty("spliceImported", true, nullptr);
            writeNativeTrimReference(clipTree,clip);
            // This payload is imported provenance, not a derived playback cache.
            // Parts use the same recursive codec as parent clips.
            if(clip.mld5OriginalAnalysis)
            {
                auto original=mld5OriginalAnalysisToValueTree(*clip.mld5OriginalAnalysis);
                if(original.isValid())clipTree.addChild(original,-1,nullptr);
            }
            clipTree.setProperty("glideConnectedToNext", clip.glideConnectedToNext, nullptr);
            clipTree.setProperty("glideConnectedFromPrevious", clip.glideConnectedFromPrevious, nullptr);

            for (const auto& point : clip.sourceTimeMap)
            {
                juce::ValueTree pointTree("SourceTimePoint");
                pointTree.setProperty("targetSeconds", point.targetSeconds, nullptr);
                pointTree.setProperty("sourceSeconds", point.sourceSeconds, nullptr);
                if(point.userHandle){pointTree.setProperty("timeHandle",true,nullptr);pointTree.setProperty("handleRest",point.handleRest,nullptr);}
                clipTree.addChild(pointTree, -1, nullptr);
            }

            for (const auto& note : clip.notes)
            {
                juce::ValueTree noteTree("Note");
                noteTree.setProperty("id", note.id, nullptr);
                if(note.clipPartId.isNotEmpty())noteTree.setProperty("clipPartId",note.clipPartId,nullptr);
                noteTree.setProperty("label", note.label, nullptr);
                noteTree.setProperty("materialAudioId", note.materialAudioId, nullptr);
                noteTree.setProperty("materialRegionId", note.materialRegionId, nullptr);
                noteTree.setProperty("materialBoundAlias",note.materialBoundAlias,nullptr);
                noteTree.setProperty("materialAliasFollowsPrimary",note.materialAliasFollowsPrimary,nullptr);
                noteTree.setProperty("materialLabelFollowsAlias",note.materialLabelFollowsAlias,nullptr);
                noteTree.setProperty("materialTargetPitchLocked",note.materialTargetPitchLocked,nullptr);
                if(note.nativeScoreMaterialAligned)noteTree.setProperty("nativeScoreMaterialAligned",true,nullptr);
                if(note.nativeSourceTrendTranspose)noteTree.setProperty("nativeSourceTrendTranspose",true,nullptr);
                if(note.pitchSupportAuthored)noteTree.setProperty("pitchSupportAuthored",true,nullptr);
                noteTree.setProperty("materialSourceStartSeconds", note.materialSourceStartSeconds, nullptr);
                noteTree.setProperty("materialSourceEndSeconds", note.materialSourceEndSeconds, nullptr);
                noteTree.setProperty("materialLocalOverride", note.materialLocalOverride, nullptr);
                noteTree.setProperty("materialReferenceUnresolved", note.materialReferenceUnresolved, nullptr);
                noteTree.setProperty("materialAdditionalAliases", juce::var(note.materialAdditionalAliases), nullptr);
                noteTree.setProperty("materialConnectedNextRegionId", note.materialConnectedNextRegionId, nullptr);
                noteTree.setProperty("pronunciationKind",pronunciationKindName(note.pronunciationKind),nullptr);
                noteTree.setProperty("simplifiedConsonant",note.simplifiedConsonant,nullptr);
                noteTree.setProperty("vowelSplitsExplicit",note.vowelSplitsExplicit,nullptr);
                if(note.nativePronunciationEdges)noteTree.setProperty("nativePronunciationEdges",nativePronunciationEdgesValue(*note.nativePronunciationEdges),nullptr);
                if(note.nativeTransition)noteTree.setProperty("nativeTransition",nativeTransitionShapeValue(*note.nativeTransition),nullptr);
                noteTree.setProperty("nativeRole", nativeSegmentRoleName(note.nativeRole), nullptr);
                if(note.spliceFadeIn>0.)noteTree.setProperty("spliceFadeIn",note.spliceFadeIn,nullptr);
                if(note.spliceFadeOut>0.)noteTree.setProperty("spliceFadeOut",note.spliceFadeOut,nullptr);
                noteTree.setProperty("nativeProvenance", note.nativeProvenance, nullptr);
                noteTree.setProperty("nativeConfidence", note.nativeConfidence, nullptr);
                noteTree.setProperty("nativeSourceStartSeconds",
                    note.nativeSourceStartSeconds, nullptr);
                noteTree.setProperty("nativeSourceEndSeconds",
                    note.nativeSourceEndSeconds, nullptr);
                noteTree.setProperty("utauFlags", note.utauFlags, nullptr);
                noteTree.setProperty("diffSingerTiming", note.diffSingerTiming, nullptr);
                noteTree.setProperty("diffSingerPronunciation", note.diffSingerPronunciation, nullptr);
                noteTree.setProperty("vibratoEnabled", note.vibratoEnabled, nullptr);
                noteTree.setProperty("vibratoLengthPercent", note.vibratoLengthPercent, nullptr);
                noteTree.setProperty("vibratoCycleMs", note.vibratoCycleMs, nullptr);
                noteTree.setProperty("vibratoDepthCents", note.vibratoDepthCents, nullptr);
                noteTree.setProperty("vibratoFadeInPercent", note.vibratoFadeInPercent, nullptr);
                noteTree.setProperty("vibratoFadeOutPercent", note.vibratoFadeOutPercent, nullptr);
                noteTree.setProperty("vibratoPhasePercent", note.vibratoPhasePercent, nullptr);
                noteTree.setProperty("vibratoOffsetPercent", note.vibratoOffsetPercent, nullptr);
                noteTree.setProperty("vibratoEndPercent", note.vibratoEndPercent, nullptr);
                noteTree.setProperty("vibratoReferenceDurationSeconds", note.vibratoReferenceDurationSeconds, nullptr);
                noteTree.setProperty("vibratoTimeOffsetSeconds", note.vibratoTimeOffsetSeconds, nullptr);
                if(note.joinedVibratoClock)noteTree.setProperty("joinedVibratoClock",true,nullptr);
                noteTree.setProperty("vibratoRealLine", note.vibratoRealLine, nullptr);
                noteTree.setProperty("utauTailFadeMode",note.utauTailFadeMode,nullptr);
                noteTree.setProperty("utauTailFadeStartFraction",note.utauTailFade.startFraction,nullptr);
                noteTree.setProperty("utauTailFadeEndFraction",note.utauTailFade.endFraction,nullptr);
                noteTree.setProperty("utauTailFadeStartGain",note.utauTailFade.startGain,nullptr);
                noteTree.setProperty("utauTailFadeEndGain",note.utauTailFade.endGain,nullptr);
                noteTree.setProperty("utauTailFadeCurvePower",note.utauTailFade.curvePower,nullptr);
                noteTree.setProperty("utauHeadEnvelopeMode",note.utauTailFade.head.mode,nullptr);
                noteTree.setProperty("utauHeadEnvelopeStartFraction",note.utauTailFade.head.startFraction,nullptr);
                noteTree.setProperty("utauHeadEnvelopeEndFraction",note.utauTailFade.head.endFraction,nullptr);
                noteTree.setProperty("utauHeadEnvelopeStartGain",note.utauTailFade.head.startGain,nullptr);
                noteTree.setProperty("utauHeadEnvelopeEndGain",note.utauTailFade.head.endGain,nullptr);
                noteTree.setProperty("utauHeadEnvelopeCurvePower",note.utauTailFade.head.curvePower,nullptr);
                noteTree.setProperty("utauHeadEnvelopeCustomCurve",note.utauTailFade.head.customCurve,nullptr);
                noteTree.setProperty("utauHeadEnvelopeControl1Time",note.utauTailFade.head.control1Time,nullptr);
                noteTree.setProperty("utauHeadEnvelopeControl1Progress",note.utauTailFade.head.control1Progress,nullptr);
                noteTree.setProperty("utauHeadEnvelopeControl2Time",note.utauTailFade.head.control2Time,nullptr);
                noteTree.setProperty("utauHeadEnvelopeControl2Progress",note.utauTailFade.head.control2Progress,nullptr);
                noteTree.setProperty("utauTailFadeCustomCurve",note.utauTailFade.customCurve,nullptr);
                noteTree.setProperty("utauTailFadeControl1Time",note.utauTailFade.control1Time,nullptr);
                noteTree.setProperty("utauTailFadeControl1Progress",note.utauTailFade.control1Progress,nullptr);
                noteTree.setProperty("utauTailFadeControl2Time",note.utauTailFade.control2Time,nullptr);
                noteTree.setProperty("utauTailFadeControl2Progress",note.utauTailFade.control2Progress,nullptr);
                noteTree.setProperty("utauTailMixed",backend::mixedEnvelopeText(note.utauTailFade),nullptr);
                noteTree.setProperty("utauHeadMixed",backend::mixedEnvelopeText(note.utauTailFade.head),nullptr);
                noteTree.setProperty("nativeEnvelope",juce::JSON::toString(backend::nativeEnvelopeToVar(note.nativeEnvelope),true,17),nullptr);
                if(note.nativeWcsFlags.isNotEmpty())noteTree.setProperty("nativeWcsFlags",note.nativeWcsFlags,nullptr);
                // An explicit empty tone is a reset; reopening must not resurrect imported values.
                if(!note.wcsTone.lanes.empty()||note.nativeWcsFlags.isNotEmpty())noteTree.setProperty("nativeWcsTone",note.wcsTone.encode(),nullptr);
                if(note.wcsKernel&&isWcsPitch(*note.wcsKernel))noteTree.setProperty("nativeWcsKernel",pitchAlgorithmName(*note.wcsKernel),nullptr);
                noteTree.setProperty("amplitudeEnvelopeBasePercent",
                                     note.amplitudeEnvelopeBasePercent, nullptr);
                noteTree.setProperty("utauFlagSplit", note.utauFlagSplit, nullptr);
                noteTree.setProperty("utauFlagCurveEnabled",
                                     note.utauFlagCurveEnabled, nullptr);
                if (trackIsDiffSinger(track))
                    noteTree.setProperty("diffSingerOffsetEnabled", note.utauFlagCurveEnabled, nullptr);
                noteTree.setProperty("utauSplice", note.utauSplice, nullptr);
                noteTree.setProperty("utauAutoPitchTransition",
                                     note.utauAutoPitchTransition, nullptr);
                if(note.utauPitchAttackOffset)noteTree.setProperty("utauPitchAttackOffset",*note.utauPitchAttackOffset,nullptr);
                noteTree.setProperty("nativeIndependentPitch", note.nativeIndependentPitch, nullptr);
                if(note.nativeLocalEnvelope)noteTree.setProperty("nativeLocalEnvelope",true,nullptr);
                noteTree.setProperty("nativeUnpitched", note.nativeUnpitched, nullptr);
                noteTree.setProperty("nativePitchHandlesPlaced", note.nativePitchHandlesPlaced, nullptr);
                if (note.pitchUserAuthored) noteTree.setProperty("pitchUserAuthored", true, nullptr);
                noteTree.setProperty("utauRegionFlags1", note.utauRegionFlags1, nullptr);
                noteTree.setProperty("utauRegionFlags2", note.utauRegionFlags2, nullptr);
                noteTree.setProperty("utauRegionFlags3", note.utauRegionFlags3, nullptr);
                noteTree.setProperty("utauRegionFlags4", note.utauRegionFlags4, nullptr);
                noteTree.setProperty("utauJieSplitSet", note.utauJieSplitSet, nullptr);
                noteTree.setProperty("utauJieSplit1", note.utauJieSplit1, nullptr);
                noteTree.setProperty("utauJieSplit2", note.utauJieSplit2, nullptr);
                noteTree.setProperty("utauJieSplit3", note.utauJieSplit3, nullptr);
                noteTree.setProperty("utauConsonantVelocity",
                                     note.utauConsonantVelocity, nullptr);
                noteTree.setProperty("utauConsonantVelocityInherited",
                    note.utauConsonantVelocity == inheritedUtauConsonantVelocity,
                    nullptr);
                if(note.importedConsonantVelocity)noteTree.setProperty("importedConsonantVelocity",*note.importedConsonantVelocity,nullptr);
        if(note.automaticConsonantVelocity)noteTree.setProperty("automaticConsonantVelocity",*note.automaticConsonantVelocity,nullptr);
                if(note.importedConsonantVelocityAmbiguous)noteTree.setProperty("importedConsonantVelocityAmbiguous",true,nullptr);
                if(clip.sourceFile.hasFileExtension("ustx")||track.ustxDefaultConsonantVelocity){
                    if(note.importedConsonantVelocityAmbiguous)noteTree.setProperty("ustxVelocityAmbiguous",true,nullptr);
                    else if(note.importedConsonantVelocity)noteTree.setProperty("ustxVelocity",*note.importedConsonantVelocity,nullptr);
                }
                noteTree.setProperty("utauPreutteranceOverrideEnabled",
                    note.utauPreutteranceOverrideEnabled, nullptr);
                noteTree.setProperty("utauPreutteranceSeconds",
                    note.utauPreutteranceSeconds, nullptr);
                noteTree.setProperty("utauOverlapOverrideEnabled",
                    note.utauOverlapOverrideEnabled, nullptr);
                noteTree.setProperty("utauOverlapSeconds",
                    note.utauOverlapSeconds, nullptr);
                noteTree.setProperty("utauStpSeconds", note.utauStpSeconds, nullptr);
                noteTree.setProperty("utauModulationPercent",note.utauModulationPercent,nullptr);
                noteTree.setProperty("ustSourceSection",note.ustSourceSection,nullptr);
                noteTree.setProperty("ustSourceSectionIndex",note.ustSourceSectionIndex,nullptr);
                noteTree.setProperty("ustBaseline",note.ustBaseline,nullptr);
                if (note.utauOto.enabled)
                {
                    noteTree.setProperty("utauOto", true, nullptr);
                    noteTree.setProperty("utauOtoOffsetMs", note.utauOto.offsetMs, nullptr);
                    noteTree.setProperty("utauOtoConsonantMs", note.utauOto.consonantMs, nullptr);
                    noteTree.setProperty("utauOtoCutoffMs", note.utauOto.cutoffMs, nullptr);
                    noteTree.setProperty("utauOtoPreutteranceMs", note.utauOto.preutteranceMs, nullptr);
                    noteTree.setProperty("utauOtoOverlapMs", note.utauOto.overlapMs, nullptr);
                    noteTree.setProperty("utauOtoOnsetMs", note.utauOto.onsetMs, nullptr);
                    noteTree.setProperty("utauOtoGlideMs", note.utauOto.glideMs, nullptr);
                    noteTree.setProperty("utauOtoNucleusMs", note.utauOto.nucleusMs, nullptr);
                    noteTree.setProperty("utauOtoHasRegions", note.utauOto.hasRegions, nullptr);
                    noteTree.setProperty("utauOtoClasses", note.utauOto.classes, nullptr);
                }
                noteTree.setProperty("startSeconds", note.startSeconds, nullptr);
                noteTree.setProperty("durationSeconds", note.durationSeconds, nullptr);
                // Imported score provenance (Melodyne's "intended note"). Only
                // written when the note really has one, so hand-drawn notes stay
                // small and a missing property means "no score".
                if (note.scoreBaseline.valid)
                {
                    noteTree.setProperty("scoreBaseline", true, nullptr);
                    noteTree.setProperty("scoreBaselineMidi", note.scoreBaseline.midi, nullptr);
                    noteTree.setProperty("scoreBaselineStartSeconds",
                                         note.scoreBaseline.startSeconds, nullptr);
                    noteTree.setProperty("scoreBaselineDurationSeconds",
                                         note.scoreBaseline.durationSeconds, nullptr);
                    noteTree.setProperty("scoreBaselineLabel", note.scoreBaseline.label, nullptr);
                    noteTree.setProperty("scoreBaselineKind",
                        pronunciationKindName(note.scoreBaseline.kind), nullptr);
                }
                noteTree.setProperty("consonantSeconds", note.consonantSeconds, nullptr);
                noteTree.setProperty("melodyneConsonantCandidate",
                    note.melodyneConsonantCandidate, nullptr);
                noteTree.setProperty("melodyneVowelNoteId",
                    note.melodyneVowelNoteId, nullptr);
                if(note.melodyneAttackSeconds>0.0)noteTree.setProperty("melodyneAttackSeconds",note.melodyneAttackSeconds,nullptr);
                if(note.consonantMergeId.isNotEmpty())noteTree.setProperty("consonantMergeId",note.consonantMergeId,nullptr);
                noteTree.setProperty("midiNote", note.midiNote, nullptr);
                noteTree.setProperty("sourceMidiCenter", note.sourceMidiCenter, nullptr);
                noteTree.setProperty("sourcePitchMeasured", note.sourcePitchMeasured, nullptr);
                if (note.nativeMaterialPitchVersion == 1)
                    noteTree.setProperty("nativeMaterialPitchVersion", 1, nullptr);
                noteTree.setProperty("modulation", note.modulation, nullptr);
                noteTree.setProperty("drift", note.drift, nullptr);
                if (note.bodyResidualScale != 1.f && NoteData::validBodyResidualScale(note.bodyResidualScale))
                    noteTree.setProperty("bodyResidualScale", note.bodyResidualScale, nullptr);
                noteTree.setProperty("tension", note.tension, nullptr);
                noteTree.setProperty("breath", note.breath, nullptr);
                noteTree.setProperty("formantSemitones", note.formantSemitones, nullptr);
                noteTree.setProperty("gain", note.gain, nullptr);
                if (note.gain == 0.f && note.gainBeforeAmplitudeMute > 0.f)
                    noteTree.setProperty("gainBeforeAmplitudeMute", note.gainBeforeAmplitudeMute, nullptr);
                noteTree.setProperty("attackSpeed", note.attackSpeed, nullptr);
                noteTree.setProperty("utauTailFadeMode",note.utauTailFadeMode,nullptr);
                noteTree.setProperty("utauTailFadeStartFraction",note.utauTailFade.startFraction,nullptr);
                noteTree.setProperty("utauTailFadeEndFraction",note.utauTailFade.endFraction,nullptr);
                noteTree.setProperty("utauTailFadeStartGain",note.utauTailFade.startGain,nullptr);
                noteTree.setProperty("utauTailFadeEndGain",note.utauTailFade.endGain,nullptr);
                noteTree.setProperty("utauTailFadeCurvePower",note.utauTailFade.curvePower,nullptr);
                noteTree.setProperty("utauHeadEnvelopeMode",note.utauTailFade.head.mode,nullptr);
                noteTree.setProperty("utauHeadEnvelopeStartFraction",note.utauTailFade.head.startFraction,nullptr);
                noteTree.setProperty("utauHeadEnvelopeEndFraction",note.utauTailFade.head.endFraction,nullptr);
                noteTree.setProperty("utauHeadEnvelopeStartGain",note.utauTailFade.head.startGain,nullptr);
                noteTree.setProperty("utauHeadEnvelopeEndGain",note.utauTailFade.head.endGain,nullptr);
                noteTree.setProperty("utauHeadEnvelopeCurvePower",note.utauTailFade.head.curvePower,nullptr);
                noteTree.setProperty("utauHeadEnvelopeCustomCurve",note.utauTailFade.head.customCurve,nullptr);
                noteTree.setProperty("utauHeadEnvelopeControl1Time",note.utauTailFade.head.control1Time,nullptr);
                noteTree.setProperty("utauHeadEnvelopeControl1Progress",note.utauTailFade.head.control1Progress,nullptr);
                noteTree.setProperty("utauHeadEnvelopeControl2Time",note.utauTailFade.head.control2Time,nullptr);
                noteTree.setProperty("utauHeadEnvelopeControl2Progress",note.utauTailFade.head.control2Progress,nullptr);
                noteTree.setProperty("utauTailFadeCustomCurve",note.utauTailFade.customCurve,nullptr);
                noteTree.setProperty("utauTailFadeControl1Time",note.utauTailFade.control1Time,nullptr);
                noteTree.setProperty("utauTailFadeControl1Progress",note.utauTailFade.control1Progress,nullptr);
                noteTree.setProperty("utauTailFadeControl2Time",note.utauTailFade.control2Time,nullptr);
                noteTree.setProperty("utauTailFadeControl2Progress",note.utauTailFade.control2Progress,nullptr);
                noteTree.setProperty("utauTailMixed",backend::mixedEnvelopeText(note.utauTailFade),nullptr);
                noteTree.setProperty("utauHeadMixed",backend::mixedEnvelopeText(note.utauTailFade.head),nullptr);
                noteTree.setProperty("nativeEnvelope",juce::JSON::toString(backend::nativeEnvelopeToVar(note.nativeEnvelope),true,17),nullptr);
                noteTree.setProperty("amplitudeEnvelopeBase",
                                     note.amplitudeEnvelopeBasePercent, nullptr);
                if(!note.cvvcBoundaries.empty())noteTree.setProperty("cvvcBoundaries",
                    juce::JSON::toString(backend::cvvcBoundariesToVar(note.cvvcBoundaries),true,17),nullptr);
                if(!note.cvvcEnvelopes.empty())noteTree.setProperty("cvvcEnvelopes",
                    juce::JSON::toString(backend::cvvcEnvelopesToVar(note.cvvcEnvelopes),true,17),nullptr);
                if(includeDerived&&note.cvvcPhonemeCache.isNotEmpty())
                    noteTree.setProperty("cvvcPhonemeCache",note.cvvcPhonemeCache,nullptr);
                noteTree.setProperty("robustPitchCurve", note.robustPitchCurve, nullptr);
                noteTree.setProperty("connectedToPrevious", note.connectedToPrevious, nullptr);
                noteTree.setProperty("connectedToNext", note.connectedToNext, nullptr);
                 noteTree.setProperty("softSeparationOriginally", note.softSeparationOriginally, nullptr);
                 if (note.originallySoftNextNoteId.isNotEmpty())
                     noteTree.setProperty("originallySoftNextNoteId", note.originallySoftNextNoteId, nullptr);
                 if (note.originallySoftPreviousNoteId.isNotEmpty())
                     noteTree.setProperty("originallySoftPreviousNoteId", note.originallySoftPreviousNoteId, nullptr);
                for (const auto& point : note.contour)
                {
                    juce::ValueTree pointTree("PitchPoint");
                    pointTree.setProperty("timeSeconds", point.timeSeconds, nullptr);
                    pointTree.setProperty("relativeCents", point.relativeCents, nullptr);
                    pointTree.setProperty("withoutVibratoCents", point.withoutVibratoCents, nullptr);
                    pointTree.setProperty("voiced", point.voiced, nullptr);
                    pointTree.setProperty("manualTargetCents", point.manualTargetCents, nullptr);
                    pointTree.setProperty("hasManualTarget", point.hasManualTarget, nullptr);
                    noteTree.addChild(pointTree, -1, nullptr);
                }
                const auto writePitchPoint = [&](const PitchCurveEditPoint& point, const char* type)
                {
                    juce::ValueTree pointTree(type);
                    if(point.highPrecisionBezier)pointTree.setProperty("highPrecisionBezier",true,nullptr);
                    pointTree.setProperty("timeSeconds", point.timeSeconds, nullptr);
                    pointTree.setProperty("targetMidi", point.targetMidi, nullptr);
                    pointTree.setProperty("shape", pitchCurveShapeName(point.shape), nullptr);
                    pointTree.setProperty("bezierX1", point.bezierX1, nullptr);
                    pointTree.setProperty("bezierY1", point.bezierY1, nullptr);
                    pointTree.setProperty("bezierX2", point.bezierX2, nullptr);
                    pointTree.setProperty("bezierY2", point.bezierY2, nullptr);
                    if (point.diffSingerRestoreSupport)
                        pointTree.setProperty("diffSingerRestoreSupport", true, nullptr);
                    noteTree.addChild(pointTree, -1, nullptr);
                };
                for (const auto& point : note.pitchControlPoints) writePitchPoint(point, "PitchControlPoint");
                for (const auto& point : note.nativeAuthorPitchBaseline) writePitchPoint(point, "NativeAuthorPitchBaselinePoint");
                if (!note.diffSingerPitchReference.empty() && note.diffSingerPitchReferenceFromSavedPitch)
                    noteTree.setProperty("diffSingerPitchReferenceFromSavedPitch", true, nullptr);
                for (const auto& point : note.diffSingerPitchOffset)
                {
                    juce::ValueTree pointTree("DiffSingerPitchOffsetPoint");
                    pointTree.setProperty("timeSeconds",point.timeSeconds,nullptr);
                    pointTree.setProperty("semitones",point.targetMidi,nullptr);
                    noteTree.addChild(pointTree,-1,nullptr);
                }
                for (const auto& point : note.diffSingerPitchReference)
                {
                    juce::ValueTree pointTree("DiffSingerPitchReferencePoint");
                    if(point.highPrecisionBezier)pointTree.setProperty("highPrecisionBezier",true,nullptr);
                    pointTree.setProperty("timeSeconds", point.timeSeconds, nullptr);
                    pointTree.setProperty("targetMidi", point.targetMidi, nullptr);
                    pointTree.setProperty("shape", pitchCurveShapeName(point.shape), nullptr);
                    pointTree.setProperty("bezierX1", point.bezierX1, nullptr);
                    pointTree.setProperty("bezierY1", point.bezierY1, nullptr);
                    pointTree.setProperty("bezierX2", point.bezierX2, nullptr);
                    pointTree.setProperty("bezierY2", point.bezierY2, nullptr);
                    noteTree.addChild(pointTree, -1, nullptr);
                }
                for (const auto& point : note.amplitudeEnvelope)
                {
                    juce::ValueTree pointTree("AmplitudeEnvelopePoint");
                    pointTree.setProperty("timeSeconds", point.timeSeconds, nullptr);
                    pointTree.setProperty("gainDb", point.gainDb, nullptr);
                    if (point.linearToNext)
                        pointTree.setProperty("linearToNext", true, nullptr);
                    if (point.nativeSeamAnchor) pointTree.setProperty("nativeSeamAnchor", true, nullptr);
                    if(point.autoFade!=backend::AutoFadeSide::none)
                        pointTree.setProperty("autoFadeSide",static_cast<int>(point.autoFade),nullptr);
                    noteTree.addChild(pointTree, -1, nullptr);
                }
                for (const auto& segment : note.nativeSegments)
                {
                    juce::ValueTree segmentTree("NativeSegment");
                    segmentTree.setProperty("id", segment.id, nullptr);
                    segmentTree.setProperty("alias", segment.alias, nullptr);
                    segmentTree.setProperty("role", nativeSegmentRoleName(segment.role), nullptr);
                    segmentTree.setProperty("sourceStartSeconds", segment.sourceStartSeconds, nullptr);
                    segmentTree.setProperty("sourceEndSeconds", segment.sourceEndSeconds, nullptr);
                    segmentTree.setProperty("provenance", segment.provenance, nullptr);
                    segmentTree.setProperty("confidence", segment.confidence, nullptr);
                    segmentTree.setProperty("alignmentSeconds", segment.alignmentSeconds, nullptr);
                    segmentTree.setProperty("overlapSeconds", segment.overlapSeconds, nullptr);
                    segmentTree.setProperty("stretchable", segment.stretchable, nullptr);
                    segmentTree.setProperty("stretchWeight", segment.stretchWeight, nullptr);
                    noteTree.addChild(segmentTree, -1, nullptr);
                }
                for (const auto& curve : note.utauFlagCurves)
                {
                    if (curve.points.empty() && curve.flag.startsWith("HIFI:")) {
                        juce::ValueTree overrideTree("FlagCurveOverride");
                        overrideTree.setProperty("flag",curve.flag,nullptr);
                        noteTree.addChild(overrideTree,-1,nullptr);
                    }
                for (const auto& point : curve.points)
                {
                    juce::ValueTree pointTree("FlagCurvePoint");
                    pointTree.setProperty("flag", curve.flag, nullptr);
                    pointTree.setProperty("timeSeconds", point.timeSeconds, nullptr);
                    pointTree.setProperty("value", point.value, nullptr);
                    pointTree.setProperty("shape", pitchCurveShapeName(point.shape),
                                          nullptr);
                    pointTree.setProperty("bezierX1", point.bezierX1, nullptr);
                    pointTree.setProperty("bezierY1", point.bezierY1, nullptr);
                    pointTree.setProperty("bezierX2", point.bezierX2, nullptr);
                    pointTree.setProperty("bezierY2", point.bezierY2, nullptr);
                    noteTree.addChild(pointTree, -1, nullptr);
                }
                }
                for (const auto marker : note.sibilantMarkers)
                {
                    juce::ValueTree markerTree("Sibilant");
                    markerTree.setProperty("timeSeconds", marker, nullptr);
                    noteTree.addChild(markerTree, -1, nullptr);
                }
                clipTree.addChild(noteTree, -1, nullptr);
            }
            if(!clip.parts.empty())
            {
                const auto partsBegin=codecTrace?projectCodecTraceNow():0.;
                ProjectModel partsModel;
                partsModel.project.tracks.clear();
                TrackData sources;sources.id="sources";sources.clips=clip.parts;
                partsModel.project.tracks.push_back(std::move(sources));
                // The sub-tree reads this instance's own state; no copy needed.
                partsModel.codecStateView=&partsModel.project;
                juce::ValueTree partsTree("ClipParts");
                partsTree.addChild(partsModel.toValueTree(projectFile,includeDerived),-1,nullptr);
                clipTree.addChild(partsTree,-1,nullptr);
                if(codecTrace){partsMs+=projectCodecTraceNow()-partsBegin;++partsSubtrees;}
            }
            trackTree.addChild(clipTree, -1, nullptr);
        }
        root.addChild(trackTree, -1, nullptr);
    }
    if(codecTrace)
    {
        --projectCodecTraceDepth();
        if(myDepth==0)
            projectCodecTraceLine("codec "+projectCodecShape(data)
                +" snapshot_copy_ms="+juce::String(bodyBegin-snapshotBegin,3)
                +" body_ms="+juce::String(projectCodecTraceNow()-bodyBegin,3)
                +" parts_subtrees="+juce::String(partsSubtrees)
                +" parts_ms="+juce::String(partsMs,3));
    }
    return root;
}

static juce::String migrateWcsFlagNames(int dialect, const juce::String& value)
{
    juce::String result;
    for (int i=0; i<value.length(); ++i) {
        const auto c=value[i], next=value[i+1];
        if (c=='M' && (next=='g' || next=='c')) {
            result+=(next=='g' ? "NG" : "NC");
            ++i;
            continue;
        }
        result+=c;
        if (c=='M' && juce::CharacterFunctions::isLetter(next)) {
            result+=(dialect<2 && (next=='o'||next=='t'||next=='b')) ? juce::CharacterFunctions::toUpperCase(next) : next;
            ++i;
        } else if (c=='T' && next=='M') {
            result+=next;
            ++i;
        }
    }
    return result;
}

// Old NG/NC noise controls have no native dev tone lane. Preserve their raw
// tokens, but do not let them suppress supported controls in the same string.
static bool readStoredWcsTone(const juce::String& raw,backend::WcsNativeFlagValues& values)
{
    if(backend::parseWcsNativeFlags(raw,values))return true;
    if(!raw.contains("NG")&&!raw.contains("NC"))return false;
    juce::String supported;
    const auto* p=raw.toRawUTF8();
    while(*p){
        while(*p==' '||*p=='\t'||*p==',')++p;
        if(!*p)break;
        const auto* start=p;
        while((*p>='A'&&*p<='Z')||(*p>='a'&&*p<='z'))++p;
        if(start==p)return false;
        const bool inactive=p-start==2&&start[0]=='N'&&(start[1]=='G'||start[1]=='C');
        char* end=nullptr;const auto value=std::strtod(p,&end);
        if(end==p||!std::isfinite(value))return false;
        if(!inactive)supported+=juce::String::fromUTF8(start,int(end-start))+",";
        p=end;
    }
    return backend::parseWcsNativeFlags(supported,values);
}

ProjectData ProjectModel::fromValueTree(const juce::ValueTree& root,
                                        const juce::File& projectFile)
{
    ProjectData data;
    data.hamoodState=root["hamoodState"].toString();
    const int dialect = int(root.getProperty("wcsFlagDialect", 1));
    const bool oldWcsDialect = dialect < 3;
    juce::File defaultResampler;
    if (oldWcsDialect) {
        juce::PropertiesFile::Options options;
        options.applicationName="HachiShifterNext"; options.filenameSuffix="settings";
        options.folderName=juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR","HachiShifterNext");
        options.osxLibrarySubFolder="Application Support";
        options.storageFormat=juce::PropertiesFile::storeAsXML;
        juce::PropertiesFile settings(options);
        const auto path=settings.getValue("algorithm.utauResampler").trim().unquoted();
        if(juce::File::isAbsolutePath(path))defaultResampler=juce::File(path);
    }
    const auto projectDirectory = projectFile.getParentDirectory();
    std::map<juce::String, juce::File> recursiveMedia;
    auto indexedMedia = false;
    const auto resolveSource = [&](const juce::ValueTree& clipTree)
    {
        const auto storedPath = clipTree.getProperty("sourceFile").toString();
        juce::File source(storedPath);
        if (source.existsAsFile()) return source;
        const auto relative = clipTree.getProperty("sourceFileRelative").toString();
        if (relative.isNotEmpty())
        {
            const auto candidate = projectDirectory.getChildFile(relative);
            if (candidate.existsAsFile()) return candidate;
        }
        const auto fileName = source.getFileName();
        if (fileName.isNotEmpty())
        {
            const auto besideProject = projectDirectory.getChildFile(fileName);
            if (besideProject.existsAsFile()) return besideProject;
            if (!indexedMedia && projectDirectory.isDirectory())
            {
                indexedMedia = true;
                juce::Array<juce::File> files;
                projectDirectory.findChildFiles(files, juce::File::findFiles, true);
                for (const auto& file : files)
                    recursiveMedia.try_emplace(file.getFileName().toLowerCase(), file);
            }
            if (const auto found = recursiveMedia.find(fileName.toLowerCase());
                found != recursiveMedia.end()) return found->second;
        }
        return source;
    };
    data.name = root.getProperty("name", "Untitled").toString();
    data.bpm = static_cast<double>(root.getProperty("bpm", 120.0));
    data.beatOriginSeconds = static_cast<double>(root.getProperty("beatOriginSeconds", 0.0));
    data.numerator = static_cast<int>(root.getProperty("numerator", 4));
    data.denominator = static_cast<int>(root.getProperty("denominator", 4));
    data.gridDivision = root.getProperty("gridDivision", "1/16").toString();
    data.noteEditDivision = juce::jlimit(2, 128,
        static_cast<int>(root.getProperty("noteEditDivision", 64)));
    data.baseScale = root.getProperty("baseScale", "C").toString();
    data.pitchGrid = PitchGrid::fromToken(root.getProperty("pitchGrid", "chromatic").toString());
    data.referencePitchHz = std::clamp(static_cast<double>(root.getProperty("referencePitchHz", 440.0)), 300.0, 600.0);
    data.assetManagerVisible = static_cast<bool>(root.getProperty("assetManagerVisible", false));
    data.materialBrowserState=root.getProperty("materialBrowserState").toString();

    for (const auto child : root)
        if (child.hasType("TempoChange"))
        {
            const auto position = std::max(0.0,
                static_cast<double>(child.getProperty("quarterPosition", 0.0)));
            const auto tempo = juce::jlimit(20.0, 400.0,
                static_cast<double>(child.getProperty("bpm", data.bpm)));
            if (position > 1.0e-7) data.tempoChanges.push_back({ position, tempo });
        }
    std::stable_sort(data.tempoChanges.begin(), data.tempoChanges.end(),
        [](const auto& left, const auto& right)
        {
            return left.quarterPosition < right.quarterPosition;
        });

    for(const auto archiveTree:root)if(archiveTree.hasType("ConsonantMerge"))
    {NativeConsonantMergeRecord record;juce::String issue;if(nativeConsonantMergeFromTree(archiveTree,record,issue))data.consonantMerges.push_back(std::move(record));}
    for(const auto annotationTree:root)if(annotationTree.hasType("LogicalTransition"))
    {NativeLogicalTransition annotation;juce::String issue;if(nativeLogicalTransitionFromTree(annotationTree,annotation,issue))data.logicalTransitions.push_back(std::move(annotation));}
    for(const auto groupTree:root)if(groupTree.hasType("NativeVirtualGroup"))
    {NativeVirtualGroup group;juce::String issue;if(nativeVirtualGroupFromTree(groupTree,group,issue))data.nativeVirtualGroups.push_back(std::move(group));}
    for (const auto connectionTree : root)
        if (connectionTree.hasType("NativeConnection"))
        {
            NativeConnection connection;
            connection.id = connectionTree.getProperty("id").toString();
            connection.leftNoteId = connectionTree.getProperty("leftNoteId").toString();
            connection.rightNoteId = connectionTree.getProperty("rightNoteId").toString();
            connection.type = connectionTree.getProperty("type", "pitch-and-amplitude").toString();
            connection.boundarySeconds = static_cast<double>(
                connectionTree.getProperty("boundarySeconds", 0.0));
            connection.pitchCurveEndpointRelative=static_cast<bool>(connectionTree.getProperty("pitchCurveEndpointRelative",false));
            connection.pitchStartOffsetSeconds=static_cast<double>(connectionTree.getProperty("pitchStartOffsetSeconds",-.05));
            connection.pitchEndOffsetSeconds=static_cast<double>(connectionTree.getProperty("pitchEndOffsetSeconds",.05));
            for (const auto pointTree : connectionTree)
            {
                if (pointTree.hasType("PitchCurvePoint"))
                    connection.pitchCurve.push_back({
                        static_cast<double>(pointTree.getProperty("timeSeconds", 0.0)),
                        static_cast<float>(pointTree.getProperty("targetMidi", 60.0)),
                        parsePitchCurveShape(pointTree.getProperty("shape", "natural").toString()),
                        static_cast<float>(pointTree.getProperty("bezierX1", 0.33)),
                        static_cast<float>(pointTree.getProperty("bezierY1", 0.0)),
                        static_cast<float>(pointTree.getProperty("bezierX2", 0.67)),
                        static_cast<float>(pointTree.getProperty("bezierY2", 1.0)),false,
                        static_cast<bool>(pointTree.getProperty("highPrecisionBezier",false)) });
                else if (pointTree.hasType("AmplitudeCurvePoint"))
                    connection.amplitudeCurve.push_back({
                        static_cast<double>(pointTree.getProperty("timeSeconds", 0.0)),
                        static_cast<float>(pointTree.getProperty("gainDb", 0.0)) });
            }
            data.nativeConnections.push_back(std::move(connection));
        }

    for (const auto trackTree : root)
    {
        if (!trackTree.hasType("Track")) continue;
        TrackData track;
        if(trackTree.hasProperty("trackType"))
        {
            // The load entry validates explicit types before any conversion,
            // including nested source-part trees. Missing remains legacy input.
            track.trackType=parseTrackType(trackTree.getProperty("trackType").toString());
        }
        track.id = trackTree.getProperty("id").toString();
        track.name = trackTree.getProperty("name").toString();
        track.accompaniment = static_cast<bool>(trackTree.getProperty("accompaniment", false));
        track.compose = !track.accompaniment && static_cast<bool>(trackTree.getProperty("compose", true));
        track.muted = static_cast<bool>(trackTree.getProperty("muted", false));
        track.solo = static_cast<bool>(trackTree.getProperty("solo", false));
        track.referenceOnly =
            !track.accompaniment && static_cast<bool>(trackTree.getProperty("referenceOnly", false));
        track.scoreReferenceOnly =
            !track.accompaniment && static_cast<bool>(trackTree.getProperty("scoreReferenceOnly", false));
        if(track.scoreReferenceOnly){track.compose=false;track.referenceOnly=false;}
        track.referenceTrackId = trackTree.getProperty("referenceTrackId", "").toString();
        if(track.referenceTrackId == track.id) track.referenceTrackId.clear();
        track.volume = static_cast<float>(trackTree.getProperty("volume", 1.0));
        std::vector<GainEnvelopePoint> legacyTrackEnvelope;
        for (const auto pointTree : trackTree)
            if (pointTree.hasType("TrackGainPoint"))
                legacyTrackEnvelope.push_back({static_cast<double>(pointTree.getProperty("timeSeconds", 0.0)),
                    static_cast<float>(pointTree.getProperty("gainDb", 0.0))});
        legacyTrackEnvelope = normaliseTrackGainEnvelope(std::move(legacyTrackEnvelope));
        track.pan = static_cast<float>(trackTree.getProperty("pan", 0.0));
        track.smoothOverlaps = static_cast<bool>(trackTree.getProperty("smoothOverlaps", false));
        track.allowNativeAudioOverlap=static_cast<bool>(trackTree.getProperty("allowNativeAudioOverlap",false));
        track.normalizeVolume = static_cast<bool>(trackTree.getProperty("normalizeVolume", false));
        track.nsfSmoothPitchTransitions = static_cast<bool>(trackTree.getProperty("nsfSmoothPitchTransitions", true));
        track.nsfNoiseProtection = static_cast<bool>(trackTree.getProperty("nsfNoiseProtection", false));
        track.nsfHnsepEnabled = static_cast<bool>(trackTree.getProperty("nsfHnsepEnabled", false));
        track.nativeNsfAudio = static_cast<bool>(trackTree.getProperty("nativeNsfAudio", false));
        track.voicebankDirectory = juce::File(
            trackTree.getProperty("voicebankDirectory").toString());
        track.utauConsonantVelocity = static_cast<int>(
            trackTree.getProperty("utauConsonantVelocity", 100));
        if(trackTree.hasProperty("ustxDefaultVelocity")){
            const double exact=trackTree.getProperty("ustxDefaultVelocity");
            if(std::isfinite(exact)&&std::abs(exact)<=1.e9)track.ustxDefaultConsonantVelocity=exact;
        }
        track.utauGlobalFlags = trackTree.getProperty("utauGlobalFlags").toString();
        track.utauPianoPreview=bool(trackTree.getProperty("utauPianoPreview",true));
        track.ustSourceDocument=trackTree.getProperty("ustSourceDocument").toString();
        track.ustSourceBytes=trackTree.getProperty("ustSourceBytes").toString();
        track.ustSourceEncoding=trackTree.getProperty("ustSourceEncoding").toString();
        track.ustSourceBom=(bool)trackTree.getProperty("ustSourceBom",false);
        track.ustBaseline=trackTree.getProperty("ustBaseline").toString();
        track.diffSingerLanguage = trackTree.getProperty("diffSingerLanguage", "zh").toString();
        track.diffSingerSpeaker = trackTree.getProperty("diffSingerSpeaker").toString();
        track.diffSingerDictionary = trackTree.getProperty("diffSingerDictionary").toString();
        track.chineseCvvc = trackTree.getProperty("utauPhonemizer", "manual").toString() == "zh-cvvc";
        track.cvvcCurveCrossfade = trackTree.getProperty("cvvcCrossfade", "linear").toString()=="curve";
        // A project written before 谋 carries only the flag.
        track.previousUtauMode=parseUtauMode(trackTree.getProperty("previousUtauMode","mou").toString());
        const auto pitchSource=trackTree.getProperty("scorePitchSource").toString();
        if(pitchSource=="utau")track.scorePitchSource=ScorePitchSource::utau;
        if(pitchSource=="diffsinger")track.scorePitchSource=ScorePitchSource::diffSinger;
        const auto alternate=trackTree.getProperty("alternateVoicebankDirectory").toString();
        if(juce::File::isAbsolutePath(alternate))track.alternateVoicebankDirectory=juce::File(alternate);
        if(!track.alternateVoicebankDirectory.isDirectory()){
            const auto relative=trackTree.getProperty("alternateVoicebankDirectoryRelative").toString();
            if(relative.isNotEmpty()&&projectDirectory.getChildFile(relative).isDirectory())
                track.alternateVoicebankDirectory=projectDirectory.getChildFile(relative);
        }
        track.utauMode = trackTree.hasProperty("utauMode")
            ? parseUtauMode(trackTree.getProperty("utauMode", "").toString())
            : (static_cast<bool>(trackTree.getProperty("utauFourRegion", false))
                   ? UtauMode::jie : UtauMode::classic);
        if (!track.voicebankDirectory.isDirectory())
        {
            const auto relative = trackTree.getProperty("voicebankDirectoryRelative").toString();
            if (relative.isNotEmpty())
            {
                const auto candidate = projectDirectory.getChildFile(relative);
                if (candidate.isDirectory()) track.voicebankDirectory = candidate;
            }
        }
        // Compatibility is read-only: the old name is not a selectable engine.
        const auto storedPitch=trackTree.getProperty("pitchAlgorithm").toString();
        track.pitchAlgorithm=storedPitch=="llsm2"?PitchAlgorithm::wcsK2:
            parsePitchAlgorithm(storedPitch).value_or(defaultPitchAlgorithm());
        track.outputEngine = parseUtauOutputEngine(trackTree.getProperty("outputEngine").toString());
        const auto engineFile = [&](const char* key) {
            juce::File file(trackTree.getProperty(key).toString());
            const auto relative = trackTree.getProperty(juce::String(key) + "Relative").toString();
            if (!file.existsAsFile() && relative.isNotEmpty()) {
                const auto candidate = projectDirectory.getChildFile(relative);
                if (candidate.existsAsFile()) file = candidate;
            }
            return file;
        };
        track.outputResampler = engineFile("outputResampler");
        track.outputWavtool = engineFile("outputWavtool");
        const auto flagEngine=effectiveUtauResampler(track,defaultResampler);
        const bool oldWcsTrack=oldWcsDialect&&(flagEngine==juce::File{}||
            flagEngine.getFileNameWithoutExtension().startsWithIgnoreCase("WCSNDM"));
        if(oldWcsTrack)track.utauGlobalFlags=migrateWcsFlagNames(dialect,track.utauGlobalFlags);
        if (!track.trackType && !track.nativeNsfAudio && !trackTree.hasProperty("outputEngine") && track.pitchAlgorithm == PitchAlgorithm::nsfHifigan
            && !track.accompaniment && (utauModeUsesRegions(track.utauMode) || track.voicebankDirectory != juce::File{})
            && !track.voicebankDirectory.getChildFile("dsconfig.yaml").existsAsFile()) {
            track.pitchAlgorithm = PitchAlgorithm::utau;
            track.outputEngine = UtauOutputEngine::pcNsfHifigan;
        }
        if (!track.trackType&&track.voicebankDirectory.getChildFile("dsconfig.yaml").existsAsFile()) track.utauMode = UtauMode::mou;
        if(!track.trackType)track.trackType=effectiveTrackType(track);
        track.stretchAlgorithm = parseStretchAlgorithm(trackTree.getProperty("stretchAlgorithm", "melodyne-hybrid").toString());
        track.mld5UseNativeGrid=bool(trackTree.getProperty("mld5UseNativeGrid",false));
        track.referencePitchHz=std::clamp(static_cast<double>(trackTree.getProperty("referencePitchHz",data.referencePitchHz)),300.0,600.0);
        track.renderOrder = trackTree.hasProperty("renderOrder")
            ? parseRenderOrder(trackTree.getProperty("renderOrder").toString())
            : defaultRenderOrder();
        track.mergeContiguousSource = static_cast<bool>(trackTree.getProperty("mergeContiguousSource", false));
        // A persisted renderOrder IS a decided policy: re-deriving it would make
        // a project render in a different order after it was saved. Previously a
        // freshly created lane stored stretch-splice-then-pitch together with
        // mld5RenderPolicyInitialized=false, and initialiseMld5RenderPolicy then
        // overwrote it with process-then-splice on every load -- the save/reload
        // round trip silently changed what the project sounds like.
        // Keep an explicit false as well as an explicit true. A WORLD lane
        // that has never used MLD must still get its first-use defaults after
        // reopening. A persisted layout is never recomputed during the read.
        const bool savedLayout=trackTree.hasProperty("renderOrder")||trackTree.hasProperty("mergeContiguousSource");
        track.mld5RenderPolicyInitialized=bool(trackTree.getProperty("mld5RenderPolicyInitialized",
            savedLayout&&(track.pitchAlgorithm==PitchAlgorithm::mld5||track.pitchAlgorithm==PitchAlgorithm::mld3
                ||track.pitchAlgorithm==PitchAlgorithm::mld3Smooth)));
        if(!savedLayout)initialiseMld5RenderPolicy(track);
        if (trackTree.hasProperty("spliceLanes"))
        {
            const auto kinds = juce::StringArray::fromTokens(trackTree.getProperty("spliceLanes").toString(), ",", "");
            if (!kinds.isEmpty() && kinds.size() <= 3)
            {
                track.spliceLayoutExplicit=true;
                track.spliceLanes.clear();
                for (const auto& kind : kinds)
                    track.spliceLanes.push_back(kind == "raw" ? SpliceKind::raw
                        : kind == "transition" ? SpliceKind::transition : SpliceKind::normal);
            }
        }

        for (const auto clipTree : trackTree)
        {
            if (!clipTree.hasType("Clip")) continue;
            ClipData clip;
            clip.id = clipTree.getProperty("id").toString();
            clip.materialSourceFingerprint=clipTree.getProperty("materialSourceFingerprint").toString();
            clip.followsWrenchRegions=bool(clipTree.getProperty("followsWrenchRegions",false));
            clip.materialSourceUsageGroupId=clipTree.getProperty("materialSourceUsageGroupId").toString();
            clip.materialSourceAnalysisPending=static_cast<bool>(clipTree.getProperty("materialSourceAnalysisPending",false));
            clip.materialSourceResumeMuted=static_cast<bool>(clipTree.getProperty("materialSourceResumeMuted",false));
            clip.sourceFile = resolveSource(clipTree);
            clip.startSeconds = static_cast<double>(clipTree.getProperty("startSeconds", 0.0));
            clip.sourceOffsetSeconds = static_cast<double>(clipTree.getProperty("sourceOffsetSeconds", 0.0));
            clip.sourceDurationSeconds = static_cast<double>(clipTree.getProperty("sourceDurationSeconds", 0.0));
            clip.durationSeconds = static_cast<double>(clipTree.getProperty("durationSeconds", 1.0));
            // The original audio window may extend past a shortened edit area.
            clip.audioStartSeconds = static_cast<double>(clipTree.getProperty("audioStartSeconds", 0.0));
            if(!std::isfinite(clip.audioStartSeconds)||clip.audioStartSeconds<0)clip.audioStartSeconds=0;
            clip.audioDurationSeconds = static_cast<double>(clipTree.getProperty("audioDurationSeconds", -1.0));
            if(!std::isfinite(clip.audioDurationSeconds)||clip.audioDurationSeconds<0)clip.audioDurationSeconds=-1.;
            clip.fadeInSeconds = static_cast<double>(clipTree.getProperty("fadeInSeconds", 0.0));
            clip.fadeOutSeconds = static_cast<double>(clipTree.getProperty("fadeOutSeconds", 0.0));
            clip.crossfadeInSeconds = static_cast<double>(clipTree.getProperty("crossfadeInSeconds", 0.0));
            clip.crossfadeOutSeconds = static_cast<double>(clipTree.getProperty("crossfadeOutSeconds", 0.0));
            clip.gain = static_cast<float>(clipTree.getProperty("gain", 1.0));
            readClipGainEnvelope(clipTree,clip);
            if(!legacyTrackEnvelope.empty())
            {
                auto local=legacyTrackEnvelope;shiftGainEnvelope(local,-clip.startSeconds);
                if(clip.gainEnvelope.empty()){clip.gainEnvelope=std::move(local);anchorClipGainEnvelope(clip);}
                else clip.inheritedGainEnvelopes.push_back(std::move(local));
            }
            clip.muted = static_cast<bool>(clipTree.getProperty("muted", false));
            clip.showNoteHints = static_cast<bool>(clipTree.getProperty("showNoteHints", false));
            clip.showNormalDisplay = static_cast<bool>(clipTree.getProperty("showNormalDisplay", false));
            clip.nativeAudioLinked = static_cast<bool>(clipTree.getProperty("nativeAudioLinked", false));
            clip.spliceLane = static_cast<int>(clipTree.getProperty("spliceLane", 0));
            clip.spliceLaneAssigned=clipTree.hasProperty("spliceLane");
            if (!splice::validLane(track.spliceLanes, clip.spliceLane)) clip.spliceLane = 0;
            clip.spliceImported = static_cast<bool>(clipTree.getProperty("spliceImported", false));
            readNativeTrimReference(clipTree,clip);
            const auto original=clipTree.getChildWithName("Mld5OriginalAnalysis");
            if(original.isValid())clip.mld5OriginalAnalysis=mld5OriginalAnalysisFromValueTree(original);
            clip.glideConnectedToNext = static_cast<bool>(
                clipTree.getProperty("glideConnectedToNext", false));
            clip.glideConnectedFromPrevious = static_cast<bool>(
                clipTree.getProperty("glideConnectedFromPrevious", false));

            for (const auto noteTree : clipTree)
            {
                if(noteTree.hasType("ClipParts"))
                {
                    auto sources=fromValueTree(noteTree.getChild(0),projectFile);
                    if(!sources.tracks.empty())clip.parts=std::move(sources.tracks.front().clips);
                    continue;
                }
                if (noteTree.hasType("SourceTimePoint"))
                {
                    clip.sourceTimeMap.push_back({
                        static_cast<double>(noteTree.getProperty("targetSeconds", 0.0)),
                        static_cast<double>(noteTree.getProperty("sourceSeconds", 0.0)),
                        bool(noteTree.getProperty("timeHandle",false)),double(noteTree.getProperty("handleRest",-1.)) });
                    continue;
                }
                if (!noteTree.hasType("Note")) continue;
                NoteData note;
                note.id = noteTree.getProperty("id").toString();
                note.clipPartId = noteTree.getProperty("clipPartId").toString();
                note.label = noteTree.getProperty("label").toString();
                note.materialAudioId = noteTree.getProperty("materialAudioId").toString();
                note.materialRegionId = noteTree.getProperty("materialRegionId").toString();
                note.materialBoundAlias=noteTree.getProperty("materialBoundAlias").toString();
                note.materialAliasFollowsPrimary=static_cast<bool>(noteTree.getProperty("materialAliasFollowsPrimary",true));
                // Old files cannot distinguish renamed project labels from a
                // source alias. Preserve their display conservatively until an
                // explicit source/alias choice supplies the missing intent.
                note.materialLabelFollowsAlias=static_cast<bool>(noteTree.getProperty("materialLabelFollowsAlias",note.materialAudioId.isEmpty()));
                note.materialTargetPitchLocked=static_cast<bool>(noteTree.getProperty("materialTargetPitchLocked",false));
                note.nativeScoreMaterialAligned=static_cast<bool>(noteTree.getProperty("nativeScoreMaterialAligned",false));
                note.nativeSourceTrendTranspose=static_cast<bool>(noteTree.getProperty("nativeSourceTrendTranspose",false));
                note.pitchSupportAuthored=static_cast<bool>(noteTree.getProperty("pitchSupportAuthored",false));
                note.materialSourceStartSeconds = static_cast<double>(noteTree.getProperty("materialSourceStartSeconds", -1.0));
                note.materialSourceEndSeconds = static_cast<double>(noteTree.getProperty("materialSourceEndSeconds", -1.0));
                note.materialLocalOverride = static_cast<bool>(noteTree.getProperty("materialLocalOverride", false));
                note.materialReferenceUnresolved = static_cast<bool>(noteTree.getProperty("materialReferenceUnresolved", false));
                if (const auto* aliases = noteTree.getProperty("materialAdditionalAliases").getArray())
                    for (const auto& alias : *aliases) note.materialAdditionalAliases.add(alias.toString());
                note.materialConnectedNextRegionId = noteTree.getProperty("materialConnectedNextRegionId").toString();
                if(noteTree.hasProperty("pronunciationKind"))
                    note.pronunciationKind=parsePronunciationKind(noteTree.getProperty("pronunciationKind").toString());
                else if(static_cast<bool>(noteTree.getProperty("materialTransitionPronunciation",false)))
                    note.pronunciationKind=PronunciationKind::transition;
                else
                {
                    // Legacy role is INTERNAL metadata and is parsed separately
                    // below. Only old breath/transition identity is recovered;
                    // old consonant/vowel elements remain structurally untouched.
                    const auto legacyRole=parseNativeSegmentRole(noteTree.getProperty("nativeRole","unknown").toString());
                    note.pronunciationKind=legacyRole==NativeSegmentRole::breath?PronunciationKind::breath
                        :legacyRole==NativeSegmentRole::transition?PronunciationKind::transition:PronunciationKind::normal;
                }
                note.simplifiedConsonant=static_cast<bool>(noteTree.getProperty("simplifiedConsonant",false));
                note.vowelSplitsExplicit=static_cast<bool>(noteTree.getProperty("vowelSplitsExplicit",false));
                if(noteTree.hasProperty("nativeTransition")){NativeTransitionShape shape;juce::String problem;if(nativeTransitionShapeFromValue(noteTree.getProperty("nativeTransition"),shape,problem))note.nativeTransition=std::move(shape);}
                if(noteTree.hasProperty("nativePronunciationEdges"))
                {
                    NativePronunciationEdges profile;juce::String profileError;
                    if(nativePronunciationEdgesFromValue(noteTree.getProperty("nativePronunciationEdges"),profile,profileError))note.nativePronunciationEdges=std::move(profile);
                }
                note.nativeRole = parseNativeSegmentRole(
                    noteTree.getProperty("nativeRole", "unknown").toString());
                note.nativeProvenance = noteTree.getProperty("nativeProvenance", "estimated").toString();
                note.nativeConfidence = static_cast<float>(
                    noteTree.getProperty("nativeConfidence", 0.0));
                note.nativeSourceStartSeconds = static_cast<double>(
                    noteTree.getProperty("nativeSourceStartSeconds", -1.0));
                note.nativeSourceEndSeconds = static_cast<double>(
                    noteTree.getProperty("nativeSourceEndSeconds", -1.0));
                note.utauFlags = noteTree.getProperty("utauFlags").toString();
                if(oldWcsTrack)note.utauFlags=migrateWcsFlagNames(dialect,note.utauFlags);
                note.nativeWcsFlags=noteTree.getProperty("nativeWcsFlags").toString();
                if(oldWcsDialect)note.nativeWcsFlags=migrateWcsFlagNames(dialect,note.nativeWcsFlags);
                note.diffSingerTiming = noteTree.getProperty("diffSingerTiming").toString();
                note.diffSingerPronunciation = noteTree.getProperty("diffSingerPronunciation").toString();
                note.diffSingerPitchReferenceFromSavedPitch = static_cast<bool>(
                    noteTree.getProperty("diffSingerPitchReferenceFromSavedPitch", false));
                const auto storedVelocity = static_cast<int>(
                    noteTree.getProperty("utauConsonantVelocity", -1));
                note.utauJieSplitSet = static_cast<bool>(
                    noteTree.getProperty("utauJieSplitSet", false));
                note.vibratoEnabled = static_cast<bool>(
                    noteTree.getProperty("vibratoEnabled", false));
                note.vibratoLengthPercent = noteTree.getProperty("vibratoLengthPercent", 65.0);
                note.vibratoCycleMs = noteTree.getProperty("vibratoCycleMs", 180.0);
                note.vibratoDepthCents = noteTree.getProperty("vibratoDepthCents", 35.0);
                note.vibratoFadeInPercent = noteTree.getProperty("vibratoFadeInPercent", 20.0);
                note.vibratoFadeOutPercent = noteTree.getProperty("vibratoFadeOutPercent", 20.0);
                note.vibratoPhasePercent = noteTree.getProperty("vibratoPhasePercent", 0.0);
                note.vibratoOffsetPercent = noteTree.getProperty("vibratoOffsetPercent", 0.0);
                // Older projects have none, and 100 is where UTAU stops.
                note.vibratoEndPercent = juce::jlimit(1.0, 100.0, static_cast<double>(
                    noteTree.getProperty("vibratoEndPercent", 100.0)));
                note.vibratoReferenceDurationSeconds = std::max(0.0, static_cast<double>(noteTree.getProperty("vibratoReferenceDurationSeconds", 0.0)));
                note.vibratoTimeOffsetSeconds = std::max(0.0, static_cast<double>(noteTree.getProperty("vibratoTimeOffsetSeconds", 0.0)));
                note.joinedVibratoClock=bool(noteTree.getProperty("joinedVibratoClock",false));
                note.vibratoRealLine = static_cast<bool>(
                    noteTree.getProperty("vibratoRealLine", false));
                note.amplitudeEnvelopeBasePercent = juce::jlimit(0.0f, 200.0f,
                    static_cast<float>(static_cast<double>(
                        noteTree.getProperty("amplitudeEnvelopeBasePercent", 100.0))));
                note.cvvcBoundaries=backend::cvvcBoundariesFromVar(juce::JSON::parse(noteTree.getProperty("cvvcBoundaries").toString()));
                note.cvvcEnvelopes=backend::cvvcEnvelopesFromVar(juce::JSON::parse(noteTree.getProperty("cvvcEnvelopes").toString()));
                const auto phonemes=noteTree.getProperty("cvvcPhonemeCache").toString();
                if(!backend::readCvvcPhonemeCache(phonemes).spans.empty())note.cvvcPhonemeCache=phonemes;
                note.utauTailFadeMode=juce::jlimit(0,2,(int)noteTree.getProperty("utauTailFadeMode",0));
                note.nativeEnvelope=backend::nativeEnvelopeFromVar(juce::JSON::parse(noteTree.getProperty("nativeEnvelope").toString()));
                note.utauTailFade.startFraction=(double)noteTree.getProperty("utauTailFadeStartFraction",0.0);
                note.utauTailFade.endFraction=(double)noteTree.getProperty("utauTailFadeEndFraction",1.0);
                note.utauTailFade.startGain=(double)noteTree.getProperty("utauTailFadeStartGain",1.0);
                note.utauTailFade.endGain=(double)noteTree.getProperty("utauTailFadeEndGain",0.0);
                note.utauTailFade.curvePower=(double)noteTree.getProperty("utauTailFadeCurvePower",1.0);
                note.utauTailFade.customCurve=(bool)noteTree.getProperty("utauTailFadeCustomCurve",false);
                note.utauTailFade.control1Time=(double)noteTree.getProperty("utauTailFadeControl1Time",1.0/3.0);
                note.utauTailFade.control1Progress=(double)noteTree.getProperty("utauTailFadeControl1Progress",0.0);
                note.utauTailFade.control2Time=(double)noteTree.getProperty("utauTailFadeControl2Time",2.0/3.0);
                note.utauTailFade.control2Progress=(double)noteTree.getProperty("utauTailFadeControl2Progress",1.0);
                note.utauTailFade.head.mode=(int)noteTree.getProperty("utauHeadEnvelopeMode",0);
                note.utauTailFade.head.startFraction=(double)noteTree.getProperty("utauHeadEnvelopeStartFraction",0.0);
                note.utauTailFade.head.endFraction=(double)noteTree.getProperty("utauHeadEnvelopeEndFraction",1.0);
                note.utauTailFade.head.startGain=(double)noteTree.getProperty("utauHeadEnvelopeStartGain",0.0);
                note.utauTailFade.head.endGain=(double)noteTree.getProperty("utauHeadEnvelopeEndGain",1.0);
                note.utauTailFade.head.curvePower=(double)noteTree.getProperty("utauHeadEnvelopeCurvePower",1.0);
                note.utauTailFade.head.customCurve=(bool)noteTree.getProperty("utauHeadEnvelopeCustomCurve",false);
                note.utauTailFade.head.control1Time=(double)noteTree.getProperty("utauHeadEnvelopeControl1Time",1.0/3.0);
                note.utauTailFade.head.control1Progress=(double)noteTree.getProperty("utauHeadEnvelopeControl1Progress",0.0);
                note.utauTailFade.head.control2Time=(double)noteTree.getProperty("utauHeadEnvelopeControl2Time",2.0/3.0);
                note.utauTailFade.head.control2Progress=(double)noteTree.getProperty("utauHeadEnvelopeControl2Progress",1.0);
                if(!backend::mixedEnvelopeFromVar(juce::JSON::parse(noteTree.getProperty("utauTailMixed").toString()),note.utauTailFade)
                    ||!backend::mixedEnvelopeFromVar(juce::JSON::parse(noteTree.getProperty("utauHeadMixed").toString()),note.utauTailFade.head)
                    ||!note.utauTailFade.valid())note.utauTailFade={};
                note.utauFlagSplit = static_cast<bool>(
                    noteTree.getProperty("utauFlagSplit", false));
                // Distinguish a deliberate disable from the old default-off flag.
                note.utauFlagCurveEnabled = trackIsDiffSinger(track)
                    ? static_cast<bool>(noteTree.getProperty("diffSingerOffsetEnabled", true))
                    : static_cast<bool>(noteTree.getProperty("utauFlagCurveEnabled", false));
                note.utauSplice = static_cast<bool>(
                    noteTree.getProperty("utauSplice", false));
                // A project saved before this was read carries no such
                // property, and its notes glided; they still do.
                note.utauAutoPitchTransition = static_cast<bool>(
                    noteTree.getProperty("utauAutoPitchTransition", true));
                if(noteTree.hasProperty("utauPitchAttackOffset")){
                    const auto offset=static_cast<float>(noteTree.getProperty("utauPitchAttackOffset"));
                    if(std::isfinite(offset)&&std::abs(offset)<=127.f)note.utauPitchAttackOffset=offset;
                }
                note.nativeIndependentPitch = static_cast<bool>(noteTree.getProperty("nativeIndependentPitch", false));
                note.nativeLocalEnvelope = static_cast<bool>(noteTree.getProperty("nativeLocalEnvelope",false));
                const auto readFade=[&](const char* name){const double v=noteTree.getProperty(name,0.);return std::isfinite(v)&&v>0.?v:0.;};
                note.spliceFadeIn=readFade("spliceFadeIn");note.spliceFadeOut=readFade("spliceFadeOut");
                note.nativeUnpitched = static_cast<bool>(noteTree.getProperty("nativeUnpitched", false));
                note.nativePitchHandlesPlaced = static_cast<bool>(noteTree.getProperty("nativePitchHandlesPlaced", false));
                note.pitchUserAuthored = static_cast<bool>(noteTree.getProperty("pitchUserAuthored", false));
                note.utauRegionFlags1 = noteTree.getProperty("utauRegionFlags1").toString();
                note.utauRegionFlags2 = noteTree.getProperty("utauRegionFlags2").toString();
                note.utauRegionFlags3 = noteTree.getProperty("utauRegionFlags3").toString();
                note.utauRegionFlags4 = noteTree.getProperty("utauRegionFlags4").toString();
                if(oldWcsTrack)for(auto* flags:{&note.utauRegionFlags1,&note.utauRegionFlags2,&note.utauRegionFlags3,&note.utauRegionFlags4})
                    *flags=migrateWcsFlagNames(dialect,*flags);
                note.utauJieSplit1 = noteTree.getProperty("utauJieSplit1", 0.0);
                note.utauJieSplit2 = noteTree.getProperty("utauJieSplit2", 0.0);
                note.utauJieSplit3 = noteTree.getProperty("utauJieSplit3", 0.0);
                if (noteTree.hasProperty("utauConsonantVelocityInherited"))
                    note.utauConsonantVelocity = static_cast<bool>(noteTree.getProperty(
                        "utauConsonantVelocityInherited", false))
                            ? inheritedUtauConsonantVelocity : storedVelocity;
                else
                    // Before signed velocity support, every negative value was
                    // normalised to -1 and meant "use the track value".
                    note.utauConsonantVelocity = storedVelocity < 0
                        ? inheritedUtauConsonantVelocity : storedVelocity;
                if(noteTree.hasProperty("importedConsonantVelocity"))
                {
                    const double value=static_cast<double>(noteTree.getProperty("importedConsonantVelocity"));
                    if(std::isfinite(value))note.importedConsonantVelocity=value;
                }
                note.importedConsonantVelocityAmbiguous=static_cast<bool>(noteTree.getProperty("importedConsonantVelocityAmbiguous",noteTree.getProperty("ustxVelocityAmbiguous",false)));
                if(note.importedConsonantVelocityAmbiguous)note.importedConsonantVelocity.reset();
                else if(!note.importedConsonantVelocity&&noteTree.hasProperty("ustxVelocity")){
                    const double exact=noteTree.getProperty("ustxVelocity");
                    if(std::isfinite(exact)&&std::abs(exact)<=1.e9)note.importedConsonantVelocity=exact;
                }
                if(noteTree.hasProperty("automaticConsonantVelocity"))
                {
                    const double value=static_cast<double>(noteTree.getProperty("automaticConsonantVelocity"));
                    if(std::isfinite(value))note.automaticConsonantVelocity=value;
                }
                note.utauPreutteranceOverrideEnabled = static_cast<bool>(
                    noteTree.getProperty("utauPreutteranceOverrideEnabled", false));
                note.utauPreutteranceSeconds = std::max(0.0, static_cast<double>(
                    noteTree.getProperty("utauPreutteranceSeconds", 0.0)));
                note.utauOverlapOverrideEnabled = static_cast<bool>(
                    noteTree.getProperty("utauOverlapOverrideEnabled", false));
                note.utauOverlapSeconds = static_cast<double>(
                    noteTree.getProperty("utauOverlapSeconds", 0.0));
                note.utauStpSeconds = static_cast<double>(
                    noteTree.getProperty("utauStpSeconds", 0.0));
                note.utauModulationPercent=(double)noteTree.getProperty("utauModulationPercent",0.0);
                note.ustSourceSection=noteTree.getProperty("ustSourceSection").toString();
                note.ustSourceSectionIndex=(int)noteTree.getProperty("ustSourceSectionIndex",-1);
                note.ustBaseline=noteTree.getProperty("ustBaseline").toString();
                note.utauOto.enabled = static_cast<bool>(
                    noteTree.getProperty("utauOto", false));
                if (note.utauOto.enabled)
                {
                    note.utauOto.offsetMs = static_cast<double>(
                        noteTree.getProperty("utauOtoOffsetMs", 0.0));
                    note.utauOto.consonantMs = static_cast<double>(
                        noteTree.getProperty("utauOtoConsonantMs", 0.0));
                    note.utauOto.cutoffMs = static_cast<double>(
                        noteTree.getProperty("utauOtoCutoffMs", 0.0));
                    note.utauOto.preutteranceMs = static_cast<double>(
                        noteTree.getProperty("utauOtoPreutteranceMs", 0.0));
                    note.utauOto.overlapMs = static_cast<double>(
                        noteTree.getProperty("utauOtoOverlapMs", 0.0));
                    note.utauOto.onsetMs = static_cast<double>(
                        noteTree.getProperty("utauOtoOnsetMs", 0.0));
                    note.utauOto.glideMs = static_cast<double>(
                        noteTree.getProperty("utauOtoGlideMs", 0.0));
                    note.utauOto.nucleusMs = static_cast<double>(
                        noteTree.getProperty("utauOtoNucleusMs", 0.0));
                    note.utauOto.hasRegions = static_cast<bool>(
                        noteTree.getProperty("utauOtoHasRegions", false));
                    note.utauOto.classes = noteTree.getProperty("utauOtoClasses").toString();
                }
                note.startSeconds = static_cast<double>(noteTree.getProperty("startSeconds", 0.0));
                note.durationSeconds = static_cast<double>(noteTree.getProperty("durationSeconds", 0.25));
                if (static_cast<bool>(noteTree.getProperty("scoreBaseline", false)))
                {
                    note.scoreBaseline.valid = true;
                    note.scoreBaseline.midi = static_cast<float>(
                        noteTree.getProperty("scoreBaselineMidi", note.midiNote));
                    note.scoreBaseline.startSeconds = static_cast<double>(
                        noteTree.getProperty("scoreBaselineStartSeconds", note.startSeconds));
                    note.scoreBaseline.durationSeconds = static_cast<double>(
                        noteTree.getProperty("scoreBaselineDurationSeconds", note.durationSeconds));
                    note.scoreBaseline.label = noteTree.getProperty(
                        "scoreBaselineLabel", note.label).toString();
                    note.scoreBaseline.kind = parsePronunciationKind(
                        noteTree.getProperty("scoreBaselineKind", "normal").toString());
                }
                note.consonantSeconds = static_cast<double>(noteTree.getProperty("consonantSeconds", 0.04));
                note.melodyneConsonantCandidate = static_cast<bool>(
                    noteTree.getProperty("melodyneConsonantCandidate", false));
                note.melodyneVowelNoteId = noteTree.getProperty(
                    "melodyneVowelNoteId").toString();
                note.melodyneAttackSeconds = static_cast<double>(
                    noteTree.getProperty("melodyneAttackSeconds", 0.0));
                note.consonantMergeId=noteTree.getProperty("consonantMergeId").toString();
                note.midiNote = static_cast<float>(noteTree.getProperty("midiNote", 60.0));
                note.sourceMidiCenter = static_cast<float>(noteTree.getProperty("sourceMidiCenter", -1.0));
                note.sourcePitchMeasured = static_cast<bool>(noteTree.getProperty("sourcePitchMeasured", false));
                const auto pitchVersion = noteTree.getProperty("nativeMaterialPitchVersion");
                note.nativeMaterialPitchVersion = (pitchVersion.isInt() || pitchVersion.isInt64()) && static_cast<juce::int64>(pitchVersion) == 1 ? 1 : 0;
                note.modulation = static_cast<float>(noteTree.getProperty("modulation", 1.0));
                note.drift = static_cast<float>(noteTree.getProperty("drift", 1.0));
                const auto scale = noteTree.getProperty("bodyResidualScale");
                if ((scale.isDouble() || scale.isInt() || scale.isInt64())
                    && NoteData::validBodyResidualScale(static_cast<double>(scale)))
                    note.bodyResidualScale = static_cast<float>(scale);
                note.tension = static_cast<float>(noteTree.getProperty("tension", 0.0));
                note.breath = static_cast<float>(noteTree.getProperty("breath", 0.0));
                note.formantSemitones = static_cast<float>(noteTree.getProperty("formantSemitones", 0.0));
                note.wcsTone=backend::WcsTone::decode(noteTree.getProperty("nativeWcsTone").toString());
                if(!noteTree.hasProperty("nativeWcsTone")&&note.nativeWcsFlags.isNotEmpty()){
                    backend::WcsNativeFlagValues values{};
                    static_assert(std::size(backend::wcsNativeFlagNames)==backend::wcsNames.size());
                    if(readStoredWcsTone(note.nativeWcsFlags,values))
                        for(int i=0;i<int(values.size());++i)if(values[i]!=0)
                            note.wcsTone.set({i,values[i],false,{}});
                }
                if(auto mode=parsePitchAlgorithm(noteTree.getProperty("nativeWcsKernel").toString());mode&&isWcsPitch(*mode))note.wcsKernel=*mode;
                note.gain = static_cast<float>(noteTree.getProperty("gain", 1.0));
                if (note.gain == 0.f)
                {
                    const auto previous = static_cast<float>(noteTree.getProperty("gainBeforeAmplitudeMute", 0.0));
                    if (std::isfinite(previous) && previous > 0.f && previous <= 4.f) note.gainBeforeAmplitudeMute = previous;
                }
                note.attackSpeed = static_cast<float>(noteTree.getProperty("attackSpeed", 1.0));
                // Older projects have no base, and 100 is the envelope as drawn.
                note.amplitudeEnvelopeBasePercent = juce::jlimit(0.0f, 200.0f,
                    static_cast<float>(noteTree.getProperty("amplitudeEnvelopeBase", 100.0)));
                note.utauTailFadeMode=juce::jlimit(0,2,(int)noteTree.getProperty("utauTailFadeMode",0));
                note.nativeEnvelope=backend::nativeEnvelopeFromVar(juce::JSON::parse(noteTree.getProperty("nativeEnvelope").toString()));
                note.utauTailFade.startFraction=(double)noteTree.getProperty("utauTailFadeStartFraction",0.0);
                note.utauTailFade.endFraction=(double)noteTree.getProperty("utauTailFadeEndFraction",1.0);
                note.utauTailFade.startGain=(double)noteTree.getProperty("utauTailFadeStartGain",1.0);
                note.utauTailFade.endGain=(double)noteTree.getProperty("utauTailFadeEndGain",0.0);
                note.utauTailFade.curvePower=(double)noteTree.getProperty("utauTailFadeCurvePower",1.0);
                note.utauTailFade.customCurve=(bool)noteTree.getProperty("utauTailFadeCustomCurve",false);
                note.utauTailFade.control1Time=(double)noteTree.getProperty("utauTailFadeControl1Time",1.0/3.0);
                note.utauTailFade.control1Progress=(double)noteTree.getProperty("utauTailFadeControl1Progress",0.0);
                note.utauTailFade.control2Time=(double)noteTree.getProperty("utauTailFadeControl2Time",2.0/3.0);
                note.utauTailFade.control2Progress=(double)noteTree.getProperty("utauTailFadeControl2Progress",1.0);
                note.utauTailFade.head.mode=(int)noteTree.getProperty("utauHeadEnvelopeMode",0);
                note.utauTailFade.head.startFraction=(double)noteTree.getProperty("utauHeadEnvelopeStartFraction",0.0);
                note.utauTailFade.head.endFraction=(double)noteTree.getProperty("utauHeadEnvelopeEndFraction",1.0);
                note.utauTailFade.head.startGain=(double)noteTree.getProperty("utauHeadEnvelopeStartGain",0.0);
                note.utauTailFade.head.endGain=(double)noteTree.getProperty("utauHeadEnvelopeEndGain",1.0);
                note.utauTailFade.head.curvePower=(double)noteTree.getProperty("utauHeadEnvelopeCurvePower",1.0);
                note.utauTailFade.head.customCurve=(bool)noteTree.getProperty("utauHeadEnvelopeCustomCurve",false);
                note.utauTailFade.head.control1Time=(double)noteTree.getProperty("utauHeadEnvelopeControl1Time",1.0/3.0);
                note.utauTailFade.head.control1Progress=(double)noteTree.getProperty("utauHeadEnvelopeControl1Progress",0.0);
                note.utauTailFade.head.control2Time=(double)noteTree.getProperty("utauHeadEnvelopeControl2Time",2.0/3.0);
                note.utauTailFade.head.control2Progress=(double)noteTree.getProperty("utauHeadEnvelopeControl2Progress",1.0);
                if(!backend::mixedEnvelopeFromVar(juce::JSON::parse(noteTree.getProperty("utauTailMixed").toString()),note.utauTailFade)
                    ||!backend::mixedEnvelopeFromVar(juce::JSON::parse(noteTree.getProperty("utauHeadMixed").toString()),note.utauTailFade.head)
                    ||!note.utauTailFade.valid())note.utauTailFade={};
                note.robustPitchCurve = static_cast<bool>(
                    noteTree.getProperty("robustPitchCurve", false));
                note.connectedToPrevious = static_cast<bool>(noteTree.getProperty("connectedToPrevious", false));
                note.connectedToNext = static_cast<bool>(noteTree.getProperty("connectedToNext", false));
                note.softSeparationOriginally = static_cast<bool>(noteTree.getProperty("softSeparationOriginally", false));
                note.originallySoftNextNoteId = noteTree.getProperty("originallySoftNextNoteId").toString();
                note.originallySoftPreviousNoteId = noteTree.getProperty("originallySoftPreviousNoteId").toString();
                for (const auto child : noteTree)
                {
                    if (child.hasType("PitchPoint"))
                    {
                        const auto relative = static_cast<float>(child.getProperty("relativeCents", 0.0));
                        note.contour.push_back({ static_cast<double>(child.getProperty("timeSeconds", 0.0)),
                                                 relative,
                                                 static_cast<float>(child.getProperty("withoutVibratoCents", relative)),
                                                 static_cast<bool>(child.getProperty("voiced", true)),
                                                 static_cast<float>(child.getProperty("manualTargetCents", 0.0)),
                                                 static_cast<bool>(child.getProperty("hasManualTarget", false)) });
                    }
                    else if (child.hasType("PitchControlPoint") || child.hasType("NativeAuthorPitchBaselinePoint"))
                    {
                        const bool baseline = child.hasType("NativeAuthorPitchBaselinePoint");
                        auto& points = baseline ? note.nativeAuthorPitchBaseline : note.pitchControlPoints;
                        if (baseline)
                        {
                            const auto time = static_cast<double>(child.getProperty("timeSeconds", 0.0));
                            const auto offset = static_cast<double>(child.getProperty("targetMidi", 0.0));
                            if (!std::isfinite(time) || !std::isfinite(offset) || std::abs(offset) > 127.
                                || (!points.empty() && time < points.back().timeSeconds)) continue;
                        }
                        points.push_back({
                            static_cast<double>(child.getProperty("timeSeconds", 0.0)),
                            static_cast<float>(child.getProperty("targetMidi", note.midiNote)),
                            parsePitchCurveShape(child.getProperty("shape", "natural").toString()),
                            static_cast<float>(child.getProperty("bezierX1", 0.33)),
                            static_cast<float>(child.getProperty("bezierY1", 0.0)),
                            static_cast<float>(child.getProperty("bezierX2", 0.67)),
                            static_cast<float>(child.getProperty("bezierY2", 1.0)),
                            static_cast<bool>(child.getProperty("diffSingerRestoreSupport", false)),
                            static_cast<bool>(child.getProperty("highPrecisionBezier",false)) });
                    }
                    else if (child.hasType("DiffSingerPitchOffsetPoint"))
                    {
                        const auto time=static_cast<double>(child.getProperty("timeSeconds",0.0));
                        const auto value=static_cast<float>(child.getProperty("semitones",0.0));
                        if (std::isfinite(time) && std::isfinite(value))
                            note.diffSingerPitchOffset.push_back({juce::jlimit(0.0,note.durationSeconds,time),
                                juce::jlimit(-127.0f,127.0f,value),PitchCurveShape::linear});
                    }
                    else if (child.hasType("DiffSingerPitchReferencePoint"))
                        note.diffSingerPitchReference.push_back({
                            static_cast<double>(child.getProperty("timeSeconds", 0.0)),
                            static_cast<float>(child.getProperty("targetMidi", note.midiNote)),
                            parsePitchCurveShape(child.getProperty("shape", "natural").toString()),
                            static_cast<float>(child.getProperty("bezierX1", 0.33)),
                            static_cast<float>(child.getProperty("bezierY1", 0.0)),
                            static_cast<float>(child.getProperty("bezierX2", 0.67)),
                            static_cast<float>(child.getProperty("bezierY2", 1.0)),false,
                            static_cast<bool>(child.getProperty("highPrecisionBezier",false)) });
                    else if (child.hasType("AmplitudeEnvelopePoint"))
                        note.amplitudeEnvelope.push_back({
                            static_cast<double>(child.getProperty("timeSeconds", 0.0)),
                            juce::jlimit(-60.0f, 12.0f,
                                static_cast<float>(child.getProperty("gainDb", 0.0))),
                            static_cast<bool>(child.getProperty("linearToNext", false)),
                            static_cast<bool>(child.getProperty("nativeSeamAnchor", false)),
                            static_cast<backend::AutoFadeSide>(juce::jlimit(0,2,static_cast<int>(child.getProperty("autoFadeSide",0)))) });
                    else if (child.hasType("NativeSegment"))
                        note.nativeSegments.push_back({
                            child.getProperty("id", "segment").toString(),
                            child.getProperty("alias", "-").toString(),
                            parseNativeSegmentRole(child.getProperty("role", "unknown").toString()),
                            static_cast<double>(child.getProperty("sourceStartSeconds", 0.0)),
                            static_cast<double>(child.getProperty("sourceEndSeconds", 0.0)),
                            child.getProperty("provenance", "estimated").toString(),
                            static_cast<float>(child.getProperty("confidence", 0.0)),
                            static_cast<double>(child.getProperty("alignmentSeconds", 0.0)),
                            static_cast<double>(child.getProperty("overlapSeconds", 0.0)),
                            static_cast<bool>(child.getProperty("stretchable", true)),
                            static_cast<double>(child.getProperty("stretchWeight", 1.0)) });
                    // "FlagCurveG" is how the g curve was written before any
                    // other flag could have one; it reads as the g curve.
                    else if (child.hasType("FlagCurveOverride"))
                    {
                        const auto flag=child.getProperty("flag").toString();
                        if (flag.startsWith("HIFI:") && std::none_of(note.utauFlagCurves.begin(),note.utauFlagCurves.end(),
                            [&](const auto& c){return c.flag==flag;})) note.utauFlagCurves.push_back({flag,{}});
                    }
                    else if (child.hasType("FlagCurvePoint")
                             || child.hasType("FlagCurveG"))
                    {
                        auto flag = child.hasType("FlagCurveG")
                            ? juce::String("g")
                            : child.getProperty("flag", "g").toString();
                        if(oldWcsDialect&&(flag.startsWith("WCS:")||(oldWcsTrack&&!flag.containsChar(':'))))
                            flag=migrateWcsFlagNames(dialect,flag);
                        const auto& kind = flagCurveKindFor(flag);
                        auto found = std::find_if(note.utauFlagCurves.begin(),
                            note.utauFlagCurves.end(),
                            [&flag](const auto& curve) { return curve.flag == flag; });
                        if (found == note.utauFlagCurves.end())
                        {
                            note.utauFlagCurves.push_back({ flag, {} });
                            found = std::prev(note.utauFlagCurves.end());
                        }
                        const bool legacyNoise=flag=="NG"||flag=="NC"||flag=="WCS:NG"||flag=="WCS:NC";
                        const auto rawValue=static_cast<float>(child.getProperty("value",0.0));
                        if(!std::isfinite(rawValue))continue;
                        found->points.push_back({
                            static_cast<double>(child.getProperty("timeSeconds", 0.0)),
                            legacyNoise?rawValue:juce::jlimit(kind.minimum,kind.maximum,rawValue),
                            parsePitchCurveShape(
                                child.getProperty("shape", "linear").toString()),
                            static_cast<float>(child.getProperty("bezierX1", 0.33)),
                            static_cast<float>(child.getProperty("bezierY1", 0.0)),
                            static_cast<float>(child.getProperty("bezierX2", 0.67)),
                            static_cast<float>(child.getProperty("bezierY2", 1.0)) });
                    }
                    else if (child.hasType("Sibilant"))
                        note.sibilantMarkers.push_back(static_cast<double>(child.getProperty("timeSeconds", 0.0)));
                }
                for (auto& curve : note.utauFlagCurves)
                    std::stable_sort(curve.points.begin(), curve.points.end(),
                        [](const auto& left, const auto& right)
                        {
                            return left.timeSeconds < right.timeSeconds;
                        });
                // Updates before 088 stored measured source curves as dense
                // PitchPoints, without a provenance bit. Two-point authored
                // notes and voicebank/MIDI tracks must not acquire that bit.
                if (!noteTree.hasProperty("sourcePitchMeasured")
                    && !trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track)
                    && note.nativeProvenance != "utau" && note.sourceMidiCenter >= 0.0f
                    && note.contour.size() > 2)
                    note.sourcePitchMeasured = true;
                std::stable_sort(note.amplitudeEnvelope.begin(),
                                 note.amplitudeEnvelope.end(),
                    [](const auto& left, const auto& right)
                    {
                        return left.timeSeconds < right.timeSeconds;
                    });
                // Old CVVC files materialised the default whole-note envelope
                // without an interpolation flag. Those dB ramps survived the
                // independent-phoneme defaults and multiplied the mixer again
                // at the phrase head/tail. Migrate only the exact old 5/15 ms,
                // 35 ms unity template; authored shapes and modern files keep
                // their semantics. No OTO scan or file write is needed here.
                if (!root.hasProperty("cvvcEnvelopeVersion") && track.chineseCvvc
                    && trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track)
                    && note.utauTailFadeMode==0 && note.utauTailFade.head.mode==0
                    && note.ustSourceSection.isEmpty() && note.amplitudeEnvelope.size()==4)
                {
                    const auto& p=note.amplitudeEnvelope;
                    const auto near=[](double a,double b){return std::abs(a-b)<1.e-7;};
                    const auto attack=p[1].timeSeconds-p[0].timeSeconds;
                    if (std::all_of(p.begin(),p.end(),[](const auto& v){return !v.linearToNext&&!v.nativeSeamAnchor;})
                        && near(p[0].gainDb,-60)&&near(p[1].gainDb,0)&&near(p[2].gainDb,0)&&near(p[3].gainDb,-60)
                        && p[0].timeSeconds<=0 && (near(attack,.005)||near(attack,.015))
                        && near(p[3].timeSeconds-p[2].timeSeconds,.035)
                        && near(p[3].timeSeconds,note.durationSeconds) && p[1].timeSeconds<p[2].timeSeconds)
                        note.amplitudeEnvelope.clear();
                }
                // Before the reference field existed, DS files saved only the
                // current pitch. Keep that as an explicitly labelled load-time
                // reference; never replace a genuine saved prediction or create
                // a reference for a new MIDI-only note in a current-format file.
                std::stable_sort(note.diffSingerPitchOffset.begin(),note.diffSingerPitchOffset.end(),
                    [](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
                if (!root.hasProperty("diffSingerPitchReferenceVersion")
                    && trackIsDiffSinger(track) && note.diffSingerPitchReference.empty()
                    && (!note.pitchControlPoints.empty()
                        || std::any_of(note.contour.begin(), note.contour.end(),
                            [](const auto& p) { return p.hasManualTarget; })))
                {
                    note.diffSingerPitchReference = ownPitchPoints(note);
                    note.diffSingerPitchReferenceFromSavedPitch = !note.diffSingerPitchReference.empty();
                }
                clip.notes.push_back(std::move(note));
            }
            std::stable_sort(clip.sourceTimeMap.begin(), clip.sourceTimeMap.end(),
                [](const auto& left, const auto& right)
                {
                    return left.targetSeconds < right.targetSeconds;
                });
            auto previousTarget = -1.0;
            auto previousSource = -1.0;
            const auto mapEnd=std::max(clip.durationSeconds,clip.audioStartSeconds+clip.audioLength());
            std::erase_if(clip.sourceTimeMap, [&](auto& point)
            {
                point.targetSeconds = juce::jlimit(0.0, mapEnd,
                                                   point.targetSeconds);
                point.sourceSeconds = juce::jlimit(0.0,
                    clip.sourceDurationSeconds > 0.0 ? clip.sourceDurationSeconds
                                                     : clip.audioLength(),
                    point.sourceSeconds);
                const auto invalid = !std::isfinite(point.targetSeconds)
                    || !std::isfinite(point.sourceSeconds)
                    || point.targetSeconds <= previousTarget + 1.0e-9
                    || point.sourceSeconds < previousSource - 1.0e-9;
                if (!invalid)
                {
                    previousTarget = point.targetSeconds;
                    previousSource = point.sourceSeconds;
                }
                return invalid;
            });
            if (clip.sourceTimeMap.size() < 2) clip.sourceTimeMap.clear();
            // Older files kept the C4 placeholder as the measured centre.
            (void)adoptSplicePitch(clip);
            track.clips.push_back(std::move(clip));
        }
        (void)repairJoinedTrackPitch(track);
        if(root.hasProperty("wcsFlagDialect")&&!root.hasProperty("explicitJoinedVibrato")){
            // 0.31 inferred groups from a shared reference clock. Only adopt
            // complete spans: a trimmed dev fragment is not an authored group.
            std::map<juce::String,NoteData*> candidates;
            for(auto& c:track.clips)for(auto& n:c.notes)if(n.vibratoReferenceDurationSeconds>0){
                n.joinedVibratoClock=true;candidates[n.id]=&n;
            }
            if(!candidates.empty()){
                const auto groups=joinedVibratos(track);
                for(auto& [id,n]:candidates)n->joinedVibratoClock=false;
                for(const auto& group:groups){
                    const auto* head=candidates.at(group.notes.front());const auto* tail=candidates.at(group.notes.back());
                    if(head->vibratoTimeOffsetSeconds>1.e-7||std::abs(tail->vibratoTimeOffsetSeconds+tail->durationSeconds-group.duration)>1.e-7)continue;
                    for(const auto& id:group.notes){auto& n=*candidates.at(id);copyVibratoParameters(n,*head);n.joinedVibratoClock=true;}
                }
            }
        }
        data.tracks.push_back(std::move(track));
    }
    std::set<juce::String> liveTracks;
    for(const auto& t:data.tracks)if(t.id.isNotEmpty())liveTracks.insert(t.id);
    const auto active=root["lastActiveTrackId"].toString();
    if(liveTracks.contains(active))data.lastActiveTrackId=active;
    for(auto state:root)if(state.hasType("TrackEditorView")){
        const auto id=state["trackId"].toString();
        if(!liveTracks.contains(id)||!state.hasProperty("leftSeconds")||!state.hasProperty("topMidi"))continue;
        if(auto v=validatedTrackEditorView({double(state["horizontalZoom"]),double(state["verticalZoom"]),
            double(state["leftSeconds"]),double(state["topMidi"])}))data.trackEditorViews[id]=*v;
    }
    return data;
}

juce::MemoryBlock ProjectModel::serializeState(const juce::File& origin, bool includeDerived) const
{
    juce::MemoryOutputStream bytes;toValueTree(origin,includeDerived).writeToStream(bytes);
    return bytes.getMemoryBlock();
}

bool ProjectModel::saveWithPendingTts(ProjectData& captured,const juce::File& file,const juce::File& pending,
    std::shared_ptr<TtsMaterialMove>& published,juce::String& error)
{
    published.reset();error.clear();
    if(pending==juce::File{}||!pending.isDirectory())return saveSnapshot(captured,file,error);
    const auto target=file.getSiblingFile(juce::String::fromUTF8("无中生有"));
    if(file.isAChildOf(pending)){error="Choose a project file outside TTS staging.";return false;}
    juce::InterProcessLock folderLock(TtsMaterialMove::lockName(target));
    const juce::InterProcessLock::ScopedLockType hold(folderLock);
    if(!hold.isLocked()){error="Could not lock project material folder.";return false;}
    auto move=std::make_shared<TtsMaterialMove>(pending,target);
    if(!move->prepare(error))return false;
    move->updateReferences(captured);
    if(!saveSnapshot(captured,file,error))return false;
    move->commit();published=std::move(move);return true;
}

bool ProjectModel::adoptTtsSave(const TtsMaterialMove& move,SavePoint& point,std::uint64_t& capturedRevision)
{
    const juce::ScopedLock guard(lock);
    if(documentSerial!=point.document)return false;
    const bool unchanged=revision==capturedRevision;
    ProjectData savedBrowser;savedBrowser.materialBrowserState=point.browser;move.updateReferences(savedBrowser);
    point.browser=savedBrowser.materialBrowserState;
    move.updateReferences(project);
    for(auto* history:{&undoHistory,&redoHistory})for(auto& entry:*history)
        if(!entry.groupOnly&&!entry.clip&&entry.levels.empty())move.updateReferences(entry.data);
    ++revision;if(unchanged)capturedRevision=revision;
    sendChangeMessage();return true;
}

bool ProjectModel::saveSnapshot(const ProjectData& data,const juce::File& file,juce::String& error)
{
    ProjectModel serializer;
    serializer.codecStateView=&data;
    return serializer.save(file,error);
}

bool ProjectModel::save(const juce::File& file, juce::String& error) const
{
    return projectio::save(file, serializeState(file), error, true);
}

bool ProjectModel::saveRecoverySnapshot(ProjectData data, const juce::File& recoveryFile,
                                         const juce::File& originalFile, juce::String& error)
{
    ProjectModel captured;
    captured.project = std::move(data);
    // Paths are relative to the recovery file; absolute paths are also retained.
    auto tree = captured.toValueTree(recoveryFile);
    tree.setProperty("recoveryOriginalFile", originalFile.getFullPathName(), nullptr);
    if(originalFile==juce::File{})tree.setProperty("recoveryTtsStagingId",captured.project.ttsStagingId(),nullptr);
    tree.setProperty("recoverySavedAt", juce::Time::getCurrentTime().toISO8601(true), nullptr);
    juce::MemoryOutputStream bytes;
    tree.writeToStream(bytes);
    return projectio::save(recoveryFile, bytes.getMemoryBlock(), error, false);
}

bool ProjectModel::load(const juce::File& file, juce::String& error)
{
    juce::MemoryBlock bytes;
    if(!file.loadFileAsData(bytes))
    {error="Invalid HachiShifter Next project: "+file.getFullPathName();return false;}
    return loadSerializedState(bytes,file,error);
}

bool ProjectModel::loadSerializedState(const juce::MemoryBlock& bytes, const juce::File& file, juce::String& error)
{
    return decodeProjectState(bytes,file,error,false);
}

bool ProjectModel::decodeProjectState(const juce::MemoryBlock& bytes,const juce::File& file,juce::String& error,bool claimedRecovery)
{
    error.clear();
    // File loading and registered analysis packages use this same complete
    // validated-tree/ownership/legacy-recovery path; no cache-only bypass.
    {
        auto tree = projectio::validatedTree(bytes);
        if (tree.hasType("HachiShifterProject"))
        {
            std::set<juce::String> virtualGroupIds,virtualMemberIds,logicalTransitionIds,logicalTransitionMembers,consonantArchiveIds;
            std::function<bool(const juce::ValueTree&)> validTrackTypes;
            validTrackTypes=[&](const juce::ValueTree& node)
            {
                if(node.hasType("Track")&&node.hasProperty("trackType")&&!parseTrackType(node.getProperty("trackType").toString()))
                {error="Unsupported explicit track type: "+node.getProperty("trackType").toString();return false;}
                if(node.hasProperty("nativePronunciationEdges"))
                {
                    NativePronunciationEdges profile;
                    if(!nativePronunciationEdgesFromValue(node.getProperty("nativePronunciationEdges"),profile,error))return false;
                }
                if(node.hasType("ConsonantMerge"))
                {
                    NativeConsonantMergeRecord record;if(!nativeConsonantMergeFromTree(node,record,error))return false;
                    if(!consonantArchiveIds.insert(record.id).second){error="Duplicate consonant archive identity";return false;}
                }
                if(node.hasType("LogicalTransition"))
                {
                    NativeLogicalTransition annotation;if(!nativeLogicalTransitionFromTree(node,annotation,error))return false;
                    if(!logicalTransitionIds.insert(annotation.evidence.logicalId).second||!logicalTransitionMembers.insert(annotation.evidence.frontNoteId).second||!logicalTransitionMembers.insert(annotation.evidence.backNoteId).second)
                    {error="Duplicate or overlapping logical transition identity";return false;}
                }
                if(node.hasType("NativeVirtualGroup"))
                {
                    NativeVirtualGroup group;if(!nativeVirtualGroupFromTree(node,group,error))return false;
                    if(!virtualGroupIds.insert(group.id).second){error="Duplicate virtual group identity";return false;}
                    for(const auto& id:group.orderedNoteIds)if(!virtualMemberIds.insert(id).second){error="Ambiguous virtual membership across groups";return false;}
                    // The strict group codec already validates nested curve
                    // payloads. They are values, NOT additional source groups.
                    return true;
                }
                if(node.hasProperty("nativeTransition"))
                {NativeTransitionShape shape;if(!nativeTransitionShapeFromValue(node.getProperty("nativeTransition"),shape,error))return false;}
                for(const auto child:node)if(!validTrackTypes(child))return false;
                return true;
            };
            if(!validTrackTypes(tree))return false;
            auto loaded = fromValueTree(tree, file);
            // Only a claimed, unmodified recovery entry may resume an unnamed
            // document's staging area. Ordinary files and memory imports cannot.
            if(claimedRecovery && tree["recoverySavedAt"].toString().isNotEmpty()
               && tree.hasProperty("recoveryOriginalFile") && tree["recoveryOriginalFile"].toString().isEmpty()) {
                const auto staging=tree["recoveryTtsStagingId"].toString();
                if(staging.length()==32&&staging.containsOnly("0123456789abcdef"))loaded.recoveredTtsStagingId=staging;
            }
            restoreLegacyNativeSourceUsages(loaded,tree);
            juce::StringArray missing;
            for (const auto& track : loaded.tracks)
                for (const auto& clip : track.clips)
                    if (clip.sourceFile != juce::File{} && !clip.sourceFile.existsAsFile())
                        missing.addIfNotAlreadyThere(clip.sourceFile.getFullPathName());
            resetDocument(std::move(loaded));
            if (!missing.isEmpty())
                error = missing.joinIntoString("\n");
            return true;
        }
    }
    error = "Invalid HachiShifter Next project: " + file.getFullPathName();
    return false;
}
}

#include "ProjectMaterialRegistrationModel.inc"
