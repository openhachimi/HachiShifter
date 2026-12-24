#pragma once

#include "m3_note_render_engine.h"

#include <array>
#include <functional>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

namespace mld {

inline constexpr int case5_default_rate = 44100;

// Control arrays use the source analysis grid. Boundaries use project seconds.
struct PeriodicControls {
    double origin, scale, start, end, fade_in, fade_out, multiplier, offset, analysis_hz;
    std::vector<double> time_map, boundaries, formant_factors;
    std::vector<float> gains, frequencies, source_periods, alternate_periods;
    std::optional<std::size_t> source_window_frames;
    int source_rate = case5_default_rate;
    float pitch_ratio = 1.0f;
    float formant_scale = 1.0f;
};

using Case5Controls = PeriodicControls;

struct Case5ExportRange {
    static constexpr std::size_t default_block_frames = 1024;
    double origin;
    std::size_t frames;
    int sample_rate = case5_default_rate;
    double playback_speed = 1.0;
    std::size_t block_frames = default_block_frames;
};

struct Case6Transport {
    double origin;
    std::size_t frames;
    int sample_rate;
    double speed;
    std::size_t block_frames;
};

struct TransportBlock {
    double time, project_duration;
    std::size_t frames;
    bool reset = false;
};

using ControlHop = std::function<void(std::size_t)>;

namespace periodic_detail {

constexpr int window_size = 16384;
constexpr int control_hop = 100;
// The processor stores the reciprocal at +224 in float32 (sub_507EF0).
constexpr double ramp_rate = 1.0f / control_hop;

inline const std::array<float, window_size + 1>& periodic_window() {
    static const auto window = [] {
        std::array<float, window_size + 1> values{};
        for (int i = 0; i <= window_size; ++i)
            values[i] = static_cast<float>(0.5 * (std::cos(-kPi + i * (2 * kPi) / window_size) + 1));
        return values;
    }();
    return window;
}

struct GrainControls {
    double position;
    float pitch, source_period, formant_period, width, gain;
};

struct SegmentBlockEntry {
    double time;
    std::size_t padding;
    int direction;
};

inline std::optional<SegmentBlockEntry> segment_block_entry(const PeriodicControls& c, const TransportBlock& block,
                                                             double tick, bool initialized) {
    const int direction = block.project_duration > 1e-7 ? 1 : block.project_duration < -1e-7 ? -1 : 0;
    if (initialized) return SegmentBlockEntry{block.time, 0, direction};
    const double end = block.time + block.project_duration;
    const bool intersects = direction < 0 ? block.time > c.start && end < c.end
                                          : end > c.start && block.time < c.end;
    if (!intersects) return std::nullopt;
    const double time = direction < 0 ? std::min(c.end, block.time)
        : direction > 0 ? std::max(c.start, block.time) : block.time;
    const double padding = time == block.time ? 0 : (time - block.time) / tick;
    if (padding >= block.frames) return std::nullopt;
    return SegmentBlockEntry{time, static_cast<std::size_t>(std::max(0.0, padding)), direction};
}

inline GrainControls grain_controls_at_index(const PeriodicControls& c, int count,
                                             double index, std::size_t event, std::size_t frames) {
    index = std::max(0.0, index);
    if (index >= count) index = count - 1;
    const int row = static_cast<int>(index);
    const double mapped = c.time_map[row] + (index - row) * (c.time_map[row + 1] - c.time_map[row]);
    index = std::min(std::nextafter(static_cast<double>(count), 0.0), mapped * count);
    const int base = static_cast<int>(index);
    // The row is selected before the full index is stored in float32.
    const double fraction = static_cast<float>(index) - base;
    const auto table = [&](const std::vector<float>& values) {
        return static_cast<float>(values[base] + fraction * (double(values[base + 1]) - values[base]));
    };

    const float source = static_cast<float>(table(c.source_periods) * c.multiplier);
    const float frequency = table(c.frequencies) * c.pitch_ratio;
    const float pitch_period = static_cast<float>(double(c.source_rate) / frequency);
    const float pitch = std::max(2.0f, std::clamp(static_cast<float>(pitch_period * c.multiplier),
                                                source / 16, source * 16));
    const float alternate = static_cast<float>(table(c.alternate_periods) * c.formant_factors[event]);
    const float formant = std::clamp(static_cast<float>(alternate * c.multiplier), source / 16, source * 16);
    const double ratio = std::min(1.0, double(formant) / pitch);
    const double exponent = std::min(1.0f, static_cast<float>(1 / ratio - 1));
    const float width = static_cast<float>(std::max(2.0, pitch * std::pow(ratio, exponent)));
    return {mapped * frames + c.offset, pitch, source, formant, width, table(c.gains)};
}

inline GrainControls grain_controls(const PeriodicControls& c, int count,
                                    double time, std::size_t event, std::size_t frames) {
    return grain_controls_at_index(c, count, (time - c.origin) * c.scale * c.analysis_hz, event, frames);
}

inline float segment_fade(const PeriodicControls& c, double time) {
    const auto fade_ratio = [](float numerator, float denominator) {
        return denominator > 0 ? std::max(0.0f, numerator / denominator) : 0.0f;
    };
    if (time > c.fade_out)
        return fade_ratio(static_cast<float>(c.end - time), static_cast<float>(c.end - c.fade_out));
    if (time < c.fade_in)
        return fade_ratio(static_cast<float>(time - c.start), static_cast<float>(c.fade_in - c.start));
    return 1;
}

inline double pcm_at(const std::vector<float>& pcm, std::ptrdiff_t n) {
    return n >= 0 && static_cast<std::size_t>(n) < pcm.size() ? pcm[n] : 0;
}

// Both periodic paths call the same native readers, sub_5060A0 and sub_5062F0.
inline float read_case6_pcm(const std::vector<float>& pcm, double position, bool cubic,
                            std::ptrdiff_t origin = 0, const std::vector<float>* fold_with = nullptr,
                            bool clamp_cubic = false) {
    if (position <= -3.0 - origin || position >= pcm.size() + 1.0 - origin) return 0;
    const auto row = static_cast<std::ptrdiff_t>(position);
    const double t = static_cast<float>(position - row);
    const auto sample = row + origin;
    const auto at = [&](std::ptrdiff_t index) {
        const double left = pcm_at(pcm, index);
        return fold_with ? double(static_cast<float>(left + pcm_at(*fold_with, index))) : left;
    };
    const double b = at(sample), c = at(sample + 1);
    const double channel_gain = fold_with ? 0.5 : 1;
    if (!cubic) return row >= 0 ? static_cast<float>((b + t * (c - b)) * channel_gain) : 0.0f;
    const double a = at(sample - 1), d = at(sample + 2);
    // Keep the double constants loaded by the original x87 reader.
    constexpr double one_sixth = 0.1666666666666666;
    constexpr double one_third = 0.3333333333333333;
    const double square = static_cast<float>(t * t);
    const double left = static_cast<float>(a * square);
    // The four-tap reader stores both stages of this coefficient in float32.
    const double right_sum = static_cast<float>(3 * b + d);
    const double right = static_cast<float>(right_sum * one_sixth);
    const float value = static_cast<float>(b + left * 0.5 + (c - left * one_sixth - right - a * one_third) * t
                                          + (right - c * 0.5) * (t * square) + (c * 0.5 - b) * square);
    const float mixed = static_cast<float>(value * channel_gain);
    return clamp_cubic ? std::clamp(mixed, -1.0f, 1.0f) : mixed;
}

inline float case6_lobe(const std::vector<float>& pcm, const std::array<float, window_size + 1>& window,
                        float distance, double position, float source_phase, float source_period,
                        float inverse_formant, float window_scale, bool cubic, float value,
                        const std::vector<float>* fold_with = nullptr, bool clamp_cubic = false) {
    const int index = static_cast<int>(window_size / 2.0 + double(distance) * window_scale);
    const double coefficient = window[std::clamp(index, 0, window_size)];
    const double relative = static_cast<float>(double(distance) * inverse_formant - source_phase);
    const double phase = static_cast<float>(relative - std::floor(relative));
    const double sample_position = position + phase * source_period;
    const double current = read_case6_pcm(pcm, sample_position, cubic, 0, fold_with, clamp_cubic);
    const double previous = read_case6_pcm(pcm, sample_position - source_period, cubic, 0, fold_with, clamp_cubic);
    return static_cast<float>(value + coefficient * (current + phase * (previous - current)));
}

inline void check_controls(const std::vector<float>& pcm, const PeriodicControls& c) {
    const auto cells = c.time_map.size();
    const auto finite_positive = [](double x) { return std::isfinite(x) && x > 0; };
    const auto valid_track = [cells](const auto& track, const auto& predicate) {
        return track.size() == cells && std::all_of(track.begin(), track.end(), predicate);
    };
    if (pcm.empty() || c.source_rate <= 0 || cells < 2 || cells > 2000001 || c.boundaries.empty()
        || c.boundaries.size() != c.formant_factors.size()
        || !std::is_sorted(c.boundaries.begin(), c.boundaries.end())
        || !std::all_of(c.boundaries.begin(), c.boundaries.end(), [](double x) { return std::isfinite(x); })
        || !std::all_of(c.formant_factors.begin(), c.formant_factors.end(), finite_positive)
        || !valid_track(c.time_map, [](double x) { return x >= 0 && x <= 1; })
        || !valid_track(c.source_periods, [&](float x) {
            return x >= 2 && x * c.multiplier <= std::numeric_limits<float>::max() / 32.0;
        })
        || !valid_track(c.alternate_periods, finite_positive)
        || !finite_positive(c.pitch_ratio) || !valid_track(c.frequencies, [&](float value) {
            return finite_positive(value) && finite_positive(value * c.pitch_ratio);
        })
        || !valid_track(c.gains, [](float x) { return std::isfinite(x); })
        || !finite_positive(c.scale) || !finite_positive(c.analysis_hz)
        || !std::isfinite(c.multiplier) || c.multiplier < 1
        || !std::isfinite(c.start) || !std::isfinite(c.end) || c.start >= c.end
        || !std::isfinite(c.origin) || !std::isfinite(c.fade_in) || !std::isfinite(c.fade_out)
        || !std::isfinite(c.offset) || std::abs(c.offset) > static_cast<double>(pcm.size())
        || (c.source_window_frames && (c.offset < 0 || *c.source_window_frames == 0
            || c.offset + *c.source_window_frames > double(pcm.size())))) {
        throw std::invalid_argument("invalid mono periodic playback controls");
    }
}

} // namespace periodic_detail

class Case5Playback {
public:
    Case5Playback(const std::vector<float>& pcm, const Case5Controls& controls, bool cubic, int output_rate,
                  const std::vector<float>* right = nullptr, int channels = 1, bool clamp_cubic = false)
        : pcm_(pcm), c_(controls), cubic_(cubic), output_rate_(output_rate), right_(right),
          channels_(channels), clamp_cubic_(clamp_cubic),
          source_step_(double(c_.source_rate) / output_rate), inverse_source_step_(1.0 / source_step_),
          cells_(static_cast<int>(c_.time_map.size()) - 1),
          span_(c_.source_window_frames.value_or(pcm.size())) {
        periodic_detail::check_controls(pcm_, c_);
        if (output_rate_ <= 0 || (channels_ != 1 && channels_ != 2) || (right_ && right_->size() != pcm_.size()))
            throw std::invalid_argument("invalid case 5 output geometry");
    }

