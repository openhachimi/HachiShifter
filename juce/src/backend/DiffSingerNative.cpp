// Before any system header: the DirectML provider pulls in windows.h.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "DiffSingerNative.h"
#include "DiffSingerLexicon.h"
#include "OrtExecution.h"

#include <juce_cryptography/juce_cryptography.h>
#include <yaml-cpp/yaml.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <limits>
#include <list>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <thread>
#include <unordered_map>
#include <variant>

#if defined(HACHI_HAS_ORT_DML) && HACHI_HAS_ORT_DML
#include <dml_provider_factory.h>
#endif
#if JUCE_WINDOWS
#include <windows.h>
#endif

namespace hachi::backend::dsNative
{
namespace
{
juce::var failureResult(const juce::String& message)
{
    auto* data = new juce::DynamicObject();
    data->setProperty("ok", false);
    data->setProperty("error", message);
    return juce::var(data);
}

#if defined(HACHI_HAS_ONNX_ANALYSIS) && HACHI_HAS_ONNX_ANALYSIS

using Floats = std::vector<float>;
using Integers = std::vector<std::int64_t>;
using Flags = std::vector<std::uint8_t>;
using Points = std::vector<std::pair<double, double>>;
using Curves = std::map<std::string, Floats>;

constexpr double infinity = std::numeric_limits<double>::infinity();
constexpr float notANumber = std::numeric_limits<float>::quiet_NaN();

juce::String utf8(const char* text) { return juce::String::fromUTF8(text); }
juce::String utf8(const std::string& text) { return juce::String::fromUTF8(text.c_str(), static_cast<int>(text.size())); }
std::string std8(const juce::String& text) { return text.toStdString(); }

struct Failure : std::runtime_error
{ explicit Failure(const juce::String& message) : std::runtime_error(message.toStdString()) {} };
struct Cancelled : std::exception {};

[[noreturn]] void fail(const juce::String& message) { throw Failure(message); }
juce::String describe(const std::exception& error) { return utf8(error.what()); }

// ---- numeric helpers matching the reference implementation ------------------

// Bankers' rounding, once per absolute boundary.
std::int64_t roundEven(double value) { return static_cast<std::int64_t>(std::nearbyint(value)); }

// The static CRT's float exp2 is off by one ulp for half of all pitches. A
// vocoder integrates f0 into phase, so waveforms would slowly diverge.
float exactExp2(float value) { return static_cast<float>(std::exp2(static_cast<double>(value))); }

template <typename T>
T pairwiseSum(const T* data, std::size_t count, std::size_t stride = 1)
{
    if (count < 8)
    {
        T sum = 0;
        for (std::size_t i = 0; i < count; ++i) sum += data[i * stride];
        return sum;
    }
    if (count <= 128)
    {
        T r[8];
        for (std::size_t i = 0; i < 8; ++i) r[i] = data[i * stride];
        std::size_t i = 8;
        for (; i + 8 <= count; i += 8) for (std::size_t k = 0; k < 8; ++k) r[k] += data[(i + k) * stride];
        auto sum = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]));
        for (; i < count; ++i) sum += data[i * stride];
        return sum;
    }
    auto half = count / 2;
    half -= half % 8;
    return pairwiseSum(data, half, stride) + pairwiseSum(data + half * stride, count - half, stride);
}

template <typename X, typename Y>
double interpolate(double at, std::size_t count, X&& x, Y&& y)
{
    if (at <= x(0)) return y(0);
    if (at >= x(count - 1)) return y(count - 1);
    std::size_t low = 0, high = count;
    while (high - low > 1)
    {
        const auto middle = low + (high - low) / 2;
        if (at >= x(middle)) low = middle; else high = middle;
    }
    if (at == x(low)) return y(low);
    return (y(low + 1) - y(low)) / (x(low + 1) - x(low)) * (at - x(low)) + y(low);
}

double interpolate(double at, const Points& points)
{ return interpolate(at, points.size(), [&](std::size_t i) { return points[i].first; }, [&](std::size_t i) { return points[i].second; }); }

bool finite(const Floats& values)
{ return std::all_of(values.begin(), values.end(), [](float v) { return std::isfinite(v); }); }

Integers allocate(std::vector<double> weights, std::int64_t length)
{
    for (auto& w : weights) w = std::max(w, .001);
    if (length < static_cast<std::int64_t>(weights.size()))
        fail(utf8("音符过短，无法容纳其音素；请延长音符或减少音素。"));
    const auto remaining = static_cast<double>(length - static_cast<std::int64_t>(weights.size()));
    const auto total = pairwiseSum(weights.data(), weights.size());
    Integers result;
    double running = 0;
    std::int64_t previous = 0;
    for (const auto w : weights)
    {
        running += w;
        const auto next = roundEven(running / total * remaining);
        result.push_back(next - previous + 1);
        previous = next;
    }
    return result;
}

// ---- tensors and sessions ---------------------------------------------------

struct Tensor
{
    Integers shape;
    std::variant<Floats, std::vector<double>, Integers, Flags> data;

    std::size_t size() const { return std::visit([](const auto& v) { return v.size(); }, data); }
    template <typename T> std::vector<T> as() const
    {
        return std::visit([](const auto& v)
        {
            std::vector<T> out;
            out.reserve(v.size());
            for (const auto x : v) out.push_back(static_cast<T>(x));
            return out;
        }, data);
    }
};

Tensor row(Floats v) { const auto n = static_cast<std::int64_t>(v.size()); return { { 1, n }, std::move(v) }; }
Tensor row(Integers v) { const auto n = static_cast<std::int64_t>(v.size()); return { { 1, n }, std::move(v) }; }
Tensor row(Flags v) { const auto n = static_cast<std::int64_t>(v.size()); return { { 1, n }, std::move(v) }; }
Tensor scalar(double v) { return { { 1 }, std::vector<double> { v } }; }
using Tensors = std::map<std::string, Tensor>;

const char* typeName(ONNXTensorElementDataType type)
{
    switch (type)
    {
        case ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT: return "tensor(float)";
        case ONNX_TENSOR_ELEMENT_DATA_TYPE_DOUBLE: return "tensor(double)";
        case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64: return "tensor(int64)";
        case ONNX_TENSOR_ELEMENT_DATA_TYPE_BOOL: return "tensor(bool)";
        case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT32: return "tensor(int32)";
        case ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16: return "tensor(float16)";
        default: return "unknown";
    }
}
bool supportedInput(ONNXTensorElementDataType type)
{
    return type == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || type == ONNX_TENSOR_ELEMENT_DATA_TYPE_DOUBLE
        || type == ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64 || type == ONNX_TENSOR_ELEMENT_DATA_TYPE_BOOL;
}

struct Options
{
    juce::String backend { "cpu" }, quality { "standard" };
    int device = 0;
    std::map<std::string, int> steps;
    double depth = 1;

    static Options read(const juce::var& value)
    {
        Options o;
        const auto get = [&](const char* name, juce::var fallback) { return value.hasProperty(name) ? value[name] : fallback; };
        o.backend = get("backend", "cpu").toString();
        if (o.backend != "cpu" && o.backend != "auto" && o.backend != "directml")
            fail(utf8("DS 推理设备必须为 auto、cpu 或 directml"));
        const auto whole = [](const juce::var& v, double low, double high)
        {
            const auto number = static_cast<double>(v);
            return (v.isInt() || v.isInt64() || v.isDouble()) && std::isfinite(number)
                && number == std::floor(number) && number >= low && number <= high;
        };
        const auto device = get("device", 0);
        if (!whole(device, 0, 31)) fail(utf8("DS GPU 编号必须在 0–31 之间"));
        o.device = static_cast<int>(device);
        o.quality = get("quality", "standard").toString();
        const std::map<juce::String, std::array<int, 3>> presets { { "fast", { 8, 8, 8 } }, { "standard", { 20, 20, 20 } }, { "high", { 50, 40, 40 } } };
        const bool custom = o.quality == "custom";
        if (!custom && !presets.count(o.quality)) fail(utf8("未知 DS 质量档位"));
        const auto defaults = presets.at(custom ? "standard" : o.quality);
        const char* names[] { "acoustic", "pitch", "variance" };
        for (std::size_t i = 0; i < 3; ++i)
        {
            const auto v = custom ? get((juce::String(names[i]) + "_steps").toRawUTF8(), defaults[i]) : juce::var(defaults[i]);
            if (!whole(v, 1, 1000)) fail(utf8("DS 采样步数必须是 1–1000 之间的整数"));
            o.steps[names[i]] = static_cast<int>(v);
        }
        o.depth = custom ? static_cast<double>(get("depth", 1.0)) : 1.0;
        if (!std::isfinite(o.depth) || o.depth <= 0 || o.depth > 1) fail(utf8("DS 声学深度必须大于 0 且不超过 1"));
        return o;
    }
    int stepsFor(const std::string& name) const { const auto at = steps.find(name); return at == steps.end() ? 20 : at->second; }
    juce::var toVar() const
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("backend", backend); o->setProperty("device", device); o->setProperty("quality", quality);
        for (const auto& [name, count] : steps) o->setProperty(juce::Identifier(utf8(name) + "_steps"), count);
        o->setProperty("depth", depth);
        return juce::var(o);
    }
};

Ort::Env& environment()
{
    static Ort::Env value(ORT_LOGGING_LEVEL_ERROR, "hachishifter-diffsinger");
    return value;
}

struct Session;
// Settings and reporting shared by all models of one loaded voicebank.
struct Execution
{
    Options options;
    std::vector<const Session*> sessions;
    juce::StringArray warnings;
    juce::NamedValueSet sampling;
    Ort::RunOptions* run = nullptr;
    const std::atomic<bool>* cancelled = nullptr;

    void check() const { if (cancelled != nullptr && cancelled->load()) throw Cancelled(); }
    juce::var report() const;
};

struct Session
{
    struct Input { std::string name; ONNXTensorElementDataType type; };
    std::vector<Input> inputs;
    std::vector<std::string> outputs;
    juce::String label;
    bool gpu = false;

    Session(Execution& owner, const juce::File& path, const juce::String& name) : label(name), execution(owner), file(path)
    {
        owner.check();
        gpu = owner.options.backend != "cpu";
        if (gpu && !inferenceBackendAvailable(InferenceBackend::directML))
        {
            if (owner.options.backend == "directml") fail(utf8("此版本不含 DS DirectML 推理，请切换 CPU / 自动。"));
            warn(utf8("DirectML 不可用，已使用 CPU"));
            gpu = false;
        }
        try { create(); }
        catch (const std::exception& error)
        {
            if (!gpu || owner.options.backend != "auto") fail(label + utf8(" 加载失败：") + describe(error));
            warn(utf8("GPU 加载失败，已回退 CPU：") + describe(error));
            gpu = false;
            try { create(); }
            catch (const std::exception& retry) { fail(label + utf8(" 加载失败：") + describe(retry)); }
        }
        owner.sessions.push_back(this);
    }

    bool takes(const std::string& name) const { return std::any_of(inputs.begin(), inputs.end(), [&](const auto& i) { return i.name == name; }); }

    std::vector<std::pair<std::string, Tensor>> run(const Tensors& values)
    {
        // Values keep their storage until every Ort::Value below is released.
        std::vector<Tensor> storage;
        storage.reserve(inputs.size());
        for (const auto& input : inputs)
        {
            const auto found = values.find(input.name);
            if (found == values.end()) fail(utf8("不支持的 ") + label + utf8(" 模型输入：") + utf8(input.name));
            const auto& value = found->second;
            switch (input.type)
            {
                case ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT: storage.push_back({ value.shape, value.as<float>() }); break;
                case ONNX_TENSOR_ELEMENT_DATA_TYPE_DOUBLE: storage.push_back({ value.shape, value.as<double>() }); break;
                case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64: storage.push_back({ value.shape, value.as<std::int64_t>() }); break;
                case ONNX_TENSOR_ELEMENT_DATA_TYPE_BOOL:
                {
                    auto flags = value.as<double>();
                    Flags bits;
                    for (const auto v : flags) bits.push_back(v != 0);
                    storage.push_back({ value.shape, std::move(bits) });
                    break;
                }
                default: fail(utf8("不支持的模型类型：") + typeName(input.type));
            }
        }
        execution.check();
        try { return invoke(storage); }
        catch (const Ort::Exception& error)
        {
            execution.check(); // a terminated run is a cancellation, not a model error
            if (!gpu || execution.options.backend != "auto") fail(label + utf8(" 推理失败：") + describe(error));
            warn(utf8("GPU 执行失败，已回退 CPU：") + describe(error));
        }
        gpu = false;
        create();
        try { return invoke(storage); }
        catch (const Ort::Exception& error) { execution.check(); fail(label + utf8(" 推理失败：") + describe(error)); }
    }

private:
    void warn(const juce::String& message) { execution.warnings.addIfNotAlreadyThere(label + utf8("：") + message); }

    void create()
    {
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads(4);
        options.SetInterOpNumThreads(1);
        options.SetLogSeverityLevel(3);
        // Some DS graphs stall in ORT's generic optimizer. DirectML still
        // compiles its own graph with generic optimizations disabled.
        options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_DISABLE_ALL);
        options.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
        // The model threads share this process with the audio callback.
        options.AddConfigEntry("session.intra_op.allow_spinning", "0");
        options.AddConfigEntry("session.inter_op.allow_spinning", "0");
        if (gpu)
        {
#if defined(HACHI_HAS_ORT_DML) && HACHI_HAS_ORT_DML
            options.DisableMemPattern();
            Ort::ThrowOnError(OrtSessionOptionsAppendExecutionProvider_DML(options, execution.options.device));
#endif
        }
#if JUCE_WINDOWS
        session = std::make_unique<Ort::Session>(environment(), file.getFullPathName().toWideCharPointer(), options);
#else
        session = std::make_unique<Ort::Session>(environment(), file.getFullPathName().toRawUTF8(), options);
#endif
        Ort::AllocatorWithDefaultOptions allocator;
        inputs.clear();
        outputs.clear();
        for (std::size_t i = 0; i < session->GetInputCount(); ++i)
        {
            const auto info = session->GetInputTypeInfo(i);
            inputs.push_back({ session->GetInputNameAllocated(i, allocator).get(),
                info.GetONNXType() == ONNX_TYPE_TENSOR ? info.GetTensorTypeAndShapeInfo().GetElementType() : ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED });
        }
        for (std::size_t i = 0; i < session->GetOutputCount(); ++i)
            outputs.emplace_back(session->GetOutputNameAllocated(i, allocator).get());
    }

    std::vector<std::pair<std::string, Tensor>> invoke(std::vector<Tensor>& storage)
    {
        const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        std::vector<Ort::Value> feed;
        std::vector<const char*> inputNames, outputNames;
        for (std::size_t i = 0; i < inputs.size(); ++i)
        {
            inputNames.push_back(inputs[i].name.c_str());
            auto& shape = storage[i].shape;
            std::visit([&](auto& v)
            {
                using T = typename std::decay_t<decltype(v)>::value_type;
                if constexpr (std::is_same_v<T, std::uint8_t>)
                    feed.push_back(Ort::Value::CreateTensor<bool>(memory, reinterpret_cast<bool*>(v.data()), v.size(), shape.data(), shape.size()));
                else feed.push_back(Ort::Value::CreateTensor<T>(memory, v.data(), v.size(), shape.data(), shape.size()));
            }, storage[i].data);
        }
        for (const auto& name : outputs) outputNames.push_back(name.c_str());
        const Ort::RunOptions defaults { nullptr };
        auto results = session->Run(execution.run != nullptr ? *execution.run : defaults,
            inputNames.data(), feed.data(), feed.size(), outputNames.data(), outputNames.size());
        std::vector<std::pair<std::string, Tensor>> out;
        for (std::size_t i = 0; i < results.size(); ++i)
        {
            const auto info = results[i].GetTensorTypeAndShapeInfo();
            const auto count = info.GetElementCount();
            Tensor tensor;
            tensor.shape = info.GetShape();
            switch (info.GetElementType())
            {
                case ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT: { const auto* p = results[i].GetTensorData<float>(); tensor.data = Floats(p, p + count); break; }
                case ONNX_TENSOR_ELEMENT_DATA_TYPE_DOUBLE: { const auto* p = results[i].GetTensorData<double>(); tensor.data = std::vector<double>(p, p + count); break; }
                case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64: { const auto* p = results[i].GetTensorData<std::int64_t>(); tensor.data = Integers(p, p + count); break; }
                case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT32: { const auto* p = results[i].GetTensorData<std::int32_t>(); tensor.data = Integers(p, p + count); break; }
                case ONNX_TENSOR_ELEMENT_DATA_TYPE_BOOL: { const auto* p = results[i].GetTensorData<bool>(); Flags v; for (std::size_t k = 0; k < count; ++k) v.push_back(p[k]); tensor.data = std::move(v); break; }
                default: fail(label + utf8(" 返回不支持的数据类型：") + typeName(info.GetElementType()));
            }
            const bool valid = std::visit([](const auto& v) { return std::all_of(v.begin(), v.end(), [](auto x) { return std::isfinite(static_cast<double>(x)); }); }, tensor.data);
            if (!valid) fail(label + utf8(" 模型输出包含无效数值"));
            out.emplace_back(outputs[i], std::move(tensor));
        }
        return out;
    }

    Execution& execution;
    juce::File file;
    std::unique_ptr<Ort::Session> session;
};

