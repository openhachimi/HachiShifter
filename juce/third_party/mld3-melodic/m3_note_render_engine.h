// m3_note_render_engine.h
// 把 P3（时间映射）、P4（STFT 链）、P6（独立映射/重叠）的逆向结论落成可编译实现。
//
// 来源（均为伪源码实读，见 RE_time_mapping.md / RE_dsp_engine.md / RE_overlap_design.md）：
//   map            sub_4709B0   idx = clamp(round((src-t0)*inScale), 0, count)
//                               out = outScale * table[idx] + outOffset
//   填表归一化      sub_46A0F0   table[count] = 1.0  → 全局归一化（M3 行为）
//   STFT 链         sub_50D430   FFT → 包络重采样(sub_507830) → IFFT → OLA
//   9 档窗口        sub_507EF0   16/32/64/128/256/512/1024/2048/4096
//
// 这是**行为等价实现**，不是逐指令复刻。

#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <utility>
#include <vector>

namespace mld {

using cf = std::complex<float>;

constexpr double kPi = 3.14159265358979323846;

// ---------------------------------------------------------------- radix-2 FFT
// 自实现（reference_impl 只有缩放，没有本体）
inline void fft(std::vector<cf>& a, bool inverse) {
    const std::size_t n = a.size();
    if (n < 2) return;

    // bit-reversal 置换
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }

    for (std::size_t len = 2; len <= n; len <<= 1) {
        const double ang = 2.0 * kPi / static_cast<double>(len) * (inverse ? 1.0 : -1.0);
        const cf wlen(static_cast<float>(std::cos(ang)), static_cast<float>(std::sin(ang)));
        for (std::size_t i = 0; i < n; i += len) {
            cf w(1.0f, 0.0f);
            for (std::size_t j = 0; j < len / 2; ++j) {
                const cf u = a[i + j];
                const cf v = a[i + j + len / 2] * w;
                a[i + j]             = u + v;
                a[i + j + len / 2]   = u - v;
                w *= wlen;
            }
        }
    }
    if (inverse) {
        const float inv = 1.0f / static_cast<float>(n);
        for (auto& x : a) x *= inv;
    }
}

// ---------------------------------------------------------------- 窗函数
inline std::vector<float> hann(std::size_t n) {
    std::vector<float> w(n);
    for (std::size_t i = 0; i < n; ++i) {
        const float s = static_cast<float>(std::sin(kPi * i / n));
        w[i] = s * s;
    }
    return w;
}

// ============================================================ 时间映射（P3）
struct TimeMapper {
    double t0        = 0.0;   // 源原点
    double inScale   = 1.0;   // 源 → 表索引
    double outScale  = 1.0;   // 表值 → 输出时间
    double outOffset = 0.0;   // 输出偏移
    int    count     = 0;     // 表项数（表长 count+1）
    std::vector<double> table;

    // sub_4709B0
    double map(double src) const {
        int idx = static_cast<int>((src - t0) * inScale + 0.5);
        idx = std::clamp(idx, 0, count);
        return outScale * table[static_cast<std::size_t>(idx)] + outOffset;
    }
};

// 构建 M3 风格的全局归一化表（sub_46A0F0 行为）
inline TimeMapper build_normalized(const std::vector<std::pair<double, double>>& notes,
                                   int tableSize = 1000) {
    TimeMapper m;
    m.count = tableSize;
    m.table.resize(static_cast<std::size_t>(tableSize) + 1);

    const double srcMin = notes.front().first;
    const double srcMax = notes.back().second;
    const double span   = std::max(srcMax - srcMin, 1e-12);

    m.t0      = srcMin;
    m.inScale = static_cast<double>(tableSize) / span;

    for (int k = 0; k <= tableSize; ++k)
        m.table[static_cast<std::size_t>(k)] = static_cast<double>(k) / tableSize;
    m.table[static_cast<std::size_t>(tableSize)] = 1.0;   // ★ 强制收尾
    return m;
}

