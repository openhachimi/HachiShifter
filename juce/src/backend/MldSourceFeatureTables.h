#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace hachi::backend
{
// Read-only access to 441 Hz source-feature tables produced offline by the
// Melodyne 3 reverse front end (tools/m3_detection_frontend.py). This module
// performs no analysis of its own: it only returns the rows that detector wrote.
//
// Rows are 441 Hz (2.2676 ms) and carry the detector's signed period confidence
// and activity mask, so a caller can refine a source pitch curve far below the
// 10 ms frame / 64 ms window that FCPE provides. Callers must not treat a
// positive period as voiced; `voiced()` requires confidence > 0 AND active.
struct MldSourceFeatureTable
{
    double sampleRate = 0.0;
    std::size_t rows = 0;
    std::vector<float> periods;     // samples, 0 where unvoiced
    std::vector<float> confidence;  // signed; > 0 means the detector heard a period
    std::vector<std::uint8_t> active;
    std::vector<double> rowSeconds; // absolute seconds inside the source file

    bool voiced(std::size_t row) const
    {
        return row < rows && active[row] != 0 && confidence[row] > 0.f && periods[row] > 0.f;
    }
    float hz(std::size_t row) const
    {
        return sampleRate > 0.0 && periods[row] > 0.f
            ? static_cast<float>(sampleRate / periods[row]) : 0.f;
    }
    float midi(std::size_t row) const
    {
        const auto f = hz(row);
        return f > 0.f ? static_cast<float>(69.0 + 12.0 * std::log2(f / 440.0)) : 0.f;
    }
};

class MldSourceFeatureTables
{
public:
    static MldSourceFeatureTables& instance()
    {
        static MldSourceFeatureTables tables;
        return tables;
    }

    // `directory` must contain index.json plus the <sha>.bin files.
    bool open(const juce::File& directory)
    {
        const juce::ScopedLock lock(mutex);
        directory_ = directory;
        index_.clear();
        cache_.clear();
        auto parsed = juce::JSON::parse(directory.getChildFile("index.json").loadFileAsString());
        // index.json is an ARRAY of {sha, bin, ...}. SHA-256 strings may start with
        // a digit, and juce::Identifier rejects those as object property names, so
        // an object keyed by SHA must not be used here.
        if (auto* array = parsed.getArray())
            for (const auto& entry : *array)
                if (auto* object = entry.getDynamicObject())
                {
                    const auto sha = object->getProperty("sha").toString();
                    const auto bin = object->getProperty("bin").toString();
                    if (sha.isNotEmpty() && bin.isNotEmpty())
                        index_[sha.toStdString()] = bin.toStdString();
                }
        return !index_.empty();
    }

    bool ready() const noexcept { return !index_.empty(); }
    std::size_t tableCount() const noexcept { return index_.size(); }

    // Returns nullptr when this source has no table. Blocks only while reading
    // and parsing one small file; safe from an export worker.
    std::shared_ptr<const MldSourceFeatureTable> find(const std::string& sha)
    {
        {
            const juce::ScopedLock lock(mutex);
            if (!index_.empty())
                if (const auto it = cache_.find(sha); it != cache_.end()) return it->second;
            if (index_.find(sha) == index_.end()) return {};
        }
        auto table = std::make_shared<MldSourceFeatureTable>();
        if (!load(sha, *table)) return {};
        const juce::ScopedLock lock(mutex);
        cache_[sha] = table;
        return table;
    }

private:
    bool load(const std::string& sha, MldSourceFeatureTable& out) const
    {
        const juce::ScopedLock lock(mutex);
        const auto it = index_.find(sha);
        if (it == index_.end()) return false;
        juce::MemoryBlock block;
        if (!directory_.getChildFile(juce::String(it->second)).loadFileAsData(block)) return false;
        const auto* raw = static_cast<const char*>(block.getData());
        const auto size = block.getSize();
        if (size < 24 || std::memcmp(raw, "MLD5SRC1", 8) != 0) return false;
        std::uint32_t rows = 0, ranges = 0;
        double rate = 0.0;
        std::memcpy(&rows, raw + 8, 4);
        std::memcpy(&ranges, raw + 12, 4);
        std::memcpy(&rate, raw + 16, 8);
        juce::ignoreUnused(ranges);
        const auto pad = (4 - rows % 4) % 4;
        const auto need = std::size_t(24) + std::size_t(rows) * (4 + 4 + 1) + pad
            + std::size_t(rows) * 8;
        if (rows == 0 || size < need) return false;
        out.sampleRate = rate;
        out.rows = rows;
        out.periods.resize(rows);
        out.confidence.resize(rows);
        out.active.resize(rows);
        out.rowSeconds.resize(rows);
        const auto* p = raw + 24;
        std::memcpy(out.periods.data(), p, std::size_t(rows) * 4);
        p += std::size_t(rows) * 4;
        std::memcpy(out.confidence.data(), p, std::size_t(rows) * 4);
        p += std::size_t(rows) * 4;
        std::memcpy(out.active.data(), p, rows);
        p += rows + pad;
        std::memcpy(out.rowSeconds.data(), p, std::size_t(rows) * 8);
        return true;
    }

    mutable juce::CriticalSection mutex;
    juce::File directory_;
    std::unordered_map<std::string, std::string> index_;
    std::unordered_map<std::string, std::shared_ptr<const MldSourceFeatureTable>> cache_;
};
} // namespace hachi::backend
