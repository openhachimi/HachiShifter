#include "DiffSingerLexicon.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <unordered_map>

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#pragma comment(lib, "normaliz.lib")
#endif

namespace hachi::backend::dsLexicon
{
namespace
{
std::mutex dataMutex;
juce::File dataFolder;

std::string readData(const char* name)
{
    const auto file = dataFolder.getChildFile(name);
    juce::MemoryBlock bytes;
    if (!file.loadFileAsData(bytes) || bytes.isEmpty())
        throw std::runtime_error((juce::String::fromUTF8("缺少 DiffSinger 读音资源：") + file.getFullPathName()).toStdString());
    return { static_cast<const char*>(bytes.getData()), bytes.getSize() };
}

// ---- pypinyin -------------------------------------------------------------

char32_t plainVowel(char32_t c)
{
    switch (c)
    {
        case U'ā': case U'á': case U'ǎ': case U'à': return U'a';
        case U'ē': case U'é': case U'ě': case U'è': return U'e';
        case U'ō': case U'ó': case U'ǒ': case U'ò': return U'o';
        case U'ī': case U'í': case U'ǐ': case U'ì': return U'i';
        case U'ū': case U'ú': case U'ǔ': case U'ù': return U'u';
        case U'ü': case U'ǖ': case U'ǘ': case U'ǚ': case U'ǜ': return U'v';
        case U'ń': case U'ň': case U'ǹ': return U'n';
        case 0x1E3F: return U'm';                    // m with acute
        case 0x1EBF: case 0x1EC1: return U'ê';       // e circumflex acute / grave
        default: return c;
    }
}

struct Pinyin
{
    std::unordered_map<char32_t, std::string> single;
    // Sorted by phrase; also answers "is this a prefix of any phrase".
    std::vector<std::pair<std::string, std::vector<std::string>>> phrases;