juce::var Execution::report() const
{
    auto* o = new juce::DynamicObject();
    const bool gpu = std::any_of(sessions.begin(), sessions.end(), [](const auto* s) { return s->gpu; });
    o->setProperty("options", options.toVar());
    o->setProperty("backend", gpu ? "DirectML + CPU" : "CPU");
    auto* names = new juce::DynamicObject();
    for (const auto* session : sessions)
        names->setProperty(juce::Identifier(session->label), session->gpu
            ? juce::Array<juce::var> { "DmlExecutionProvider", "CPUExecutionProvider" } : juce::Array<juce::var> { "CPUExecutionProvider" });
    o->setProperty("sessions", juce::var(names));
    auto* used = new juce::DynamicObject();
    for (const auto& item : sampling) used->setProperty(item.name, item.value);
    o->setProperty("sampling", juce::var(used));
    juce::Array<juce::var> notes;
    for (const auto& warning : warnings) notes.add(warning);
    o->setProperty("warnings", notes);
    o->setProperty("runtime", "native");
    return juce::var(o);
}

// ---- configuration ----------------------------------------------------------

struct Config
{
    std::map<std::string, YAML::Node> values;

    static YAML::Node load(const juce::File& file)
    {
        juce::MemoryBlock bytes;
        if (!file.loadFileAsData(bytes)) fail(utf8("无法读取配置：") + file.getFullPathName());
        std::string text(static_cast<const char*>(bytes.getData()), bytes.getSize());
        if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
        YAML::Node root;
        try { root = YAML::Load(text); }
        catch (const YAML::Exception& error) { fail(utf8("配置无法解析：") + file.getFullPathName() + "\n" + describe(error)); }
        if (!root.IsMap()) fail(utf8("配置不是 YAML 对象：") + file.getFullPathName());
        return root;
    }
    static Config read(const juce::File& file)
    {
        Config result;
        for (const auto& item : load(file)) if (item.first.IsScalar()) result.values[item.first.Scalar()] = item.second;
        return result;
    }
    const YAML::Node* find(const char* key) const { const auto at = values.find(key); return at == values.end() || at->second.IsNull() ? nullptr : &at->second; }
    bool on(const char* key, bool fallback = false) const
    {
        const auto* node = find(key);
        if (node == nullptr) return values.count(key) ? false : fallback;
        if (!node->IsScalar()) return node->size() > 0;
        const auto text = utf8(node->Scalar()).trim().toLowerCase();
        return !(text.isEmpty() || text == "false" || text == "no" || text == "off" || text == "0");
    }
    double number(const char* key, double fallback) const
    {
        const auto* node = find(key);
        if (node == nullptr) return fallback;
        double value = 0;
        if (!node->IsScalar() || !YAML::convert<double>::decode(*node, value)) fail(utf8("配置项不是数字：") + key);
        return value;
    }
    std::string text(const char* key, const char* fallback = "") const
    { const auto* node = find(key); return node != nullptr && node->IsScalar() ? node->Scalar() : fallback; }
    std::vector<std::string> list(const char* key) const
    {
        std::vector<std::string> out;
        if (const auto* node = find(key); node != nullptr && node->IsSequence())
            for (const auto& item : *node) if (item.IsScalar()) out.push_back(item.Scalar());
        return out;
    }
};

juce::File resolvePath(const juce::File& root, const std::string& relative)
{
    if (relative.empty()) fail(utf8("模型配置缺少文件路径：") + root.getFullPathName());
    return root.getChildFile(utf8(relative));
}

std::unordered_map<std::string, std::int64_t> readTable(const juce::File& file)
{
    std::unordered_map<std::string, std::int64_t> result;
    const auto parsed = juce::JSON::parse(file);
    if (const auto* object = parsed.getDynamicObject())
        for (const auto& item : object->getProperties())
        {
            if (!item.value.isInt() && !item.value.isInt64()) fail(utf8("音素表须为“音素: 非负整数”映射：") + file.getFullPathName());
            result[std8(item.name.toString())] = static_cast<juce::int64>(item.value);
        }
    return result;
}

Floats readEmbedding(const juce::File& root, const std::string& speaker, int hidden)
{
    juce::MemoryBlock bytes;
    const auto file = root.getChildFile(utf8(speaker + ".emb"));
    if (!file.loadFileAsData(bytes) || bytes.isEmpty()) fail(utf8("音色 embedding 缺失或为空：") + file.getFullPathName());
    Floats values(bytes.getSize() / sizeof(float));
    std::memcpy(values.data(), bytes.getData(), values.size() * sizeof(float));
    if (static_cast<int>(values.size()) != hidden || bytes.getSize() % sizeof(float) != 0 || !finite(values))
        fail(utf8("音色 embedding 长度或数值错误：") + file.getFullPathName());
    return values;
}

// ---- expressions ------------------------------------------------------------

struct ExpressionSpec { std::string key, code; juce::String label; double minimum, maximum, neutral; };
struct Variance { const char* code; const char* name; const char* use; const char* predict; bool predictedByDefault; };
constexpr Variance variances[] {
    { "ENE", "energy", "use_energy_embed", "predict_energy", true },
    { "BREC", "breathiness", "use_breathiness_embed", "predict_breathiness", true },
    { "VOIC", "voicing", "use_voicing_embed", "predict_voicing", false },
    { "TENC", "tension", "use_tension_embed", "predict_tension", false } };
const Variance* varianceFor(const std::string& code)
{ for (const auto& v : variances) if (code == v.code) return &v; return nullptr; }
std::pair<float, float> varianceLimits(const std::string& code) { return code == "TENC" ? std::pair { -10.f, 10.f } : std::pair { -96.f, 0.f }; }

std::vector<ExpressionSpec> expressionSpecs(const std::vector<std::string>& speakers)
{
    const std::tuple<const char*, const char*, int, int, int> table[] {
        { "DYN", "响度（0.1 dB）", -240, 120, 0 }, { "GENC", "共振峰 / 性别", -100, 100, 0 }, { "VELC", "发音速度", 0, 200, 100 },
        { "ENE", "能量偏移", -100, 100, 0 }, { "BREC", "气声偏移", -100, 100, 0 }, { "TENC", "张力偏移", -100, 100, 0 },
        { "VOIC", "实声偏移（100 为零偏移）", 0, 100, 100 }, { "PEXP", "音高表现（生成 pitch 时）", 0, 100, 100 }, { "SHFC", "音区偏移（音分）", -1200, 1200, 0 } };
    std::vector<ExpressionSpec> out;
    for (const auto& [code, label, low, high, neutral] : table)
        out.push_back({ std::string("DS:") + code, code, utf8(label), double(low), double(high), double(neutral) });
    for (const auto& speaker : speakers)
        out.push_back({ "DS:CLR:" + speaker, "CLR", utf8("音色 · ") + utf8(speaker.substr(speaker.rfind('/') + 1)), 0, 100, 0 });
    return out;
}

// Rows are frames, columns are speakers.
Floats speakerWeights(const Curves& curves, const std::vector<std::string>& speakers, const std::string& chosen)
{
    const auto n = curves.at("DS:DYN").size(), count = speakers.size();
    Floats weights(n * count);
    for (std::size_t s = 0; s < count; ++s)
        if (const auto found = curves.find("DS:CLR:" + speakers[s]); found != curves.end())
            for (std::size_t i = 0; i < n; ++i) weights[i * count + s] = found->second[i] / 100.f;
    const auto at = std::find(speakers.begin(), speakers.end(), chosen);
    const auto base = at == speakers.end() ? 0u : static_cast<std::size_t>(at - speakers.begin());
    for (std::size_t i = 0; i < n; ++i)
    {
        auto* line = weights.data() + i * count;
        const auto total = pairwiseSum(line, count);
        for (std::size_t s = 0; s < count; ++s) line[s] /= std::max(1.f, total);
        line[base] += std::max(0.f, 1.f - total);
    }
    return weights;
}

// ---- voicebank models -------------------------------------------------------

struct Model
{
    juce::File root;
    Config config;
    std::unordered_map<std::string, std::int64_t> tokens, languages;
    std::string speaker;
    const Curves* curves = nullptr;

    Model(const juce::File& folder, Execution& owner, std::string chosen) : root(folder), speaker(std::move(chosen)), execution(owner)
    {
        config = Config::read(root.getChildFile("dsconfig.yaml"));
        const auto path = resolvePath(root, config.text("phonemes", "phonemes.txt"));
        if (path.hasFileExtension("json")) tokens = readTable(path);
        else
        {
            juce::StringArray lines;
            path.readLines(lines);
            if (!lines.isEmpty() && lines[lines.size() - 1].isEmpty()) lines.remove(lines.size() - 1);
            for (int i = 0; i < lines.size(); ++i) tokens[std8(lines[i].trim())] = i;
        }
        if (config.on("use_lang_id")) languages = readTable(resolvePath(root, config.text("languages")));
    }

    double frameSeconds() const { return config.number("hop_size", 512) / config.number("sample_rate", 44100); }
    std::vector<std::string> speakers() const { return config.list("speakers"); }
    bool has(const std::string& token) const { return tokens.count(token) != 0; }

    Session& session(const std::string& name)
    {
        auto& slot = sessions[name];
        if (slot == nullptr)
            slot = std::make_unique<Session>(execution, resolvePath(root, config.text(name.c_str())), root.getFileName() + "/" + utf8(name));
        return *slot;
    }

    // Diffusion inputs differ by export generation: continuous "steps", or a
    // 1000-step integer timeline driven by "speedup" (and optionally "depth").
    Tensors samplingInputs(const Session& model, int steps, double depth) const
    {
        Tensors out;
        const auto type = [&](const char* name) -> const Session::Input*
        { for (const auto& i : model.inputs) if (i.name == name) return &i; return nullptr; };
        const auto* depthInput = type("depth");
        if (depthInput != nullptr)
        {
            auto maximum = config.number("max_depth", 1.0);
            // OpenUtau: without continuous acceleration max_depth counts steps
            // out of 1000. Newer exports already store a fraction.
            if (maximum > 1 && !config.on("use_continuous_acceleration")) maximum /= 1000;
            if (!std::isfinite(maximum) || maximum <= 0 || maximum > 1) fail(utf8("max_depth 必须大于 0 且不超过 1"));
            depth = std::min(depth, maximum);
            if (!supportedInput(depthInput->type) || depthInput->type == ONNX_TENSOR_ELEMENT_DATA_TYPE_BOOL)
                fail(utf8("不支持的 depth 输入类型：") + typeName(depthInput->type));
        }
        else depth = 1;
        if (type("steps") != nullptr) out["steps"] = scalar(steps);
        std::int64_t speedup = 1;
        if (type("speedup") != nullptr)
        {
            speedup = std::max<std::int64_t>(1, std::max<std::int64_t>(1, roundEven(depth * 1000)) / steps);
            if (depthInput == nullptr) while (1000 % speedup != 0) --speedup;
            out["speedup"] = scalar(static_cast<double>(speedup));
        }
        if (depthInput != nullptr)
            out["depth"] = scalar(depthInput->type == ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64
                ? static_cast<double>(std::max<std::int64_t>(1, roundEven(depth * 1000)) / speedup * speedup) : depth);
        return out;
    }

    std::vector<std::pair<std::string, Tensor>> run(const std::string& name, Tensors values, std::size_t frames)
    {
        auto& model = session(name);
        const auto sampling = samplingInputs(model, execution.options.stepsFor(name), name == "acoustic" ? execution.options.depth : 1.0);
        if (!sampling.empty())
        {
            auto* used = new juce::DynamicObject();
            for (const auto& [key, value] : sampling)
            {
                const auto v = value.as<double>().front();
                used->setProperty(juce::Identifier(utf8(key)), juce::Array<juce::var> { v == std::floor(v) && key != "depth" ? juce::var(static_cast<juce::int64>(v)) : juce::var(v) });
                values[key] = value;
            }
            execution.sampling.set(juce::Identifier(utf8(name)), juce::var(used));
        }
        if (model.takes("spk_embed")) values["spk_embed"] = speakerEmbedding(name, frames);
        return model.run(values);
    }

