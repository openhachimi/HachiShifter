#pragma once

#include "../backend/AudioFileReader.h"
#include <algorithm>
#include <array>
#include <future>
#include <iostream>
#include <latch>

namespace hachi
{
inline bool compressedSourceSmoke(const juce::File& folder, const juce::File& input)
{
    bool ok = true;
    const auto check = [&](const char* name, bool pass)
    {
        std::cout << name << "=" << (pass ? 1 : 0) << std::endl;
        ok &= pass;
        return pass;
    };
    if (!check("mp3_fixture", input.hasFileExtension("mp3") && input.existsAsFile()
                             && folder.createDirectory().wasOk())) return false;
    const juce::TemporaryFile copy(folder.getChildFile("compressed-source.mp3"));
    const auto& file = copy.getFile();
    if (!check("private_copy", input.copyFileTo(file))) return false;

    // Establish the decoder's own sample clock without ever seeking. A reference
    // made with another MP3 decoder can include a different amount of padding.
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> raw(formats.createReaderFor(file));
    if (!check("native_mp3_decoder", raw && raw->lengthInSamples >= 8192
        && raw->lengthInSamples <= 32000000 && raw->numChannels >= 1 && raw->numChannels <= 2)) return false;
    const auto rate = raw->sampleRate;
    const int frames = static_cast<int>(raw->lengthInSamples);
    juce::AudioBuffer<float> reference(static_cast<int>(raw->numChannels), frames);
    if (!check("sequential_reference", raw->read(&reference, 0, frames, 0, true, true)
        && reference.getMagnitude(0, frames) > 0.001f)) return false;
    raw.reset();

    const auto slicesMatch = [](juce::AudioFormatReader& reader, const juce::AudioBuffer<float>& source)
    {
        const int n = source.getNumSamples();
        if (reader.lengthInSamples != n || int(reader.numChannels) != source.getNumChannels()) return false;
        juce::AudioBuffer<float> block(source.getNumChannels(), 2051);
        for (const int start : { n * 3 / 4 + 7, 31, n / 5, n - 113, -47, n / 2 + 3, n / 5, 0 })
        {
            for (int ch = 0; ch < block.getNumChannels(); ++ch)
                std::fill_n(block.getWritePointer(ch), block.getNumSamples(), 2.f);
            if (!reader.read(&block, 1, 2049, start, true, true)) return false;
            for (int ch = 0; ch < block.getNumChannels(); ++ch)
            {
                if (block.getSample(ch, 0) != 2.f || block.getSample(ch, 2050) != 2.f) return false;
                for (int k = 0; k < 2049; ++k)
                {
                    const auto expected = juce::isPositiveAndBelow(start + k, n) ? source.getSample(ch, start + k) : 0.f;
                    if (block.getSample(ch, k + 1) != expected) return false;
                }
            }
        }
        return true;
    };

    // Two consumers start cold, as when an imported clip enters analysis and
    // waveform generation at once. Each consumer owns its reader and cursor.
    std::latch start(2);
    const auto openAndRead = [&]
    {
        juce::AudioFormatManager manager;
        manager.registerBasicFormats();
        start.arrive_and_wait();
        auto reader = backend::createAudioReader(manager, file);
        if (reader && (reader->sampleRate != rate || !slicesMatch(*reader, reference))) reader.reset();
        return reader;
    };
    auto worker = std::async(std::launch::async, openAndRead);
    auto a = openAndRead();
    auto b = worker.get();
    if (!check("parallel_random_slices_exact", a && b)) return false;
    const auto* identity = backend::sharedPcm(*a);
    check("independent_readers_share_pcm", a.get() != b.get() && identity && identity == backend::sharedPcm(*b));
    check("end_read_completes_decode", !backend::audioReaderPending(*a) && !backend::audioReaderFailed(*a));
    auto next = backend::createAudioReader(formats, file);
    check("repeated_crop_reuses_pcm", next && identity == backend::sharedPcm(*next)
                                     && slicesMatch(*next, reference));

    // A valid, independent silent MP3. MPEG-1 Layer III, mono, 128 kbps,
    // 44.1 kHz, 417 bytes/frame, zero granule data. Only replace our copy.
    std::array<unsigned char, 417 * 64> silent {};
    for (std::size_t pos = 0; pos < silent.size(); pos += 417)
    {
        silent[pos] = 0xff;
        silent[pos + 1] = 0xfb;
        silent[pos + 2] = 0x90;
        silent[pos + 3] = 0xc0;
    }
    if (!check("replace_private_mp3", file.replaceWithData(silent.data(), silent.size()))) return false;
    auto replacement = backend::createAudioReader(formats, file);
    juce::AudioBuffer<float> probe(1, 4096);
    check("replacement_has_new_pcm", replacement && backend::sharedPcm(*replacement)
        && backend::sharedPcm(*replacement) != identity && replacement->sampleRate == 44100
        && replacement->numChannels == 1 && replacement->lengthInSamples >= 8192
        && replacement->read(&probe, 0, 4096, replacement->lengthInSamples - 4096, true, true)
        && probe.getMagnitude(0, 4096) < 0.0001f);
    check("existing_reader_retains_its_samples", slicesMatch(*a, reference));

    const juce::TemporaryFile wav(folder.getChildFile("direct-source.wav"));
    juce::AudioBuffer<float> stereo(2, 8192);
    for (int k = 0; k < stereo.getNumSamples(); ++k)
    {
        stereo.setSample(0, k, (k % 97 - 48) / 64.f);
        stereo.setSample(1, k, (k % 73 - 36) / 64.f);
    }
    {
        auto stream = wav.getFile().createOutputStream();
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream
            ? format.createWriterFor(stream.release(), 48000, 2, 32, {}, 0) : nullptr);
        if (!check("stereo_wav_fixture", writer && writer->writeFromAudioSampleBuffer(stereo, 0, 8192))) return false;
    }
    auto direct = backend::createAudioReader(formats, wav.getFile());
    check("stereo_wav_direct_and_exact", direct && !backend::sharedPcm(*direct)
          && direct->sampleRate == 48000 && slicesMatch(*direct, stereo));
    return ok;
}
}