    const std::vector<std::string>* phrase(const std::string& text) const
    {
        const auto at = lower(text);
        return at != phrases.end() && at->first == text ? &at->second : nullptr;
    }
    bool prefix(const std::string& text) const
    {
        const auto at = lower(text);
        return at != phrases.end() && at->first.compare(0, text.size(), text) == 0;
    }
private:
    std::vector<std::pair<std::string, std::vector<std::string>>>::const_iterator lower(const std::string& text) const
    { return std::lower_bound(phrases.begin(), phrases.end(), text, [](const auto& item, const auto& key) { return item.first < key; }); }
};

std::string jsonString(const std::string& text, std::size_t& i)
{
    std::string out;
    for (++i; i < text.size() && text[i] != '"'; ++i)
    {
        if (text[i] != '\\') { out += text[i]; continue; }
        if (++i >= text.size()) break;
        if (text[i] == 'u' && i + 4 < text.size())
        {
            out += toUtf8(std::u32string(1, static_cast<char32_t>(std::stoul(text.substr(i + 1, 4), nullptr, 16))));
            i += 4;
        }
        else out += text[i];
    }
    return out;
}

const Pinyin& pinyinData()
{
    static const Pinyin data = []
    {
        Pinyin result;
        // Both files are flat maps of strings; a full JSON tree of 47k phrases
        // would cost far more than the text itself.
        const auto singles = readData("pypinyin/pinyin_dict.json");
        std::string key;
        bool haveKey = false;
        for (std::size_t i = 0; i < singles.size(); ++i)
            if (singles[i] == '"')
            {
                auto value = jsonString(singles, i);
                if (!haveKey) key = std::move(value);
                else result.single.emplace(static_cast<char32_t>(std::stoul(key)),
                                           plainPinyin(value.substr(0, value.find(','))));
                haveKey = !haveKey;
            }
        const auto phrases = readData("pypinyin/phrases_dict.json");
        int depth = 0;
        bool first = false;
        for (std::size_t i = 0; i < phrases.size(); ++i)
        {
            if (phrases[i] == '[') { ++depth; first = depth == 2; }
            else if (phrases[i] == ']') --depth;
            else if (phrases[i] == '"')
            {
                auto value = jsonString(phrases, i);
                if (depth == 0) result.phrases.push_back({ std::move(value), {} });
                else if (depth == 2 && first && !result.phrases.empty())
                {
                    result.phrases.back().second.push_back(plainPinyin(value));
                    first = false;
                }
            }
        }
        std::sort(result.phrases.begin(), result.phrases.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        return result;
    }();
    return data;
}

// ---- CMUdict --------------------------------------------------------------

struct English
{
    std::string text;
    std::unordered_map<std::string_view, std::string_view> words;
};

const English& englishData()
{
    static const auto data = []
    {
        auto result = std::make_unique<English>();
        result->text = readData("cmudict.dict");
        auto& text = result->text;
        for (std::size_t line = 0; line < text.size();)
        {
            auto end = text.find('\n', line);
            if (end == std::string::npos) end = text.size();
            const auto next = end + 1;
            if (const auto comment = text.find('#', line); comment < end) end = comment;
            while (line < end && std::isspace(static_cast<unsigned char>(text[line]))) ++line;
            auto split = line;
            while (split < end && !std::isspace(static_cast<unsigned char>(text[split])))
            {
                text[split] = static_cast<char>(std::tolower(static_cast<unsigned char>(text[split])));
                ++split;
            }
            auto word = std::string_view(text).substr(line, split - line);
            if (word.size() > 3 && word.back() == ')')
                if (const auto open = word.rfind('('); open != std::string_view::npos && open + 2 < word.size()
                    && std::all_of(word.begin() + static_cast<std::ptrdiff_t>(open) + 1, word.end() - 1, [](char c) { return c >= '0' && c <= '9'; }))
                    word = word.substr(0, open);
            const auto phones = std::string_view(text).substr(split, end - split);
            if (!word.empty() && phones.find_first_not_of(" \t\r") != std::string_view::npos) result->words.emplace(word, phones);
            line = next;
        }
        return result;
    }();
    return *data;
}

// ---- g2p-en ---------------------------------------------------------------
// Adapted from g2p-en 2.1.0, Kyubyong Park and Jongseok Kim. Apache-2.0; see
// pronunciation-data/LICENSE-g2p-en.txt. Ported to C++; predictor only.

struct Matrix
{
    std::vector<float> data;
    int rows = 0, columns = 1;
    const float* row(int index) const { return data.data() + static_cast<std::size_t>(index) * static_cast<std::size_t>(columns); }
};

struct Predictor
{
    std::map<std::string, Matrix> weights;
    const Matrix& at(const char* name) const { return weights.at(name); }
};

Matrix readNpy(juce::InputStream& stream, const juce::String& name)
{
    juce::MemoryBlock bytes;
    stream.readIntoMemoryBlock(bytes);
    const auto* raw = static_cast<const unsigned char*>(bytes.getData());
    const auto bad = [&] { return std::runtime_error(("Invalid G2P weights: " + name).toStdString()); };
    if (bytes.getSize() < 12 || std::memcmp(raw, "\x93NUMPY", 6) != 0) throw bad();
    const bool wide = raw[6] >= 2;
    const std::size_t length = wide ? static_cast<std::size_t>(juce::ByteOrder::littleEndianInt(raw + 8))
                                    : static_cast<std::size_t>(juce::ByteOrder::littleEndianShort(raw + 8));
    const std::size_t start = (wide ? 12u : 10u) + length;
    if (start > bytes.getSize()) throw bad();
    const std::string header(reinterpret_cast<const char*>(raw) + (wide ? 12 : 10), length);
    if (header.find("<f4") == std::string::npos || header.find("False") == std::string::npos) throw bad();
    Matrix result;
    const auto open = header.find('('), close = header.find(')');
    if (open == std::string::npos || close == std::string::npos) throw bad();
    juce::StringArray sizes;
    sizes.addTokens(juce::String(header.substr(open + 1, close - open - 1)), ",", {});
    sizes.trim();
    sizes.removeEmptyStrings();
    if (sizes.isEmpty() || sizes.size() > 2) throw bad();
    result.rows = sizes[0].getIntValue();
    result.columns = sizes.size() == 2 ? sizes[1].getIntValue() : 1;
    const auto count = static_cast<std::size_t>(result.rows) * static_cast<std::size_t>(result.columns);
    if (count == 0 || start + count * sizeof(float) > bytes.getSize()) throw bad();
    result.data.resize(count);
    std::memcpy(result.data.data(), raw + start, count * sizeof(float));
    return result;
}

const Predictor& predictor()
{
    static const Predictor data = []
    {
        Predictor result;
        const auto file = dataFolder.getChildFile("checkpoint20.npz");
        juce::ZipFile archive(file);
        for (const auto* name : { "enc_emb", "enc_w_ih", "enc_w_hh", "enc_b_ih", "enc_b_hh",
                                  "dec_emb", "dec_w_ih", "dec_w_hh", "dec_b_ih", "dec_b_hh", "fc_w", "fc_b" })
        {
            const auto index = archive.getIndexOfFileName(juce::String(name) + ".npy");
            std::unique_ptr<juce::InputStream> stream(index < 0 ? nullptr : archive.createStreamForEntry(index));
            if (stream == nullptr)
                throw std::runtime_error((juce::String::fromUTF8("缺少 DiffSinger 读音资源：") + file.getFullPathName()).toStdString());
            result.weights.emplace(name, readNpy(*stream, name));
        }
        return result;
    }();
    return data;
}

std::vector<float> multiply(const Matrix& w, const std::vector<float>& x, const Matrix& bias)
{
    std::vector<float> out(static_cast<std::size_t>(w.rows));
    for (int r = 0; r < w.rows; ++r)
    {
        float sum = 0;
        const auto* row = w.row(r);
        for (int c = 0; c < w.columns; ++c) sum += row[c] * x[static_cast<std::size_t>(c)];
        out[static_cast<std::size_t>(r)] = sum + bias.data[static_cast<std::size_t>(r)];
    }
    return out;
}

std::vector<float> gru(const std::vector<float>& x, const std::vector<float>& h,
                       const Matrix& wi, const Matrix& wh, const Matrix& bi, const Matrix& bh)
{
    const auto a = multiply(wi, x, bi), b = multiply(wh, h, bh);
    const auto n = h.size();
    std::vector<float> next(n);
    const auto sigmoid = [](float v) { return 1.0f / (1.0f + std::exp(-v)); };
    for (std::size_t i = 0; i < n; ++i)
    {
        const auto r = sigmoid(a[i] + b[i]), z = sigmoid(a[n + i] + b[n + i]);
        next[i] = (1.0f - z) * std::tanh(a[2 * n + i] + r * b[2 * n + i]) + z * h[i];
    }
    return next;
}

constexpr const char* phonemes[] {
    "<pad>", "<unk>", "<s>", "</s>", "AA0", "AA1", "AA2", "AE0", "AE1", "AE2", "AH0", "AH1", "AH2", "AO0", "AO1", "AO2",
    "AW0", "AW1", "AW2", "AY0", "AY1", "AY2", "B", "CH", "D", "DH", "EH0", "EH1", "EH2", "ER0", "ER1", "ER2", "EY0", "EY1",
    "EY2", "F", "G", "HH", "IH0", "IH1", "IH2", "IY0", "IY1", "IY2", "JH", "K", "L", "M", "N", "NG", "OW0", "OW1", "OW2",
    "OY0", "OY1", "OY2", "P", "R", "S", "SH", "T", "TH", "UH0", "UH1", "UH2", "UW", "UW0", "UW1", "UW2", "V", "W", "Y", "Z", "ZH" };
}

void setDataFolder(const juce::File& folder)
{
    const std::lock_guard guard(dataMutex);
    dataFolder = folder;
}

std::u32string toUtf32(const std::string& text)
{
    std::u32string out;
    const juce::CharPointer_UTF8 start(text.c_str());
    for (auto at = start; !at.isEmpty();) out += static_cast<char32_t>(at.getAndAdvance());
    return out;
}

std::string toUtf8(const std::u32string& text)
{
    std::string out;
    for (const auto c : text) out += juce::String::charToString(static_cast<juce::juce_wchar>(c)).toStdString();
    return out;
}

std::string normaliseNfkc(const std::string& text)
{
#if JUCE_WINDOWS
    const auto source = juce::String::fromUTF8(text.c_str());
    const auto* wide = source.toWideCharPointer();
    auto size = NormalizeString(NormalizationKC, wide, -1, nullptr, 0);
    for (int attempt = 0; attempt < 8 && size > 0; ++attempt)
    {
        std::vector<wchar_t> buffer(static_cast<std::size_t>(size));
        const auto written = NormalizeString(NormalizationKC, wide, -1, buffer.data(), size);
        if (written > 0) return juce::String(buffer.data()).toStdString();
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) break;
        size = -written;
    }
    return text;
#else
    // Lyrics only need the full-width ASCII part of NFKC here.
    auto wide = toUtf32(text);
    for (auto& c : wide)
        if (c >= 0xFF01 && c <= 0xFF5E) c -= 0xFEE0;
        else if (c == 0x3000) c = U' ';
    return toUtf8(wide);
#endif
}

bool isHan(const std::string& text)
{
    const auto wide = toUtf32(text);
    return !wide.empty() && std::all_of(wide.begin(), wide.end(), [](char32_t c) { return c >= 0x3400 && c <= 0x9FFF; });
}

std::string plainPinyin(const std::string& text)
{
    std::u32string out;
    for (const auto c : toUtf32(text))
    {
        // m and e-circumflex carry their tones as combining marks.
        if (!out.empty() && ((out.back() == U'm' && (c == 0x0304 || c == 0x0300))
                             || (out.back() == U'ê' && (c == 0x0304 || c == 0x030C)))) continue;
        if (c >= U'0' && c <= U'9') continue;
        out += plainVowel(c);
    }
    return toUtf8(out);
}

std::vector<std::string> pinyin(const std::string& han)
{
    const std::lock_guard guard(dataMutex);
    const auto& data = pinyinData();
    std::vector<std::string> characters;
    for (const auto c : toUtf32(han)) characters.push_back(toUtf8(std::u32string(1, c)));
    std::vector<std::string> out;
    const auto single = [&](std::size_t index)
    {
        const auto found = data.single.find(toUtf32(characters[index]).front());
        out.push_back(found == data.single.end() ? characters[index] : found->second);
    };
    for (std::size_t at = 0; at < characters.size();)
    {
        std::string word;
        std::size_t valid = 0, end = at;
        const std::vector<std::string>* reading = nullptr;
        for (; end < characters.size(); ++end)
        {
            word += characters[end];
            if (!data.prefix(word)) break;
            if (const auto* found = data.phrase(word)) { reading = found; valid = end + 1; }
        }
        if (reading != nullptr) { out.insert(out.end(), reading->begin(), reading->end()); at = valid; }
        // pypinyin reads an unfinished phrase at the end one character at a time.
        else if (end == characters.size()) for (; at < end; ++at) single(at);
        else single(at++);
    }
    return out;
}

std::optional<std::vector<std::string>> englishWord(const std::string& word)
{
    const std::lock_guard guard(dataMutex);
    const auto& data = englishData();
    const auto found = data.words.find(word);
    if (found == data.words.end()) return {};
    juce::StringArray parts;
    parts.addTokens(juce::String(std::string(found->second)), " \t\r", {});
    parts.removeEmptyStrings();
    std::vector<std::string> out;
    for (const auto& part : parts) out.push_back(part.toStdString());
    return out;
}

std::vector<std::string> predictEnglish(const std::string& word)
{
    const std::lock_guard guard(dataMutex);
    const auto& model = predictor();
    const auto embedding = [](const Matrix& table, int index)
    { return std::vector<float>(table.row(index), table.row(index) + table.columns); };
    std::vector<float> h(static_cast<std::size_t>(model.at("enc_w_hh").columns));
    std::vector<int> input;
    for (const auto c : word) input.push_back(c >= 'a' && c <= 'z' ? 3 + (c - 'a') : 1);
    input.push_back(2);
    for (const auto index : input)
        h = gru(embedding(model.at("enc_emb"), index), h, model.at("enc_w_ih"), model.at("enc_w_hh"), model.at("enc_b_ih"), model.at("enc_b_hh"));
    std::vector<std::string> out;
    int previous = 2;
    for (int i = 0; i < 20; ++i)
    {
        h = gru(embedding(model.at("dec_emb"), previous), h, model.at("dec_w_ih"), model.at("dec_w_hh"), model.at("dec_b_ih"), model.at("dec_b_hh"));
        const auto logits = multiply(model.at("fc_w"), h, model.at("fc_b"));
        previous = static_cast<int>(std::max_element(logits.begin(), logits.end()) - logits.begin());
        if (previous == 3) break;
        out.push_back(previous < static_cast<int>(std::size(phonemes)) ? phonemes[previous] : "<unk>");
    }
    return out;
}
}