    std::vector<std::pair<std::string, Tensor>> linguistic(const std::vector<std::string>& phones, const Integers& durations,
                                                           const Integers& wordDiv, const Integers& wordDur)
    {
        std::set<std::string> missing;
        for (const auto& p : phones) if (!has(p)) missing.insert(p);
        if (!missing.empty())
        {
            juce::StringArray names;
            for (const auto& p : missing) names.add(utf8(p));
            fail(root.getFileName() + utf8(" 不支持音素：") + names.joinIntoString(" "));
        }
        return run("linguistic", { { "tokens", tokenRow(phones) }, { "ph_dur", row(durations) }, { "word_div", row(wordDiv) },
                                   { "word_dur", row(wordDur) }, { "languages", languageRow(phones) } }, 0);
    }
    Tensor tokenRow(const std::vector<std::string>& phones) const
    { Integers out; for (const auto& p : phones) out.push_back(tokens.at(p)); return row(std::move(out)); }
    Tensor languageRow(const std::vector<std::string>& phones) const
    {
        Integers out;
        for (const auto& p : phones)
        {
            const auto slash = p.find('/');
            const auto found = slash == std::string::npos ? languages.end() : languages.find(p.substr(0, slash));
            out.push_back(found == languages.end() ? 0 : found->second);
        }
        return row(std::move(out));
    }

private:
    Tensor speakerEmbedding(const std::string& name, std::size_t frames) const
    {
        const auto names = speakers();
        if (names.empty()) fail(root.getFullPathName() + utf8(": 模型需要说话人 embedding，但配置没有 speakers"));
        const auto chosen = std::find(names.begin(), names.end(), speaker) != names.end() ? speaker : names.front();
        const auto hidden = static_cast<int>(config.number("hidden_size", 256));
        if (frames == 0) fail(utf8("内部错误：缺少 embedding 时间维度"));
        const auto width = static_cast<std::size_t>(hidden);
        Floats out(frames * width);
        if (curves != nullptr && (name == "acoustic" || name == "pitch" || name == "variance"))
        {
            const auto weights = speakerWeights(*curves, names, chosen);
            if (weights.size() != frames * names.size()) fail(utf8("音色曲线的帧数与模型不匹配"));
            for (std::size_t s = 0; s < names.size(); ++s)
            {
                const auto embedding = readEmbedding(root, names[s], hidden);
                for (std::size_t f = 0; f < frames; ++f)
                    if (const auto w = weights[f * names.size() + s]; w != 0)
                        for (std::size_t h = 0; h < width; ++h) out[f * width + h] += w * embedding[h];
            }
        }
        else
        {
            const auto embedding = readEmbedding(root, chosen, hidden);
            for (std::size_t f = 0; f < frames; ++f) std::copy(embedding.begin(), embedding.end(), out.begin() + static_cast<std::ptrdiff_t>(f * width));
        }
        return { { 1, static_cast<std::int64_t>(frames), hidden }, std::move(out) };
    }

    Execution& execution;
    std::map<std::string, std::unique_ptr<Session>> sessions;
};

// ---- notes, plans, caches ---------------------------------------------------

struct Note
{
    std::string id, lyric, pronunciation, context;
    double start = 0, duration = 0, midi = 0;
    bool audible = true, extension = false;
    std::vector<std::string> phones;
    std::map<std::string, Points> expressions, parameters;
    Points pitch;
    juce::var timing;
};

struct Plan
{
    double origin = 0;
    std::vector<std::string> phones;
    std::vector<int> owners;
    Integers durations, wordDiv, wordDur, noteDur;
    Floats noteMidi, pitch;
    Flags noteRest;
    std::size_t total = 0;
    std::vector<double> onsets;
    std::string context;
};

template <typename Value>
class Cache
{
public:
    Cache(std::size_t bytes, std::size_t entries) : limit(bytes), maximum(entries) {}
    const Value* get(const std::string& key)
    {
        const auto at = std::find_if(items.begin(), items.end(), [&](const auto& i) { return i.key == key; });
        if (at == items.end()) return nullptr;
        items.splice(items.end(), items, at);
        ++hits;
        return &items.back().value;
    }
    void put(const std::string& key, Value value, std::size_t bytes)
    {
        if (bytes > limit) return;
        if (const auto at = std::find_if(items.begin(), items.end(), [&](const auto& i) { return i.key == key; }); at != items.end())
        { size -= at->bytes; items.erase(at); }
        while (!items.empty() && (size + bytes > limit || items.size() >= maximum)) { size -= items.front().bytes; items.pop_front(); }
        items.push_back({ key, std::move(value), bytes });
        size += bytes;
    }
    std::size_t size = 0, hits = 0;
private:
    struct Item { std::string key; Value value; std::size_t bytes; };
    std::list<Item> items;
    std::size_t limit, maximum;
};

struct Digest
{
    juce::MemoryOutputStream bytes;
    template <typename T> Digest& raw(const std::vector<T>& v) { bytes.writeInt64(static_cast<juce::int64>(v.size())); bytes.write(v.data(), v.size() * sizeof(T)); return *this; }
    Digest& text(const std::string& v) { bytes.writeInt64(static_cast<juce::int64>(v.size())); bytes.write(v.data(), v.size()); return *this; }
    Digest& number(double v) { bytes.writeDouble(v); return *this; }
    std::string finish() const { return juce::SHA256(bytes.getData(), bytes.getDataSize()).toHexString().toStdString(); }
};

