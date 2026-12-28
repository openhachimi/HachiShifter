#pragma once
#include "backend/AudioFileReader.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "SourceWaveformPreview.h"
#include <deque>
#include <map>
#include <memory>
#include <vector>
#include <functional>

namespace hachi
{
// Lazy, bounded source-waveform cache for the material picker.
//
// The picker lists up to 128 rows at a time out of tens of thousands of
// candidates. Reading every recording up front would destroy the listing
// latency, so a thumbnail is created only when a row is actually painted, and
// the set of open recordings is capped: painting a page cannot open the whole
// page, let alone the whole library. JUCE builds peak blocks on its own thread;
// the message thread only ever asks for the cheap approximate min/max.
class CandidateWaveformCache final : private juce::ChangeListener
{
public:
    CandidateWaveformCache() : thumbnailCache(maximumOpenRecordings)
    {
        formats.registerBasicFormats();
    }
    ~CandidateWaveformCache() override
    {
        for (auto& entry : open) entry.second->removeChangeListener(this);
    }
    void setOnChanged(std::function<void()> callback) { onChanged=std::move(callback); }

    // Draws the requested source window into `bounds`. A recording that is not
    // open yet is opened here (bounded by the LRU cap) and starts loading; the
    // row simply shows no ink until JUCE has its peaks, which is a normal
    // intermediate state rather than an error.
    void draw(juce::Graphics& g, const juce::File& file, double fromSeconds,
              double toSeconds, juce::Rectangle<float> bounds, juce::Colour ink)
    {
        if (!file.existsAsFile() || bounds.getWidth() < 2.0f || bounds.getHeight() < 3.0f)
            return;
        auto* thumbnail = openFor(file);
        if (thumbnail == nullptr || thumbnail->getTotalLength() <= 0.0) return;
        const auto length = thumbnail->getTotalLength();
        const auto begin = juce::jlimit(0.0, length, fromSeconds);
        const auto end = juce::jlimit(begin, length, toSeconds);
        if (end - begin <= 1.0e-9) return;
        const auto peak=[&](double a,double b)
        {
            float low=0,high=0;thumbnail->getApproximateMinMax(begin+a,begin+b,0,low,high);
            const auto amplitude=std::max(std::abs(low),std::abs(high));
            return amplitude<=1.f/128.f?0.f:amplitude;
        };
        drawNativePeakShape(g,end-begin,peak,bounds,.94f,false,NativeWaveformTint::warm,ink);
    }

    // Test seams: how many recordings this picker ever opened, and whether the
    // cap held while painting a full page.
    [[nodiscard]] int openedRecordings() const { return static_cast<int>(opened); }
    [[nodiscard]] int currentlyOpenRecordings() const { return static_cast<int>(open.size()); }
    static constexpr std::size_t maximumOpenRecordings = 8;

private:
    juce::AudioThumbnail* openFor(const juce::File& file)
    {
        const auto key = file.getFullPathName().toStdString();
        if (const auto found = open.find(key); found != open.end())
        {
            touch(key);
            return found->second.get();
        }
        // Evict before inserting so the cap is a hard bound, not a soft target.
        while (open.size() >= maximumOpenRecordings && !recent.empty())
        {
            const auto oldest = recent.front();
            recent.pop_front();
            if (const auto stale = open.find(oldest); stale != open.end())
            {
                stale->second->removeChangeListener(this);
                open.erase(stale);
            }
        }
        auto thumbnail = std::make_unique<juce::AudioThumbnail>(256, formats, thumbnailCache);
        thumbnail->addChangeListener(this);
        backend::setSourceThumbnail(*thumbnail, formats, file);
        ++opened;
        auto* result = thumbnail.get();
        open.emplace(key, std::move(thumbnail));
        recent.push_back(key);
        return result;
    }
    void touch(const std::string& key)
    {
        const auto found = std::find(recent.begin(), recent.end(), key);
        if (found != recent.end()) recent.erase(found);
        recent.push_back(key);
    }
    void changeListenerCallback(juce::ChangeBroadcaster*) override
    {
        // AudioThumbnail finishes peak decoding asynchronously. Repaint the
        // actual picker when it does; otherwise a row appears to have no
        // waveform until the user clicks/selects it and causes an incidental repaint.
        if(onChanged)onChanged();
    }

    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache thumbnailCache;
    std::map<std::string, std::unique_ptr<juce::AudioThumbnail>> open;
    std::deque<std::string> recent;
    std::function<void()> onChanged;
    int opened = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CandidateWaveformCache)
};
}
