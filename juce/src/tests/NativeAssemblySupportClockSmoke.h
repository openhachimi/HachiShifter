#pragma once
#include "../backend/NsfHifiganRenderer.h"
#include "../NativeVirtualConnectionPlan.h"
#include <iostream>
namespace hachi
{
inline bool runNativeAssemblySupportClockSmoke(const juce::File& out)
{
    if(out.createDirectory().failed())return false;bool ok=true;juce::String log;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";};
    constexpr double origin=89.64,seam=89.79,end=90.03,rate=44100.;
    NativeVirtualConnectionPlan plan;NativeVirtualMember a,b;
    a.noteId="left";a.from=origin;a.to=seam;b.noteId="right";b.from=seam;b.to=end;
    plan.members={a,b};plan.handovers.push_back({a.noteId,b.noteId,seam,seam,false});
    backend::NsfHifiganSourcePart part;part.supportFrom=seam-origin;part.supportTo=end-origin;
    part.gainAt=[&](double local){return float(nativeVirtualMemberContribution(plan,1,origin+local));};
    const auto local=6615./rate;
    check("reproduces_absolute_owner_vs_inverse_origin_roundoff",origin+local==seam&&local<part.supportFrom&&part.gainAt(local)==1.f);
    check("old_duplicate_local_gate_reproduces_sample_hole",backend::nativeSourceAssemblyGainAt(part,local)==0.f);
    part.gainDefinesSupport=true;
    check("absolute_contribution_is_single_support_authority",backend::nativeSourceAssemblyGainAt(part,local)==1.f);
    int losses=0,extra=0;
    for(int sample=0;sample<22050;++sample)
    {
        const auto t=sample/rate,absolute=origin+t;const auto expected=absolute>=seam&&absolute<end?1.f:0.f;
        const auto actual=backend::nativeSourceAssemblyGainAt(part,t);losses+=actual<expected;extra+=actual>expected;
    }
    check("no_lost_or_added_samples_across_original_absolute_support",losses==0&&extra==0);
    part.gainAt=[&](double t){return .25f*float(nativeVirtualMemberContribution(plan,1,origin+t));};
    check("author_gain_is_not_normalized_or_applied_twice",backend::nativeSourceAssemblyGainAt(part,local)==.25f);
    part.gainAt=[](double){return 0.f;};check("authored_zero_is_preserved",backend::nativeSourceAssemblyGainAt(part,local)==0.f);
    part.gainAt=[](double){return 1.f;};part.gainDefinesSupport=false;
    check("generic_external_callback_retains_explicit_half_open_support",backend::nativeSourceAssemblyGainAt(part,local)==0.f&&backend::nativeSourceAssemblyGainAt(part,part.supportFrom)==1.f&&backend::nativeSourceAssemblyGainAt(part,part.supportTo)==0.f);
    const bool saved=out.getChildFile("verification.txt").replaceWithText(log);if(!ok)std::cerr<<log<<std::endl;
    std::cout<<"native-assembly-support-clock="<<ok<<std::endl;return ok&&saved;
}
}
