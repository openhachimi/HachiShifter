    // Shared picker lifecycle for manual review and revision-checked Live MCP actions.
    struct MaterialCandidatePreview;
    std::shared_ptr<MaterialCandidatePreview> materialCandidatePreview;
    struct LiveMaterialPicker
    {
        std::uint64_t serial = 0, revision = 0;
        juce::String token, document, noteId, state, error;
    } liveMaterialPicker;

    void connectMaterialPreview(class PronunciationCandidateBox&, const std::shared_ptr<MaterialInputSession>&);
    void finishLiveMaterialPicker(std::uint64_t serial, bool accepted, const juce::String& error);
    void dismissIdleBackgroundPicker();
    juce::var liveMaterialChoice(const juce::String& action, const juce::var& args, juce::String& error);
    bool previewMaterialCandidate(const MaterialPronunciationCandidate& candidate, juce::String& state);
