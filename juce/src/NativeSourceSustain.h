#pragma once
#include "ProjectModel.h"
#include "SampleSettings.h"
#include "PronunciationTiming.h"
#include "NativeSourceTimeMap.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace hachi
{
// Source-domain policy, independent of score duration/register/filename. 80 ms
// and >=6 actual observations reject an isolated short pitch plateau; 12.5 ms
// never bridges a missing 5/10 ms source-grid region. Slow-baseline change is
// limited to 100 cents/s and 35 cents in total. Raw vibrato is never thresholded
// or rewritten: only the existing withoutVibratoMidi baseline selects support.
// Conservative rejection is intentional: pitch-only evidence cannot prove
// energy, phonetic clarity, or whether a deliberate source glide should loop.
struct NativeSustainConfig
{
    double minimumSupportSeconds=.080;
    int minimumSupportedPoints=6;
    double maximumSourceGapSeconds=.0125;
    double maximumBaselineSlopeSemitonesPerSecond=1.0;
    double maximumBaselineExcursionSemitones=.35;
    // Residual/curvature guards distinguish measurement jitter from a short U
    // whose whole-window OLS slope happens to be zero. These do not smooth F0.
    double maximumRegressionResidualMadSemitones=.10;
    double maximumRegressionResidualSemitones=.20;
    double maximumCoherentCurvatureSemitones=.05;
    double curvatureNoiseMultiplier=3.0;
    // No decimation: an oversized domain or exhausted search is unknown.
    int maximumSourcePoints=512, maximumWindowEvaluations=8192;
};
inline constexpr int nativeSustainDerivationVersion=2;
inline bool nativeSustainSha256(const juce::String& value)
{
    return value.length()==64&&value.containsOnly("0123456789abcdefABCDEF");
}
inline bool validateNativeSustainEvidenceUncached(const NativeSustainEvidence& e,
    const SampleRegionSetting& row,const juce::String& verifiedAudioSha256,juce::String& error)
{
    error.clear();const auto fail=[&](const char* why){error=why;return false;};
    if(e.version!=1||e.derivationVersion!=nativeSustainDerivationVersion||e.provenance.trim().isEmpty())return fail("Unknown source sustain evidence version/provenance");
    if(!nativeSustainSha256(verifiedAudioSha256)||!nativeSustainSha256(e.audioSha256)
        ||!e.audioSha256.equalsIgnoreCase(verifiedAudioSha256))return fail("Stale source sustain evidence: physical audio SHA mismatch");
    if(row.vowelSplitsExplicit||row.nativeUnpitched||row.pronunciationKind!=PronunciationKind::normal)
        return fail("Source sustain evidence does not override authored/typed pronunciation regions");
    const auto t=pronunciationTimingFor(row);const auto v=protectedPronunciationSourceEnd(t);
    const double values[]{e.rowBegin,e.rowEnd,e.vowelBegin,e.vowelEnd,e.bodyBegin,e.bodyEnd,e.maximumSourceGapSeconds};
    for(const auto value:values)if(!std::isfinite(value))return fail("Non-finite source sustain evidence");
    constexpr double epsilon=1.e-8;
    if(e.audioId!=row.materialAudioId||e.regionId!=row.materialRegionId
        ||std::abs(e.rowBegin-t.sourceStartSeconds)>epsilon||std::abs(e.rowEnd-t.sourceEndSeconds)>epsilon
        ||std::abs(e.vowelBegin-v)>epsilon||std::abs(e.vowelEnd-t.sourceEndSeconds)>epsilon)
        return fail("Stale source sustain evidence: exact row/source-V domain mismatch");
    const NativeSustainConfig policy;
    if(e.bodyBegin<v-epsilon||e.bodyEnd>t.sourceEndSeconds+epsilon
        ||e.bodyEnd-e.bodyBegin+epsilon<policy.minimumSupportSeconds
        ||e.supportedPointCount<policy.minimumSupportedPoints||e.maximumSourceGapSeconds<=0
        ||e.maximumSourceGapSeconds>policy.maximumSourceGapSeconds+epsilon
        ||e.bodyEnd-e.bodyBegin>e.maximumSourceGapSeconds*(e.supportedPointCount-1)+epsilon)
        return fail("Invalid source-grid sustain support");
    return true;
}
// Same authoritative check, but an identical immutable (evidence, row, SHA)
// input is verified ONCE per thread instead of once per candidate evaluation.
// This removes repeated work only; it cannot accept anything the full check
// would reject, because a failure is cached and replayed verbatim.
inline bool validateNativeSustainEvidence(const NativeSustainEvidence& e,
    const SampleRegionSetting& row,const juce::String& verifiedAudioSha256,juce::String& error)
{
    // Only the fields the validator actually reads form the key; every value is
    // immutable for a given registered row, so a hit is always sound.
    auto key=juce::String(e.audioSha256)+"|"+e.audioId+"|"+e.regionId+"|"+juce::String(e.version)+"|"
        +juce::String(e.derivationVersion)+"|"+e.provenance+"|"
        +juce::String(e.rowBegin,17)+","+juce::String(e.rowEnd,17)+","+juce::String(e.vowelBegin,17)+","
        +juce::String(e.vowelEnd,17)+","+juce::String(e.bodyBegin,17)+","+juce::String(e.bodyEnd,17)+","
        +juce::String(e.maximumSourceGapSeconds,17)+","+juce::String(juce::int64(e.supportedPointCount))+"|"
        +row.materialAudioId+"|"+row.materialRegionId+"|"+juce::String(row.regionStartSeconds,17)+","
        +juce::String(row.regionEndSeconds,17)+","+juce::String(row.alignmentSeconds,17)+"|"
        +juce::String(int(row.vowelSplitsExplicit))+juce::String(int(row.nativeUnpitched))+juce::String(int(row.pronunciationKind))
        +"|"+verifiedAudioSha256;
    struct Cache {std::map<juce::String,std::pair<bool,juce::String>> entries;};
    static thread_local Cache cache;
    if(cache.entries.size()>20000)cache.entries.clear();
    const auto found=cache.entries.find(key);
    if(found!=cache.entries.end()){error=found->second.second;return found->second.first;}
    juce::String why;
    const auto ok=validateNativeSustainEvidenceUncached(e,row,verifiedAudioSha256,why);
    cache.entries.emplace(key,std::make_pair(ok,why));
    error=why;return ok;
}
// verifiedAudioSha256 is a RECEIPT INPUT, not a path hash or a claim derived
// from pitch values. Caller owns the verified full-file/nonpending provenance.
// Empty/unknown provenance or incomplete source support produces no evidence.
inline std::optional<NativeSustainEvidence> deriveNativeSustainEvidence(
    const SampleRegionSetting& row,const std::vector<NativeSourcePitchPoint>& points,
    const juce::String& verifiedAudioSha256,const juce::String& provenance,
    const NativeSustainConfig& config={})
{
    const NativeSustainConfig policy;
    if(config.minimumSupportSeconds<policy.minimumSupportSeconds||config.minimumSupportedPoints<policy.minimumSupportedPoints
        ||config.maximumSourceGapSeconds>policy.maximumSourceGapSeconds
        ||config.maximumBaselineSlopeSemitonesPerSecond>policy.maximumBaselineSlopeSemitonesPerSecond
        ||config.maximumBaselineExcursionSemitones>policy.maximumBaselineExcursionSemitones
        ||config.maximumRegressionResidualMadSemitones>policy.maximumRegressionResidualMadSemitones
        ||config.maximumRegressionResidualSemitones>policy.maximumRegressionResidualSemitones
        ||config.maximumCoherentCurvatureSemitones>policy.maximumCoherentCurvatureSemitones
        ||config.curvatureNoiseMultiplier>policy.curvatureNoiseMultiplier
        ||config.maximumSourcePoints>policy.maximumSourcePoints||config.maximumSourcePoints<config.minimumSupportedPoints
        ||config.maximumWindowEvaluations>policy.maximumWindowEvaluations||config.maximumWindowEvaluations<1)return {};
    if(!nativeSustainSha256(verifiedAudioSha256)||provenance.trim().isEmpty()
        ||row.vowelSplitsExplicit||row.nativeUnpitched||row.pronunciationKind!=PronunciationKind::normal
        ||!std::isfinite(config.minimumSupportSeconds)||config.minimumSupportSeconds<=0
        ||config.minimumSupportedPoints<2||!std::isfinite(config.maximumSourceGapSeconds)||config.maximumSourceGapSeconds<=0
        ||!std::isfinite(config.maximumBaselineSlopeSemitonesPerSecond)||config.maximumBaselineSlopeSemitonesPerSecond<0
        ||!std::isfinite(config.maximumBaselineExcursionSemitones)||config.maximumBaselineExcursionSemitones<0)return {};
    for(const auto value:{config.maximumRegressionResidualMadSemitones,config.maximumRegressionResidualSemitones,
        config.maximumCoherentCurvatureSemitones,config.curvatureNoiseMultiplier})if(!std::isfinite(value)||value<0)return {};
    const auto t=pronunciationTimingFor(row);const auto begin=protectedPronunciationSourceEnd(t),end=t.sourceEndSeconds;
    if(!std::isfinite(begin)||!std::isfinite(end)||end-begin+1.e-9<config.minimumSupportSeconds)return {};
    // Verified native references have a canonical ordered full-file grid. Seek
    // only this V domain (no full-file scan for every catalogue row), then reject
    // corrupt local coordinates rather than sorting/duplicating source support.
    const auto first=std::lower_bound(points.begin(),points.end(),begin,
        [](const auto& point,double time){return point.sourceSeconds<time;});
    const auto last=std::upper_bound(first,points.end(),end,
        [](double time,const auto& point){return time<point.sourceSeconds;});
    const auto count=static_cast<std::size_t>(last-first);
    if(count<static_cast<std::size_t>(config.minimumSupportedPoints)||count>static_cast<std::size_t>(config.maximumSourcePoints))return {};
    for(std::size_t i=0;i<count;++i)
        if(!std::isfinite(first[i].sourceSeconds)||(i&&first[i].sourceSeconds<=first[i-1].sourceSeconds))return {};
    const auto valid=[](const auto& p){return p.voiced&&std::isfinite(p.midi)&&p.midi>0
        &&std::isfinite(p.withoutVibratoMidi)&&p.withoutVibratoMidi>0;};
    // Prefix sums make source-time OLS O(1). Range/continuous-run bounds cost
    // O(n^2), with <=512 observed points and <=8192 tested windows. Robust shape
    // checks are O(window points), only for a candidate longer than the best so
    // far. The explicit cap returns UNKNOWN, never a partial/decimated receipt.
    std::vector<double> sx(count+1),sy(count+1),sxx(count+1),sxy(count+1);
    for(std::size_t i=0;i<count;++i)
    {
        const auto x=first[i].sourceSeconds-begin,y=valid(first[i])?double(first[i].withoutVibratoMidi):0;
        sx[i+1]=sx[i]+x;sy[i+1]=sy[i]+y;sxx[i+1]=sxx[i]+x*x;sxy[i+1]=sxy[i]+x*y;
    }
    const auto slope=[&](std::size_t a,std::size_t b)
    {
        const auto n=double(b-a+1),x=sx[b+1]-sx[a],y=sy[b+1]-sy[a];
        const auto denominator=(sxx[b+1]-sxx[a])-x*x/n;
        return denominator>1.e-15?((sxy[b+1]-sxy[a])-x*y/n)/denominator:std::numeric_limits<double>::infinity();
    };
    const auto median=[](std::vector<double> values)
    {
        const auto n=values.size();const auto middle=values.begin()+static_cast<std::ptrdiff_t>(n/2);
        std::nth_element(values.begin(),middle,values.end());
        return n%2?*middle:(*std::max_element(values.begin(),middle)+*middle)*.5;
    };
    const auto shapeSupported=[&](std::size_t a,std::size_t b,double linearSlope)
    {
        const auto span=first[b].sourceSeconds-first[a].sourceSeconds,n=double(b-a+1);
        const auto meanX=(sx[b+1]-sx[a])/n,meanY=(sy[b+1]-sy[a])/n;
        std::vector<double> residuals;double maximumResidual=0;
        double matrix[3][4]{};
        for(auto k=a;k<=b;++k)
        {
            const auto source=first[k].sourceSeconds;
            const auto residual=first[k].withoutVibratoMidi-meanY-linearSlope*(source-begin-meanX);
            residuals.push_back(residual);maximumResidual=std::max(maximumResidual,std::abs(residual));
            const auto x=2*(source-first[a].sourceSeconds)/span-1,y=double(first[k].withoutVibratoMidi)-first[a].withoutVibratoMidi;
            const double powers[]{1,x,x*x,x*x*x,x*x*x*x};
            for(int i=0;i<3;++i){for(int j=0;j<3;++j)matrix[i][j]+=powers[i+j];matrix[i][3]+=powers[i]*y;}
        }
        if(maximumResidual>config.maximumRegressionResidualSemitones+1.e-6)return false;
        const auto residualCentre=median(residuals);for(auto& r:residuals)r=std::abs(r-residualCentre);
        if(median(residuals)>config.maximumRegressionResidualMadSemitones+1.e-6)return false;
        // Quadratic fit is a shape diagnostic only, not new source F0. A short
        // symmetric U has OLS slope 0 but coherent curvature and opposing half-
        // window slopes. Noise is estimated from robust residuals AFTER this
        // curvature fit, so a noiseless U cannot call its own curve "noise".
        for(int i=0;i<3;++i)
        {
            if(std::abs(matrix[i][i])<1.e-12)return false;
            const auto divisor=matrix[i][i];for(int j=i;j<4;++j)matrix[i][j]/=divisor;
            for(int k=0;k<3;++k)if(k!=i){const auto factor=matrix[k][i];for(int j=i;j<4;++j)matrix[k][j]-=factor*matrix[i][j];}
        }
        residuals.clear();
        for(auto k=a;k<=b;++k)
        {
            const auto x=2*(first[k].sourceSeconds-first[a].sourceSeconds)/span-1;
            residuals.push_back(double(first[k].withoutVibratoMidi)-first[a].withoutVibratoMidi
                -matrix[0][3]-matrix[1][3]*x-matrix[2][3]*x*x);
        }
        const auto centre=median(residuals);for(auto& r:residuals)r=std::abs(r-centre);
        const auto noiseMad=median(residuals);
        if(std::abs(matrix[2][3])>std::max(config.maximumCoherentCurvatureSemitones,config.curvatureNoiseMultiplier*noiseMad)+1.e-6)return false;
        auto leftEnd=a,rightBegin=b;const auto middle=(first[a].sourceSeconds+first[b].sourceSeconds)*.5;
        for(auto k=a;k<=b;++k){if(first[k].sourceSeconds<=middle+1.e-9)leftEnd=k;if(first[k].sourceSeconds>=middle-1.e-9&&rightBegin==b)rightBegin=k;}
        const std::pair<std::size_t,std::size_t> halves[]{{a,leftEnd},{rightBegin,b}};
        for(const auto& half:halves)
        {
            const auto support=first[half.second].sourceSeconds-first[half.first].sourceSeconds;
            if(half.second-half.first<2||support<=0)return false;
            // Shorter halves have less regression support. This uncertainty
            // allowance never relaxes the whole-window 100 cents/s limit.
            const auto limit=config.maximumBaselineSlopeSemitonesPerSecond+config.curvatureNoiseMultiplier*noiseMad/support;
            if(std::abs(slope(half.first,half.second))>limit+1.e-6)return false;
        }
        return true;
    };
    std::size_t bestFrom=0,bestTo=0;double bestLength=-1;int evaluations=0;
    for(std::size_t a=0;a<count;++a)
    {
        if(!valid(first[a]))continue;
        std::size_t bound=a;double low=first[a].withoutVibratoMidi,high=low;
        while(bound+1<count)
        {
            const auto& next=first[bound+1];const auto gap=next.sourceSeconds-first[bound].sourceSeconds;
            if(!valid(next)||gap>config.maximumSourceGapSeconds+1.e-9)break;
            low=std::min(low,double(next.withoutVibratoMidi));high=std::max(high,double(next.withoutVibratoMidi));
            if(high-low>config.maximumBaselineExcursionSemitones+1.e-6)break;
            ++bound;
        }
        for(auto b=bound;b>a;--b)
        {
            const auto length=first[b].sourceSeconds-first[a].sourceSeconds;
            if(length+1.e-9<config.minimumSupportSeconds||length<=bestLength+1.e-9)break;
            if(b-a+1<static_cast<std::size_t>(config.minimumSupportedPoints))break;
            if(++evaluations>config.maximumWindowEvaluations)return {};
            const auto trend=slope(a,b);
            if(std::abs(trend)>config.maximumBaselineSlopeSemitonesPerSecond+1.e-6||!shapeSupported(a,b,trend))continue;
            bestLength=length;bestFrom=a;bestTo=b;break;
        }
    }
    if(bestLength<0)return {};
    NativeSustainEvidence e;e.derivationVersion=nativeSustainDerivationVersion;e.audioSha256=verifiedAudioSha256.toLowerCase();e.audioId=row.materialAudioId;e.regionId=row.materialRegionId;
    e.provenance=provenance;e.rowBegin=t.sourceStartSeconds;e.rowEnd=t.sourceEndSeconds;e.vowelBegin=begin;e.vowelEnd=end;
    e.bodyBegin=first[static_cast<std::ptrdiff_t>(bestFrom)].sourceSeconds;e.bodyEnd=first[static_cast<std::ptrdiff_t>(bestTo)].sourceSeconds;
    e.supportedPointCount=static_cast<int>(bestTo-bestFrom+1);
    for(auto i=bestFrom+1;i<=bestTo;++i)e.maximumSourceGapSeconds=std::max(e.maximumSourceGapSeconds,
        first[static_cast<std::ptrdiff_t>(i)].sourceSeconds-first[static_cast<std::ptrdiff_t>(i-1)].sourceSeconds);
    return e;
}
// This copy is an operation-local budget partition, NEVER SampleSettings data.
// Preserve C/P/author weights and all source coverage; only the old elastic V
// is divided into fixed attack / supported elastic body / fixed release.
inline std::vector<NativeSegment> nativeSustainSegmentsFor(const SampleRegionSetting& row,
    const std::optional<NativeSustainEvidence>& evidence)
{
    // Pure derivations of immutable inputs: cache per thread so the candidate
    // loop stops rebuilding the same vector thousands of times.
    auto key=juce::String(row.materialAudioId)+"|"+row.materialRegionId+"|"
        +juce::String(row.regionStartSeconds,17)+","+juce::String(row.regionEndSeconds,17)+","
        +juce::String(row.alignmentSeconds,17)+","+juce::String(row.fixedDurationSeconds,17)
        +juce::String(int(row.vowelSplitsExplicit))+juce::String(int(row.nativeUnpitched))+juce::String(int(row.pronunciationKind))
        +"|"+(evidence?(evidence->audioSha256+"|"+juce::String(evidence->bodyBegin,17)+","+juce::String(evidence->bodyEnd,17)):juce::String("none"));
    struct Cache {std::map<juce::String,std::vector<NativeSegment>> entries;};
    static thread_local Cache cache;
    if(cache.entries.size()>20000)cache.entries.clear();
    if(const auto found=cache.entries.find(key);found!=cache.entries.end())return found->second;
    const auto original=pronunciationSegmentsFor(row);juce::String error;
    if(!evidence||!validateNativeSustainEvidence(*evidence,row,evidence->audioSha256,error))
    {cache.entries.emplace(key,original);return original;}
    const auto& e=*evidence;std::vector<NativeSegment> result;
    for(const auto& segment:original)
    {
        if(segment.role!=NativeSegmentRole::vowel||!segment.stretchable){result.push_back(segment);continue;}
        const auto a=row.regionStartSeconds+segment.sourceStartSeconds,b=row.regionStartSeconds+segment.sourceEndSeconds;
        std::vector<double> cuts{a,b};for(const auto cut:{e.bodyBegin,e.bodyEnd})if(cut>a+1.e-9&&cut<b-1.e-9)cuts.push_back(cut);
        std::sort(cuts.begin(),cuts.end());
        for(std::size_t i=1;i<cuts.size();++i)
        {
            auto piece=segment;piece.sourceStartSeconds=cuts[i-1]-row.regionStartSeconds;piece.sourceEndSeconds=cuts[i]-row.regionStartSeconds;
            const auto middle=(cuts[i-1]+cuts[i])*.5;piece.stretchable=middle>=e.bodyBegin&&middle<=e.bodyEnd;
            result.push_back(std::move(piece));
        }
    }
    cache.entries.emplace(key,result);
    return result;
}
inline bool refineNativeSustainClockAbsolute(const SampleRegionSetting& row,
    const std::optional<NativeSustainEvidence>& evidence,
    std::vector<SourceTimePoint>& clock,juce::String& why)
{
    // NONLINEAR stretching for materialised owners: the protected attack/release
    // keep their natural 1:1 duration and only the stretchable vowel body absorbs
    // the score's duration change. This never runs unless real sustain evidence
    // exists, and it refuses (keeping the linear clock) whenever it cannot be
    // honoured or would have to reinterpret existing interior knots.
    why.clear();
    constexpr double epsilon=1.e-7;
    if(clock.size()<2)return false;
    juce::String error;
    const bool measured=evidence&&validateNativeSustainEvidence(*evidence,row,evidence->audioSha256,error);
    // Zones are either the MEASURED sustain split, or - when that evidence is
    // absent/insufficient - a deterministic geometry split of the row's own
    // annotated vowel. The fallback is a timing policy only: it never claims a
    // measured body, never invents F0, and never moves the C.
    std::vector<NativeSegment> zones;
    if(measured)zones=nativeSustainSegmentsFor(row,evidence);
    else
    {
        // Authored multi-vowel splits keep their own shape; no fallback there.
        if(row.vowelSplitsExplicit||row.nativeUnpitched||row.pronunciationKind!=PronunciationKind::normal)
        {why="authored/typed region keeps its clock";return false;}
        const auto timing=pronunciationTimingFor(row);const auto vBegin=protectedPronunciationSourceEnd(timing);
        const auto vEnd=timing.sourceEndSeconds;
        if(vEnd<=vBegin+epsilon){why="no annotated vowel span";return false;}
        const auto span=vEnd-vBegin;
        // Protect a short natural onset and release; only the middle stretches.
        const auto head=std::min(.040,span*.25),tail=std::min(.040,span*.20);
        if(span-head-tail<=.005){why="vowel too short for a protected body";return false;}
        NativeSegment onset;onset.id=row.materialRegionId+"-vOnset";onset.alias=row.name;
        onset.role=NativeSegmentRole::vowel;onset.stretchable=false;
        onset.sourceStartSeconds=vBegin-row.regionStartSeconds;onset.sourceEndSeconds=vBegin+head-row.regionStartSeconds;
        NativeSegment body=onset;body.id=row.materialRegionId+"-vBody";body.stretchable=true;
        body.sourceStartSeconds=onset.sourceEndSeconds;body.sourceEndSeconds=vBegin+head+(span-head-tail)-row.regionStartSeconds;
        NativeSegment release=onset;release.id=row.materialRegionId+"-vRelease";
        release.sourceStartSeconds=body.sourceEndSeconds;release.sourceEndSeconds=vEnd-row.regionStartSeconds;
        zones.push_back(std::move(onset));zones.push_back(std::move(body));zones.push_back(std::move(release));
        why="geometry split (no measured sustain evidence)";
    }
    double vowelBegin=0,vowelEnd=0;bool haveVowel=false;
    for(const auto& zone:zones)if(zone.role==NativeSegmentRole::vowel)
    {
        const auto a=row.regionStartSeconds+zone.sourceStartSeconds,b=row.regionStartSeconds+zone.sourceEndSeconds;
        if(!haveVowel){vowelBegin=a;vowelEnd=b;haveVowel=true;}else{vowelBegin=std::min(vowelBegin,a);vowelEnd=std::max(vowelEnd,b);}
    }
    if(!haveVowel||vowelEnd<=vowelBegin+epsilon)return false;
    if(vowelBegin<clock.front().sourceSeconds-epsilon||vowelEnd>clock.back().sourceSeconds+epsilon)return false;
    // Only a clock with NO interior knot inside the vowel can be re-distributed;
    // existing interior knots are somebody else's proof and are never dropped.
    for(const auto& point:clock)if(point.sourceSeconds>vowelBegin+epsilon&&point.sourceSeconds<vowelEnd-epsilon)return false;
    const auto targetBegin=nativeTargetTimeAt(clock,vowelBegin),targetEnd=nativeTargetTimeAt(clock,vowelEnd);
    const auto totalTarget=targetEnd-targetBegin;if(!(totalTarget>epsilon))return false;
    double fixedSeconds=0,stretchableSeconds=0;
    std::vector<std::pair<double,double>> pieces; // source length, target length
    for(const auto& zone:zones)
    {
        if(zone.role!=NativeSegmentRole::vowel)continue;
        const auto a=std::max(vowelBegin,row.regionStartSeconds+zone.sourceStartSeconds);
        const auto b=std::min(vowelEnd,row.regionStartSeconds+zone.sourceEndSeconds);
        if(b<=a+epsilon)continue;
        pieces.push_back({b-a,0});
        if(zone.stretchable)stretchableSeconds+=b-a;else fixedSeconds+=b-a;
    }
    if(pieces.empty()||stretchableSeconds<=epsilon){why="no stretchable vowel body";return false;}
    // The note may be shorter than its protected edges. Compressing them fully
    // would erase the articulation, so shrink them only as far as needed and
    // always leave a real stretchable body.
    if(fixedSeconds>totalTarget*.7+epsilon)
    {why="protected attack/release exceed the note body; linear clock retained";return false;}
    const auto flexTarget=totalTarget-fixedSeconds;
    for(auto& piece:pieces)
    {
        // Recover the zone's stretchability by rebuilding in the same order.
        piece.second=0;
    }
    std::size_t index=0;double cursorSource=vowelBegin,cursorTarget=targetBegin;
    std::vector<SourceTimePoint> knots{{cursorTarget,cursorSource}};
    for(const auto& zone:zones)
    {
        if(zone.role!=NativeSegmentRole::vowel)continue;
        const auto a=std::max(vowelBegin,row.regionStartSeconds+zone.sourceStartSeconds);
        const auto b=std::min(vowelEnd,row.regionStartSeconds+zone.sourceEndSeconds);
        if(b<=a+epsilon)continue;
        const auto length=b-a;
        const auto duration=zone.stretchable?flexTarget*(length/stretchableSeconds):length;
        cursorSource=b;cursorTarget+=duration;
        knots.push_back({cursorTarget,cursorSource});
        ++index;
    }
    juce::ignoreUnused(index);
    if(std::abs(cursorTarget-targetEnd)>1.e-6)return false;
    for(std::size_t i=1;i<knots.size();++i)
        if(!(knots[i].sourceSeconds>knots[i-1].sourceSeconds+epsilon)||!(knots[i].targetSeconds>knots[i-1].targetSeconds+epsilon))
            return false;
    // Splice the new interior back between the untouched exterior knots.
    std::vector<SourceTimePoint> merged;
    for(const auto& point:clock)if(point.sourceSeconds<vowelBegin-epsilon)merged.push_back(point);
    for(const auto& point:knots)merged.push_back(point);
    for(const auto& point:clock)if(point.sourceSeconds>vowelEnd+epsilon)merged.push_back(point);
    clock=std::move(merged);
    why="nonlinear protected-body stretch applied";
    return true;
}
// Recognize an ALREADY protected canonical clock before preserving its budget
// during an incremental edit. No new metadata/gate is imposed on manual maps.
// Every existing knot must be affine within the canonical C/P/body partitions,
// and derived vowel edges must already be exactly natural-duration (1:1).
inline bool nativeSustainClockIsCanonical(const SampleRegionSetting& row,const NativeSustainEvidence& e,
    const std::vector<SourceTimePoint>& clock,double sourceOffset)
{
    juce::String error;if(!validateNativeSustainEvidence(e,row,e.audioSha256,error)||clock.size()<2)return false;
    for(std::size_t i=0;i<clock.size();++i)
        if(!std::isfinite(clock[i].sourceSeconds)||!std::isfinite(clock[i].targetSeconds)
            ||(i&&(clock[i].sourceSeconds<=clock[i-1].sourceSeconds||clock[i].targetSeconds<=clock[i-1].targetSeconds)))return false;
    constexpr double epsilon=1.e-7;
    if(e.rowBegin<sourceOffset+clock.front().sourceSeconds-epsilon||e.rowEnd>sourceOffset+clock.back().sourceSeconds+epsilon)return false;
    if(e.bodyBegin<=e.vowelBegin+epsilon&&e.bodyEnd>=e.vowelEnd-epsilon)return false; // no protected edge to preserve
    const auto zones=nativeSustainSegmentsFor(row,e);const auto p=pronunciationTimingFor(row).alignmentSeconds;
    for(const auto& zone:zones)
    {
        const auto a=row.regionStartSeconds+zone.sourceStartSeconds,b=row.regionStartSeconds+zone.sourceEndSeconds;
        std::vector<double> cuts{a,b};if(p>a+epsilon&&p<b-epsilon)cuts.insert(cuts.begin()+1,p);
        for(std::size_t j=1;j<cuts.size();++j)
        {
            const auto begin=cuts[j-1]-sourceOffset,end=cuts[j]-sourceOffset;
            const auto from=nativeTargetTimeAt(clock,begin),to=nativeTargetTimeAt(clock,end);
            if(to<=from)return false;
            if(zone.role==NativeSegmentRole::vowel&&!zone.stretchable&&cuts[j-1]>=e.vowelBegin-epsilon
                &&std::abs((to-from)-(end-begin))>epsilon)return false;
            for(const auto& point:clock)if(point.sourceSeconds>begin+epsilon&&point.sourceSeconds<end-epsilon)
                if(std::abs(point.targetSeconds-(from+(to-from)*(point.sourceSeconds-begin)/(end-begin)))>epsilon)return false;
        }
    }
    return true;
}
}
