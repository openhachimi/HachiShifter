#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <vector>

namespace hachi::backend
{
struct LocalAiEntry
{
    juce::String id, title, cwd;
    bool resumable = true;
};

// Blocking, read-only discovery. Invoke on a worker, never on the UI/audio thread.
std::vector<LocalAiEntry> listLocalAiSessions(const juce::String& provider, const std::atomic_bool& cancel);
LocalAiEntry readLocalAiSession(const juce::String& provider, const juce::String& id,
                                juce::String& transcript, const std::atomic_bool& cancel);
}