    void set_interpolation(bool cubic) { cubic_ = cubic; }

    void restart(double clock, double frame_seconds) {
        using namespace periodic_detail;
        const auto previous = std::lower_bound(c_.boundaries.begin(), c_.boundaries.end(), clock);
        event_ = previous == c_.boundaries.begin() ? 0 : previous - c_.boundaries.begin() - 1;
        boundary_ = event_ + 1 < c_.boundaries.size() ? c_.boundaries[event_ + 1] : c_.end;

        const double elapsed = (clock - c_.origin) * c_.scale;
        const float initial_pitch = grain_controls_at_index(c_, cells_, elapsed * c_.analysis_hz, event_, span_).pitch;
        // sub_50BA50 adds the first grain's lookahead to the segment-relative clock.
        const double lookahead = double(initial_pitch) * (frame_seconds * c_.scale) * inverse_source_step_;
        // The first grain starts from the gain table. Updates apply the envelope.
        params_ = grain_controls_at_index(c_, cells_, (elapsed + lookahead) * c_.analysis_hz, event_, span_);
        center_ = params_.position;
        next_ = params_.pitch;
        trigger_ = next_ - params_.width;
        speed_ = static_cast<float>(double(params_.source_period) / params_.formant_period);
        read_start_ = center_ - double(params_.width) * speed_;
        window_step_ = static_cast<float>(source_step_ * ((window_size / 2.0) / params_.width));
        gain_ = params_.gain;
        gain_step_ = 0.0f;
        source_tick_ = 0;
        grains_ = {};
        slot_ = remain_ = 0;
        initialized_ = true;
    }