// ==================================================== 淡化（移植自 MelodyneTweak）
// 来源：MelodyneTweak2/src/fade.cpp 的 Fade_Gain()（hook 版），现在改为引擎原生。
//   fadeIn/fadeOut : 淡入/淡出占音符长度的比例（0..1）
//   shapeIn/shapeOut: 曲线陡峭度（-1..1），expo = FADE_EXPO_BASE^shape
// 关键：增益取 min(gIn, gOut)，**不是乘积** —— 淡入淡出交叠时不会互相吃掉。
constexpr float kFadeExpoBase = 4.5f;   // 对齐 MelodyneTweak 的 FADE_EXPO_BASE

struct Fade {
    float fadeIn   = 0.0f;
    float fadeOut  = 0.0f;
    float shapeIn  = 0.0f;
    float shapeOut = 0.0f;

    bool active() const { return fadeIn > 1e-4f || fadeOut > 1e-4f; }
};

// 移植自 Fade_Gain()：给定时刻 now 与音符区间 [t0, t1]，返回增益
inline float fade_gain(const Fade& f, double now, double t0, double t1) {
    if (!(t1 > t0)) return 1.0f;

    const double len = t1 - t0;
    const auto clamp01 = [](double x) -> float {
        return static_cast<float>(x < 0.0 ? 0.0 : (x > 1.0 ? 1.0 : x));
    };
    const auto clampShape = [](float s) -> float {
        return s < -1.0f ? -1.0f : (s > 1.0f ? 1.0f : s);
    };

    const float expoIn  = static_cast<float>(std::pow(kFadeExpoBase, clampShape(f.shapeIn)));
    const float expoOut = static_cast<float>(std::pow(kFadeExpoBase, clampShape(f.shapeOut)));

    float gIn = 1.0f, gOut = 1.0f;
    if (f.fadeIn > 1e-4f) {
        const double x = (now - t0) / (static_cast<double>(f.fadeIn) * len);
        gIn = static_cast<float>(std::pow(clamp01(x), expoIn));
    }
    if (f.fadeOut > 1e-4f) {
        const double x = (t1 - now) / (static_cast<double>(f.fadeOut) * len);
        gOut = static_cast<float>(std::pow(clamp01(x), expoOut));
    }
    return std::clamp(std::min(gIn, gOut), 0.0f, 1.0f);   // ★ min，不是乘
}

// ==================================================== 独立映射 / 重叠（P6）
struct NoteLayout {
    double srcStart = 0.0, srcEnd = 0.0;
    double outStart = 0.0, outEnd = 0.0;   // 可独立编辑，不受邻居影响
    Fade   fade;                            // ★ 每个音符自带的淡化包络
};

// P6 的核心：每个音符独立布局，不重排邻居
inline std::vector<NoteLayout> layout_independent(
    const std::vector<std::pair<double, double>>& notes) {
    const double srcMin = notes.front().first;
    const double srcMax = notes.back().second;
    const double span   = std::max(srcMax - srcMin, 1e-12);

    std::vector<NoteLayout> out;
    out.reserve(notes.size());
    for (const auto& [s, e] : notes)
        out.push_back({s, e, (s - srcMin) / span, (e - srcMin) / span});
    return out;
}

// 重叠检测：返回所有重叠的 (i, j)
inline std::vector<std::pair<int, int>> find_overlaps(const std::vector<NoteLayout>& lay) {
    std::vector<std::pair<int, int>> r;
    for (std::size_t i = 0; i < lay.size(); ++i) {
        for (std::size_t j = i + 1; j < lay.size(); ++j) {
            const double lo = std::max(lay[i].outStart, lay[j].outStart);
            const double hi = std::min(lay[i].outEnd,   lay[j].outEnd);
            if (hi > lo + 1e-12) r.push_back({static_cast<int>(i), static_cast<int>(j)});
        }
    }
    return r;
}

// ============================================================ STFT（P4）
struct StftParams {
    std::size_t windowSize = 2048;   // 必须是 2 的幂
    std::size_t hopSize    = 512;    // 通常 window/4
};