std::string canonicalPath(const juce::File& folder)
{
#if JUCE_WINDOWS
    // Same text as Python's Path.resolve(); saved phoneme timing hashes use it.
    const auto handle = CreateFileW(folder.getFullPathName().toWideCharPointer(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle != INVALID_HANDLE_VALUE)
    {
        std::vector<wchar_t> buffer(32768);
        const auto length = GetFinalPathNameByHandleW(handle, buffer.data(), static_cast<DWORD>(buffer.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        CloseHandle(handle);
        if (length > 0 && length < buffer.size())
        {
            auto path = juce::String(buffer.data());
            if (path.startsWith("\\\\?\\UNC\\")) path = "\\\\" + path.substring(8);
            else if (path.startsWith("\\\\?\\")) path = path.substring(4);
            return std8(path);
        }
    }
#endif
    return std8(folder.getFullPathName());
}

std::string jsonText(const std::string& text)
{
    std::string out = "\"";
    for (const auto c : text)
        switch (c)
        {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) { char code[8]; std::snprintf(code, sizeof code, "\\u%04x", c); out += code; }
                else out += c;
        }
    return out + "\"";
}

juce::var stringArray(const std::vector<std::string>& values)
{ juce::Array<juce::var> out; for (const auto& v : values) out.add(utf8(v)); return out; }

juce::String stripped(const std::string& text) { return utf8(text).trim(); }
bool isSyllableMark(const juce::String& text) // +2, +3 ...
{ return text.length() > 1 && text[0] == '+' && text.substring(1).containsOnly("0123456789"); }
bool isContinuation(const juce::String& text) { return text == "+" || text == "-"; }
bool isSilent(const std::string& phone) { return phone == "SP" || phone == "AP"; }

// ---- voicebank --------------------------------------------------------------

class Resolver;

struct Bank
{
    struct Phones { std::vector<std::string> list; };
    using Dictionary = std::unordered_map<std::string, std::string>; // phonemes joined by spaces

    juce::File root, vocoders;
    std::string language, speaker, resolvedRoot;
    Execution execution;
    Model main;
    Dictionary dictionary;
    std::vector<std::string> dictionaryOrder;
    std::set<std::string> vowels { "SP", "AP" };
    Cache<Floats> audioCache { 64u << 20, 32 };
    Cache<Plan> planCache { 8u << 20, 32 };
    juce::Array<juce::var> parameterEvents;

    struct VarianceState { Floats values, pitch, speaker; Flags frozen; };
    Cache<VarianceState> varianceStates { 16u << 20, 16 }, varianceExact { 16u << 20, 32 };

    Bank(const juce::var& request, Ort::RunOptions* run, const std::atomic<bool>* cancelled)
        : root(request["voicebank"].toString()), vocoders(request["vocoders"].toString()),
          language(std8(request.hasProperty("language") ? request["language"].toString() : "zh")), speaker(std8(request["speaker"].toString())),
          resolvedRoot(canonicalPath(root)), execution(makeExecution(request, run, cancelled)), main(root, execution, speaker)
    {
        for (const auto& file : { root.getChildFile("dsdur/dsdict-" + utf8(language) + ".yaml"), root.getChildFile("dsdur/dsdict.yaml"),
                                  root.getChildFile("dsdict-" + utf8(language) + ".yaml"), root.getChildFile("dsdict.yaml") })
            if (file.existsAsFile()) { dictionary = readDictionary(file, &dictionaryOrder); break; }
    }

    double frameSeconds() const { return main.frameSeconds(); }
    double sampleRate() const { return main.config.number("sample_rate", 44100); }

    Dictionary readDictionary(const juce::File& file, std::vector<std::string>* order = nullptr)
    {
        Dictionary result;
        const auto data = Config::load(file);
        if (const auto symbols = data["symbols"]; symbols && symbols.IsSequence())
            for (const auto& s : symbols)
                if (s.IsMap() && s["symbol"] && s["type"] && s["type"].Scalar() == "vowel") vowels.insert(s["symbol"].Scalar());
        if (const auto entries = data["entries"]; entries && entries.IsSequence())
            for (const auto& entry : entries)
            {
                if (!entry.IsMap()) continue;
                std::string word, phones;
                for (const auto& field : entry)
                {
                    if (field.first.Scalar() == "grapheme") word = field.second.Scalar();
                    else if (field.first.Scalar() == "phonemes")
                    {
                        if (field.second.IsSequence())
                            for (const auto& p : field.second) phones += (phones.empty() ? "" : " ") + p.Scalar();
                        else phones = field.second.Scalar();
                    }
                }
                if (order != nullptr && !result.count(word)) order->push_back(word);
                result[word] = phones;
            }
        return result;
    }

    Model* model(const char* folder)
    {
        if (const auto at = models.find(folder); at != models.end()) return at->second.get();
        const auto location = root.getChildFile(folder);
        if (!location.getChildFile("dsconfig.yaml").existsAsFile()) return nullptr;
        auto loaded = std::make_unique<Model>(location, execution, speaker);
        if (std::abs(loaded->frameSeconds() - main.frameSeconds()) > 1e-9)
            fail(utf8("暂不支持帧率与声学模型不同的 ") + folder + utf8(" 模型"));
        return (models[folder] = std::move(loaded)).get();
    }

    struct Vocoder { juce::File folder; Config config; };
    const Vocoder* vocoder(bool required = true)
    {
        if (vocoderInfo == nullptr)
        {
            const auto name = main.config.text("vocoder");
            std::vector<juce::File> folders { root.getChildFile("dsvocoder") };
            if (!name.empty()) { folders.push_back(resolvePath(root, name)); folders.push_back(vocoders.getChildFile(utf8(name))); }
            for (const auto& folder : folders)
                if (const auto file = folder.getChildFile("vocoder.yaml"); file.existsAsFile())
                { vocoderInfo = std::make_unique<Vocoder>(Vocoder { folder, Config::read(file) }); break; }
            if (vocoderInfo == nullptr && required)
                fail(utf8("缺少声码器 ") + utf8(name) + utf8("。请放入音源的 dsvocoder 或软件 models/diffsinger/vocoders/") + utf8(name) + utf8("。"));
        }
        return vocoderInfo.get();
    }
    Session& vocoderSession()
    {
        if (vocoderModel == nullptr)
        {
            const auto* info = vocoder();
            vocoderModel = std::make_unique<Session>(execution, resolvePath(info->folder, info->config.text("model", "model.onnx")), "vocoder");
        }
        return *vocoderModel;
    }
    bool pitchControllable() { return vocoder()->config.on("pitch_controllable"); }

    // ---- validation ----

    void validateVocoder()
    {
        const auto& acoustic = main.config;
        const auto& synth = vocoder()->config;
        const std::pair<const char*, double> numbers[] { { "sample_rate", 44100 }, { "hop_size", 512 }, { "win_size", 2048 }, { "fft_size", 2048 },
                                                          { "num_mel_bins", 128 }, { "mel_fmin", 40 }, { "mel_fmax", 16000 } };
        for (const auto& [label, config] : { std::pair { "声学模型", &acoustic }, std::pair { "声码器", &synth } })
        {
            for (std::size_t i = 0; i < 5; ++i)
            {
                const auto v = config->number(numbers[i].first, numbers[i].second);
                if (!std::isfinite(v) || v <= 0 || v != std::floor(v)) fail(utf8(label) + utf8(" 的 ") + numbers[i].first + utf8(" 必须是正整数"));
            }
            if (const auto base = config->text("mel_base", "10"); base != "e" && base != "10") fail(utf8(label) + utf8(" 的 mel_base 必须是 e 或 10"));
            if (const auto scale = config->text("mel_scale", "slaney"); scale != "slaney" && scale != "htk") fail(utf8(label) + utf8(" 的 mel_scale 必须是 slaney 或 htk"));
        }
        for (const auto& [key, fallback] : numbers)
            if (acoustic.number(key, fallback) != synth.number(key, fallback))
                fail(utf8("声学模型与声码器的 ") + key + utf8(" 不匹配：") + juce::String(acoustic.number(key, fallback)) + " / " + juce::String(synth.number(key, fallback)));
        if (acoustic.text("mel_scale", "slaney") != synth.text("mel_scale", "slaney"))
            fail(utf8("声学模型与声码器的 mel_scale 不匹配：") + utf8(acoustic.text("mel_scale", "slaney")) + " / " + utf8(synth.text("mel_scale", "slaney")));
    }

    static void requireFile(const juce::File& file, const char* label)
    { if (!file.existsAsFile() || file.getSize() == 0) fail(utf8(label) + utf8(" 缺失或为空：") + file.getFullPathName()); }

    static void validateSession(const Session& session, const std::set<std::string>& allowed, const juce::String& label)
    {
        for (const auto& input : session.inputs)
        {
            if (!allowed.count(input.name)) fail(label + utf8(" 有不支持的模型输入：") + utf8(input.name));
            if (!supportedInput(input.type)) fail(label + utf8(" 有不支持的输入类型：") + utf8(input.name) + " / " + typeName(input.type));
        }
        if (session.outputs.empty()) fail(label + utf8(" 没有输出"));
    }

    void validateModel(Model& model, const std::string& name)
    {
        if (model.tokens.empty()) fail(utf8("音素表为空或格式错误：") + model.root.getFullPathName());
        for (const auto& [token, index] : model.tokens) if (index < 0) fail(utf8("音素表须为“音素: 非负整数”映射：") + model.root.getFullPathName());
        if (!model.has("SP")) fail(utf8("音素表缺少休止音素 SP：") + model.root.getFullPathName());
        if (model.config.on("use_lang_id") && model.languages.empty()) fail(utf8("缺少有效语言 ID 映射：") + model.root.getFullPathName());
        for (const auto& s : model.speakers()) (void) readEmbedding(model.root, s, static_cast<int>(model.config.number("hidden_size", 256)));
        if (const auto dt = model.frameSeconds(); !std::isfinite(dt) || dt <= 0) fail(utf8("采样率或 hop_size 无效：") + model.root.getFullPathName());

        const std::array<const char*, 4> varianceNames { "energy", "breathiness", "voicing", "tension" };
        requireFile(model.root.getChildFile(utf8(model.config.text(name.c_str()))), (name + " 模型").c_str());
        std::set<std::string> allowed { "languages", "spk_embed", "steps", "speedup", "depth" };
        allowed.insert(varianceNames.begin(), varianceNames.end());
        if (name == "acoustic") allowed.insert({ "tokens", "durations", "f0", "gender", "velocity" });
        else
        {
            requireFile(model.root.getChildFile(utf8(model.config.text("linguistic"))), "linguistic 模型");
            const auto& encoder = model.session("linguistic");
            validateSession(encoder, { "tokens", "ph_dur", "word_div", "word_dur", "languages" }, model.root.getChildFile("linguistic").getFullPathName());
            allowed.insert(encoder.outputs.begin(), encoder.outputs.end());
            allowed.insert({ "ph_midi", "ph_dur", "note_midi", "note_dur", "note_rest", "note_glide", "pitch", "retake", "expr" });
        }
        const auto& session = model.session(name);
        validateSession(session, allowed, model.root.getChildFile(utf8(name)).getFullPathName());
        (void) model.samplingInputs(session, 20, 1);
        if (name == "acoustic")
        {
            const auto agree = [&](const char* flag, const char* input)
            { if (model.config.on(flag) != session.takes(input)) fail(juce::String(flag) + utf8(" 与模型输入 ") + input + utf8(" 不一致")); };
            agree("use_key_shift_embed", "gender");
            agree("use_speed_embed", "velocity");
            for (const auto& v : variances) agree(v.use, v.name);
        }
        if (session.takes("languages") && !model.config.on("use_lang_id")) fail(utf8("模型需要 languages，但配置未启用 use_lang_id"));
        if (session.takes("spk_embed") && model.speakers().empty()) fail(utf8(name) + utf8(" 需要音色 embedding，但没有配置 speakers"));
    }

    std::vector<const Variance*> requiredVariances() const
    { std::vector<const Variance*> out; for (const auto& v : variances) if (main.config.on(v.use)) out.push_back(&v); return out; }

    void preflight()
    {
        if (checked) return;
        errors.clear(); notices.clear();
        const auto check = [&](const juce::String& label, const std::function<void()>& work)
        {
            try { work(); }
            catch (const Cancelled&) { throw; }
            catch (const std::exception& error) { errors.add(label + utf8("：") + describe(error)); }
        };
        check(utf8("声学模型"), [&] { validateModel(main, "acoustic"); });
        for (const auto& [folder, name] : { std::pair { "dsdur", "dur" }, std::pair { "dspitch", "pitch" }, std::pair { "dsvariance", "variance" } })
            check(folder, [&, folder = folder, name = name]
            {
                const auto location = root.getChildFile(folder);
                if (location.isDirectory() && !location.getChildFile("dsconfig.yaml").existsAsFile())
                    fail(utf8("目录存在但缺少 dsconfig.yaml：") + location.getFullPathName());
                if (auto* found = model(folder)) { available.insert(folder); validateModel(*found, name); }
            });
        if (!available.count("dsdur")) notices.add(utf8("没有时长预测模型：使用规则时长。"));
        if (!available.count("dspitch")) notices.add(utf8("没有 pitch 预测模型：可使用已有 MIDI/pitch 合成，不能自动生成 pitch。"));
        const auto required = requiredVariances();
        juce::StringArray names;
        for (const auto* v : required) names.add(v->name);
        if (!required.empty() && !available.count("dsvariance"))
            errors.add(utf8("声学模型需要 ") + names.joinIntoString(", ") + utf8("，但缺少 dsvariance 模型。"));
        else if (!required.empty())
            check(utf8("variance 输出"), [&]
            {
                const auto& outputs = model("dsvariance")->session("variance").outputs;
                juce::StringArray missing;
                for (const auto* v : required)
                    if (std::none_of(outputs.begin(), outputs.end(), [&](const auto& o) { return o == v->name || o == std::string(v->name) + "_pred"; })) missing.add(v->name);
                if (!missing.isEmpty()) fail(utf8("没有输出声学模型需要的 ") + missing.joinIntoString(", "));
            });
        if (dictionary.empty()) notices.add(utf8("没有可用的 ") + utf8(language) + utf8(" 歌词词典：请使用音素或 [音素 音素]。"));
        else
        {
            juce::StringArray invalid;
            for (const auto& word : dictionaryOrder)
            {
                const auto phones = juce::StringArray::fromTokens(utf8(dictionary.at(word)), " ", {});
                if (std::any_of(phones.begin(), phones.end(), [&](const auto& p) { return !main.has(std8(p)); })) invalid.add(utf8(word));
            }
            if (!invalid.isEmpty())
            {
                const auto count = invalid.size();
                invalid.removeRange(5, count);
                notices.add(utf8("词典有 ") + juce::String(count) + utf8(" 个条目含不支持的音素，例如：") + invalid.joinIntoString(utf8("、")));
            }
        }
        check(utf8("声码器"), [&]
        {
            const auto* info = vocoder();
            requireFile(info->folder.getChildFile(utf8(info->config.text("model", "model.onnx"))), "声码器模型");
            validateVocoder();
            validateSession(vocoderSession(), { "mel", "f0" }, info->folder.getFullPathName());
        });
        checked = true;
    }

    std::vector<std::pair<ExpressionSpec, juce::String>> capabilities() // reason empty = supported
    {
        std::vector<std::pair<ExpressionSpec, juce::String>> out;
        const auto& config = main.config;
        const auto* pitchModel = model("dspitch");
        const auto* varianceModel = model("dsvariance");
        const auto* synth = vocoder(false);
        const auto speakers = main.speakers();
        for (auto& spec : expressionSpecs(speakers))
        {
            bool supported = true;
            const auto& code = spec.code;
            if (code == "GENC") supported = config.on("use_key_shift_embed");
            else if (code == "VELC") supported = config.on("use_speed_embed");
            else if (const auto* v = varianceFor(code)) supported = config.on(v->use) && varianceModel != nullptr && varianceModel->config.on(v->predict, v->predictedByDefault);
            else if (code == "PEXP") supported = pitchModel != nullptr && pitchModel->config.on("use_expr");
            else if (code == "SHFC") supported = synth != nullptr && synth->config.on("pitch_controllable");
            else if (code == "CLR") supported = speakers.size() > 1;
            const auto reason = supported ? juce::String() : utf8(code == "SHFC" ? "当前声码器不支持" : code == "CLR" ? "音源只有一个音色" : "当前音源不支持");
            out.emplace_back(std::move(spec), reason);
        }
        return out;
    }

    juce::var inspect()
    {
        preflight();
        auto* o = new juce::DynamicObject();
        const bool ok = errors.isEmpty();
        juce::Array<juce::var> list;
        o->setProperty("ok", ok);
        for (const auto& e : errors) list.add(e);
        o->setProperty("errors", list);
        list.clear();
        for (const auto& w : notices) list.add(w);
        for (const auto& w : execution.warnings) list.add(w);
        o->setProperty("warnings", list);
        o->setProperty("error", ok ? juce::String() : utf8("音源预检失败：\n") + errors.joinIntoString("\n"));
        o->setProperty("has_pitch", available.count("dspitch") != 0);
        o->setProperty("has_duration", available.count("dsdur") != 0);
        o->setProperty("name", root.getFileName());
        std::set<std::string> languages;
        for (const auto& folder : { root, root.getChildFile("dsdur") })
            for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, "dsdict-*.yaml"))
                languages.insert(std8(file.getFileNameWithoutExtension().substring(7)));
        o->setProperty("languages", stringArray({ languages.begin(), languages.end() }));
        o->setProperty("speakers", stringArray(main.speakers()));
        o->setProperty("sample_rate", static_cast<int>(sampleRate()));
        list.clear();
        if (ok) for (const auto& [spec, reason] : capabilities())
        {
            auto* item = new juce::DynamicObject();
            item->setProperty("key", utf8(spec.key)); item->setProperty("code", utf8(spec.code)); item->setProperty("label", spec.label);
            item->setProperty("minimum", spec.minimum); item->setProperty("maximum", spec.maximum); item->setProperty("default", spec.neutral);
            item->setProperty("supported", reason.isEmpty()); item->setProperty("reason", reason);
            list.add(juce::var(item));
        }
        o->setProperty("expressions", list);
        o->setProperty("inference", execution.report());
        return juce::var(o);
    }
    juce::StringArray errors, notices;

    // ---- planning ----

    const Plan plan(const std::vector<Note>& notes)
    {
        Digest digest;
        for (const auto& n : notes)
        {
            digest.number(n.start).number(n.duration).number(n.midi).text(n.lyric).number(n.extension);
            for (const auto& p : n.phones) digest.text(p);
            digest.text("|");
        }
        const auto key = digest.finish();
        if (const auto* cached = planCache.get(key)) return *cached;
        auto result = makePlan(notes);
        planCache.put(key, result, result.pitch.size() * sizeof(float) + result.phones.size() * 100 + notes.size() * 80);
        return result;
    }

    Plan makePlan(const std::vector<Note>& notes)
    {
        struct Word { std::vector<std::string> phones; std::int64_t start, end; int owner; };
        const auto dt = frameSeconds();
        // Absolute boundaries are rounded once; a long file cannot collect one
        // rounding error per note. Fixed padding is removed after inference.
        const auto head = std::max<std::int64_t>(16, roundEven(.5 / dt));
        Plan out;
        out.origin = notes.front().start - static_cast<double>(head) * dt;
        std::vector<Word> words { { { "SP" }, 0, head, -1 } };
        std::vector<double> melody { notes.front().midi };
        out.noteDur = { head };
        out.noteRest = { 1 };
        auto last = head;
        const auto add = [&](double midi, std::int64_t length, bool rest) { melody.push_back(midi); out.noteDur.push_back(length); out.noteRest.push_back(rest); };
        for (std::size_t i = 0; i < notes.size(); ++i)
        {
            const auto& note = notes[i];
            const auto start = std::max(head, roundEven((note.start - out.origin) / dt));
            const auto end = std::max(start + 1, roundEven((note.start + note.duration - out.origin) / dt));
            if (start < last) fail(utf8("DiffSinger 要求单声部；请将重叠音符移到另一条轨道。"));
            if (start > last)
            {
                words.push_back({ { "SP" }, last, start, -1 });
                add(note.midi, start - last, true);
            }
            bool rest = false;
            if (note.extension)
            {
                if (words.size() < 2 || words.back().phones == std::vector<std::string> { "SP" })
                    fail(utf8("延音符号 + 或 - 必须紧接有歌词的音符。"));
                words.back().end = end;
            }
            else
            {
                words.push_back({ note.phones, start, end, static_cast<int>(i) });
                rest = std::all_of(note.phones.begin(), note.phones.end(), isSilent);
            }
            add(note.midi, end - start, rest);
            last = end;
        }
        words.push_back({ { "SP" }, last, last + 16, -1 });
        add(notes.back().midi, 16, true);
        for (const auto& w : words) for (const auto& p : w.phones) { out.phones.push_back(p); out.owners.push_back(w.owner); }

        // Duration groups run from one vowel anchor to the next. An onset
        // consonant belongs to the PRECEDING group's time budget.
        std::vector<std::pair<std::size_t, std::int64_t>> anchors { { 0, 0 } };
        std::size_t offset = 0;
        for (const auto& w : words)
        {
            const auto vowel = std::find_if(w.phones.begin(), w.phones.end(), [&](const auto& p) { return vowels.count(p) != 0; });
            const std::pair anchor { offset + (vowel == w.phones.end() ? 0u : static_cast<std::size_t>(vowel - w.phones.begin())), w.start };
            if (anchor != anchors.back()) anchors.push_back(anchor);
            offset += w.phones.size();
        }
        anchors.push_back({ out.phones.size(), last + 16 });
        for (std::size_t g = 1; g < anchors.size(); ++g)
        {
            const auto [a, t0] = anchors[g - 1];
            const auto [b, t1] = anchors[g];
            if (b <= a || t1 <= t0) fail(utf8("音素的元音对齐位置无效"));
            out.wordDiv.push_back(static_cast<std::int64_t>(b - a));
            out.wordDur.push_back(t1 - t0);
            std::vector<double> weights;
            for (auto i = a; i < b; ++i) weights.push_back(vowels.count(out.phones[i]) ? 1 : .15);
            const auto part = allocate(std::move(weights), t1 - t0);
            out.durations.insert(out.durations.end(), part.begin(), part.end());
        }
        if (auto* predictor = model("dsdur"))
        {
            Tensors values;
            for (auto& [name, tensor] : predictor->linguistic(out.phones, out.durations, out.wordDiv, out.wordDur)) values[name] = std::move(tensor);
            Integers midi;
            for (std::size_t g = 1; g < anchors.size(); ++g)
            {
                auto frame = anchors[g - 1].second;
                std::size_t note = 0;
                while (note + 1 < melody.size() && frame >= out.noteDur[note]) frame -= out.noteDur[note++];
                midi.insert(midi.end(), anchors[g].first - anchors[g - 1].first, roundEven(melody[note]));
            }
            values["ph_midi"] = row(std::move(midi));
            const auto predicted = predictor->run("dur", std::move(values), out.phones.size()).front().second.as<float>();
            if (predicted.size() != out.phones.size()) fail(utf8("时长模型输出长度与音素数量不一致"));
            out.durations.clear();
            for (std::size_t g = 1; g < anchors.size(); ++g)
            {
                const auto [a, t0] = anchors[g - 1];
                const auto [b, t1] = anchors[g];
                std::vector<double> weights;
                for (auto i = a; i < b; ++i) weights.push_back(std::max(predicted[i], 0.f));
                if (a == 0 && b > 1)
                {
                    // Keep predicted leading consonants in frames; SP takes the
                    // remaining padding. See OpenUtau's starting-consonant rule.
                    Integers leading;
                    for (std::size_t i = 1; i < weights.size(); ++i) leading.push_back(std::max<std::int64_t>(1, roundEven(weights[i])));
                    const auto used = std::accumulate(leading.begin(), leading.end(), std::int64_t { 0 });
                    if (used < t1 - t0)
                    {
                        out.durations.push_back(t1 - t0 - used);
                        out.durations.insert(out.durations.end(), leading.begin(), leading.end());
                        continue;
                    }
                    weights[0] = 1;
                }
                const auto part = allocate(std::move(weights), t1 - t0);
                out.durations.insert(out.durations.end(), part.begin(), part.end());
            }
        }
        out.total = static_cast<std::size_t>(std::accumulate(out.durations.begin(), out.durations.end(), std::int64_t { 0 }));
        if (static_cast<std::int64_t>(out.total) != std::accumulate(out.noteDur.begin(), out.noteDur.end(), std::int64_t { 0 }))
            fail(utf8("音素时长和音符时长不一致"));
        for (std::size_t i = 0; i < melody.size(); ++i)
        {
            out.noteMidi.push_back(static_cast<float>(melody[i]));
            out.pitch.insert(out.pitch.end(), static_cast<std::size_t>(out.noteDur[i]), static_cast<float>(melody[i]));
        }
        return out;
    }

    // ---- prediction and synthesis ----

    Floats pitch(const Plan& plan, const Curves& curves, const Floats* existing = nullptr, const Flags* retake = nullptr)
    {
        auto* predictor = model("dspitch");
        if (predictor == nullptr) fail(utf8("该音源没有 dspitch 音高预测模型；仍可使用编辑器已有 pitch 合成。"));
        predictor->curves = &curves;
        if (retake != nullptr && !predictor->session("pitch").takes("retake"))
            fail(utf8("该音源 pitch 模型没有 retake 输入，不能保留上下文局部重生成；可使用整轨生成"));
        Tensors values;
        for (auto& [name, tensor] : predictor->linguistic(plan.phones, plan.durations, plan.wordDiv, plan.wordDur)) values[name] = std::move(tensor);
        values["note_midi"] = row(plan.noteMidi);
        values["note_dur"] = row(plan.noteDur);
        values["note_rest"] = row(plan.noteRest);
        values["note_glide"] = row(Integers(plan.noteMidi.size()));
        values["ph_dur"] = row(plan.durations);
        values["pitch"] = row(existing == nullptr ? plan.pitch : *existing);
        values["retake"] = row(retake == nullptr ? Flags(plan.total, 1) : *retake);
        Floats expressiveness;
        for (const auto v : curves.at("DS:PEXP")) expressiveness.push_back(v / 100.f);
        values["expr"] = row(std::move(expressiveness));
        auto result = predictor->run("pitch", std::move(values), plan.total).front().second.as<float>();
        if (result.size() != plan.total || std::any_of(result.begin(), result.end(), [](float v) { return v < 0 || v > 127; }))
            fail(utf8("pitch 模型返回超出 MIDI 范围或长度不符的曲线"));
        // Some exported models do not restore the locked frames themselves.
        if (retake != nullptr) for (std::size_t i = 0; i < result.size(); ++i) if (!(*retake)[i]) result[i] = (*existing)[i];
        return result;
    }

    // Variance prediction with exact locks. `existing`+`retake` recompute only a
    // selection; otherwise frames are recomputed where their condition changed.
    std::map<std::string, Floats> predictParameters(const Plan& plan, const Floats& pitch, const Curves& curves,
                                                    const Curves* existing = nullptr, const Flags* retake = nullptr, bool full = false)
    {
        const auto required = requiredVariances();
        if (required.empty()) return {};
        const auto n = plan.total;
        auto* predictor = model("dsvariance");
        juce::StringArray names;
        for (const auto* v : required) names.add(v->name);
        if (predictor == nullptr) fail(utf8("声学模型需要 ") + names.joinIntoString(", ") + utf8("，但音源缺少 dsvariance 模型"));
        std::vector<const Variance*> channels;
        for (const auto& v : variances) if (predictor->config.on(v.predict, v.predictedByDefault)) channels.push_back(&v);
        for (const auto* v : required)
            if (std::find(channels.begin(), channels.end(), v) == channels.end()) fail(utf8("variance 配置未声明声学模型需要的预测参数"));
        if (pitch.size() != n || !finite(pitch)) fail(utf8("实参预测的 pitch 长度或数值无效"));
        const auto speakers = predictor->speakers();
        const auto condition = speakers.empty() ? Floats() : speakerWeights(curves, speakers, predictor->speaker);
        if (condition.size() != n * speakers.size() || !finite(condition)) fail(utf8("实参预测的音色曲线无效"));

        const auto width = channels.size();
        Digest structure;
        for (const auto& p : plan.phones) structure.text(p);
        structure.raw(plan.durations).raw(plan.wordDiv).raw(plan.wordDur).number(plan.origin).number(static_cast<double>(n)).text(plan.context);
        for (const auto* c : channels) structure.text(c->name);
        structure.number(execution.options.stepsFor("variance"));
        const auto key = structure.finish();
        const auto* stored = varianceStates.get(key);
        const auto previous = stored == nullptr ? std::optional<VarianceState> {} : std::optional<VarianceState> { *stored };

        Floats base = previous ? previous->values : Floats(n * width, notANumber);
        Flags known(n * width);
        const auto& supplied = existing != nullptr ? *existing : curves;
        if (!full) for (std::size_t c = 0; c < width; ++c)
        {
            const auto found = supplied.find(std::string("DS:ABS:") + channels[c]->code);
            if (found == supplied.end()) continue;
            if (found->second.size() != n) fail(utf8(channels[c]->code) + utf8(" 局部重算上下文长度或数值错误"));
            for (std::size_t i = 0; i < n; ++i)
                if (std::isfinite(found->second[i])) { known[i * width + c] = 1; base[i * width + c] = found->second[i]; }
        }
        Flags initialized(n * width), mask(n * width);
        for (std::size_t i = 0; i < base.size(); ++i) initialized[i] = !std::isfinite(base[i]);
        const bool manual = retake != nullptr;
        for (std::size_t i = 0; i < n; ++i)
        {
            bool changed = false;
            if (!manual && !full && previous)
            {
                changed = std::abs(pitch[i] - previous->pitch[i]) > 1e-4f;
                for (std::size_t s = 0; s < speakers.size(); ++s)
                    changed |= std::abs(condition[i * speakers.size() + s] - previous->speaker[i * speakers.size() + s]) > 1e-6f;
            }
            for (std::size_t c = 0; c < width; ++c)
            {
                const auto at = i * width + c;
                if (manual) mask[at] = (*retake)[i] || initialized[at];
                else if (full) mask[at] = 1;
                else if (!previous) mask[at] = !known[at];
                // Releasing a frozen base returns those frames to prediction.
                else mask[at] = (changed || initialized[at] || previous->frozen[at]) && !known[at];
            }
        }
        // Exact condition cache keeps repeated preview / undo stable.
        Floats locked = base;
        for (std::size_t i = 0; i < locked.size(); ++i) if (!known[i]) locked[i] = 0;
        Digest exactDigest;
        exactDigest.text(key).raw(pitch).raw(condition).raw(known).raw(locked);
        const auto exactKey = exactDigest.finish();
        juce::String mode = manual ? "selected" : "automatic";
        const auto any = [](const Flags& f) { return std::any_of(f.begin(), f.end(), [](auto v) { return v != 0; }); };
        const auto all = [](const Flags& f) { return std::all_of(f.begin(), f.end(), [](auto v) { return v != 0; }); };
        if (full) mode = "full";
        else if (!previous && !any(known)) mode = "initial";
        if (!manual && !full)
            if (const auto* exact = varianceExact.get(exactKey)) { base = exact->values; std::fill(mask.begin(), mask.end(), std::uint8_t { 0 }); }
        bool fallback = false;
        if (any(mask))
        {
            if (!all(mask))
            {
                // A partial request must condition on the previous values, not
                // merely crop the output.
                const auto& session = predictor->session("variance");
                const bool canLock = session.takes("retake") && std::all_of(channels.begin(), channels.end(), [&](const auto* c) { return session.takes(c->name); });
                if (!canLock && manual) fail(utf8("该音源 variance 模型缺少 retake 或参数上下文输入，不能局部重算；请使用“重新生成整轨实参”"));
                if (!canLock)
                {
                    std::fill(mask.begin(), mask.end(), std::uint8_t { 1 });
                    mode = "fallback_full"; fallback = true;
                    execution.warnings.addIfNotAlreadyThere(utf8("该音源 variance 模型不支持局部重算，自动预测已回退为整句"));
                }
            }
            predictor->curves = &curves;
            Tensors values;
            for (auto& [name, tensor] : predictor->linguistic(plan.phones, plan.durations, plan.wordDiv, plan.wordDur)) values[name] = std::move(tensor);
            values["ph_dur"] = row(plan.durations);
            values["pitch"] = row(pitch);
            values["retake"] = Tensor { { 1, static_cast<std::int64_t>(n), static_cast<std::int64_t>(width) }, mask };
            for (std::size_t c = 0; c < width; ++c)
            {
                Floats column(n);
                for (std::size_t i = 0; i < n; ++i) if (const auto v = base[i * width + c]; std::isfinite(v)) column[i] = v;
                values[channels[c]->name] = row(std::move(column));
            }
            const auto outputs = predictor->run("variance", std::move(values), n);
            for (std::size_t c = 0; c < width; ++c)
            {
                const std::string name = channels[c]->name;
                auto found = std::find_if(outputs.begin(), outputs.end(), [&](const auto& o) { return o.first == name + "_pred"; });
                if (found == outputs.end()) found = std::find_if(outputs.begin(), outputs.end(), [&](const auto& o) { return o.first == name; });
                if (found == outputs.end() || found->second.size() != n) fail(utf8("variance 模型没有返回有效的 ") + utf8(name) + utf8(" 曲线"));
                const auto raw = found->second.as<float>();
                // Some exports drift outside the mask; enforce exact locks here.
                for (std::size_t i = 0; i < n; ++i) if (mask[i * width + c]) base[i * width + c] = raw[i];
            }
        }
        else mode = "cached";
        VarianceState state { base, pitch, condition, known };
        const auto bytes = (base.size() + pitch.size() + condition.size()) * sizeof(float) + known.size();
        varianceStates.put(key, state, bytes);
        if (!manual && !full) varianceExact.put(exactKey, state, bytes);

        auto* event = new juce::DynamicObject();
        int changedFrames = 0;
        auto* perChannel = new juce::DynamicObject();
        juce::Array<juce::var> channelNames;
        std::vector<int> counts(width);
        for (std::size_t i = 0; i < n; ++i)
        {
            bool touched = false;
            for (std::size_t c = 0; c < width; ++c) if (mask[i * width + c]) { touched = true; ++counts[c]; }
            changedFrames += touched;
        }
        for (std::size_t c = 0; c < width; ++c) { channelNames.add(channels[c]->name); perChannel->setProperty(channels[c]->name, counts[c]); }
        event->setProperty("mode", mode); event->setProperty("frames", static_cast<int>(n)); event->setProperty("changed_frames", changedFrames);
        event->setProperty("locked_values", static_cast<int>(std::count(mask.begin(), mask.end(), 0)));
        event->setProperty("initialized_values", static_cast<int>(std::count(initialized.begin(), initialized.end(), 1)));
        event->setProperty("channels", channelNames); event->setProperty("channel_frames", juce::var(perChannel)); event->setProperty("fallback_full", fallback);
        parameterEvents.add(juce::var(event));

        std::map<std::string, Floats> out;
        for (const auto* v : required)
        {
            const auto c = static_cast<std::size_t>(std::find(channels.begin(), channels.end(), v) - channels.begin());
            Floats column(n);
            for (std::size_t i = 0; i < n; ++i) column[i] = base[i * width + c];
            out[v->code] = std::move(column);
        }
        return out;
    }

    static Floats shifted(const Floats& pitch, const Curves& curves, bool apply)
    {
        auto out = pitch;
        if (apply) for (std::size_t i = 0; i < out.size(); ++i) out[i] = pitch[i] + curves.at("DS:SHFC")[i] / 100.f;
        return out;
    }

    // Fill missing absolute variance values so rendering and history agree.
    void parameterBases(const Plan& plan, const Floats& pitch, Curves& curves)
    {
        const auto required = requiredVariances();
        const auto complete = [&](const Variance* v) { const auto at = curves.find(std::string("DS:ABS:") + v->code); return at != curves.end() && finite(at->second); };
        if (std::all_of(required.begin(), required.end(), complete)) return;
        const auto predicted = predictParameters(plan, shifted(pitch, curves, pitchControllable()), curves);
        for (const auto* v : required)
        {
            auto& values = curves[std::string("DS:ABS:") + v->code];
            if (values.empty()) values.assign(plan.total, notANumber);
            const auto& fresh = predicted.at(v->code);
            for (std::size_t i = 0; i < values.size(); ++i) if (!std::isfinite(values[i])) values[i] = fresh[i];
        }
    }

    Floats render(const Plan& plan, const Floats& pitch, const Curves& curves)
    {
        Digest digest;
        for (const auto& p : plan.phones) digest.text(p);
        digest.raw(plan.durations).raw(plan.wordDiv).raw(plan.wordDur).raw(pitch);
        for (const auto& [name, values] : curves) if (name != "DS:DYN" && name != "DS:PEXP") digest.text(name).raw(values);
        digest.number(execution.options.stepsFor("acoustic")).number(execution.options.stepsFor("variance")).number(execution.options.depth);
        const auto key = digest.finish();
        Floats wave;
        if (const auto* cached = audioCache.get(key)) wave = *cached;
        else
        {
            wave = synthesise(plan, pitch, curves);
            audioCache.put(key, wave, wave.size() * sizeof(float));
        }
        // Dynamics never touch the cached audio: undoing a curve must return
        // the identical original samples.
        const auto rate = sampleRate(), dt = frameSeconds();
        const auto& dynamics = curves.at("DS:DYN");
        if (std::any_of(dynamics.begin(), dynamics.end(), [](float v) { return v != 0; }))
            for (std::size_t i = 0; i < wave.size(); ++i)
            {
                const auto db = interpolate(static_cast<double>(i) / rate, plan.total,
                    [&](std::size_t k) { return static_cast<double>(k) * dt; }, [&](std::size_t k) { return static_cast<double>(dynamics[k]); }) / 10;
                wave[i] *= static_cast<float>(std::pow(10.0, db / 20));
            }
        return wave;
    }

    Floats synthesise(const Plan& plan, const Floats& pitch, const Curves& curves)
    {
        const auto n = plan.total;
        const auto& config = main.config;
        const auto hertz = [](const Floats& midi) { Floats out; for (const auto v : midi) out.push_back(440.f * exactExp2((v - 69.f) / 12.f)); return out; };
        main.curves = &curves;
        double low = -12, high = 12;
        if (const auto* arguments = config.find("augmentation_args"); arguments != nullptr && arguments->IsMap())
            if (const auto shifting = (*arguments)["random_pitch_shifting"]; shifting && shifting.IsMap())
                if (const auto range = shifting["range"]; range && range.IsSequence() && range.size() == 2) { low = range[0].as<double>(); high = range[1].as<double>(); }
        const auto down = static_cast<float>(high != 0 ? 12 / high / 100 : 0), up = static_cast<float>(low != 0 ? -12 / low / 100 : 0);
        Floats gender(n), velocity(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            const auto g = curves.at("DS:GENC")[i];
            gender[i] = -g * (g < 0 ? down : up);
            velocity[i] = exactExp2((curves.at("DS:VELC")[i] - 100.f) / 100.f);
        }
        Tensors values { { "tokens", main.tokenRow(plan.phones) }, { "durations", row(plan.durations) },
                         { "f0", row(hertz(shifted(pitch, curves, pitchControllable()))) }, { "languages", main.languageRow(plan.phones) },
                         { "gender", row(std::move(gender)) }, { "velocity", row(std::move(velocity)) } };
        for (const auto* v : requiredVariances())
        {
            const auto& base = curves.at(std::string("DS:ABS:") + v->code);
            const auto& offset = curves.at(std::string("DS:") + v->code);
            const auto [minimum, maximum] = varianceLimits(v->code);
            const auto tension = std::string(v->code) == "TENC", voicing = std::string(v->code) == "VOIC";
            Floats out(n);
            for (std::size_t i = 0; i < n; ++i)
                out[i] = std::clamp(base[i] + (tension ? offset[i] / 20.f : (voicing ? offset[i] - 100.f : offset[i]) * 12.f / 100.f), minimum, maximum);
            values[v->name] = row(std::move(out));
        }
        auto mel = main.run("acoustic", std::move(values), n).front().second;
        // Bank-local vocoders take precedence. Never substitute one merely
        // because its filename looks right.
        validateVocoder();
        const auto base = [](const Config& c) { return c.text("mel_base", "10") == "e" ? 1.0 : std::log(10.0); };
        const auto scale = static_cast<float>(base(config) / base(vocoder()->config));
        auto frames = mel.as<float>();
        if (scale != 1.f) for (auto& v : frames) v *= scale;
        auto wave = vocoderSession().run({ { "mel", Tensor { mel.shape, std::move(frames) } }, { "f0", row(hertz(pitch)) } }).front().second.as<float>();
        if (!finite(wave)) fail(utf8("声码器返回无效数值"));
        return wave;
    }

private:
    static Execution makeExecution(const juce::var& request, Ort::RunOptions* run, const std::atomic<bool>* cancelled)
    {
        Execution out;
        out.options = Options::read(request["inference"]);
        out.run = run;
        out.cancelled = cancelled;
        return out;
    }
    std::map<std::string, std::unique_ptr<Model>> models;
    std::unique_ptr<Vocoder> vocoderInfo;
    std::unique_ptr<Session> vocoderModel;
    std::set<std::string> available;
    bool checked = false;
};

