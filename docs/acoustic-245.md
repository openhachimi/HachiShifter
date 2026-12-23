# 245 · 原生合成分层验证

## 复现与边界

原路径 `D:/hjm/perf215/library` 是独立实体库。两个归档的音频、CSV 和字典签名均为 d19558e5…；278 条、831 个标注变体、4629 个桥视图，重算后再次注册 278 命中、0 推理。人工清单 a7b9e301… 与历史一致，含分析缓存的清单 afc7f090… 不等于历史的 1f066baf…。见 `D:/hjm/perf215/RESTORE-1214.md`。

对 `G:/test/raa-character-producer` 下的 01、02 工程分别运行 `--render-project-mld5 PROJECT NEW_WAV`。48 kHz/24 bit 双声道各 34,830,104 B；01 AD5645BA645B414FCB7345A943329B417961EE325DCEBA6A62236306E0DD0272，02 与 `G:/test/perf-engine/frozen.hjpx` 均为 518182A266FD4C23BA9FAE4EAFE5C49AE1956CAE7EDA8E3E8D8520EEB7D92A45。两份工程在桥选择上不完全相同，不是只改音高的因果实验。开关按进程切换，每次用独立设置目录，不复用渲染缓存。

## UV

MLD5 资料包洁净规格 v1.1 §10：共享 S，独立 Cn，Rn=1；§7 整周期是有声通路。MLD3 的 `m3_periodic_renderer.h` Case5/6 使用源时间表，干声在宿主混合。以下是宿主实验，不是原厂算法复刻。

- `HACHI_MLD3_UV_SMOOTH_CLOCK=1`：保留平滑混合的原速干声，回声带前最多 4 ms 双读交接；默认关。回退整曲 F2759B7A… 与更改前相同。
- `HACHI_MLD_UV_TRANSPORT=1`：优先于上一开关，在 UV 区间内按时间图定位小片，片内原速，限制首尾，避免借用下一音；`HACHI_MLD5_UV_NORESAMPLE=0` 禁用。不是固定位置插值。144 种长度组合均未越界，恒等读一致；单采样输出只保留最后一点。尚未证明爆破只出现一次。MLD5 两套回归通过，MLD3 原有两项要求逐采样跟随变速时间图，原速路径失败，关闭原速保护后通过，未放松断言。
- 实验版 MLD5/3 整曲相邻采样差 >0.1 的数量 12453→10749、13598→9575，但 MLD5 差异区边缘 P99 0.0488→0.0520，不能等同听感改善。单次 MLD5 实验/回退 13.64/14.80 秒，不推断提速。

## 后合成拼接与归因

`--render-native-seam PROJECT 44 54 OUT project mld5`，另测 73–83 秒。设 `HACHI_SEAM_MLD5_PROCESS_FIRST=1`、`HACHI_SEAM_EDGE_EVIDENCE=1`、`HACHI_SEAM_OWNER_CONTROLS=1`。从 source-sessions.json 取 clip 和 targetStart，分别传给 `HACHI_SEAM_TAP_OWNER_ID`、`HACHI_SEAM_OWNER_TAP_AT`，新目录复跑。owner-pair.json 为该时刻起最多 1 秒的 48 kHz 左通道原始合成与加权采样。两段开关采集前后 WAV 相同。

相位试验复用已有 `HACHI_SEAM_ENGINE_PHASE_TRIAL=all`、`HACHI_SEAM_PHASE_PITCH_GUARD=1`、`HACHI_SEAM_PHASE_BACKOFF=1`，两段分别获准 1 和 18 对。加 `HACHI_SEAM_LOCAL_ENERGY=1` 只在双方周期证据充足的 6 ms 区间按移相后实际相消量补偿，峰值约 +1.5 dB；保留双声道实际混音保护。前段无变化，后段 5925 个左声道采样变化，最大 4 ms 局部提升 1.49 dB，整段最大步长不增。只供停止的诊断引擎使用，不是实时播放策略。

47.34807 s 开始的连续 su/ki 源为 1001_1003_01_008_3.wav 4.37007–5.05 s。原标注 s/u/k/i = 69.93/260/90/260 ms；投影后 47.76/42.69/61.47/104.17 ms。两个 P 之间 104.17 ms，减去下一 k 后只剩 42.69 ms。u 的三段等比 6.09×，不是头尾固定长度挤压。44–54 秒起始的 121 个有效映射中只有这一例超过 4×，73–83 秒 73 个中没有。47.39 s 附近 10 ms 左右贡献 RMS 0.00234/0.17228，均无周期证据；8 kHz 以上短窗峰值原声/独立合成/加权/混合 −22.48/−22.55/−23.08/−26.08 dB（同一 Hann 分析尺度，非响度）。不能归因于双辅音叠加。78.958、79.375、85.625 秒停顿在 cl 内，不补静音。18.333 秒 hyo 缺料是独立问题。后续优先做同发音短素材对照，不改作者 P 或硬截辅音。
