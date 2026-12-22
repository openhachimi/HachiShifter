#pragma once
#include "ProjectModel.h"
#include "backend/RenderService.h"
#include <map>
namespace hachi
{
// Owned by a single headless export. Never allocated or armed in the editor.
struct NativeSeamTrace
{
    static constexpr int rate = 48000;
    struct Lane
    {
        juce::String track, id, backend, source, memberId, precedingMember, followingMember;
        double from{}, to{}, fadeIn{}, fadeOut{}, sourceOffset{}, sourceRate{};
        int start{};
        std::vector<float> before, after, gain;
        std::vector<unsigned char> periodic;
        juce::Array<juce::var> controls, notes, clock;
        juce::String assignment, session;
        juce::var factor, details;
        bool nativeGrid=false;
        int voicedHints=0;
        std::vector<float> fixedMix;
        bool hasPeriodic=false;
        std::vector<float> phaseShift;
        double bridgeTime=-1.,supportTime=-1.;
        int supportLength=0;
        bool outgoing=false;
    };
    double from{},to{};
    std::map<std::pair<std::string,juce::String>,Lane> lanes;
    Lane* lane(const std::string&,const ClipData&);
    void controls(const std::string&,const ClipData&,const backend::Mld5FileRenderRequest&,
                  const juce::String& assignment,const juce::String& session={});
    template<class Owners> void planFullSupport(const Owners&);
    bool fullSupport=false;
    juce::String factorError;
    bool write(const juce::File&,juce::DynamicObject&);
    bool trialPass=false, trialPrepared=false;
    float adjustedWeight(const Lane&,double time,float weight) const;
};
int runNativeSeamDiagnostic(const juce::StringArray&);
}
