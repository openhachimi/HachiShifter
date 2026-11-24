# 原生真实波形检查与修复（内部更新 259）

公开版本仍为 0.28。实际修复集中在 AudioEngine 的缓存／波形标识与 TimelineComponent 的只读分组标识，未改音高点编辑和合成算法。

## 旧六项失败逐项结论

| 旧检查 | 原因与证据 | 处理 |
| --- | --- | --- |
| pending_render_keeps_warm_source_preview | 未完成渲染时已正确显示暖色源波形；浅蓝边框的 31 个像素被旧颜色分类器误认为合成波形。 | 直接检查绘制使用的真实波形查找结果为空，保留截图。 |
| actual_waveform_switch_hides_blue_blocks | 关闭真实波形后查找结果正确为空；31 个浅蓝边框像素仍触发旧断言。 | 使用真实查找状态验证开关，保持源波形开关独立。 |
| pitch_edit_hides_stale_real_waveform | 修改音高后旧缓存已失配；24 个边框像素导致误报，截图只有源波形。 | 验证旧波形不可读取、重合成后恢复。 |
| note_gain_edit_hides_stale_waveform | 修改响度后旧缓存已失配；24 个边框像素导致误报。 | 验证旧波形不可读取。 |
| moving_clip_rebinds_ready_waveform | 实际问题：共享音高上下文把绝对时间写入音频缓存，单独平移片段也触发重合成，波形等待新渲染。 | 音高上下文按当前片段起点记录相对时间；纳秒级取整只用于缓存键去除浮点加减误差。波形显示标识仍保留时间轴位置。验证复用同一音频／峰值对象且不排队重合成。 |
| merged_parts_share_render_and_view_identity | 测试创建了合并片段，却仍以未合并旧轨道计算它的共享音高上下文；两份测试数据不属于同一工程状态。 | 使用同一合并工程的真实渲染展开和显示展开，另外实际合成并检查上下视图。 |

## 扩展检查发现并修复的实际问题

1. 原生连接的合并片段：上方时间轴直接展开子片段时漏掉临时 `nativePitchGroupId`，导致上方找不到已完成波形；现在与 `expandProjectClipParts` 使用一致的只读归属，不把临时标识写回工程。
2. 虚拟组合并片段：下方使用父区域坐标，上方与渲染使用子片段实际音频窗口，组依赖的波形标识未统一。现在先通过 `nativeAudioPreviewClip` 规范化参与标识的每个子源窗口，再计算标识；移除了仅按区域 ID 重绑的旧补丁，避免合并后父／子 ID 不同漏配。

## 验证范围

- 旧六项问题已在安装版 258 重现，首次日志单独保留，没有把失败记录改写成通过。
- 波形专项：59 个独立断言及最终汇总全部通过。包括真实波形与导出 PCM 的峰值一致、开关／编辑失效、平移复用、带手工音高点平移、邻段修改失效、分割、普通合并、原生连接合并、虚拟组合并、NSF 整句切片、拖动预览／撤销兼容。
- 现有工程虚拟连接组 43 项通过；原生点优先、稀疏音高、颤音回归通过。
- 现有 Untitled 第 4 条轨道（索引 3）的 48 kHz 双声道导出，与更新 258 共 13,231,250 帧逐样本相同，最大绝对误差 0。原工程 SHA-256 未变化。
- 截图核对：待合成／修改后仅显示暖色源波形；完成后显示浅蓝真实波形。颜色数量只作为诊断，不再单独判断缓存是否失效。

命令：`HachiShifter Next.exe --smoke-native-rendered-waveform <输出目录> <nsf_hifigan模型目录>`。

实现：`AudioEngine.cpp::writeNativePitchContext/nativeClipWaveformHash`、`TimelineComponent.cpp::rebuildNativeWaveformHashes`。测试实现为 `juce/src/tests/NativeRenderedWaveformSmoke.cpp`，原 `.h` 仅保留兼容包含入口。

本机详细日志、截图、音频和机器记录：`E:/和声合成新UI/review-026-dev-20261023/update259-verified/`。