// ---- pronunciation ----------------------------------------------------------

// Every output is checked against this bank. No missing sound is silently
// dropped. Bank dictionaries take priority over general English G2P.
class Resolver
{
public:
    explicit Resolver(Bank& owner) : bank(owner) {}
    struct Reading { std::vector<std::string> phones; juce::String source; };
    using UserDictionary = std::map<std::pair<std::string, std::string>, std::string>;

    std::vector<Note> prepare(const std::vector<Note>& notes, const juce::String& dictionaryText, const std::vector<Note>& contextNotes, juce::Array<juce::var>& reports)
    {
        const auto user = userDictionary(dictionaryText);
        // Validate dictionary entries even when no current note uses them.
        for (const auto& [key, value] : user) (void) resolve(value, key.first, &user);
        const auto byStart = [](std::vector<Note> list)
        { std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.start < b.start; }); return list; };
        auto ordered = byStart(notes);
        // Adjacent Chinese notes form context for words such as 音乐 and 银行.
        // It may cross a phrase boundary; only scoped notes are resolved below.
        std::map<std::string, std::string> readings;
        std::vector<const Note*> run;
        const auto flush = [&]
        {
            if (run.empty()) return;
            std::string text;
            for (const auto* n : run) text += n->lyric;
            const auto values = dsLexicon::pinyin(text);
            std::size_t offset = 0;
            for (const auto* n : run)
            {
                std::string joined;
                for (auto count = dsLexicon::toUtf32(n->lyric).size(); count > 0 && offset < values.size(); --count, ++offset)
                    joined += (joined.empty() ? "" : " ") + values[offset];
                readings[n->id] = joined;
            }
            run.clear();
        };
        const auto text = byStart(contextNotes);
        for (const auto& n : text)
        {
            const bool eligible = bank.language == "zh" && dsLexicon::isHan(n.lyric) && n.pronunciation.empty();
            if (!eligible || (!run.empty() && (n.start > run.back()->start + run.back()->duration + .08 || n.context != run.back()->context))) flush();
            if (eligible) run.push_back(&n);
        }
        flush();

        const auto report = [&](const Note& n, const std::vector<std::string>& phones, const juce::String& source)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty("id", utf8(n.id)); o->setProperty("lyric", utf8(n.lyric)); o->setProperty("phones", stringArray(phones)); o->setProperty("source", source);
            reports.add(juce::var(o));
        };
        const auto touches = [](const Note& a, const Note& b) { return std::abs(b.start - a.start - a.duration) <= 1e-5 && a.context == b.context; };
        for (std::size_t i = 0; i < ordered.size();)
        {
            auto& n = ordered[i];
            const auto authored = stripped(n.pronunciation);
            const auto lyric = authored.isNotEmpty() ? authored : stripped(n.lyric);
            if (isContinuation(lyric))
            {
                if (i == 0 || !touches(ordered[i - 1], n)) fail(utf8("延音 + 或 - 必须紧接有歌词的音符"));
                const auto previous = std::find_if(std::make_reverse_iterator(ordered.begin() + static_cast<std::ptrdiff_t>(i)), ordered.rend(), [](const auto& p) { return !p.phones.empty(); });
                if (previous == ordered.rend() || std::all_of(previous->phones.begin(), previous->phones.end(), isSilent)) fail(utf8("休止或换气后不能使用延音"));
                n.extension = true;
                report(n, {}, utf8("延音"));
                ++i;
                continue;
            }
            if (isSyllableMark(lyric)) fail(lyric + utf8(" 必须紧接多音节词，并按 +2、+3 顺序分配"));
            const auto found = readings.find(n.id);
            auto reading = found == readings.end() ? std8(lyric) : found->second;
            if (user.count({ bank.language, std8(lyric.toLowerCase()) })) reading = std8(lyric);
            Reading result;
            try { result = resolve(reading, bank.language, &user); }
            catch (const Failure& error) { fail(utf8("音符 ") + utf8(n.lyric) + utf8("：") + describe(error)); }
            if (reading != std8(lyric)) result.source = utf8("中文词组读音：") + utf8(reading);
            const auto chunks = syllables(result.phones);
            auto end = i + 1;
            while (end < ordered.size() && isSyllableMark(stripped(ordered[end].lyric)))
            {
                const auto& item = ordered[end];
                if (!item.pronunciation.empty() || stripped(item.lyric) != "+" + juce::String(static_cast<int>(end - i + 1)))
                    fail(utf8("多音节分配请依次使用 +2、+3；分配音符不要另填读音覆盖"));
                if (!touches(ordered[end - 1], item)) fail(utf8("多音节词与 +2、+3 音符必须在同一片段内连续"));
                ++end;
            }
            const auto count = end - i;
            if (count > chunks.size())
                fail(utf8("“") + utf8(n.lyric) + utf8("”只有 ") + juce::String(static_cast<int>(chunks.size())) + utf8(" 个音节；多余音符请使用 + 延音"));
            for (std::size_t j = 0; j < count; ++j)
            {
                auto& item = ordered[i + j];
                item.phones = chunks[j];
                if (j + 1 == count) for (auto k = j + 1; k < chunks.size(); ++k) item.phones.insert(item.phones.end(), chunks[k].begin(), chunks[k].end());
                report(item, item.phones, result.source + (count > 1 ? utf8(" · 第 ") + juce::String(static_cast<int>(j + 1)) + utf8(" 音节") : juce::String()));
            }
            i = end;
        }
        return ordered;
    }