// 相位 vocoder 时间拉伸（不变调）。
// 对应 sub_50D430 的 FFT → 相位处理 → IFFT → OLA 链。
// 关键：**必须做相位累积**（accPhase），否则相邻帧相位不连续，
//       会导致频谱泄漏与峰值频率偏移（实测简单 OLA 会偏 5~6%）。
inline std::vector<float> time_stretch_phase_vocoder(const std::vector<float>& in,
                                                     double timeRatio,
                                                     const StftParams& p = {}) {
    if (in.empty() || timeRatio <= 0.0) return in;
    if (std::abs(timeRatio - 1.0) < 1e-9) return in;

    const std::size_t N  = p.windowSize;
    const std::size_t Ha = p.hopSize ? p.hopSize : N / 4;   // 分析步长
    const std::size_t Hs = static_cast<std::size_t>(
        std::max<std::size_t>(1, static_cast<std::size_t>(std::llround(Ha * timeRatio))));
    const std::size_t outLen = static_cast<std::size_t>(
        std::max(1.0, std::ceil(static_cast<double>(in.size()) * timeRatio)));

    std::vector<float> out(outLen, 0.0f);
    std::vector<float> norm(outLen, 0.0f);
    const std::vector<float> win = hann(N);

    std::vector<cf> frame(N);
    const std::size_t half = N / 2;
    std::vector<double> prevPhase(half + 1, 0.0);
    std::vector<double> accPhase(half + 1, 0.0);
    bool first = true;

    std::size_t inPos = 0, outPos = 0;
    while (outPos + N <= outLen && inPos + N <= in.size()) {
        for (std::size_t i = 0; i < N; ++i)
            frame[i] = cf(in[inPos + i] * win[i], 0.0f);

        fft(frame, false);

        // 相位累积（标准 phase vocoder）
        // 关键：分析步长是 Ha，但合成帧间隔是 Hs，
        // 所以相位增量必须按 Hs/Ha 缩放，否则输出会变调
        // （实测漏掉该因子会让频率偏 -7.3%）
        const double hopRatio = static_cast<double>(Hs) / static_cast<double>(Ha);
        for (std::size_t k = 1; k <= half; ++k) {
            const double phase = static_cast<double>(std::arg(frame[k]));
            const double mag   = static_cast<double>(std::abs(frame[k]));
            if (first) {
                accPhase[k] = phase;
            } else {
                const double dphi     = phase - prevPhase[k];
                const double expected = 2.0 * kPi * static_cast<double>(k) *
                                        static_cast<double>(Ha) / static_cast<double>(N);
                const double dev = std::remainder(dphi - expected, 2.0 * kPi);
                // 真实频率 bin = k + dev*N/(2π*Ha)；合成相位按 Hs 推进
                accPhase[k] += (expected + dev) * hopRatio;
            }
            prevPhase[k] = phase;
            frame[k] = std::polar(static_cast<float>(mag), static_cast<float>(accPhase[k]));
            // 实信号的负频点必须与更新后的正频点互为共轭。
            if (k < half) frame[N - k] = std::conj(frame[k]);
        }
        frame[half] = cf(frame[half].real(), 0.0f);  // 奈奎斯特频点为实数
        first = false;

        fft(frame, true);

        for (std::size_t i = 0; i < N && outPos + i < outLen; ++i) {
            out[outPos + i]  += frame[i].real() * win[i];
            norm[outPos + i] += win[i] * win[i];
        }
        inPos  += Ha;
        outPos += Hs;
    }

    for (std::size_t i = 0; i < outLen; ++i)
        if (norm[i] > 1e-8f) out[i] /= norm[i];
    return out;
}

// 兼容旧接口：stft_process = 仅时间拉伸（pitchRatio 已弃用，见 pitch_shift）
inline std::vector<float> stft_process(const std::vector<float>& in,
                                       double /*pitchRatio*/,
                                       double timeRatio,
                                       const StftParams& p = {}) {
    return time_stretch_phase_vocoder(in, timeRatio, p);
}

