#pragma once
#include <juce_cryptography/juce_cryptography.h>
#include <functional>
#include <cmath>

namespace hachi::backend::wcsSourceRecovery
{
// Only the engine selects and decodes a model. These inexpensive metadata
// stamps invalidate the editor's rendered audio when a candidate changes.
inline juce::String signature(const juce::File& nominal, const juce::File& engine)
{
    if (nominal == juce::File{} || nominal.existsAsFile()) return {};
    const auto adjacent = [&](const juce::String& suffix) {
        return nominal.getSiblingFile(nominal.getFileName() + suffix);
    };
    const auto engineDir = engine.getParentDirectory();
    const auto installed = engineDir.getFileName().equalsIgnoreCase("engines")
        ? engineDir.getParentDirectory() : engineDir;
    auto cacheName = nominal.withFileExtension("cs").getFileName();
    juce::Array<juce::File> candidates;
    candidates.add(nominal.withFileExtension("cs")); candidates.add(adjacent(".cs"));
    candidates.add(installed.getChildFile("Cache/WCSNDM/Native").getChildFile(cacheName));
    const auto localPath = juce::SystemStats::getEnvironmentVariable("LOCALAPPDATA", {});
    if (localPath.isNotEmpty())
    {
        const juce::File local(localPath);
        candidates.add(local.getChildFile("HachiShifter/Cache/WCSNDM/Native").getChildFile(cacheName));
        const auto identity = nominal.getFullPathName().toLowerCase();
        const auto digest = juce::SHA256(identity.toRawUTF8(), identity.getNumBytesAsUTF8()).toHexString();
        candidates.add(local.getChildFile("WCSNDM/analysis").getChildFile(digest).getChildFile("analysis.cs"));
    }
    for (auto ext : {".l0", ".llsm2", ".llsm"})
    {
        candidates.add(adjacent(ext));
        candidates.add(nominal.withFileExtension(ext));
    }
    juce::MemoryOutputStream stream;
    const auto stamp = [&](const juce::File& file) {
        stream.writeString(file.getFullPathName());
        stream.writeInt64(file.getSize());
        stream.writeInt64(file.getLastModificationTime().toMilliseconds());
    };
    for (const auto& file : candidates)
        if (file.existsAsFile())
        {
            stamp(file);
            const auto wal = file.getSiblingFile(file.getFileName() + "-wal");
            if (file.hasFileExtension("cs") && wal.existsAsFile()) stamp(wal);
        }
    if (stream.getDataSize() == 0) return {};
    stamp(engine);
    for (auto name : {"wcs_cs.py", "WCSNDM-K0-native.exe"})
        stamp(engine.getSiblingFile(name));
    return juce::SHA256(stream.getData(), stream.getDataSize()).toHexString();
}

inline bool decode(const juce::File& nominal, const juce::File& engine, const juce::File& output,
                   double knownFullDuration, const std::function<bool()>& cancelled, juce::String& error)
{
    if (cancelled && cancelled()) return false;
    juce::StringArray args {engine.getFullPathName(), "--recover-source", nominal.getFullPathName(), output.getFullPathName()};
    if (knownFullDuration > 0.0 && std::isfinite(knownFullDuration))
        args.add(juce::String(knownFullDuration, 12));
    juce::ChildProcess child;
    if (!child.start(args, 0)) { error = "Cannot start WCSNDM for " + nominal.getFileName(); return false; }
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 300000.;
    while (child.isRunning())
    {
        if ((cancelled && cancelled()) || juce::Time::getMillisecondCounterHiRes() > deadline)
        {
            child.kill(); child.waitForProcessToFinish(2000);
            error = "WCSNDM source recovery stopped: " + nominal.getFileName();
            return false;
        }
        juce::Thread::sleep(10);
    }
    if (child.getExitCode() == 0 && output.getSize() > 44) return true;
    error = "WCSNDM could not recover source audio: " + nominal.getFullPathName();
    return false;
}
}