private:
    static std::pair<std::string, std::string> splitLanguage(const std::string& text, const std::string& fallback)
    {
        const auto slash = text.find('/');
        if (slash == std::string::npos || slash < 2 || slash > 8 || slash + 1 >= text.size()
            || !std::all_of(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(slash), [](char c) { return c >= 'a' && c <= 'z'; })) return { fallback, text };
        return { text.substr(0, slash), std8(stripped(text.substr(slash + 1))) };
    }

    UserDictionary userDictionary(const juce::String& text) const
    {
        UserDictionary out;
        const auto lines = juce::StringArray::fromLines(text);
        for (int i = 0; i < lines.size(); ++i)
        {
            const auto line = lines[i].trim();
            if (line.isEmpty() || line.startsWithChar('#')) continue;
            const auto prefix = utf8("用户词典第 ") + juce::String(i + 1) + utf8(" 行");
            if (!line.containsChar('=')) fail(prefix + utf8("缺少 =，格式：歌词 = 读音"));
            const auto [language, word] = splitLanguage(std8(line.upToFirstOccurrenceOf("=", false, false).trim()), bank.language);
            const auto value = std8(line.fromFirstOccurrenceOf("=", false, false).trim());
            if (word.empty() || value.empty()) fail(prefix + utf8("歌词或读音为空"));
            if (!out.emplace(std::pair { language, std8(utf8(word).toLowerCase()) }, value).second)
                fail(utf8("用户词典重复条目：") + utf8(language) + "/" + utf8(word));
        }
        return out;
    }

    const Bank::Dictionary& table(const std::string& language)
    {
        if (language == bank.language) return bank.dictionary;
        const auto [at, added] = tables.try_emplace(language);
        if (added)
            for (const auto& file : { bank.root.getChildFile("dsdur/dsdict-" + utf8(language) + ".yaml"), bank.root.getChildFile("dsdict-" + utf8(language) + ".yaml") })
                if (file.existsAsFile()) { at->second = bank.readDictionary(file); break; }
        return at->second;
    }

    std::string token(const std::string& value, const std::string& language)
    {
        std::vector<std::string> choices { value };
        if (!isSilent(value) && value.find('/') == std::string::npos) choices.insert(choices.begin(), language + "/" + value);
        const auto found = std::find_if(choices.begin(), choices.end(), [&](const auto& p) { return bank.main.has(p); });
        if (found == choices.end())
            fail(utf8("音源不支持音素 ") + utf8(value) + utf8("（语言 ") + utf8(language) + utf8("）；请查看音素表并修改读音"));
        // Validate all installed predictors now, not at playback.
        for (const auto* folder : { "dsdur", "dspitch", "dsvariance" })
            if (const auto* model = bank.model(folder); model != nullptr && !model->has(*found)) fail(juce::String(folder) + utf8(" 不支持音素 ") + utf8(*found));
        return *found;
    }

    std::vector<std::string> explicitPhones(const std::string& text, const std::string& language)
    {
        std::vector<std::string> out;
        auto parts = juce::StringArray::fromTokens(utf8(text), " \t\r\n", {});
        parts.removeEmptyStrings();
        for (const auto& p : parts) out.push_back(token(std8(p), language));
        if (out.empty()) fail(utf8("显式音素不能为空"));
        return out;
    }

    std::optional<std::vector<std::string>> lookup(const std::string& text, const std::string& language)
    {
        // Multilingual banks often include every language in each dictionary.
        const auto find = [&](const Bank::Dictionary& from, const std::string& word) -> const std::string*
        { const auto at = from.find(word); return at == from.end() ? nullptr : &at->second; };
        const auto* value = find(bank.dictionary, language + "/" + text);
        if (value == nullptr && language == bank.language) value = find(bank.dictionary, text);
        if (value == nullptr)
        {
            const auto& own = table(language);
            value = find(own, language + "/" + text);
            if (value == nullptr) value = find(own, text);
        }
        if (value == nullptr) return {};
        return explicitPhones(*value, language);
    }

    static bool isEnglish(const std::string& word, bool lowerOnly)
    {
        const auto letter = [&](char c) { return (c >= 'a' && c <= 'z') || (!lowerOnly && c >= 'A' && c <= 'Z'); };
        const auto quote = word.find('\'');
        const auto letters = [&](const std::string& part) { return !part.empty() && std::all_of(part.begin(), part.end(), letter); };
        return quote == std::string::npos ? letters(word) : letters(word.substr(0, quote)) && letters(word.substr(quote + 1));
    }

    Reading english(const std::string& word)
    {
        static const std::set<std::string> vowelNames { "aa", "ae", "ah", "ao", "aw", "ay", "eh", "er", "ey", "ih", "iy", "ow", "oy", "uh", "uw", "ax" };
        Reading out;
        out.source = utf8("英文词典");
        auto raw = dsLexicon::englishWord(word);
        if (!raw)
        {
            if (!isEnglish(word, true) || word.size() > 80)
                fail(utf8("无法转换英文“") + utf8(word) + utf8("”；数字请写成单词，特殊读音请手动覆盖"));
            raw = dsLexicon::predictEnglish(word);
            out.source = utf8("英文生词预测（请试听确认）");
        }
        for (const auto& phone : *raw)
        {
            auto base = phone;
            if (!base.empty() && base.back() >= '0' && base.back() <= '2') base.pop_back();
            base = std8(utf8(base).toLowerCase());
            // ARPAbet dictionaries may distinguish unstressed schwa.
            const auto candidates = phone == "AH0" ? std::vector<std::string> { "ax", "ah" } : std::vector<std::string> { base };
            const auto found = std::find_if(candidates.begin(), candidates.end(), [&](const auto& p) { return bank.main.has("en/" + p) || bank.main.has(p); });
            if (found == candidates.end()) fail(utf8("英文音素 ") + utf8(phone) + utf8(" 无对应音源标识，请用读音覆盖指定该音源的音素"));
            const auto mapped = token(*found, "en");
            if (vowelNames.count(base)) bank.vowels.insert(mapped);
            out.phones.push_back(mapped);
        }
        return out;
    }

    Reading resolve(const std::string& source, std::string language, const UserDictionary* user, int depth = 0)
    {
        if (depth > 8) fail(utf8("用户词典存在循环读音引用"));
        std::string text;
        std::tie(language, text) = splitLanguage(std8(stripped(dsLexicon::normaliseNfkc(source))), language);
        const auto upper = utf8(text).toUpperCase(), lowerText = utf8(text).toLowerCase();
        const auto lower = std8(lowerText);
        if (text.empty() || upper == "RR" || upper == "R" || upper == "SP") return { { token("SP", language) }, utf8("休止") };
        if (text == "AP") return { { token("AP", language) }, utf8("换气") };
        const auto open = text.find('['), close = text.find(']');
        if (open != std::string::npos && close == text.size() - 1 && text.rfind('[') == open)
        {
            // lyric[phones] and [phones] share the same explicit form.
            (void) table(language);
            return { explicitPhones(text.substr(open + 1, close - open - 1), language), utf8("手动音素") };
        }
        if (open != std::string::npos || close != std::string::npos) fail(utf8("读音括号不完整：") + utf8(text));
        if (user != nullptr)
            if (const auto at = user->find({ language, lower }); at != user->end())
                return { resolve(at->second, language, user, depth + 1).phones, utf8("用户词典") };
        auto found = lookup(text, language);
        if (!found) found = lookup(lower, language);
        if (found) return { *found, utf8("音源词典") };
        if (bank.main.has(text) || bank.main.has(language + "/" + text)) return { { token(text, language) }, utf8("单音素") };
        if (language == "zh" && dsLexicon::isHan(text))
        {
            Reading out;
            out.source = utf8("中文词组读音");
            for (const auto& syllable : dsLexicon::pinyin(text))
            {
                if (dsLexicon::isHan(syllable)) fail(utf8("汉字无法注音：") + utf8(syllable) + utf8("；请填写拼音"));
                const auto part = resolve(syllable, "zh", user, depth + 1).phones;
                out.phones.insert(out.phones.end(), part.begin(), part.end());
            }
            return out;
        }
        if (language == "zh")
            if (const auto value = lookup(dsLexicon::plainPinyin(std8(lowerText.replace("u:", "v"))), "zh")) return { *value, utf8("拼音") };
        // Whitespace/apostrophe splits explicit pinyin syllables; English words
        // retain apostrophes. Unprefixed Latin OOVs in Chinese use English G2P.
        auto pieces = juce::StringArray::fromTokens(utf8(text), " \t\r\n", {});
        pieces.removeEmptyStrings();
        if (language == "zh" && text.find('\'') != std::string::npos)
        {
            const auto parts = juce::StringArray::fromTokens(utf8(text), "'", {});
            if (std::all_of(parts.begin(), parts.end(), [&](const auto& p) { return lookup(std8(p), "zh").has_value(); })) pieces = parts;
        }
        if (pieces.size() > 1)
        {
            Reading out;
            juce::StringArray sources;
            for (const auto& piece : pieces)
            {
                if (piece.isEmpty()) continue;
                const auto part = resolve(std8(piece), language, user, depth + 1);
                out.phones.insert(out.phones.end(), part.phones.begin(), part.phones.end());
                sources.addIfNotAlreadyThere(part.source);
            }
            out.source = sources.joinIntoString(" / ");
            return out;
        }
        if (language == "en" || (language == "zh" && isEnglish(text, false)))
        {
            if (language != "en") if (const auto value = lookup(lower, "en")) return { *value, utf8("英文音源词典") };
            return english(lower);
        }
        fail(utf8("词典未找到“") + utf8(text) + utf8("”（") + utf8(language) + utf8("），请指定读音或 [音素 音素]"));
    }

    std::vector<std::vector<std::string>> syllables(const std::vector<std::string>& phones) const
    {
        static const std::set<std::string> onsets { "bl", "br", "ch", "cl", "cr", "dr", "dw", "fl", "fr", "gl", "gr", "kl", "kr", "pl", "pr", "sk", "sl",
            "sm", "sn", "sp", "st", "sw", "tr", "tw", "th", "sh", "shr", "spl", "spr", "str", "skr", "skw", "thr" };
        std::vector<std::size_t> nuclei, starts { 0 };
        for (std::size_t i = 0; i < phones.size(); ++i) if (bank.vowels.count(phones[i]) && !isSilent(phones[i])) nuclei.push_back(i);
        if (nuclei.size() < 2) return { phones };
        for (std::size_t k = 1; k < nuclei.size(); ++k)
        {
            std::size_t onset = 0;
            std::string tail;
            for (std::size_t length = 1; length < nuclei[k] - nuclei[k - 1]; ++length)
            {
                const auto& full = phones[nuclei[k] - length];
                const auto name = full.substr(full.rfind('/') + 1);
                tail = name + tail;
                if ((length == 1 && name != "ng" && name != "N") || onsets.count(tail)) onset = length;
            }
            starts.push_back(nuclei[k] - onset);
        }
        std::vector<std::vector<std::string>> out;
        for (std::size_t k = 0; k < starts.size(); ++k)
            out.emplace_back(phones.begin() + static_cast<std::ptrdiff_t>(starts[k]), k + 1 < starts.size() ? phones.begin() + static_cast<std::ptrdiff_t>(starts[k + 1]) : phones.end());
        return out;
    }

    Bank& bank;
    std::map<std::string, Bank::Dictionary> tables;
};

