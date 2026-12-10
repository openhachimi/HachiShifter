#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace hachi::backend
{
struct Mld5VcPitchCheck
{
    double relativeMs;
    double baselineCents, candidateCents;
    bool baselineReliable, candidateReliable;
};
enum class Mld5VcCandidateDecision { accept, insufficientEvidence, pitchRegression, noCentralBenefit, levelRegression, sampleStepRegression, scopeViolation };

// Post-render guard for a short, mono, same-grid VC trial. The caller provides
// independent measured PCM pitch, not F0 inherited from the renderer request.
// Indices are half-open and define where changes are allowed and measured.
[[nodiscard]] inline Mld5VcCandidateDecision validateMld5VcCandidate(
    std::span<const Mld5VcPitchCheck> pitch, std::span<const float> before,
    std::span<const float> after, std::size_t ownerBegin, std::size_t ownerEnd,
    std::size_t metricBegin, std::size_t metricEnd) noexcept
{
    using D=Mld5VcCandidateDecision;
    if(before.size()!=after.size()||ownerBegin>=ownerEnd||ownerEnd>before.size()
        ||metricBegin<1||metricBegin>=metricEnd||metricEnd>before.size())return D::scopeViolation;
    double energy[2]{},step[2]{};
    for(std::size_t i=0;i<before.size();++i)
    {
        const double a=before[i],b=after[i];
        if(!std::isfinite(a)||!std::isfinite(b))return D::insufficientEvidence;
        if((i<ownerBegin||i>=ownerEnd)&&a!=b)return D::scopeViolation;
        if(i>=metricBegin&&i<metricEnd)
        {
            energy[0]+=a*a;energy[1]+=b*b;
            step[0]=std::max(step[0],std::abs(a-before[i-1]));step[1]=std::max(step[1],std::abs(b-after[i-1]));
        }
    }
    if(energy[0]<=0.||energy[1]<=0.||std::abs(10.*std::log10(energy[1]/energy[0]))>=1.)return D::levelRegression;
    if(step[1]>std::max(step[0]*1.2,step[0]+.005))return D::sampleStepRegression;
    std::array<int,3> counts{};
    std::array<double,3> a{},b{};
    double last=-1000.;
    for(const auto& v:pitch)
    {
        if(!std::isfinite(v.relativeMs)||v.relativeMs<=last)return D::insufficientEvidence;
        last=v.relativeMs;
        if(v.relativeMs< -12.||v.relativeMs>24.||!v.baselineReliable)continue;
        if(!v.candidateReliable||!std::isfinite(v.baselineCents)||!std::isfinite(v.candidateCents))return D::insufficientEvidence;
        const int part=v.relativeMs<0.?0:v.relativeMs<=9.?1:2;
        ++counts[part];a[part]=std::max(a[part],std::abs(v.baselineCents));b[part]=std::max(b[part],std::abs(v.candidateCents));
        if(std::abs(v.candidateCents)>std::abs(v.baselineCents)+20.)return D::pitchRegression;
    }
    if(counts[0]<2||counts[1]<3||counts[2]<2)return D::insufficientEvidence;
    if(b[0]>a[0]+5.||b[2]>a[2]+5.)return D::pitchRegression;
    return a[1]>=50.&&b[1]<=a[1]*.75?D::accept:D::noCentralBenefit;
}
}
