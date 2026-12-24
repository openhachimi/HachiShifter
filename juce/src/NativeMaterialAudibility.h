#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include <string>

namespace hachi
{
// Source-domain selection evidence only. This does not change a source clock,
// audio samples, voicing, F0, annotation rows or renderer. Energy is not clarity.
struct NativeMaterialRmsProfile
{
    std::string sourceSHA;
    double frameSeconds=.005,durationSeconds=0;
    std::vector<float> rms;
};
struct NativeMaterialBodyEvidence
{
    bool known=false,hardRejected=false;
    double domainSeconds=0,activeSeconds=0,stableSeconds=0,activeFraction=0;
    double leadingQuietSeconds=0,trailingQuietSeconds=0;
    bool operator==(const NativeMaterialBodyEvidence&) const=default;
};
inline NativeMaterialBodyEvidence nativeMaterialBodyEvidence(const NativeMaterialRmsProfile& profile,double from,double to)
{
    NativeMaterialBodyEvidence result;
    if(!std::isfinite(from)||!std::isfinite(to)||from<0||to<=from||to>profile.durationSeconds+1.e-6||profile.rms.empty())return result;
    const auto a=std::min(profile.rms.size(),std::size_t(std::floor(from/profile.frameSeconds)));
    const auto b=std::min(profile.rms.size(),std::size_t(std::ceil(to/profile.frameSeconds)));
    if(b<=a)return result;
    std::vector<float> levels(profile.rms.begin()+a,profile.rms.begin()+b);
    for(const auto value:levels)if(!std::isfinite(value)||value<0)return result;
    std::sort(levels.begin(),levels.end());
    // Only digital/near-digital silence is a hard exclusion. Scale relative to
    // the domain's loudest measured frame so quiet speech/whisper and naturally
    // unvoiced vowels are not confused with absent F0 or a fixed dBFS gate.
    const auto peak=levels.back();
    const auto quiet=std::max(1.e-7f,peak*.01f); // -40 dB relative amplitude
    std::vector<float> active;for(const auto level:levels)if(level>quiet)active.push_back(level);
    const auto median=active.empty()?0.f:active[active.size()/2];
    const auto stableThreshold=std::max(quiet,median*.5011872f); // median -6 dB
    result.known=true;result.domainSeconds=to-from;
    double stableRun=0,bestStable=0,firstActive=to,lastActive=from;
    for(std::size_t i=a;i<b;++i)
    {
        const auto lo=std::max(from,i*profile.frameSeconds),hi=std::min(to,(i+1)*profile.frameSeconds),weight=hi-lo;
        if(weight<=0)continue;
        const auto level=profile.rms[i];
        if(level>quiet){result.activeSeconds+=weight;firstActive=std::min(firstActive,lo);lastActive=std::max(lastActive,hi);}
        if(level>=stableThreshold&&level>quiet){stableRun+=weight;bestStable=std::max(bestStable,stableRun);}else stableRun=0;
    }
    result.activeFraction=result.activeSeconds/result.domainSeconds;result.stableSeconds=bestStable;
    result.leadingQuietSeconds=std::max(0.,firstActive-from);result.trailingQuietSeconds=std::max(0.,to-lastActive);
    // Require a real, sufficiently long semantic vowel domain. A 5 ms closure
    // or explicitly unpitched consonant is never sent here as an ordinary vowel.
    // Relative quiet/stability weaknesses remain soft evidence; they cannot
    // independently prove a vowel absent or reject natural unvoiced speech.
    // Hard absence requires EVERY overlapping energy bin to be near digital
    // zero, independent of peak-relative thresholds. A loud click above a real
    // quiet/whispered vowel must never turn that vowel into a hard exclusion.
    // Boundary bins include adjacent PCM, so they can only conservatively KEEP
    // a silent edge domain, never prove it absent from outside-domain content.
    result.hardRejected=result.domainSeconds>=.020-1.e-9&&peak<=1.e-7f;
    return result;
}
// DLL-inspired shortage asymmetry is used on AUDIBLE body seconds only. The
// physical protected/elastic clock remains the existing authority for routing.
inline double nativeMaterialEffectiveLengthCost(double available,double required,double weight)
{
    const auto shortage=available+1.e-9<required;
    return std::abs(std::log(std::max(.005,available))-std::log(std::max(.005,required)))*weight*(shortage?3.:1.);
}
}
