#pragma once
#include <juce_core/juce_core.h>
#include <optional>
namespace hachi
{
// Separate diagnostic TU keeps the production application's already-large Main
// from expanding the entire new test suite on every frontend rebuild.
std::optional<int> runNativeAutoMaterialDiagnostic(const juce::StringArray& arguments);
}
