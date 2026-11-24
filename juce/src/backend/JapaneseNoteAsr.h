#pragma once
#include "JapanesePhonemeAsr.h"
#include <map>
namespace hachi::backend
{
// One inference session for all note slices in a single recording.
class JapaneseNoteAsr final
{
public:
    JapaneseNoteAsr(const juce::File& folder, OrtExecutionConfig settings) : directory(folder), execution(settings) {}
    bool transcribe(const AnnotationAudio&, JapaneseAsrResult&, juce::String&, const AnnotationCancel&, bool isolatedNote = true);
    bool verify(juce::String& error) const;
private:
    juce::File directory;
    OrtExecutionConfig execution;
    juce::String modelHash, vocabHash, metadataHash, activeBackend;
    std::map<std::int64_t, juce::String> symbols;
#if defined(HACHI_HAS_ONNX_ANALYSIS) && HACHI_HAS_ONNX_ANALYSIS
    std::unique_ptr<Ort::Session> session;
#endif
};
}
