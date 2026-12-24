# 非同源拼接：OpenUtau 对照与固定读速试验

对照版本 OpenUtau `bc194b6fe4897427a73066390b286e11205fd10f`。实际 CLASSIC/moresampler 试听调用 `ExeWavtool`：逐音独立合成，传递 `skipOver`、时长、原发音包络给外部 wavtool。不能由这个包装器推断 moresampler 内部有相位补偿。[ExeWavtool](https://github.com/stakira/OpenUtau/blob/bc194b6fe4897427a73066390b286e11205fd10f/OpenUtau.Core/Classic/ExeWavtool.cs)；[ResamplerItem](https://github.com/stakira/OpenUtau/blob/bc194b6fe4897427a73066390b286e11205fd10f/OpenUtau.Core/Classic/ResamplerItem.cs)。

另有内置 [SharpWavtool convergence](https://github.com/stakira/OpenUtau/blob/bc194b6fe4897427a73066390b286e11205fd10f/OpenUtau.Core/Classic/SharpWavtool.cs)：依据段头尾包络窗和目标 F0 估相位，给后段一个恒定采样位置补偿再混合，不连续改变读取速度。该内置实现不是本次真实 moresampler 对照的 wavtool。

原生 `AudioEngine::diagnosticInstallMld5PhasePair` 在 `--render-native-seam` 的既有相位诊断内，新增 `HACHI_SEAM_FIXED_PHASE=1`：只在认证双周期合成支持内，用原位置与固定偏移的两条恒速读数局部混合。保留工程位置、源 clock、原发音包络、旁路原声，既有双声道安全检查及不堆叠限制仍生效。固定读速不等于混合后的主导周期恒定；局部相消仍可能出现。未启用默认播放／导出，不适用于目前没有同等周期资格标记的 NSF。

同一工程先合成后拼接，四个 5 秒窗口、同等有声恢复、仅切换固定相位处理。23 个接受的交接，交接外 PCM 零变化；有效 4 ms 窗最大回升约 9.22 dB、最大下降约 1.68 dB，不能视为听验。报告 `G:/test/mottai-20261203/fixed-phase31/pcm-audit.json`；串行峰值 499 MiB，未部署。

关闭实验性有声恢复的第二轮对照：5 个窗口有 17 处接点采用固定读速补偿，2 个窗口与对照全同。恒速并不保证混合后的主导周期连续：5.138 s 与 81.787 s 的相邻 2 ms 测点跳变相对对照多约 173c、127c。固定读速候选现用真实双声道混合的前后各约 8.4 ms 上下文检查，仅对双方均有可靠周期的测点比较；候选跳变大于 80c 且较对照多 40c 时减量重试或拒绝。三个复测窗口仍分别接受 1、9、7 处，交接外 PCM 不变，新增跳变在此指标下最坏约 23c；该指标不等于听验。收据 `G:/test/mottai-20261203/fixed-phase32/guard-period-audit.json`。