    bool render_sample(float* output, double time, double playback_speed, double hop_seconds) {
        using namespace periodic_detail;
        if (remain_ == 0 || time >= boundary_ || source_tick_ >= trigger_) {
            // A scheduled fade may keep emitting samples past the segment end.
            if (time < c_.start || time > c_.end) {
                initialized_ = false;
                return false;
            }
            if (event_ + 1 < c_.boundaries.size() && time >= boundary_) {
                ++event_;
                boundary_ = event_ + 1 < c_.boundaries.size() ? c_.boundaries[event_ + 1] : c_.end;
            }
            if (source_tick_ >= trigger_) {
                // sub_50BA50 multiplies by the saved reciprocal before storing the delay in float32.
                const float late = static_cast<float>((source_tick_ - trigger_) * inverse_source_step_);
                const double read_step = speed_ * source_step_;
                slot_ = (slot_ + 1) % static_cast<int>(grains_.size());
                grains_[slot_] = {read_start_ + double(late) * read_step, read_step, late * window_step_,
                                  window_step_, true};
                params_ = at(time + double(params_.pitch) / c_.source_rate * playback_speed);
                const double half_period = 0.5 * params_.source_period;
                while (center_ < params_.position - half_period) center_ += params_.source_period;
                while (center_ > params_.position + half_period) center_ -= params_.source_period;
                if (params_.formant_period >= params_.pitch)
                    params_.width = std::min(params_.formant_period, 2 * params_.pitch);
                speed_ = static_cast<float>(double(params_.source_period) / params_.formant_period);
                read_start_ = center_ - double(params_.width) * speed_;
                window_step_ = static_cast<float>(source_step_ * ((window_size / 2.0) / params_.width));
                next_ += params_.pitch;
                trigger_ = next_ - params_.width;
            }
            const double control_time = time + hop_seconds;
            const float fade = segment_fade(c_, control_time);
            const float target = at(control_time).gain * fade;
            gain_step_ = static_cast<float>((double(target) - gain_) * ramp_rate);
            remain_ = control_hop;
            if (fade < 0.1) {
                trigger_ = std::max(trigger_, source_tick_ + control_hop * source_step_);
                boundary_ = std::max(boundary_, time + hop_seconds);
            }
        }

        const auto& window = periodic_window();
        float left = 0, right = 0;
        for (auto& grain : grains_) {
            if (!grain.active) continue;
            const int coefficient = static_cast<int>(std::clamp(grain.window, 0.0f, float(window_size)));
            left = static_cast<float>(left + double(window[coefficient]) * read_case6_pcm(
                pcm_, grain.position, cubic_, 0, channels_ == 1 ? right_ : nullptr, clamp_cubic_));
            if (channels_ == 2 && right_) {
                right = static_cast<float>(right + double(window[coefficient]) * read_case6_pcm(
                    *right_, grain.position, cubic_, 0, nullptr, clamp_cubic_));
            }
            grain.active = coefficient != window_size;
            grain.position += grain.speed;
            grain.window += grain.step;
        }
        output[0] = static_cast<float>(double(output[0]) + double(gain_) * left);
        if (channels_ == 2) {
            output[1] = static_cast<float>(double(output[1]) + double(gain_) * (right_ ? right : left));
        }
        gain_ += gain_step_;
        --remain_;
        source_tick_ += source_step_;
        return true;
    }

