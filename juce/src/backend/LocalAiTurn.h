#pragma once
#include <juce_core/juce_core.h>
#include <atomic>

namespace hachi::backend
{
struct LocalAiReply { juce::String id, text, error; };
// Actual .exe or npm entry script (only when a Node runtime is available).
// An empty string means the provider was not found. Probe on a worker.
juce::String localAiExecutablePath(const juce::String& provider);

// Only the editor tool transport uses this narrower resolver. Keep npm entry
// and runtime together so launch never performs a second PATH search.
struct TuningProgram {
    juce::File executable,script;
    static TuningProgram resolve(const juce::File& packaged,const juce::StringArray& roots);
    juce::String commandPrefix() const;
};
TuningProgram tuningProgram();

// Blocking: invoke from an owned worker, never the audio/message thread.
LocalAiReply runLocalAiTurn(const juce::String& provider, const juce::String& id,
                            const juce::File& cwd, const juce::String& prompt,
                            const std::atomic_bool& cancel,const juce::String& model = {});
}
