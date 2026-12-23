// Included after the NSF translation unit. Reuse its model discovery, HN-SEP,
// cancellation and execution gate, but never its note/chunk rendering policy.
#include "WcsNeural.h"
#include <limits>

namespace hachi::backend::wcs_neural
{
#if defined(HACHI_HAS_ONNX_ANALYSIS) && HACHI_HAS_ONNX_ANALYSIS
namespace
{
struct Pack
{
    ModelFiles files;
    Config config;
    juce::File separator;
};

Pack requirePack(const juce::File& configured, bool hn)
{
    const auto files = modelFiles(configured);
    if (!files || files->onnx.getSize() <= 0)
        throw std::runtime_error("WCS: NSF-HiFiGAN model pack not found");
    if (configured != juce::File{})
    {
        const auto requested = configured.isDirectory()
            ? configured.getChildFile("pc_nsf_hifigan.onnx") : configured;
        if (files->onnx != requested)
            throw std::runtime_error("WCS: configured NSF-HiFiGAN model or config is missing");
    }
    juce::String error;
    const auto config = readConfig(files->config, error);
    if (!config) throw std::runtime_error(error.toStdString());
    if (config->sampleRate > 192000 || config->fftSize < 64 || config->fftSize > 16384
        || config->windowSize < 4 || config->hop > config->windowSize || config->melBands > 1024
        || !(config->maximumHz > config->minimumHz))
        throw std::runtime_error("WCS: unsupported NSF-HiFiGAN audio configuration");
    Pack pack{*files, *config, {}};
    if (hn)
    {
        pack.separator = hifiHnsepFile(*files);
        if (!pack.separator.existsAsFile() || pack.separator.getSize() <= 0)
            throw std::runtime_error("WCS HN: HN-SEP model not found");
        const auto json = juce::JSON::parse(pack.separator.getSiblingFile("config.json").loadFileAsString());
        const int size = int(json.getProperty("n_fft", 2048));
        const int hop = int(json.getProperty("hop_length", 512));
        if (!json.isObject() || int(json.getProperty("sr", 44100)) != 44100
            || size < 128 || size > 8192 || (size & (size - 1)) || hop < 1 || hop > size / 2)
            throw std::runtime_error("WCS HN: invalid HN-SEP configuration");
    }
    return pack;
}

void validateRender(int samples, int rate, int modelRate, const OrtExecutionConfig& execution)
{
    if (samples <= 0 || rate < 8000 || rate > 192000
        || double(samples) * modelRate / rate > std::numeric_limits<int>::max() / 2)
        throw std::runtime_error("WCS: invalid neural audio dimensions");
    if (!inferenceBackendAvailable(execution.requested))
        throw std::runtime_error("WCS: requested ONNX execution provider unavailable");
}

// Each bin is an integral, not a density. Split it by the overlap of the two
// frequency cells. DC and Nyquist own half cells. Never fold ultrasonic energy
// into the model's last bin when converting a higher-rate source.
struct BinShare { int from, to; double fraction; };
std::vector<BinShare> frequencyMap(int bins, int rate, const Config& config)
{
    const int last = config.fftSize / 2;
    const double src = .5 * rate / (bins - 1), dst = double(config.sampleRate) / config.fftSize;
    std::vector<BinShare> shares;
    shares.reserve(std::size_t(bins) + last + 1);
    for (int i = 0, j = 0; i < bins && j <= last;)
    {
        const double lo = std::max(0., (i - .5) * src), hi = std::min(.5 * rate, (i + .5) * src);
        const double a = std::max(0., (j - .5) * dst), b = std::min(.5 * config.sampleRate, (j + .5) * dst);
        const double width = std::min(hi, b) - std::max(lo, a);
        if (width > 0) shares.push_back({i, j, width / (hi - lo)});
        if (hi <= b) ++i;
        if (b <= hi) ++j;
    }
    return shares;
}

struct Features
{
    MelData mel;
    std::vector<float> pitch;
    double targetMeanSquare = 0;
};

Features makeFeatures(const std::vector<float>& power, int bins, int rate, double step,
                      const std::vector<float>& hz, int samples, const Config& config)
{
    if (bins < 2 || bins > 65537 || !std::isfinite(step) || !(step > 0) || hz.empty()
        || power.size() % std::size_t(bins) != 0 || power.size() / std::size_t(bins) != hz.size())
        throw std::runtime_error("WCS: inconsistent power and F0 clocks");
    const double duration = double(samples) / rate;
    std::vector<double> energy(hz.size());
    for (std::size_t i = 0; i < hz.size(); ++i)
    {
        checkNsfCancellation();
        if (!std::isfinite(hz[i]) || hz[i] < 0 || hz[i] >= config.sampleRate * .5)
            throw std::runtime_error("WCS: invalid target F0");
        const auto* row = power.data() + i * bins;
        for (int j = 0; j < bins; ++j)
        {
            if (!std::isfinite(row[j]) || row[j] < 0)
                throw std::runtime_error("WCS: expected finite nonnegative bin power");
            energy[i] += row[j];
        }
    }
    Features features;
    // Integrate the piecewise-linear source energy, including a partial last
    // interval. This is a single level reference for the entire joined group.
    for (std::size_t i = 0; i < energy.size() && i * step < duration; ++i)
    {
        const double left = duration - i * step;
        const bool last = i + 1 == energy.size();
        const double dt = last ? left : std::min(step, left);
        const double delta = last ? 0. : (energy[i + 1] - energy[i]) * (dt / step);
        features.targetMeanSquare += (energy[i] + .5 * delta) * (dt / duration);
    }
    const auto frames = static_cast<std::size_t>(std::ceil(double(samples) * config.sampleRate / rate / config.hop));
    auto& mel = features.mel;
    mel.frames = frames;
    mel.values.resize(frames * config.melBands);
    features.pitch.resize(frames);
    const auto shares = frequencyMap(bins, rate, config);
    const int frequencies = config.fftSize / 2 + 1;
    const auto filters = filterbank(config);
    // The Slaney filters overlap only their two immediate neighbours.
    struct Tap { int band, bin; float weight; };
    std::vector<Tap> taps;
    for (int b = 0; b < config.melBands; ++b)
        for (int k = 0; k < frequencies; ++k)
            if (const auto value = filters[std::size_t(b * frequencies + k)]; value > 0)
                taps.push_back({b, k, value});
    if (taps.empty()) throw std::runtime_error("WCS: empty model Mel filterbank");
    std::vector<double> magnitude(std::size_t(frequencies), 0.), bands(std::size_t(config.melBands), 0.);
    // Parseval for the existing symmetric Hann frontend: sum(w^2)=3*(W-1)/8.
    // Convert one-sided mean square back to the model's unscaled |FFT| units.
    const double fftPower = config.fftSize * (3. * (config.windowSize - 1) / 8.);
    const double stride = double(config.hop) / config.sampleRate / step;
    double logSum = 0., peak = -1.e30;
    std::size_t active = 0;
    for (std::size_t f = 0; f < frames; ++f)
    {
        checkNsfCancellation();
        const double pos = std::min(double(hz.size() - 1), f * stride);
        const auto i = std::size_t(pos), j = std::min(i + 1, hz.size() - 1);
        const double fraction = pos - i;
        // Voicing is categorical. A boundary must not create a spurious low pitch.
        features.pitch[f] = hz[i] > 0 && hz[j] > 0
            ? float(std::exp((1. - fraction) * std::log(double(hz[i])) + fraction * std::log(double(hz[j]))))
            : (fraction < .5 ? hz[i] : hz[j]);
        const auto* a = power.data() + i * bins;
        const auto* b = power.data() + j * bins;
        std::fill(magnitude.begin(), magnitude.end(), 0.);
        for (const auto& share : shares)
            magnitude[share.to] += ((1. - fraction) * a[share.from] + fraction * b[share.from]) * share.fraction;
        for (int k = 0; k < frequencies; ++k)
            magnitude[k] = std::sqrt(magnitude[k] * fftPower * (k == 0 || k == frequencies - 1 ? 1. : .5));
        std::fill(bands.begin(), bands.end(), 0.);
        for (const auto& tap : taps) bands[tap.band] += tap.weight * magnitude[tap.bin];
        const bool audible = (1. - fraction) * energy[i] + fraction * energy[j] > 1.e-14;
        for (int band = 0; band < config.melBands; ++band)
        {
            const double value = std::log(std::max(1.e-10, bands[band]));
            mel.values[std::size_t(band) * frames + f] = float(value);
            if (audible) { logSum += value; ++active; }
            peak = std::max(peak, value);
        }
    }
    // WCS log-Mel v3 mean alignment, once before adding edge context. Bound
    // positive lift on sparse spectra so their few peaks do not all saturate.
    const double ceiling = std::log(50.);
    const double offset = active ? std::min(-6.047 - logSum / active, std::max(0., ceiling - peak)) : 0.;
    for (auto& v : mel.values) v = float(std::clamp(v + offset, -15., ceiling));
    return features;
}

std::vector<float> runGroup(SessionEntry& entry, const Config& config, Features& features)
{
    auto& model = *entry.model;
    auto& mel = features.mel;
    auto& pitch = features.pitch;
    if (model.GetInputCount() != 2 || model.GetOutputCount() != 1)
        throw std::runtime_error("WCS: expected two NSF inputs and one waveform output");
    const auto first = model.GetInputTypeInfo(0);
    const std::size_t mi = first.GetTensorTypeAndShapeInfo().GetShape().size() == 3 ? 0 : 1;
    const auto mt = model.GetInputTypeInfo(mi), pt = model.GetInputTypeInfo(1 - mi);
    const auto m = mt.GetTensorTypeAndShapeInfo(), p = pt.GetTensorTypeAndShapeInfo();
    const auto dims = m.GetShape();
    if (m.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || dims.size() != 3
        || p.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || p.GetShape().size() != 2
        || (dims[1] != config.melBands && dims[2] != config.melBands))
        throw std::runtime_error("WCS: incompatible NSF Mel/F0 inputs");
    constexpr std::size_t context = 16;
    addModelEdgeContext(mel, pitch, config.melBands, context);
    const bool timeFirst = dims[2] == config.melBands;
    if (timeFirst)
    {
        std::vector<float> transposed(mel.values.size());
        for (std::size_t f = 0; f < mel.frames; ++f)
            for (int b = 0; b < config.melBands; ++b)
                transposed[f * config.melBands + b] = mel.values[std::size_t(b) * mel.frames + f];
        mel.values.swap(transposed);
    }
    const auto n = static_cast<int64_t>(mel.frames);
    const int64_t ms[] {1, timeFirst ? n : config.melBands, timeFirst ? config.melBands : n};
    const int64_t ps[] {1, n};
    const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    Ort::Value inputs[] {
        Ort::Value::CreateTensor<float>(memory, mel.values.data(), mel.values.size(), ms, 3),
        Ort::Value::CreateTensor<float>(memory, pitch.data(), pitch.size(), ps, 2)
    };
    Ort::AllocatorWithDefaultOptions allocator;
    const auto melName = model.GetInputNameAllocated(mi, allocator);
    const auto pitchName = model.GetInputNameAllocated(1 - mi, allocator);
    const auto outputName = model.GetOutputNameAllocated(0, allocator);
    const char* names[] {melName.get(), pitchName.get()};
    const char* outputs[] {outputName.get()};
    std::unique_lock<std::mutex> lock;
    if (entry.runMutex) lock = cancellableNsfLock(*entry.runMutex);
    CancellableNsfRun run;
    // Unlike infer(), the WCS carrier is never restarted at chunk boundaries.
    auto output = model.Run(run.options, names, inputs, 2, outputs, 1);
    checkNsfCancellation();
    if (output.size() != 1 || !output.front().IsTensor())
        throw std::runtime_error("WCS: missing NSF waveform");
    const auto info = output.front().GetTensorTypeAndShapeInfo();
    const auto shape = info.GetShape();
    const auto expected = mel.frames * config.hop;
    if (info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || info.GetElementCount() != expected
        || shape.empty() || shape.back() != static_cast<int64_t>(expected))
        throw std::runtime_error("WCS: unexpected NSF waveform size or type");
    const auto* wave = output.front().GetTensorData<float>();
    const auto crop = context * config.hop;
    return {wave + crop, wave + expected - crop};
}
}

bool available(const juce::File& model, bool hn)
{
    try { (void)requirePack(model, hn); return true; }
    catch (const std::exception&) { return false; }
}

juce::String identity(const juce::File& model, bool hn)
{
    try
    {
        const auto pack = requirePack(model, hn);
        const auto stamp = [](const juce::File& file, const juce::File& config) {
            return file.getFullPathName() + "#" + juce::String(file.getSize()) + "#"
                + juce::String(file.getLastModificationTime().toMilliseconds()) + "#"
                + juce::SHA256(config).toHexString();
        };
        auto id = juce::String("wcs-power-mel-v1:") + stamp(pack.files.onnx, pack.files.config);
        if (hn) id << ":hn:" << stamp(pack.separator, pack.separator.getSiblingFile("config.json"));
        return id;
    }
    catch (const std::exception&) { return {}; }
}

std::vector<float> separate(const float* mono, int samples, int rate, const juce::File& model,
                            const OrtExecutionConfig& execution, const std::function<bool()>& cancel)
{
    NsfCancellationScope scope(cancel);
    checkNsfCancellation();
    constexpr int sepRate = 44100;
    validateRender(samples, rate, sepRate, execution);
    if (!mono || !std::all_of(mono, mono + samples, [](float v){ return std::isfinite(v); }))
        throw std::runtime_error("WCS HN: invalid source PCM");
    const auto pack = requirePack(model, true);
    const auto input = resample(mono, samples, rate, sepRate);
    // Use the exact same content identity as hifiSeparate. A phrase owns many
    // short recordings; avoid reopening and hashing the full separator for
    // every already-cached recording. Cold misses still take the authoritative
    // snapshot + interprocess lock in hifiSeparate, never a different model.
    struct SeparatorStamp { juce::String identity,modelDigest,configDigest; };
    static thread_local SeparatorStamp previous;
    const auto config=pack.separator.getSiblingFile("config.json");
    const auto stamp=pack.separator.getFullPathName()+"#"+juce::String(pack.separator.getSize())+"#"
        +juce::String(pack.separator.getLastModificationTime().toMilliseconds())+"#"+juce::SHA256(config).toHexString();
    if(previous.identity!=stamp)previous={stamp,juce::SHA256(pack.separator).toHexString(),juce::SHA256(config).toHexString()};
    const auto settings=juce::JSON::parse(config.loadFileAsString());
    const auto key=hnCache::identityFromDigests(input,previous.modelDigest,previous.configDigest,sepRate,
        int(settings.getProperty("n_fft",2048)),int(settings.getProperty("hop_length",512)));
    auto separated=hnCache::load(key,input.size());
    if(separated.empty())separated=hifiSeparate(input,pack.files,execution,false).harmonic;
    checkNsfCancellation();
    if (separated.size() != input.size()) throw std::runtime_error("WCS HN: incomplete separation");
    auto out = resample(separated.data(), int(separated.size()), sepRate, rate);
    // Double rounding through 44.1 kHz may lose a fractional source sample.
    if (out.empty()) throw std::runtime_error("WCS HN: empty separation");
    out.resize(std::size_t(samples), out.back());
    return out;
}

std::vector<float> decode(const std::vector<float>& power, int bins, int rate, double step,
                          const std::vector<float>& hz, int samples, const juce::File& model,
                          const OrtExecutionConfig& execution, const std::function<bool()>& cancel)
{
    NsfCancellationScope scope(cancel);
    checkNsfCancellation();
    const auto pack = requirePack(model, false);
    validateRender(samples, rate, pack.config.sampleRate, execution);
    auto features = makeFeatures(power, bins, rate, step, hz, samples, pack.config);
    auto entry = session(pack.files.onnx, execution);
    auto wave = runGroup(entry, pack.config, features);
    auto out = resample(wave.data(), int(wave.size()), pack.config.sampleRate, rate);
    if (out.size() < std::size_t(samples)) throw std::runtime_error("WCS: truncated NSF audio");
    out.resize(std::size_t(samples));
    double sum = 0.;
    for (float v : out) sum += double(v) * v;
    if (!std::isfinite(sum) || (features.targetMeanSquare > 0 && !(sum > 0)))
        throw std::runtime_error("WCS: invalid NSF output energy");
    const double gain = sum > 0 ? std::sqrt(features.targetMeanSquare * samples / sum) : 0.;
    for (float& v : out) v = float(v * gain);
    checkNsfCancellation();
    return out;
}
#else
bool available(const juce::File&, bool) { return false; }
juce::String identity(const juce::File&, bool) { return {}; }
std::vector<float> separate(const float*, int, int, const juce::File&, const OrtExecutionConfig&,
                            const std::function<bool()>&)
{
    throw std::runtime_error("WCS HN: ONNX support is not built");
}
std::vector<float> decode(const std::vector<float>&, int, int, double, const std::vector<float>&,
                          int, const juce::File&, const OrtExecutionConfig&, const std::function<bool()>&)
{
    throw std::runtime_error("WCS: ONNX support is not built");
}
#endif
}
