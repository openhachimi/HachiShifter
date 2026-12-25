#pragma once
#include "TtsMaterialMove.h"
#include <cstdio>
#include <filesystem>

namespace hachi
{
inline bool hasPendingTtsMaterials(const juce::File& pending)
{
    if (pending == juce::File{} || !pending.isDirectory()) return false;
    for (const auto& entry : juce::RangedDirectoryIterator(pending, false, "*", juce::File::findFiles))
        if (entry.getFile().hasFileExtension("wav")) return true;
    return false;
}

// Copy a snapshot. The document/its recovery copies continue to own the source.
inline juce::File exportPendingTtsMaterials(const juce::File& pending, const juce::File& chosen,
                                           juce::String& error)
{
    namespace fs = std::filesystem;
    error.clear();
    const auto fail = [&](const juce::String& message) { error = message; return juce::File{}; };
    if (!pending.isDirectory() || !chosen.isDirectory()) return fail("Material or destination folder is missing.");

    juce::InterProcessLock lock(TtsMaterialMove::lockName(pending));
    const juce::InterProcessLock::ScopedLockType hold(lock);
    if (!hold.isLocked()) return fail("Could not lock the pending recordings.");

    const auto diskPath = [](const juce::File& file) { return fs::u8path(file.getFullPathName().toStdString()); };
    std::error_code ec;
    const auto destination = fs::canonical(diskPath(chosen), ec);
    if (ec) return fail("Cannot resolve destination folder: " + chosen.getFullPathName());
    const auto stagingRoot = pending.getParentDirectory().getParentDirectory();
    if (pending.isSymbolicLink() || pending.getParentDirectory().isSymbolicLink() || stagingRoot.isSymbolicLink())
        return fail("Pending recordings folder is a link.");
    // Resolve junctions, symbolic links and alternate spellings before testing containment.
    const auto stagingRootPath = diskPath(stagingRoot);
    for (auto parent = destination;; parent = parent.parent_path())
    {
        if (fs::equivalent(parent, stagingRootPath, ec))
            return fail("Choose a destination outside the temporary recordings folder.");
        if (ec) return fail("Cannot verify the destination folder: " + chosen.getFullPathName());
        if (parent == parent.parent_path()) break;
    }

    juce::Array<juce::File> items;
    bool hasAudio = false;
    for (const auto& entry : juce::RangedDirectoryIterator(pending, false, "*", juce::File::findFilesAndDirectories))
    {
        const auto file = entry.getFile();
        const auto wav = file.hasFileExtension("wav");
        if (!wav && file.getFileName() != "otto.ini") continue;
        if (file.isSymbolicLink() || !file.existsAsFile())
            return fail("Expected a regular material file: " + file.getFullPathName());
        items.add(file);
        hasAudio |= wav;
    }
    if (!hasAudio) return fail("No pending WAV recordings were found.");

    const auto temp = chosen.getChildFile(".hachi-tts-" + juce::Uuid().toString() + ".tmp");
    if (!fs::create_directory(diskPath(temp), ec))
        return fail("Cannot create export folder in " + chosen.getFullPathName());
    bool published = false;
    const juce::ScopeGuard cleanup([&] {
        if (published) return;
        for (const auto& source : items) temp.getChildFile(source.getFileName()).deleteFile();
        temp.deleteFile();
    });
    for (const auto& source : items)
    {
        const auto copy = temp.getChildFile(source.getFileName());
        if (!fs::copy_file(diskPath(source), diskPath(copy), ec))
            return fail("Could not copy " + source.getFullPathName() + " to " + chosen.getFullPathName());
    }

    const auto base = juce::String::fromUTF8("无中生有");
    for (int suffix = 1;; ++suffix)
    {
        const auto folder = chosen.getChildFile(suffix == 1 ? base : base + juce::String(suffix));
#if JUCE_WINDOWS
        // Unlike File::moveFileTo, this never removes an existing destination.
        if (_wrename(temp.getFullPathName().toWideCharPointer(), folder.getFullPathName().toWideCharPointer()) != 0)
        {
            if (folder.exists() || folder.isSymbolicLink()) continue;
            return fail("Could not publish " + folder.getFullPathName());
        }
#else
        // Reserve the final name exclusively. POSIX rename atomically replaces our empty directory.
        if (fs::create_directory(diskPath(folder), ec))
        {
            fs::rename(diskPath(temp), diskPath(folder), ec);
            if (ec) { folder.deleteFile(); return fail("Could not publish " + folder.getFullPathName()); }
        }
        else if (folder.exists() || folder.isSymbolicLink()) continue;
        else return fail("Could not create " + folder.getFullPathName());
#endif
        published = true;
        return folder;
    }
}
}