// ---- requests ---------------------------------------------------------------

Points readPoints(const juce::var& value, const juce::String& name, bool strict)
{
    Points out;
    const auto* list = value.getArray();
    if (list == nullptr) return out;
    for (const auto& item : *list)
    {
        const auto* pair = item.getArray();
        if (pair == nullptr || pair->size() != 2) fail(name + utf8(" 曲线包含无效标点"));
        const std::pair point { static_cast<double>((*pair)[0]), static_cast<double>((*pair)[1]) };
        if (!std::isfinite(point.first) || !std::isfinite(point.second)) fail(name + utf8(" 曲线包含无效标点"));
        if (!out.empty() && (strict ? point.first <= out.back().first : point.first < out.back().first)) fail(name + utf8(" 曲线时间必须递增"));
        out.push_back(point);
    }
    return out;
}

std::vector<Note> readNotes(const juce::var& request)
{
    std::vector<Note> out;
    if (const auto* list = request["notes"].getArray()) for (const auto& item : *list)
    {
        Note n;
        n.id = std8(item["id"].toString()); n.lyric = std8(item["lyric"].toString());
        n.pronunciation = std8(item["pronunciation"].toString()); n.context = std8(item["context"].toString());
        n.start = item["start"]; n.duration = item["duration"]; n.midi = item["midi"];
        n.audible = !item.hasProperty("audible") || static_cast<bool>(item["audible"]);
        n.timing = item["timing"];
        n.pitch = readPoints(item["pitch"], utf8("已有 pitch"), false);
        const auto curves = [&](const char* field, std::map<std::string, Points>& target)
        {
            if (const auto* object = item[field].getDynamicObject())
                for (const auto& entry : object->getProperties()) target[std8(entry.name.toString())] = readPoints(entry.value, entry.name.toString(), true);
        };
        curves("expressions", n.expressions);
        curves("parameters", n.parameters);
        out.push_back(std::move(n));
    }
    return out;
}

using Selection = std::optional<std::set<std::string>>;

// Keep monophonic context, but unrelated overlap blocks are scope barriers. A
// selected member of an overlap still fails, even if its partner is muted.
std::vector<std::vector<Note>> phrasesFor(std::vector<Note> ordered, const Selection& selected, bool checkOverlap = true)
{
    std::stable_sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
    const auto wanted = [&](auto first, auto last) { return !selected || std::any_of(first, last, [&](const auto& n) { return selected->count(n.id) != 0; }); };
    for (const auto& n : ordered)
    {
        if (!std::isfinite(n.start) || !std::isfinite(n.duration) || n.duration <= 0) fail(utf8("音符时间必须是有效正时长"));
        if (n.duration > 30) fail(utf8("DiffSinger 初版单个音符最长 30 秒，请使用 + 拆分长延音。"));
    }
    std::vector<std::vector<Note>> result;
    std::vector<Note> current;
    const auto close = [&] { if (!current.empty() && wanted(current.begin(), current.end())) result.push_back(current); current.clear(); };
    for (std::size_t i = 0; i < ordered.size();)
    {
        auto end = i + 1;
        auto occupied = ordered[i].start + ordered[i].duration;
        while (checkOverlap && end < ordered.size() && ordered[end].start < occupied - 1e-6)
        { occupied = std::max(occupied, ordered[end].start + ordered[end].duration); ++end; }
        const auto first = ordered.begin() + static_cast<std::ptrdiff_t>(i), last = ordered.begin() + static_cast<std::ptrdiff_t>(end);
        if (end > i + 1)
        {
            if (wanted(first, last)) fail(utf8("DiffSinger 要求单声部；所选音符存在重叠，请将重叠音符移到另一条轨道。"));
            close();
            i = end;
            continue;
        }
        const auto& note = *first;
        const auto lyric = stripped(note.lyric);
        if (!current.empty() && !isContinuation(lyric) && !isSyllableMark(lyric) && !note.extension
            && (note.context != current.back().context || note.start - (current.back().start + current.back().duration) > .4 || note.start - current.front().start > 15)) close();
        current.push_back(note);
        i = end;
    }
    close();
    return result;
}

// Manual token onsets, applied after prediction. Rows feed the phoneme editor.
juce::Array<juce::var> applyTiming(Bank& bank, const std::vector<Note>& notes, Plan& plan, int phrase, juce::Array<juce::var>& ignored, bool& clamped)
{
    const auto dt = bank.frameSeconds();
    Integers base { 0 };
    for (const auto d : plan.durations) base.push_back(base.back() + d);
    auto bounds = base;
    std::map<std::size_t, std::int64_t> edits;
    std::vector<std::vector<std::string>> tokens(notes.size());
    std::vector<juce::String> contexts(notes.size());
    std::vector<int> local(plan.phones.size(), -1);
    for (std::size_t ni = 0; ni < notes.size(); ++ni)
    {
        const auto& note = notes[ni];
        std::vector<std::size_t> indices;
        for (std::size_t i = 0; i < plan.owners.size(); ++i)
            if (plan.owners[i] == static_cast<int>(ni)) { local[i] = static_cast<int>(indices.size()); indices.push_back(i); tokens[ni].push_back(plan.phones[i]); }
        // Saved with the project, so the text hashed here must stay stable.
        std::string text = "[" + jsonText(bank.resolvedRoot) + ", " + jsonText(bank.language) + ", " + jsonText(note.lyric) + ", [";
        for (std::size_t i = 0; i < tokens[ni].size(); ++i) text += (i ? ", " : "") + jsonText(tokens[ni][i]);
        text += "]]";
        contexts[ni] = juce::SHA256(text.data(), text.size()).toHexString();
        const auto& manual = note.timing;
        if (manual.isVoid() || manual.isUndefined()) continue;
        if (manual.getDynamicObject() == nullptr) fail(utf8("音素时长数据必须为对象"));
        if (manual.getDynamicObject()->getProperties().isEmpty()) continue;
        if (manual["context"].toString() != contexts[ni] || manual["tokens"] != stringArray(tokens[ni])) { ignored.add(utf8(note.id)); continue; }
        const auto* starts = manual["starts"].getArray();
        if (starts == nullptr || starts->size() != static_cast<int>(indices.size())) fail(utf8("音素时长数据数量与音素不符"));
        for (std::size_t k = 0; k < indices.size(); ++k)
        {
            const auto& value = (*starts)[static_cast<int>(k)];
            if (value.isVoid() || value.isUndefined()) continue;
            if (!(value.isInt() || value.isInt64() || value.isDouble()) || !std::isfinite(static_cast<double>(value))) fail(utf8("音素边界不是有效秒数"));
            edits[indices[k]] = roundEven((note.start + static_cast<double>(value) - plan.origin) / dt);
        }
    }
    // Unedited boundaries remain anchors; runs of moved boundaries are projected
    // between them, so no duration can become zero or negative.
    std::size_t left = 0;
    for (std::size_t right = 1; right < bounds.size(); ++right)
    {
        if (edits.count(right)) continue;
        for (auto i = left + 1; i < right; ++i)
        {
            bounds[i] = std::max(bounds[i - 1] + 1, std::min(edits.at(i), base[right] - static_cast<std::int64_t>(right - i)));
            clamped |= bounds[i] != edits.at(i);
        }
        left = right;
    }
    for (std::size_t i = 0; i < plan.durations.size(); ++i)
        if ((plan.durations[i] = bounds[i + 1] - bounds[i]) <= 0) fail(utf8("音符过短，无法容纳全部音素；请延长音符"));
    std::size_t at = 0;
    for (std::size_t g = 0; g < plan.wordDiv.size(); ++g)
    {
        const auto next = at + static_cast<std::size_t>(plan.wordDiv[g]);
        plan.wordDur[g] = bounds[next] - bounds[at];
        at = next;
    }
    juce::Array<juce::var> rows;
    plan.onsets.clear();
    for (const auto& n : notes) plan.onsets.push_back(n.start);
    std::vector<bool> seen(notes.size());
    for (std::size_t i = 0; i < plan.phones.size(); ++i)
    {
        const auto ni = plan.owners[i];
        const auto* note = ni >= 0 ? &notes[static_cast<std::size_t>(ni)] : nullptr;
        const auto start = plan.origin + static_cast<double>(bounds[i]) * dt;
        if (note != nullptr && !seen[static_cast<std::size_t>(ni)]) { seen[static_cast<std::size_t>(ni)] = true; plan.onsets[static_cast<std::size_t>(ni)] = start; }
        auto* o = new juce::DynamicObject();
        o->setProperty("id", note ? utf8(note->id) : juce::String()); o->setProperty("index", local[i]); o->setProperty("token", utf8(plan.phones[i]));
        o->setProperty("kind", isSilent(plan.phones[i]) ? "S" : bank.vowels.count(plan.phones[i]) ? "V" : "C");
        o->setProperty("start", start); o->setProperty("end", plan.origin + static_cast<double>(bounds[i + 1]) * dt);
        o->setProperty("predicted_start", plan.origin + static_cast<double>(base[i]) * dt); o->setProperty("edited", edits.count(i) != 0);
        o->setProperty("editable", note != nullptr && i > 0); o->setProperty("note_start", note ? note->start : 0.0);
        o->setProperty("context", ni >= 0 ? contexts[static_cast<std::size_t>(ni)] : juce::String());
        o->setProperty("tokens", ni >= 0 ? stringArray(tokens[static_cast<std::size_t>(ni)]) : juce::var(juce::Array<juce::var>()));
        o->setProperty("phrase", phrase);
        rows.add(juce::var(o));
    }
    return rows;
}

struct Loaded { std::unique_ptr<Bank> bank; std::unique_ptr<Resolver> resolver; std::string key; int loads = 0; };