    std::pair<std::size_t, std::size_t> render_block(std::vector<float>& audio, std::size_t first,
                                                     const TransportBlock& block) {
        const auto capacity = audio.size() / channels_;
        if (block.frames == 0 || first > capacity || block.frames > capacity - first
            || !std::isfinite(block.time) || !std::isfinite(block.time + block.project_duration)
            || block.project_duration <= 0)
            throw std::invalid_argument("invalid case 5 transport block");
        const double tick = block.project_duration / block.frames;
        if (tick <= 0) throw std::invalid_argument("invalid case 5 sample clock");
        const double speed = tick * output_rate_;
        const double hop_seconds = double(periodic_detail::control_hop) * speed / output_rate_;
        std::fill_n(audio.begin() + first * channels_, block.frames * channels_, 0.0f);
        if (block.reset) initialized_ = false;
        const auto entry = periodic_detail::segment_block_entry(c_, block, tick, initialized_);
        if (!entry) return {0, 0};
        if (!initialized_) restart(entry->time, tick);
        double time = entry->time;
        const auto start = first + entry->padding;
        auto i = start;
        for (; i < first + block.frames; ++i) {
            if (!render_sample(audio.data() + i * channels_, time, speed, hop_seconds)) break;
            time += tick;
        }
        return {entry->padding, i - start};
    }

private:
    periodic_detail::GrainControls at(double time) const {
        return periodic_detail::grain_controls(c_, cells_, time, event_, span_);
    }

