# 236：大工程编辑/打开卡顿——实测定位

## 测量方法

`--smoke-load-timing PROJECT.hjpx`（既有入口，未改代码）。
对象：`G:/test/tt11_234_tail_fixed/tt11_234_TailSeamFixed_Mod100_MLD5.hjpx`（12 轨 / 1655 音符 / 159 虚拟组 / 637 桥 / 81MB）。

## 实测（毫秒）

| 阶段 | ms |
|---|---|
| read_bytes（诊断专用：直接对文件流逐字段解析） | **18241.8** |
| slurp | 30.4 |
| parse_from_memory（ValueTree 解析） | 259.9 |
| load（ValueTree → 模型） | 1004.0 |
| save | 2203.2 |
| build_roll | 175.0 |
| first_refresh | 210.6 |
| second_refresh | 198.0 |
| paint | 1139.9 |
| **syncProject（第 1 次）** | **3411.4** |
| **syncProject（第 2 次，同一引擎、同一内容）** | **3498.7** |

## 结论

1. **打开时卡的主体是 `syncProject` = 3.4s**，不是解析（0.26s）也不是 load（1.0s）。
2. **第二次 sync 没有明显变快（3.5s ≥ 3.4s）**，证明重复请求准备仍贵，不能据此说“完全没有缓存”：既有引擎已有 renderCache/DSP 输出复用，欠缺的是跨同步的轨道准备结果复用。GUI 同步链 `syncAudio() → audio.syncProject() → rebuildLoadedClips()` 在消息线程执行，且旧引擎全程持有播放写锁，造成界面和音频回调等待。
3. **更正旧解释**：`read_bytes` 18.2s **不是冷盘I/O**，而是诊断专门调用 `ValueTree::readFromStream(file)` 的逐字段文件流解析。`slurp` 30.4ms 才是一次性读入；真实 `ProjectModel::load` 已使用内存解析，总约1s。不能把这18s加到真实打开时间上。

## 必须的修法（结构性，未实施）

1. **按轨内容指纹复用**：`syncProject` 只为「内容指纹变化」的轨道重建 render request 与音高线，未变化轨道直接复用。编辑通常只影响 1 轨，另外 11 轨应为 0 成本。第 2 次 sync 应接近 0，这是最直接的验收指标。
2. **异步化**：`syncAudio` 移到后台线程，UI 立即返回；音频准备完成后无感换入。避免消息线程等待 3.4s。
3. **合并抖动**：连续编辑（拖动画线、连续改滑块）只触发最后一次同步。
4. **打开路径**：文件读取与解析不放在 UI 线程；`syncProject` 首帧前不阻塞绘制。
5. **验收门槛**：同一内容第二次 `sync` ≤ 50ms；单轨编辑后 `sync` ≤ 300ms；打开到可编辑 ≤ 500ms（不含冷盘读）。

## 边界

以上是236的历史定位与目标，**已由239的后台准备/按轨复用/打开探测优化取代**；注意18s逐字段读取不是实际打开路径。新实现与真实测量见[239实测记录](<material-bridge-async-239.md>)。精确同步API仍有约1.9s准备开销（GUI不再在UI线程等待）；不得把本页50ms/300ms目标当作已实现的同步耗时。未做主观听验。