// ---------------------------------------------------------------- 重采样
// 线性插值重采样。ratio > 1 = 升调（输出变短），ratio < 1 = 降调（输出变长）。
inline std::vector<float> resample_linear(const std::vector<float>& in, double ratio) {
    if (in.empty() || ratio <= 0.0) return in;
    const std::size_t outLen = static_cast<std::size_t>(
        std::max(1.0, std::floor(static_cast<double>(in.size()) / ratio)));

    std::vector<float> out(outLen);
    for (std::size_t i = 0; i < outLen; ++i) {
        const double pos  = static_cast<double>(i) * ratio;
        const auto   i0   = static_cast<std::size_t>(pos);
        const float  frac = static_cast<float>(pos - static_cast<double>(i0));
        const float  a    = (i0 < in.size()) ? in[i0] : 0.0f;
        const float  b    = (i0 + 1 < in.size()) ? in[i0 + 1] : 0.0f;
        out[i] = a + (b - a) * frac;
    }
    return out;
}

// ---------------------------------------------------------------- 变调（P4 等价）
// 用「重采样 + 时间拉伸」组合，而不是纯频域 bin 搬运：
//   1) 重采样：频率 ×ratio，长度 /ratio（频率精确，与相位无关）
//   2) 时间拉伸：长度 ×ratio，频率不变
//   合起来：频率 ×ratio，长度不变。
//
// ⚠️ 纯频域 bin 搬运（只搬幅度不搬相位）会让相邻帧相位不连续，
//    造成频谱泄漏与峰值偏移 —— 实测误差约 5.7%，故弃用该路径。
inline std::vector<float> pitch_shift(const std::vector<float>& in, double ratio,
                                      const StftParams& p = {}) {
    if (std::abs(ratio - 1.0) < 1e-9 || ratio <= 0.0) return in;
    const std::vector<float> resampled = resample_linear(in, ratio);
    return stft_process(resampled, 1.0, ratio, p);
}

// ==================================================== 时间手柄（移植自 sub_44A820）
// Melodyne 的每个音符有一个「贝塞尔时间手柄」，四点定义源时刻 → 输出时刻的映射。
// 原版 sub_44A820 把它们**首尾相接铺满时间轴**，导致全局单调 ⇒ 不可能重叠。
//
//   P0 = (prev.start, prev.start)
//   P1 = P0 + min(a2 × gap, a4)
//   P2 = this.start − min(a3 × gap, a5)
//   P3 = (this.start, this.start)
//
// 注意：四点初始都在对角线上（x == y），即恒等映射；拉伸靠改 y 分量。
struct TimeHandle {
    double p0x = 0.0, p0y = 0.0;
    double p1x = 0.0, p1y = 0.0;
    double p2x = 0.0, p2y = 0.0;
    double p3x = 0.0, p3y = 0.0;

    bool is_identity() const {
        return p0x == p0y && p1x == p1y && p2x == p2y && p3x == p3y;
    }
};

// 默认参数：来自 sub_452020 / sub_456FA0 的字面常量
constexpr double kHandleA2 = 0.3;   // 起点侧过渡 = 30% × gap
constexpr double kHandleA3 = 0.2;   // 终点侧过渡 = 20% × gap
constexpr double kHandleA4 = 0.2;   // 起点侧上限（秒）
constexpr double kHandleA5 = 0.1;   // 终点侧上限（秒）

