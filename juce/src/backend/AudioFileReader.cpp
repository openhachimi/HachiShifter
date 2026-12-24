#include "AudioFileReader.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include <filesystem>
#include <list>
#include <map>
#include <mutex>

namespace hachi::backend
{
namespace
{
juce::StringArray ffmpegExecutables()
{
    juce::StringArray result;
    const auto configured = juce::SystemStats::getEnvironmentVariable(
        "HACHISHIFTER_FFMPEG", {});
    if (configured.isNotEmpty()) result.add(configured);
    const auto executableDirectory = juce::File::getSpecialLocation(
        juce::File::currentExecutableFile).getParentDirectory();
#if JUCE_WINDOWS
    const auto executableName = juce::String("ffmpeg.exe");
    constexpr auto pathSeparator = ";";
#else
    const auto executableName = juce::String("ffmpeg");
    constexpr auto pathSeparator = ":";
#endif
    const auto bundled = executableDirectory.getChildFile(executableName);
    if (bundled.existsAsFile()) result.add(bundled.getFullPathName());
    juce::StringArray paths;
    paths.addTokens(juce::SystemStats::getEnvironmentVariable("PATH", {}), pathSeparator, {});
    for (const auto& path : paths)
    {
        const auto candidate = juce::File(path.unquoted()).getChildFile(executableName);
        if (candidate.existsAsFile()) result.add(candidate.getFullPathName());
    }
    result.removeDuplicates(false);
    return result;
}

juce::File transcodedAudioFile(const juce::File& source)
{
    const auto identity = audioSourceStamp(source);
    const auto cache = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("HachiShifterNext-media-cache");
    if (cache.createDirectory().failed()) return {};
    const auto output = cache.getChildFile(
        "v3-" + juce::String::toHexString(identity) + ".wav");
    if (output.existsAsFile() && output.getSize() > 44) return output;

    const auto temporary = output.getSiblingFile(output.getFileNameWithoutExtension()
        + "." + juce::Uuid().toString() + ".part.wav");
    for (const auto& executable : ffmpegExecutables())
    {
        juce::StringArray arguments {
            executable, "-v", "error", "-nostdin", "-y", "-i",
            source.getFullPathName(), "-map", "0:a:0", "-vn", "-c:a",
            "pcm_s16le", temporary.getFullPathName()
        };
        juce::ChildProcess process;
        if (!process.start(arguments, 0)) continue;
        if (!process.waitForProcessToFinish(120'000))
        {
            process.kill();
            temporary.deleteFile();
            continue;
        }
        if (process.getExitCode() == 0 && temporary.existsAsFile() && temporary.getSize() > 44)
        {
            if (audioSourceStamp(source) != identity) { temporary.deleteFile(); return {}; }
            if (output.existsAsFile()) { temporary.deleteFile(); return output; }
            if (temporary.moveFileTo(output)) return output;
        }
        temporary.deleteFile();
    }
    return {};
}
}


// Compressed decoders can land on a neighbouring frame after a seek. Only the
// producer advances a decoder. Consumers have independent readers over one
// sample clock, including the channel layout and sample type used by analysis.
bool useSequentialPcm(const juce::File& file)
{
    return file.hasFileExtension("mp3;mp2;mpa;wma;wmv;asf;aac;adts;m4a;m4b;mp4;mov;ogg;oga;opus;webm");
}

juce::int64 audioSourceStamp(const juce::File& file)
{
    const auto name = file.getFullPathName();
    std::error_code error;
   #if JUCE_WINDOWS
    const std::filesystem::path path(name.toWideCharPointer());
   #else
    const std::filesystem::path path(name.toStdString());
   #endif
    const auto time = std::filesystem::last_write_time(path, error);
    auto stamp = static_cast<juce::uint64>(name.hashCode64());
    auto add = [&] (juce::uint64 value) { stamp = stamp * 1099511628211ULL ^ value; };
    add(static_cast<juce::uint64>(file.getSize()));
    add(static_cast<juce::uint64>(error ? file.getLastModificationTime().toMilliseconds()
                                       : time.time_since_epoch().count()));
    add(file.getFileIdentifier());
    return static_cast<juce::int64>(stamp);
}

struct SharedPcm
{
    using Frame = juce::int64;
    const juce::File file;
    const Frame stamp, frames;
    const unsigned channels;
    const double rate;
    const unsigned bits;
    const bool floating;
    const juce::String formatName;
    const juce::StringPairArray metadata;
    const size_t bytes;
    std::atomic<Frame> available { 0 }; // -1 on failure; [0,available) is immutable
    juce::MemoryBlock memory;
    std::unique_ptr<juce::TemporaryFile> backing;
    std::unique_ptr<juce::MemoryMappedFile> mapping;
    int* samples = nullptr;

    SharedPcm(juce::File path, Frame identity, const juce::AudioFormatReader& reader)
        : file(std::move(path)), stamp(identity), frames(reader.lengthInSamples),
          channels(reader.numChannels), rate(reader.sampleRate), bits(reader.bitsPerSample),
          floating(reader.usesFloatingPointData), formatName(reader.getFormatName()),
          metadata(reader.metadataValues), bytes(size_t(frames) * channels * sizeof(int)) {}

    bool allocate()
    {
        if (bytes <= 32u * 1024 * 1024)
        {
            memory.setSize(bytes, false);
            samples = static_cast<int*>(memory.getData());
        }
        else
        {
            // The mapping belongs to the live snapshot. Never put PCM beside user media.
            backing = std::make_unique<juce::TemporaryFile>(".hachi-pcm");
            {
                juce::FileOutputStream output(backing->getFile());
                if (!output.openedOk() || !output.setPosition(static_cast<Frame>(bytes - 1))
                    || !output.writeByte(0)) return false;
                output.flush();
                if (output.getStatus().failed()) return false;
            }
            mapping = std::make_unique<juce::MemoryMappedFile>(
                backing->getFile(), juce::MemoryMappedFile::readWrite);
            if (mapping->getSize() != bytes) return false;
            samples = static_cast<int*>(mapping->getData());
        }
        return samples != nullptr;
    }

    void publish(Frame end)
    {
        available.store(end, std::memory_order_release);
        available.notify_all();
    }

    bool decode()
    {
        // Construct/destruct the codec on the worker that uses it (Windows COM).
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> decoder(formats.createReaderFor(file));
        if (!decoder || decoder->sampleRate != rate || decoder->lengthInSamples != frames
            || decoder->numChannels != channels || decoder->usesFloatingPointData != floating
            || audioSourceStamp(file) != stamp || !allocate()) return false;

        std::vector<int*> planes(channels);
        for (Frame start = 0; start < frames;)
        {
            const auto count = static_cast<int>(std::min<Frame>(65536, frames - start));
            for (unsigned ch = 0; ch < channels; ++ch)
                planes[ch] = samples + ch * frames + start;
            if (!decoder->read(planes.data(), static_cast<int>(channels), start, count, false))
                return false;
            start += count;
            if (start < frames) publish(start);
        }
        return audioSourceStamp(file) == stamp;
    }
};

namespace
{
class PcmReader final : public juce::AudioFormatReader
{
public:
    explicit PcmReader(std::shared_ptr<SharedPcm> data)
        : AudioFormatReader(nullptr, data->formatName), pcm(std::move(data))
    {
        sampleRate = pcm->rate;
        lengthInSamples = pcm->frames;
        numChannels = pcm->channels;
        bitsPerSample = pcm->bits;
        usesFloatingPointData = pcm->floating;
        metadataValues = pcm->metadata;
    }

    bool readSamples(int* const* dst, int channels, int offset,
                     juce::int64 start, int count) override
    {
        clearSamplesBeyondAvailableLength(dst, channels, offset, start, count, lengthInSamples);
        if (count <= 0) return true;
        // Playback checks readiness before mixing. Non-realtime work may request
        // a later slice while the initial sequential pass is still in progress.
        auto end = pcm->available.load(std::memory_order_acquire);
        while (end >= 0 && end < start + count)
        {
            pcm->available.wait(end, std::memory_order_acquire);
            end = pcm->available.load(std::memory_order_acquire);
        }
        for (int ch = 0; ch < channels; ++ch)
            if (dst[ch] != nullptr)
            {
                if (end < 0 || ch >= static_cast<int>(numChannels))
                    juce::zeromem(dst[ch] + offset, size_t(count) * sizeof(int));
                else
                    std::memcpy(dst[ch] + offset, pcm->samples + ch * lengthInSamples + start,
                                size_t(count) * sizeof(int));
            }
        return end >= 0;
    }
    const std::shared_ptr<SharedPcm> pcm;
};

class PcmCache
{
    using Key = std::pair<juce::String, juce::int64>;
    std::mutex mutex;
    std::map<Key, std::weak_ptr<SharedPcm>> live;
    std::list<std::shared_ptr<SharedPcm>> recent;
    juce::ThreadPool workers { 2 };

    std::shared_ptr<SharedPcm> find(const Key& key)
    {
        auto it = live.find(key);
        if (it == live.end()) return {};
        auto entry = it->second.lock();
        if (!entry || entry->available.load() < 0) return {};
        auto pos = std::find(recent.begin(), recent.end(), entry);
        if (pos != recent.end()) recent.splice(recent.begin(), recent, pos);
        return entry;
    }

public:
    std::unique_ptr<juce::AudioFormatReader> open(juce::AudioFormatManager& formats,
                                                  const juce::File& file)
    {
        const Key key {file.getFullPathName(), audioSourceStamp(file)};
        {
            std::lock_guard lock(mutex);
            if (auto data = find(key)) return std::make_unique<PcmReader>(std::move(data));
        }
        std::unique_ptr<juce::AudioFormatReader> info(formats.createReaderFor(file));
        if (!info || info->lengthInSamples < 1 || info->numChannels < 1
            || info->numChannels > 256 || info->sampleRate <= 0
            || static_cast<juce::uint64>(info->lengthInSamples)
                > std::numeric_limits<size_t>::max() / sizeof(int) / info->numChannels) return {};

        auto data = std::make_shared<SharedPcm>(file, key.second, *info);
        info.reset();
        std::lock_guard lock(mutex);
        if (auto other = find(key)) return std::make_unique<PcmReader>(std::move(other));
        std::erase_if(live, [] (const auto& item) { return item.second.expired(); });
        live[key] = data;
        // Keep a bounded set of inactive sources warm between analysis, editing
        // and export. Evicting here never invalidates active readers.
        recent.remove_if([&](const auto& item) { return item->file == file; });
        recent.push_front(data);
        size_t remaining = 192u * 1024 * 1024;
        int slots = 16;
        for (auto it = recent.begin(); it != recent.end();)
        {
            if (slots == 0 || (*it)->bytes > remaining)
                it = recent.erase(it);
            else
            {
                remaining -= (*it)->bytes;
                --slots;
                ++it;
            }
        }
        workers.addJob([data]
        {
            bool ok = false;
            try { ok = data->decode(); }
            catch (...) { /* Wake all readers and fail this generation. */ }
            data->publish(ok ? data->frames : -1);
        });
        return std::make_unique<PcmReader>(std::move(data));
    }
};
}

const SharedPcm* sharedPcm(const juce::AudioFormatReader& reader) noexcept
{
    if (auto* cached = dynamic_cast<const PcmReader*>(&reader)) return cached->pcm.get();
    return nullptr;
}

bool audioReaderPending(const juce::AudioFormatReader& reader) noexcept
{
    if (auto* pcm = sharedPcm(reader))
    {
        const auto end = pcm->available.load(std::memory_order_acquire);
        return end >= 0 && end < pcm->frames;
    }
    return false;
}

bool audioReaderFailed(const juce::AudioFormatReader& reader) noexcept
{
    if (auto* pcm = sharedPcm(reader)) return pcm->available.load() < 0;
    return false;
}


void setSourceThumbnail(juce::AudioThumbnail& thumbnail, juce::AudioFormatManager& formats,
                        const juce::File& file)
{
    if (!useSequentialPcm(file))
    {
        thumbnail.setSource(new juce::FileInputSource(file));
        return;
    }
    auto reader = openProjectReader(formats, file);
    if (!reader) return;
    const auto* pcm = reader ? sharedPcm(*reader) : nullptr;
    thumbnail.setReader(reader.release(), pcm ? pcm->stamp : audioSourceStamp(file));
}

std::unique_ptr<juce::AudioFormatReader> openProjectReader(
    juce::AudioFormatManager& formats, const juce::File& file)
{
    if (useSequentialPcm(file)) {
        static PcmCache cache;
        return cache.open(formats,file);
    }
    return std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(file));
}

std::unique_ptr<juce::AudioFormatReader> createAudioReader(
    juce::AudioFormatManager& formats, const juce::File& file)
{
    if (!file.existsAsFile()) return {};
    if (auto reader = openProjectReader(formats,file)) return reader;
    if (!useSequentialPcm(file))
    {
        if (auto stream = file.createInputStream())
            if (auto* reader = formats.createReaderFor(std::move(stream)))
                return std::unique_ptr<juce::AudioFormatReader>(reader);
    }
    auto transcoded = transcodedAudioFile(file);
    if (!transcoded.existsAsFile()) return {};
    if (auto* reader = formats.createReaderFor(transcoded))
        return std::unique_ptr<juce::AudioFormatReader>(reader);
    if (!transcoded.deleteFile()) return {};
    transcoded = transcodedAudioFile(file);
    return std::unique_ptr<juce::AudioFormatReader>(
        transcoded.existsAsFile() ? formats.createReaderFor(transcoded) : nullptr);
}
}
