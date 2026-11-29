#pragma once
#include <juce_core/juce_core.h>
#include <optional>
namespace hachi
{
// Bounded REAL-render diagnostics. Keeps complete physical owners and the
// existing route closure; does not trim/retime author notes or invent a clock.
std::optional<int> runNativeSeamDiagnostic(const juce::StringArray& arguments);
}
