#include "AnalysisModelIdentity.h"
#include <juce_cryptography/juce_cryptography.h>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#else
 #include <sys/stat.h>
#endif

namespace hachi::backend::AnalysisModelIdentity
{
namespace
{
struct Version
{
    std::uint64_t fileId, volumeId;
    std::int64_t size, change, modification;
    bool operator==(const Version&) const = default;
};

// Only the process-local memo uses filesystem metadata. The persisted identity
// is the SHA-256 of the actual bytes and can travel with the model.
std::optional<Version> versionOf(const juce::File& file)
{
#if JUCE_WINDOWS
    const auto handle = CreateFileW(file.getFullPathName().toWideCharPointer(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return {};
    FILE_BASIC_INFO times{};
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = GetFileInformationByHandleEx(handle, FileBasicInfo, &times, sizeof(times))
                 && GetFileInformationByHandle(handle, &info);
    CloseHandle(handle);
    if (!ok || times.ChangeTime.QuadPart == 0) return {};
    return Version{ (std::uint64_t(info.nFileIndexHigh) << 32) | info.nFileIndexLow,
                    info.dwVolumeSerialNumber, (std::int64_t(info.nFileSizeHigh) << 32) | info.nFileSizeLow,
                    times.ChangeTime.QuadPart, times.LastWriteTime.QuadPart };
#else
    struct stat info{};
    if (::stat(file.getFullPathName().toRawUTF8(), &info) != 0) return {};
    const auto nanos = [](const timespec& t) { return std::int64_t(t.tv_sec) * 1000000000 + t.tv_nsec; };
   #if JUCE_MAC || JUCE_IOS
    const auto change = info.st_ctimespec, modification = info.st_mtimespec;
   #else
    const auto change = info.st_ctim, modification = info.st_mtim;
   #endif
    return Version{ std::uint64_t(info.st_ino), std::uint64_t(info.st_dev), info.st_size, nanos(change), nanos(modification) };
#endif
}
}

juce::String fileHash(const juce::File& file)
{
    struct Entry { Version version; juce::String digest; };
    static std::map<juce::String, Entry> known;
    static std::mutex mutex;
    const auto key = file.getFullPathName();
    const auto version = versionOf(file);
    if (version)
    {
        std::scoped_lock lock(mutex);
        const auto it = known.find(key);
        if (it != known.end() && it->second.version == *version) return it->second.digest;
    }
    auto stream = file.createInputStream();
    if (!stream || stream->getTotalLength() <= 0) return {};
    const auto hash = juce::SHA256(*stream).toHexString();
    if (stream->getStatus().failed() || stream->getPosition() != stream->getTotalLength() || versionOf(file) != version)
        return {};
    if (version)
    {
        std::scoped_lock lock(mutex);
        if (known.size() >= 8192 && !known.contains(key)) known.erase(known.begin());
        known.insert_or_assign(key, Entry{ *version, hash });
    }
    return hash;
}

juce::String fileRevisionKey(const juce::File& file)
{
    if (const auto stamp = versionOf(file))
    {
        juce::String key;
        key << juce::String::toHexString(stamp->volumeId) << ":" << juce::String::toHexString(stamp->fileId)
            << ":" << juce::String::toHexString(stamp->size) << ":" << juce::String::toHexString(stamp->change)
            << ":" << juce::String::toHexString(stamp->modification);
        return key;
    }
    return fileHash(file);
}

juce::String gameHash(const juce::File& directory)
{
    juce::String hashes;
    for (const auto* name : gameFiles)
    {
        const auto hash = fileHash(directory.getChildFile(name));
        if (hash.isEmpty()) return {};
        hashes += hash;
    }
    return juce::SHA256(hashes.toUTF8()).toHexString();
}
}