// 链式重建（**忠实移植 M3 的 sub_44A820**）：
//   i_2 存的是「上一个音符的起点」，每轮 i_2 = i_4 ⇒ handle 首尾相接 ⇒ 全局单调
inline std::vector<TimeHandle> rebuild_handles_chained(
    const std::vector<std::pair<double, double>>& notes,
    double a2 = kHandleA2, double a3 = kHandleA3,
    double a4 = kHandleA4, double a5 = kHandleA5) {
    std::vector<TimeHandle> out;
    if (notes.empty()) return out;

    double i2 = notes.front().first;   // 上一个音符的「起点」
    for (const auto& n : notes) {
        const double i4 = n.first;     // 本音符起点
        const double gap = i4 - i2;
        const double v15 = std::min(a2 * gap, a4);
        const double v14 = std::min(a3 * gap, a5);

        TimeHandle h;
        h.p0x = h.p0y = i2;
        h.p1x = h.p1y = i2 + v15;
        h.p2x = h.p2y = i4 - v14;
        h.p3x = h.p3y = i4;
        out.push_back(h);

        i2 = i4;                        // ★ 首尾相接
    }
    return out;
}

// 独立重建（P6 的方案）：
//   每个音符拥有自己的 [srcStart, srcEnd] → [outStart, outEnd] 映射，
//   互不相接 ⇒ 时间映射可以非单调 ⇒ 允许重叠
//
// ⚠️ 注意：过渡量 v15/v14 是**输出时间轴上的秒数**（和 sub_44A820 一致），
//    但这里 x 是源时间轴、y 是输出时间轴，两者跨度可能差很多（比如 0.137s → 1.04s）。
//    所以加到 x 上时必须按 srcSpan/outSpan 折算，否则 x 会非单调、贝塞尔反解失效。
inline std::vector<TimeHandle> rebuild_handles_independent(
    const std::vector<std::pair<double, double>>& srcNotes,
    const std::vector<std::pair<double, double>>& outNotes,
    double a2 = kHandleA2, double a3 = kHandleA3,
    double a4 = kHandleA4, double a5 = kHandleA5) {
    std::vector<TimeHandle> out;
    const std::size_t n = std::min(srcNotes.size(), outNotes.size());
    for (std::size_t i = 0; i < n; ++i) {
        const double sx = srcNotes[i].first, ex = srcNotes[i].second;
        const double so = outNotes[i].first, eo = outNotes[i].second;
        const double srcSpan = std::max(ex - sx, 1e-9);
        const double outSpan = std::max(eo - so, 1e-9);
        const double toSrc = srcSpan / outSpan;      // 输出秒 → 源秒 的折算比

        const double v15 = std::min(a2 * outSpan, a4);   // 输出轴上的过渡量
        const double v14 = std::min(a3 * outSpan, a5);

        TimeHandle h;
        h.p0x = sx;                h.p0y = so;
        h.p1x = sx + v15 * toSrc;  h.p1y = so + v15;
        h.p2x = ex - v14 * toSrc;  h.p2y = eo - v14;
        h.p3x = ex;                h.p3y = eo;
        out.push_back(h);
    }
    return out;
}

// 在手柄上求值：给定源时刻 x，返回输出时刻 y（三次贝塞尔，x 单调时按 x 求解）
inline double eval_handle(const TimeHandle& h, double x) {
    if (x <= h.p0x) return h.p0y;
    if (x >= h.p3x) return h.p3y;

    // 二分求参数 t，使 Bx(t) == x（四点 x 单调时成立）
    auto bez = [](double a, double b, double c, double d, double t) {
        const double u = 1.0 - t;
        return u * u * u * a + 3.0 * u * u * t * b + 3.0 * u * t * t * c + t * t * t * d;
    };

    double lo = 0.0, hi = 1.0;
    for (int it = 0; it < 60; ++it) {
        const double mid = 0.5 * (lo + hi);
        if (bez(h.p0x, h.p1x, h.p2x, h.p3x, mid) < x) lo = mid; else hi = mid;
    }
    const double t = 0.5 * (lo + hi);
    return bez(h.p0y, h.p1y, h.p2y, h.p3y, t);
}

