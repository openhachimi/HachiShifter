# 素材候选真实 F0 与钢琴窗样式（v50，2026-11-15）

## 纠正 v49 的错误实现

用户截图证明 v49 的线全是横线。原因是把 `relativePitchCents`（一个调音偏移标量，经常是 0）当作音高轮廓两端，画成水平线。它不是实际 F0，不足以辅助选材。旧文档称“增加音高线”不代表此项要求已实现，本轮明确撤销该结论。

## 当前权威数据路径

- 只为真正 paint 到的候选请求音高，每个 `manifest + physical WAV` 去重；不要求用户点击或试听。
- Main 的既有 owned annotation worker 使用 `NativeAutoMaterialIndex::hydrateSelectedSource`，核验原有来源 tuple、完整 WAV SHA、清单 witness、GAME/FCPE 载荷 SHA/epoch。stored-facts mode 不哈希当前模型、不声称缓存等价当前模型。
- 从注册的 `AnalysisResult::sourcePitchNotes` 转为全文件源时钟点：`note.startSeconds + point.timeSeconds`；MIDI 为源中心加原始 `relativeCents/100`。保留 voiced/UV，不拿目标工程滑音或常量调音值冒充源音高。
- 同一 WAV 的拷贝在另一个素材根没有独立 @analysis 时，使用 `MaterialSourceAnalysisCache::LookupSession`，仅允许完整源 SHA 相同的已核验载荷跨路径复用。每窗口/每 immutable manifest 建一个 header index，不为每行重新建立索引。
- UI 按候选 `[regionStartSeconds, regionEndSeconds]` 裁剪；UV 和超过 30ms 的事实空洞断线。无可用事实明确显示“源音高不可用”，不造横线，不自动调用 NN。
- worker 回调校验 Main SafePointer、session identity、active 与 picker owner，关闭或改查询后不向旧 UI 发布。

## 外观

- 移除青色实心 body 和水平占位线。
- 复用钢琴窗 `nativeNotePhaseColour`：普通音身紫色，原始 P 前区黄色，transition 仍遵守现有绿色相位；不是简单把 `noteFill` 变量名当成原生音符颜色。
- 波形直接调用钢琴窗 `drawNativePeakShape` 共用渐变/描边，不再用白色竖线做另一份波形绘制。
- 增加波形最小显示宽度，发音/素材时长仍在右侧，不压在曲线上。
- 浅色曲线表示实际源 F0，预览纵轴按该区域音高范围适配，不是目标钢琴卷帘的绝对行号坐标。

## 验证证据

- `G:\test\picker-real-f0-verified-copies\material-loading.txt`：首候选 42 个有声帧，范围 8.055031 半音，首次 F0 读取约 257ms；六条可见行无需点击全部载入；重新打开候选约 190.8/186.7ms。冷清单仍约 13.3 秒，本轮没有解决冷索引 <10秒目标。
- `G:\test\picker-real-f0-verified-copies\real-picker-measured-f0.png`：实际候选组件截图，已读取检查黄色先行区、紫色波形和真实非水平曲线；不是 AI 生成示意图。
- `G:\test\preview-real-f0-native-matrix`：21 项原生回归全部 exit 0。
- `G:\test\preview-real-f0-final-suites`：候选行和真实库 picker-scope exit 0。
- `G:\test\preview-real-f0-real-cycle`：实际 CVVC 工程连续换源、显示线、MLD5 输出、歌词/MIDI/时间保持及输入 SHA 不变，exit 0。
- `CandidateNoteRowSmoke` 现在用带起伏和 UV 的点列测试并输出实际 row PNG；移除旧“标量两端存在所以有音高线”的无效断言。

## 部署

v50 D/G EXE SHA256：`F9AFE3F3E0A53683C8D76CC711261220263F74E225A8E91921E9BBD5553C1B7C`。

备份与部署收据：`G:\hjm-perf215\deploy-v50-measured-pitch-preview\deploy-receipt.json`。

没有修改原 WAV、OTTO、CSV、字典或用户工程，没有新建推理结果。dev-1 继续暂停。