juce::var process(const juce::var& request, Loaded& loaded, juce::AudioBuffer<float>* audio, double* rate)
{
    auto& bank = *loaded.bank;
    const auto operation = request["operation"].toString();
    if (operation == "inspect") return bank.inspect();
    if (!juce::StringArray { "pitch", "render", "timing", "phonemize", "parameters" }.contains(operation)) fail(utf8("未知 DiffSinger 操作"));
    const auto notes = readNotes(request);
    Selection selected;
    if (const auto* ids = request["retake_ids"].getArray())
    {
        selected.emplace();
        for (const auto& id : *ids) selected->insert(std8(id.toString()));
        if (selected->empty() || !std::all_of(selected->begin(), selected->end(), [&](const auto& id) { return std::any_of(notes.begin(), notes.end(), [&](const auto& n) { return n.id == id; }); }))
            fail(utf8("局部生成所选音符无效或已不存在"));
    }
    Selection scope = selected;
    if (operation == "render") { scope.emplace(); for (const auto& n : notes) if (n.audible) scope->insert(n.id); }
    // Scope before lyric conversion too: an unrelated misspelled lyric must not
    // block a valid local edit. Each selected phrase keeps its word context.
    juce::Array<juce::var> pronunciations;
    const auto dictionary = request["dictionary"].toString();
    std::vector<std::vector<Note>> phrases;
    if (!scope)
    {
        auto prepared = loaded.resolver->prepare(notes, dictionary, notes, pronunciations);
        if (operation != "phonemize") phrases = phrasesFor(std::move(prepared), {});
    }
    else for (const auto& context : phrasesFor(notes, scope, operation != "phonemize"))
        phrases.push_back(loaded.resolver->prepare(context, dictionary, notes, pronunciations));
    auto* result = new juce::DynamicObject();
    const juce::var response(result);
    if (operation == "phonemize")
    {
        juce::Array<juce::var> rows;
        for (const auto& r : pronunciations) if (!selected || selected->count(std8(r["id"].toString()))) rows.add(r);
        result->setProperty("ok", true);
        result->setProperty("pronunciations", rows);
        return response;
    }
    if (const auto inspected = bank.inspect(); !static_cast<bool>(inspected["ok"])) return inspected;
    const auto sampleRate = bank.sampleRate(), dt = bank.frameSeconds();
    const auto duration = static_cast<double>(request["duration"]);
    if (!std::isfinite(duration) || duration <= 0 || duration > 3600) fail(utf8("一次请求时长须在 0 到 3600 秒之间"));
    Floats mix(operation == "render" ? static_cast<std::size_t>(std::ceil(duration * sampleRate)) : 0);
    std::set<std::string> supported;
    std::vector<ExpressionSpec> specs;
    for (auto& [spec, reason] : bank.capabilities()) { if (reason.isEmpty()) supported.insert(spec.key); specs.push_back(spec); }

    juce::Array<juce::var> curveRows, parameterRows, phonemeRows, ignored;
    bool clamped = false;
    int generated = 0;
    for (std::size_t phrase = 0; phrase < phrases.size(); ++phrase)
    {
        const auto& group = phrases[phrase];
        bank.execution.check();
        const auto chosen = [&](const Note& n) { return !selected || selected->count(n.id) != 0; };
        if ((operation == "pitch" || operation == "parameters") && std::none_of(group.begin(), group.end(), chosen)) continue;
        if (operation == "render" && std::none_of(group.begin(), group.end(), [](const auto& n) { return n.audible; })) continue;
        auto plan = bank.plan(group);
        phonemeRows.addArray(applyTiming(bank, group, plan, static_cast<int>(phrase), ignored, clamped));
        Digest identity;
        for (const auto& n : group) identity.text(n.context).text(n.id).number(n.start).number(n.duration);
        plan.context = identity.finish();
        if (operation == "timing") continue;
        std::vector<double> times(plan.total);
        for (std::size_t i = 0; i < times.size(); ++i) times[i] = plan.origin + static_cast<double>(i) * dt;
        const auto frameTime = [&](std::size_t i) { return times[i]; };
        // Frames owned by a note: from its first phoneme to the next note's.
        const auto owned = [&](std::size_t note, const auto& visit)
        {
            const auto left = note ? plan.onsets[note] : -infinity, right = note + 1 < group.size() ? plan.onsets[note + 1] : infinity;
            for (std::size_t i = 0; i < times.size(); ++i) if (times[i] >= left && times[i] < right) visit(i);
        };
        Curves curves;
        for (const auto& spec : specs) curves[spec.key].assign(plan.total, static_cast<float>(spec.neutral));
        for (std::size_t ni = 0; ni < group.size(); ++ni) for (const auto& [name, points] : group[ni].expressions)
        {
            const auto spec = std::find_if(specs.begin(), specs.end(), [&, key = name](const auto& s) { return s.key == key; });
            if (spec == specs.end()) fail(utf8("音源不支持该 DiffSinger 参数/音色：") + utf8(name));
            if (points.empty()) continue;
            auto clipped = points;
            for (auto& p : clipped) p.second = std::clamp(p.second, spec->minimum, spec->maximum);
            if (!supported.count(name) && std::any_of(clipped.begin(), clipped.end(), [&](const auto& p) { return std::abs(p.second - spec->neutral) > 1e-5; }))
                fail(utf8("当前音源/声码器不支持 ") + utf8(name) + utf8("；请重置或关闭该曲线"));
            auto& target = curves[name];
            owned(ni, [&](std::size_t i) { target[i] = static_cast<float>(interpolate(times[i] - group[ni].start, clipped)); });
        }
        // NaN marks frames still using live prediction.
        const auto absolute = [&]
        {
            Curves out;
            for (std::size_t ni = 0; ni < group.size(); ++ni) for (const auto& [code, points] : group[ni].parameters)
            {
                if (varianceFor(code) == nullptr || !supported.count("DS:" + code))
                    fail(utf8("当前音源不支持实参 ") + utf8(code) + utf8("，请先清除该实参或恢复原音源"));
                if (points.empty()) fail(utf8(code) + utf8(" 实参包含无效标点"));
                const auto [low, high] = varianceLimits(code);
                auto clipped = points;
                for (auto& p : clipped) p.second = std::clamp(p.second, double(low), double(high));
                auto& target = out["DS:ABS:" + code];
                if (target.empty()) target.assign(plan.total, notANumber);
                owned(ni, [&](std::size_t i) { target[i] = static_cast<float>(interpolate(times[i] - group[ni].start, clipped)); });
            }
            return out;
        };
        const auto parameterRow = [&](std::size_t ni, const std::map<std::string, Floats>& values)
        {
            const auto& note = group[ni];
            const auto left = plan.onsets[ni] - note.start;
            const auto right = std::max(note.duration, ni + 1 < group.size() ? plan.onsets[ni + 1] - note.start : note.duration);
            // Keep the original frame knots; no decimation of reference data.
            std::set<double> samples { left, right };
            for (const auto t : times) if (const auto local = t - note.start; local > left && local < right) samples.insert(local);
            auto* row = new juce::DynamicObject();
            auto* rowCurves = new juce::DynamicObject();
            for (const auto& [code, raw] : values)
            {
                const auto [low, high] = varianceLimits(code);
                juce::Array<juce::var> points;
                for (const auto t : samples)
                    points.add(juce::Array<juce::var> { t, interpolate(note.start + t, plan.total, frameTime, [&, &raw = raw, low = low, high = high](std::size_t i) { return double(std::clamp(raw[i], low, high)); }) });
                rowCurves->setProperty(juce::Identifier(utf8(code)), points);
            }
            row->setProperty("id", utf8(note.id));
            row->setProperty("curves", juce::var(rowCurves));
            parameterRows.add(juce::var(row));
        };

        if (operation == "pitch")
        {
            Floats pitch;
            if (!selected) pitch = bank.pitch(plan, curves);
            else
            {
                auto existing = plan.pitch;
                Flags retake(plan.total);
                for (std::size_t ni = 0; ni < group.size(); ++ni)
                {
                    // Retake follows MIDI selection boundaries. Locked notes,
                    // gaps and padding retain the effective editor pitch.
                    const auto& note = group[ni];
                    const auto left = ni ? note.start : -infinity, right = ni + 1 < group.size() ? group[ni + 1].start : infinity;
                    for (std::size_t i = 0; i < times.size(); ++i)
                    {
                        if (!note.pitch.empty() && times[i] >= left && times[i] < right) existing[i] = static_cast<float>(interpolate(times[i] - note.start, note.pitch));
                        if (chosen(note) && times[i] >= note.start && times[i] < note.start + note.duration) retake[i] = 1;
                    }
                }
                if (std::none_of(retake.begin(), retake.end(), [](auto v) { return v != 0; })) fail(utf8("所选音符短于一个预测帧，请延长音符"));
                pitch = bank.pitch(plan, curves, &existing, &retake);
            }
            ++generated;
            for (const auto& note : group)
            {
                if (!chosen(note) || (!note.phones.empty() && isSilent(note.phones.front()))) continue;
                juce::Array<juce::var> points;
                const auto add = [&](double t)
                { points.add(juce::Array<juce::var> { t, interpolate(note.start + t, plan.total, frameTime, [&](std::size_t i) { return double(pitch[i]); }) }); };
                const auto steps = static_cast<int>(std::ceil(note.duration / .005));
                for (int i = 0; i < steps; ++i) add(i * .005);
                add(note.duration);
                auto* row = new juce::DynamicObject();
                row->setProperty("id", utf8(note.id));
                row->setProperty("points", points);
                curveRows.add(juce::var(row));
            }
            continue;
        }

        // User curves, including vibrato and shared PIT, are authoritative.
        auto pitch = plan.pitch;
        for (std::size_t ni = 0; ni < group.size(); ++ni) if (!group[ni].pitch.empty())
            owned(ni, [&](std::size_t i) { pitch[i] = static_cast<float>(interpolate(times[i] - group[ni].start, group[ni].pitch)); });
        if (operation == "parameters")
        {
            const auto conditioned = Bank::shifted(pitch, curves, bank.pitchControllable());
            std::map<std::string, Floats> predicted;
            if (!selected) predicted = bank.predictParameters(plan, conditioned, curves, nullptr, nullptr, true);
            else
            {
                const auto existing = absolute();
                Flags mask(plan.total);
                for (std::size_t ni = 0; ni < group.size(); ++ni) if (chosen(group[ni]))
                {
                    const auto right = ni + 1 < group.size() ? plan.onsets[ni + 1] : group[ni].start + group[ni].duration;
                    for (std::size_t i = 0; i < times.size(); ++i) if (times[i] >= plan.onsets[ni] && times[i] < right) mask[i] = 1;
                }
                if (std::none_of(mask.begin(), mask.end(), [](auto v) { return v != 0; })) fail(utf8("所选音符的发声范围短于一个预测帧，无法局部重算实参"));
                predicted = bank.predictParameters(plan, conditioned, curves, &existing, &mask);
            }
            if (predicted.empty()) fail(utf8("当前音源没有可预测的能量/气声/张力/实声参数；其他控制仍可使用 DF FLAG"));
            for (std::size_t ni = 0; ni < group.size(); ++ni) if (chosen(group[ni])) parameterRow(ni, predicted);
            ++generated;
            continue;
        }
        for (auto& [name, values] : absolute()) curves[name] = std::move(values);
        bank.parameterBases(plan, pitch, curves);
        const auto wave = bank.render(plan, pitch, curves);
        std::map<std::string, Floats> used;
        for (const auto& v : variances)
            if (const auto at = curves.find(std::string("DS:ABS:") + v.code); at != curves.end() && finite(at->second)) used[v.code] = at->second;
        if (!used.empty()) for (std::size_t ni = 0; ni < group.size(); ++ni) if (chosen(group[ni])) parameterRow(ni, used);
        const auto start = roundEven(plan.origin * sampleRate);
        for (std::size_t i = 0; i < wave.size(); ++i)
            if (const auto at = start + static_cast<std::int64_t>(i); at >= 0 && at < static_cast<std::int64_t>(mix.size())) mix[static_cast<std::size_t>(at)] += wave[i];
    }
    if (operation == "render")
    {
        if (audio != nullptr) { audio->setSize(1, static_cast<int>(mix.size())); audio->copyFrom(0, 0, mix.data(), static_cast<int>(mix.size())); }
        if (rate != nullptr) *rate = sampleRate;
    }
    const auto report = bank.execution.report();
    result->setProperty("ok", true); result->setProperty("curves", curveRows); result->setProperty("parameters", parameterRows);
    result->setProperty("parameter_retake", bank.parameterEvents); result->setProperty("phonemes", phonemeRows); result->setProperty("pronunciations", pronunciations);
    result->setProperty("generated_phrases", generated); result->setProperty("frame_seconds", dt); result->setProperty("ignored_timings", ignored);
    result->setProperty("timing_clamped", clamped); result->setProperty("sample_rate", static_cast<int>(sampleRate)); result->setProperty("inference", report);
    result->setProperty("backend", "DiffSinger ONNX (" + report["backend"].toString() + ")");
    return response;
}

std::string bankKey(const juce::var& request)
{
    const auto options = Options::read(request["inference"]);
    Digest digest;
    digest.text(std8(options.backend)).number(options.device).text(std8(request["voicebank"].toString())).text(std8(request["language"].toString()))
        .text(std8(request["speaker"].toString())).text(std8(request["vocoders"].toString()));
    for (const auto* field : { "voicebank", "vocoders" })
    {
        const auto path = request[field].toString();
        if (!juce::File::isAbsolutePath(path)) continue;
        auto files = juce::File(path).findChildFiles(juce::File::findFiles, true, "*.yaml;*.yml;*.json;*.txt;*.onnx;*.emb;*.data;*.bin");
        files.sort();
        for (const auto& file : files)
            digest.text(std8(file.getFullPathName())).number(static_cast<double>(file.getSize())).number(static_cast<double>(file.getLastModificationTime().toMilliseconds()));
    }
    return digest.finish();
}

// One inference thread. A cancelled caller returns at once; the abandoned job
// is terminated and drained before the next one starts.
class Engine
{
public:
    ~Engine() { stop(); }

    juce::var execute(const juce::var& request, const std::function<bool()>& cancelled, juce::AudioBuffer<float>* audio, double* rate)
    {
        const auto job = std::make_shared<Job>();
        job->request = request.clone();
        const auto poll = std::chrono::milliseconds(20);
        std::unique_lock lock(mutex);
        while (pending != nullptr || running != nullptr)
        {
            if (stopping || (cancelled && isCancelled(lock, cancelled))) return failureResult("DiffSinger cancelled");
            changed.wait_for(lock, poll);
        }
        if (stopping) return failureResult("DiffSinger cancelled");
        if (!thread.joinable()) thread = std::thread([this] { run(); });
        pending = job;
        changed.notify_all();
        const auto started = juce::Time::getMillisecondCounterHiRes();
        while (!job->finished)
        {
            const bool late = juce::Time::getMillisecondCounterHiRes() - started > 900'000.0;
            if (stopping || late || (cancelled && isCancelled(lock, cancelled)))
            {
                if (job->finished) break;
                job->cancel();
                if (pending == job) pending.reset();
                changed.notify_all();
                return failureResult(late ? "DiffSinger timed out after 15 minutes" : "DiffSinger cancelled");
            }
            changed.wait_for(lock, poll);
        }
        if (audio != nullptr) *audio = std::move(job->audio);
        if (rate != nullptr) *rate = job->rate;
        return job->result;
    }

    void stop()
    {
        {
            const std::lock_guard lock(mutex);
            stopping = true;
            if (running != nullptr) running->cancel();
            pending.reset();
            changed.notify_all();
        }
        if (thread.joinable()) thread.join();
    }

private:
    struct Job
    {
        juce::var request, result;
        juce::AudioBuffer<float> audio;
        double rate = 0;
        std::atomic<bool> cancelled { false };
        Ort::RunOptions options;
        bool finished = false;
        void cancel() { cancelled = true; try { options.SetTerminate(); } catch (...) {} }
    };

    // The callback belongs to the caller and may take its own locks.
    static bool isCancelled(std::unique_lock<std::mutex>& lock, const std::function<bool()>& cancelled)
    { lock.unlock(); const bool value = cancelled(); lock.lock(); return value; }

    void run()
    {
        juce::Thread::setCurrentThreadName("DiffSinger ONNX");
        const auto idle = std::chrono::milliseconds(static_cast<int>(1000 * std::max(1.0,
            juce::SystemStats::getEnvironmentVariable("HACHI_DS_IDLE_SECONDS", "120").getDoubleValue())));
        Loaded loaded;
        std::unique_lock lock(mutex);
        while (!stopping)
        {
            if (pending == nullptr)
            {
                if (changed.wait_for(lock, idle, [this] { return stopping || pending != nullptr; })) continue;
                if (loaded.bank != nullptr) { lock.unlock(); release(loaded); lock.lock(); }
                continue;
            }
            const auto job = running = std::exchange(pending, nullptr);
            lock.unlock();
            auto result = work(*job, loaded);
            lock.lock();
            job->result = std::move(result);
            job->finished = true;
            running.reset();
            changed.notify_all();
        }
        lock.unlock();
        release(loaded);
    }

    static void release(Loaded& loaded) { loaded.resolver.reset(); loaded.bank.reset(); loaded.key.clear(); }

    static juce::var work(Job& job, Loaded& loaded)
    {
        const auto started = juce::Time::getMillisecondCounterHiRes();
        try
        {
            const auto key = bankKey(job.request);
            const bool reused = loaded.bank != nullptr && loaded.key == key;
            if (!reused)
            {
                release(loaded);
                loaded.bank = std::make_unique<Bank>(job.request, &job.options, &job.cancelled);
                loaded.resolver = std::make_unique<Resolver>(*loaded.bank);
                loaded.key = key;
                ++loaded.loads;
            }
            auto& bank = *loaded.bank;
            bank.execution.run = &job.options;
            bank.execution.cancelled = &job.cancelled;
            bank.execution.options = Options::read(job.request["inference"]);
            bank.execution.sampling.clear();
            bank.parameterEvents.clear();
            auto result = process(job.request, loaded, &job.audio, &job.rate);
            bank.execution.run = nullptr;
            bank.execution.cancelled = nullptr;
            auto* info = new juce::DynamicObject();
            info->setProperty("native", true); info->setProperty("bank_reused", reused); info->setProperty("bank_loads", loaded.loads);
            info->setProperty("seconds", (juce::Time::getMillisecondCounterHiRes() - started) / 1000);
            info->setProperty("audio_cache_hits", static_cast<int>(bank.audioCache.hits)); info->setProperty("audio_cache_bytes", static_cast<juce::int64>(bank.audioCache.size));
            info->setProperty("plan_cache_hits", static_cast<int>(bank.planCache.hits));
            if (auto* object = result.getDynamicObject()) object->setProperty("runtime", juce::var(info));
            return result;
        }
        catch (const Cancelled&) { detach(loaded); return failureResult("DiffSinger cancelled"); }
        catch (const std::exception& error) { detach(loaded); return failureResult(describe(error)); }
        catch (...) { release(loaded); return failureResult("DiffSinger failed"); }
    }
    static void detach(Loaded& loaded)
    { if (loaded.bank != nullptr) { loaded.bank->execution.run = nullptr; loaded.bank->execution.cancelled = nullptr; } }

    std::mutex mutex;
    std::condition_variable changed;
    std::thread thread;
    std::shared_ptr<Job> pending, running;
    bool stopping = false;
};

Engine& engine()
{
    environment(); // outlives the engine and its sessions
    static Engine value;
    return value;
}
#endif
}

juce::var execute(const juce::var& request, const juce::File& pronunciationData, const std::function<bool()>& cancelled,
                  juce::AudioBuffer<float>* audio, double* sampleRate)
{
#if defined(HACHI_HAS_ONNX_ANALYSIS) && HACHI_HAS_ONNX_ANALYSIS
    dsLexicon::setDataFolder(pronunciationData);
    return engine().execute(request, cancelled, audio, sampleRate);
#else
    juce::ignoreUnused(request, pronunciationData, cancelled, audio, sampleRate);
    return failureResult("This build has no ONNX Runtime");
#endif
}

void shutdown()
{
#if defined(HACHI_HAS_ONNX_ANALYSIS) && HACHI_HAS_ONNX_ANALYSIS
    engine().stop();
#endif
}
}
