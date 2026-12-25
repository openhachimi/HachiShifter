#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <functional>
#include <map>
#include <memory>

namespace hachi
{
// Optional out-of-process generator. Only explicit, acknowledged transfers
// enter the material browser; model lifetime and inference stay in the plugin.
class TtsGeneratorPlugin final : private juce::Timer
{
public:
    using ImportAudio = std::function<juce::File(const juce::File&, juce::String&)>;
    TtsGeneratorPlugin();
    ~TtsGeneratorPlugin() override;
    bool open(const juce::File& manifest, const juce::File& sessionParent,
              const juce::String& projectSession, const juce::String& destinationLabel,
              ImportAudio import, juce::String& error);
    void projectChanged(const juce::String& projectSession);
    // Both production timer and integration checks use this same consumer.
    void poll();
    juce::File sessionDirectory() const { return directory; }
    static bool validateManifest(const juce::File&, juce::File& executable,
                                 juce::File& script, juce::String& error);
private:
    friend bool runTtsTransferSmoke(const juce::File&);
    bool beginTransfer(const juce::File&,const juce::String&,const juce::String&,ImportAudio,juce::String&);
    void consumeRequests();
    void timerCallback() override { poll(); }
    void retire();
    bool writeState(bool active);
    juce::var receive(const juce::File& packet);
    juce::File directory;
    juce::String session, label;
    ImportAudio importAudio;
    std::map<juce::String, juce::var> unpublishedReceipts;
    struct Workbenches;
    std::unique_ptr<Workbenches> workbenches;
};
}