// 反解：给定输出时刻 y，求对应的源时刻 x（y 单调时成立）
inline double eval_handle_inverse(const TimeHandle& h, double y) {
    if (y <= h.p0y) return h.p0x;
    if (y >= h.p3y) return h.p3x;

    auto bez = [](double a, double b, double c, double d, double t) {
        const double u = 1.0 - t;
        return u * u * u * a + 3.0 * u * u * t * b + 3.0 * u * t * t * c + t * t * t * d;
    };

    double lo = 0.0, hi = 1.0;
    for (int it = 0; it < 60; ++it) {
        const double mid = 0.5 * (lo + hi);
        if (bez(h.p0y, h.p1y, h.p2y, h.p3y, mid) < y) lo = mid; else hi = mid;
    }
    const double t = 0.5 * (lo + hi);
    return bez(h.p0x, h.p1x, h.p2x, h.p3x, t);
}

// 用时间手柄把**源音频**重采样到输出时间轴。
// 这就是 Melodyne「拉伸一个音符」的实际做法：输出每个采样点反查源时刻。
inline std::vector<float> render_through_handle(const std::vector<float>& src,
                                                const TimeHandle& h,
                                                std::size_t outLen,
                                                int sr) {
    std::vector<float> out(outLen, 0.0f);
    if (src.empty() || sr <= 0) return out;

    const double srcDur = static_cast<double>(src.size()) / sr;

    for (std::size_t i = 0; i < outLen; ++i) {
        const double tOut = static_cast<double>(i) / sr;
        if (tOut < h.p0y || tOut > h.p3y) continue;      // 只在 handle 覆盖的输出区间内

        const double tSrc = eval_handle_inverse(h, tOut);
        if (tSrc < 0.0 || tSrc > srcDur) continue;

        // 线性插值取源样本
        const double pos = tSrc * sr;
        const auto i0 = static_cast<std::size_t>(pos);
        const float frac = static_cast<float>(pos - static_cast<double>(i0));
        const float a = (i0 < src.size()) ? src[i0] : 0.0f;
        const float b = (i0 + 1 < src.size()) ? src[i0 + 1] : 0.0f;
        out[i] = a + (b - a) * frac;
    }
    return out;
}

// Shared table built by sub_504950, used by the click and pitched oscillators.
inline const std::vector<float>& harmonic_template() {
    static const std::vector<float> tbl = [] {
        std::vector<float> v(1024);
        for (int i = 0; i < 1024; ++i) {
            const double x = static_cast<double>(i) / 1024.0 * 2.0 * kPi;
            const float fundamental = static_cast<float>(std::sin(x));
            const float first_two = static_cast<float>(fundamental + 0.5 * std::sin(2 * x));
            const float all_three = static_cast<float>(first_two + 0.25 * std::sin(4 * x));
            v[static_cast<std::size_t>(i)] = all_three * 0.8f;
        }
        return v;
    }();
    return tbl;
}

// Fixed-frequency demo oscillator with the click's decaying envelope.
//   out[k] += amp * template[(int)(phase*1024)]
//   amp    *= decay            // 每采样
//   phase  += freq / sr        // 每采样，超 1.0 回绕
inline void synth_wavetable(std::vector<float>& out,
                            double freq, double amp, double decay, int sr) {
    if (out.empty() || sr <= 0) return;
    const auto& tbl = harmonic_template();
    double phase = 0.0;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (amp < 0.005) break;                       // 与原版一样的幅度门限
        const int idx = static_cast<int>(phase * 1024.0) & 1023;
        out[i] += static_cast<float>(amp * tbl[static_cast<std::size_t>(idx)]);
        amp *= decay;
        phase += freq / static_cast<double>(sr);
        while (phase >= 1.0) phase -= 1.0;
    }
}

// 纯正弦版本（对照组：现代/干净的音色）
inline void synth_sine(std::vector<float>& out,
                       double freq, double amp, double decay, int sr) {
    if (out.empty() || sr <= 0) return;
    double phase = 0.0;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (amp < 0.005) break;
        out[i] += static_cast<float>(amp * std::sin(2.0 * kPi * phase));
        amp *= decay;
        phase += freq / static_cast<double>(sr);
        while (phase >= 1.0) phase -= 1.0;
    }
}

}  // namespace mld