    struct Grain {
        double position = 0, speed = 0;
        float window = 0, step = 0;
        bool active = false;
    };

    const std::vector<float>& pcm_;
    const Case5Controls& c_;
    bool cubic_;
    int output_rate_;
    const std::vector<float>* right_;
    int channels_;
    bool clamp_cubic_;
    double source_step_;
    double inverse_source_step_;
    int cells_;
    std::size_t span_;
    bool initialized_ = false;
    std::array<Grain, 4> grains_{};
    periodic_detail::GrainControls params_{};
    std::size_t event_ = 0;
    double boundary_ = 0, center_ = 0, next_ = 0, trigger_ = 0, read_start_ = 0, source_tick_ = 0;
    float speed_ = 0, window_step_ = 0, gain_ = 0, gain_step_ = 0;
    int slot_ = 0, remain_ = 0;
};

// Common-speed mono periodic synthesis from prepared analysis and note edits.
inline std::vector<float> render_case5(const std::vector<float>& pcm, const Case5Controls& c,
                                      bool cubic, bool reference_track,
                                      std::optional<Case5ExportRange> range = std::nullopt,
                                      std::vector<float> output = {}) {
    using namespace periodic_detail;
    if (range && (reference_track || !std::isfinite(range->origin) || range->frames == 0 || range->sample_rate <= 0
                  || !std::isfinite(range->playback_speed) || range->playback_speed / range->sample_rate <= 0
                  || range->block_frames == 0))
        throw std::invalid_argument("invalid case 5 export range or playback clock");
    const double origin = range ? range->origin : 0;
    const int output_rate = range ? range->sample_rate : c.source_rate;
    Case5Playback playback(pcm, c, cubic, output_rate);
    const double playback_speed = range ? range->playback_speed : 1;
    const auto block_frames = range ? range->block_frames : Case5ExportRange::default_block_frames;
    const double clock = reference_track ? c.start : std::max(origin, c.start);
    const auto frames = range ? range->frames : pcm.size();
    const double frame_seconds = playback_speed / output_rate;
    const double block_seconds = double(block_frames) * playback_speed / output_rate;
    double block_origin = origin;
    std::size_t block_frame = 0;
    if (range) {
        while (block_frame < frames && block_origin + block_seconds <= clock) {
            block_origin += block_seconds;
            block_frame += block_frames;
        }
    }
    // The processor truncates the clip start relative to the current output block.
    const double first_frame = reference_track ? 0 : range
        ? block_frame + std::floor((clock - block_origin) / frame_seconds)
        : std::floor((clock - origin) * output_rate);
    if (first_frame >= double(frames) || clock > c.end)
        throw std::invalid_argument("playback segment lies outside PCM timeline");
    const auto first = static_cast<std::size_t>(first_frame);
    const auto count = frames - first;
    if (output.empty()) output.resize(frames, 0.0f);
    if (output.size() != frames) throw std::invalid_argument("invalid case 5 accumulator length");
    playback.restart(clock, frame_seconds);
    const double hop_seconds = double(control_hop) * playback_speed / output_rate;
    double time = clock;
    for (std::size_t tick = 0; tick < count; ++tick) {
        const auto frame = first + tick;
        if (!range) {
            time = clock + double(tick) / output_rate;
        } else if (frame == block_frame + block_frames) {
            block_frame = frame;
            block_origin += block_seconds;
            time = block_origin;
        }
        if (!playback.render_sample(output.data() + frame, time, playback_speed, hop_seconds)) break;
        time += frame_seconds;
    }
    return output;
}

class Case6Playback {
public:
    Case6Playback(const PeriodicControls& controls, const std::vector<float>& left,
                  const std::vector<float>* right, int output_channels, int output_rate, bool cubic,
                  bool clamp_cubic = false) :
        c_(controls), left_(left), right_(right), output_channels_(output_channels), output_rate_(output_rate),
        cubic_(cubic), clamp_cubic_(clamp_cubic), source_frames_(c_.source_window_frames.value_or(left_.size())),
        cells_(static_cast<int>(c_.time_map.size()) - 1),
        source_step_(double(c_.source_rate) / output_rate), window_(periodic_detail::periodic_window()) {
        periodic_detail::check_controls(left_, c_);
        if ((right_ && right_->size() != left_.size()) || (output_channels_ != 1 && output_channels_ != 2)
            || output_rate_ <= 0) {
            throw std::invalid_argument("invalid case 6 output geometry");
        }
    }

