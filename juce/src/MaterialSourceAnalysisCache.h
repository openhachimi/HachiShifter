#pragma once
#include "backend/AnalysisService.h"

namespace hachi::MaterialSourceAnalysisCache
{
// Physical recording bytes and the resolved GAME/FCPE configuration identify
// immutable acoustic facts. Annotation IDs, source paths and project edits do not.
juce::String sourceSignature(const juce::File& audio);
bool load(const juce::File& libraryRoot, const juce::String& sourceSHA,
          const juce::String& configSignature, backend::AnalysisResult& result);
bool store(const juce::File& libraryRoot, const juce::String& sourceSHA,
           const juce::String& configSignature, const backend::AnalysisResult& result,
           juce::String& error);
}
