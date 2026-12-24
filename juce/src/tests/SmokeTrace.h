#pragma once
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

namespace hachi
{
// Crash-triage trace shared by the smoke fixtures. HACHI_SMOKE_TRACE=<file>
// appends one flushed line per step, so a fixture that ends the process with an
// access violation still shows the last statement that ran. Unset in normal
// runs; nothing is written and no file is opened.
inline void smokeTrace(const juce::String& line)
{
    static const auto path = juce::SystemStats::getEnvironmentVariable("HACHI_SMOKE_TRACE", {});
    if (path.isEmpty()) return;
    juce::File(path).appendText(juce::String("[") + juce::String(juce::Time::getMillisecondCounterHiRes(), 1)
        + "] " + line + "\n");
}
}