    void set_interpolation(bool cubic) { cubic_ = cubic; }

    void render_block(std::vector<float>& audio, std::size_t first, const TransportBlock& block,
                      std::optional<double> fixed_tick = std::nullopt, const ControlHop& publish_controls = {}) {
        const auto capacity = audio.size() / output_channels_;
        if (block.frames == 0 || first > capacity || block.frames > capacity - first
            || !std::isfinite(block.time) || !std::isfinite(block.time + block.project_duration)) {
            throw std::invalid_argument("invalid case 6 transport block");
        }
        const double tick = fixed_tick.value_or(block.project_duration / block.frames);
        std::fill_n(audio.begin() + first * output_channels_, block.frames * output_channels_, 0.0f);
        if (block.reset) initialized_ = false;
        const auto entry = periodic_detail::segment_block_entry(c_, block, tick, initialized_);
        if (!entry) return;
        if (!initialized_) remaining_ = 0;
        double time = entry->time;
        for (auto frame = first + entry->padding; frame < first + block.frames; ++frame) {
            if (remaining_ == 0 || time >= boundary_ || (entry->direction < 0 && time < event_time_)) {
                // A fresh Case 6 grain starts with the entry controls. The first hop may already read a newer table.
                if (!initialized_ && publish_controls && time >= c_.start && time <= c_.end)
                    restart(time);
                if (publish_controls) publish_controls(frame - first);
                if (time < c_.start || time > c_.end) {
                    initialized_ = false;
                    return;
                }
                if (!initialized_) restart(time);
                update(time, tick, entry->direction < 0);
            }
            render_sample(audio.data() + frame * output_channels_);
            time += tick;
        }
    }

private:
    double next_boundary() const {
        return event_ + 1 < c_.boundaries.size() ? c_.boundaries[event_ + 1] : c_.end;
    }

    void restart(double time) {
        const auto begin = std::lower_bound(c_.boundaries.begin(), c_.boundaries.end(), time);
        event_ = begin == c_.boundaries.begin() ? 0 : begin - c_.boundaries.begin() - 1;
        event_time_ = c_.boundaries[event_];
        boundary_ = next_boundary();
        state_ = periodic_detail::grain_controls(c_, cells_, time, event_, source_frames_);
        state_.gain = 0;
        source_anchor_ = state_.position;
        output_phase_ = output_anchor_ = 0;
        remaining_ = 0;
        initialized_ = true;
    }

    void update(double time, double tick, bool backwards) {
        using namespace periodic_detail;
        if (event_ + 1 < c_.boundaries.size() && time >= boundary_) {
            ++event_;
            event_time_ = boundary_;
            boundary_ = next_boundary();
        } else if (backwards && event_ > 0 && time < event_time_) {
            boundary_ = event_time_;
            event_time_ = c_.boundaries[--event_];
        }
        const double target_time = time + control_hop * tick;
        const float fade = segment_fade(c_, target_time);
        if (fade < 0.1) boundary_ = std::max(boundary_, target_time);
        const double index = ((time - c_.origin) * c_.scale + (c_.scale * tick) * control_hop) * c_.analysis_hz;
        const auto target = grain_controls_at_index(c_, cells_, index, event_, source_frames_);
        step_.position = (target.position - state_.position) * (1.0 / control_hop);
        step_.pitch = static_cast<float>((double(target.pitch) - state_.pitch) * ramp_rate);
        step_.source_period = static_cast<float>((target.source_period - state_.source_period) * ramp_rate);
        step_.formant_period = static_cast<float>((double(target.formant_period) - state_.formant_period) * ramp_rate);
        step_.width = static_cast<float>((double(target.width) - state_.width) * ramp_rate);
        const float target_gain = target.gain * fade;
        step_.gain = static_cast<float>((double(target_gain) - state_.gain) * ramp_rate);
        remaining_ = control_hop;
    }

