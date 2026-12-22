#pragma once
#include "../backend/AnalysisModelIdentity.h"
#include "../backend/AnalysisService.h"
#include <iostream>

namespace hachi
{
inline bool runMaterialModelIdentitySmoke(const juce::File& output)
{
    using namespace backend;
    const auto makeConfig = [](const juce::File& folder)
    {
        AnalysisConfig config;
        config.inference = InferenceBackend::cpu;
        config.gameModelDirectory = folder.getChildFile("medium");
        config.gameModelDirectory.createDirectory();
        for (const auto* name : AnalysisModelIdentity::gameFiles)
            config.gameModelDirectory.getChildFile(name).replaceWithText("model-content");
        config.fcpeModelPath = folder.getChildFile("fcpe.onnx");
        config.fcpeModelPath.replaceWithText("fcpe-content");
        return config;
    };
    auto config = makeConfig(output.getChildFile("model-identity-a"));
    const auto moved = makeConfig(output.getChildFile("model-identity-b"));
    const auto initial = AnalysisService::materialConfigSignature(config);
    if (initial.isEmpty()) return false;
    const bool portable = initial == AnalysisService::materialConfigSignature(moved);
    const auto file = config.gameModelDirectory.getChildFile("encoder.onnx");
    const auto timestamp = file.getLastModificationTime();
    {
        auto stream = file.createOutputStream();
        if (!stream || !stream->setPosition(0) || !stream->writeByte('X')) return false;
    }
    file.setLastModificationTime(timestamp);
    const auto changed = AnalysisService::materialConfigSignature(config);
    config.fcpeModelPath.replaceWithText("fcpe-updated");
    const auto differentFcpe = AnalysisService::materialConfigSignature(config);
    config.inference = InferenceBackend::automatic;
    const auto differentRequest = AnalysisService::materialConfigSignature(config);
    std::cout << "model_signature_survives_relocation=" << portable
              << "\nsame_length_mtime_weight_change_invalidates=" << (changed != initial)
              << "\nfcpe_change_invalidates=" << (changed != differentFcpe)
              << "\nprovider_change_invalidates=" << (differentRequest != differentFcpe) << std::endl;
    return portable && changed.isNotEmpty() && changed != initial && differentFcpe.isNotEmpty()
        && differentFcpe != changed && differentRequest.isNotEmpty() && differentRequest != differentFcpe;
}
}
