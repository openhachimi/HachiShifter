#pragma once
#include "VoiceRecordingCache.h"
#include "NativeTrimSource.h"
#include "MaterialSourceAnalysisCache.h"

namespace hachi::MaterialRecordingAnalysis
{
// Explicitly registered folders can contain plain recordings or nested classic OTO banks.
// Discover a known bank when browsing a recording outside the manager.
inline juce::File libraryFor(const juce::File& audio, const juce::File& registered = {})
{
    if (registered != juce::File{} && audio.isAChildOf(registered)) return registered;
    juce::File classic;
    for (auto dir = audio.getParentDirectory(); dir != dir.getParentDirectory(); dir = dir.getParentDirectory())
    {
        if (dir.getChildFile("otto.ini").existsAsFile() || dir.getChildFile(".hachi-analysis").isDirectory()
            || dir.getChildFile("character.txt").existsAsFile()) return dir;
        if (classic == juce::File{})
            for (const auto* name : { "oto.ini", "oto.jie.ini", "oto4.ini", "otomou.ini" })
                if (dir.getChildFile(name).existsAsFile()) { classic = dir; break; }
    }
    return classic;
}

// Called only on workers. A registration and a simultaneous first drag/preview
// share one inference. Reopening a library only needs the validated file.
inline backend::AnalysisResult analyse(const juce::File& root, const juce::File& audio,
    const backend::AnalysisConfig& config, juce::String& error, backend::AnalysisService::Progress progress = {},
    bool* cacheHit = nullptr, const juce::String& expectedSHA = {}, bool prepareOnly = false)
{
    error.clear();
    if (cacheHit) *cacheHit = false;
    // Unsaved TTS transfers remove only WAV and OTTO when the document is discarded.
    const bool temporaryTts = root != juce::File{} && root.getParentDirectory().getParentDirectory().getFileName() == "tts-pending"
        && root.getParentDirectory().getFileName().length() == 32;
    const auto signature = (root == juce::File{} || temporaryTts) ? juce::String{} : backend::AnalysisService::materialConfigSignature(config);
    if (signature.isEmpty())
        return prepareOnly ? backend::AnalysisResult{} : backend::AnalysisService::analyse(audio, config, error, progress);
    const auto hash = VoiceRecordingCache::sourceSignature(audio);
    if (hash.isEmpty() || (expectedSHA.isNotEmpty() && expectedSHA != hash))
    { error = "Material recording is missing or has changed."; return {}; }

    juce::InterProcessLock lock("HachiMaterialAnalysis-" + hash + "-" + signature);
    for (;;)
    {
        const auto started = juce::Time::getMillisecondCounterHiRes();
        if (lock.enter(250)) break; // Local RAII lock releases at scope exit.
        if (progress) progress(0.0); // Closing the material browser can cancel a queued preparation.
        // An immediate native mutex error must not prevent a recording from being used.
        // The cache writer independently protects atomic publication.
        if (juce::Time::getMillisecondCounterHiRes() - started < 125.0) break;
    }
    backend::AnalysisResult result;
    if (VoiceRecordingCache::load(root, hash, signature, result))
    {
        if (VoiceRecordingCache::sourceSignature(audio) != hash
            || backend::AnalysisService::materialConfigSignature(config) != signature)
        { error = "Material recording or analysis configuration changed while loading."; return {}; }
        const auto localStatus = backend::AnalysisService::status(config);
        result.status.gameModelDirectory = localStatus.gameModelDirectory;
        result.status.fcpeModelPath = localStatus.fcpeModelPath;
        if (cacheHit) *cacheHit = true;
        if (progress) progress(1.0);
        return result;
    }
    auto full=config;full.preserveFullSourcePitch=true;
    result = backend::AnalysisService::analyse(audio, full, error, progress);
    if((result.status.activeBackend=="GAME+FCPE"||result.status.activeBackend=="GAME+AstraF0")&&!result.sourcePitchNotes.empty()&&error.isEmpty()){
        result.sourcePitch=nativeSourcePitchReference(result.sourcePitchNotes,[](double t){return t;});
        result.gameCompleted=!result.notes.empty();
    }
    if (result.gameCompleted && result.sourcePitch && error.isEmpty())
    {
        if (VoiceRecordingCache::sourceSignature(audio) != hash
            || backend::AnalysisService::materialConfigSignature(config) != signature)
        { error = "Material recording or analysis configuration changed during analysis."; return {}; }
        juce::String reason;
        if (!VoiceRecordingCache::store(root, hash, signature, result, reason))
        {
            result.warning += (result.warning.isEmpty() ? "" : "\n") + reason;
            juce::Logger::writeToLog("Material analysis cache: " + reason);
        }
    }
    return result;
}
}