    void render_sample(float* output) {
        using namespace periodic_detail;
        float phase = static_cast<float>(output_phase_ - output_anchor_);
        if (phase > state_.pitch) {
            output_anchor_ += state_.pitch;
            phase = static_cast<float>(output_phase_ - output_anchor_);
        }
        const float source_phase = static_cast<float>(state_.position - source_anchor_) / state_.source_period;
        const float inverse_formant = 1.0f / state_.formant_period;
        const float window_scale = (window_size / 2.0f) / state_.width;
        const auto synthesize = [&](const std::vector<float>& pcm, const std::vector<float>* fold) {
            float value = 0;
            if (phase < state_.width) {
                value = case6_lobe(pcm, window_, phase, state_.position, source_phase, state_.source_period,
                                   inverse_formant, window_scale, cubic_, value, fold, clamp_cubic_);
            }
            if (phase > double(state_.pitch) - state_.width) {
                value = case6_lobe(pcm, window_, phase - state_.pitch, state_.position, source_phase, state_.source_period,
                                   inverse_formant, window_scale, cubic_, value, fold, clamp_cubic_);
            }
            return static_cast<float>(double(state_.gain) * value + 0.0);
        };
        output[0] = synthesize(left_, output_channels_ == 1 ? right_ : nullptr);
        if (output_channels_ == 2) output[1] = right_ ? synthesize(*right_, nullptr) : output[0];

        state_.position += step_.position;
        state_.pitch += step_.pitch;
        state_.source_period += step_.source_period;
        state_.formant_period += step_.formant_period;
        state_.width += step_.width;
        state_.gain += step_.gain;
        while (state_.position - source_anchor_ > state_.source_period) source_anchor_ += state_.source_period;
        while (state_.position < source_anchor_) source_anchor_ -= state_.source_period;
        output_phase_ += source_step_;
        --remaining_;
    }

    const PeriodicControls& c_;
    const std::vector<float>& left_;
    const std::vector<float>* right_;
    int output_channels_, output_rate_;
    bool cubic_, clamp_cubic_;
    std::size_t source_frames_;
    int cells_;
    double source_step_;
    const std::array<float, periodic_detail::window_size + 1>& window_;
    bool initialized_ = false;
    periodic_detail::GrainControls state_{}, step_{};
    std::size_t event_ = 0;
    double event_time_ = 0, boundary_ = 0;
    double source_anchor_ = 0, output_phase_ = 0, output_anchor_ = 0;
    int remaining_ = 0;
};

inline std::vector<float> render_case6(const std::vector<float>& pcm, const PeriodicControls& controls,
                                       bool cubic, const Case6Transport& transport) {
    if (!std::isfinite(transport.origin) || transport.frames == 0 || transport.sample_rate <= 0
        || !std::isfinite(transport.speed) || transport.block_frames == 0) {
        throw std::invalid_argument("invalid case 6 transport");
    }
    const double tick = transport.speed / transport.sample_rate;
    if (tick == 0) throw std::invalid_argument("invalid case 6 frame duration");
    double time = tick < 0 ? std::min(controls.end, transport.origin) : std::max(controls.start, transport.origin);
    const double first_frame = (time - transport.origin) / tick;
    if (!std::isfinite(first_frame) || first_frame >= double(transport.frames)
        || time < controls.start || time > controls.end) {
        throw std::invalid_argument("playback segment lies outside PCM timeline");
    }
    Case6Playback playback(controls, pcm, nullptr, 1, transport.sample_rate, cubic);
    std::vector<float> output(transport.frames);
    for (auto first = static_cast<std::size_t>(first_frame); first < output.size();) {
        const auto within_block = first % transport.block_frames;
        const auto frames = std::min(transport.block_frames - within_block, output.size() - first);
        playback.render_block(output, first, {time, tick * frames, frames}, tick);
        first += frames;
        time = transport.origin + first * tick;
    }
    return output;
}

} // namespace mld
