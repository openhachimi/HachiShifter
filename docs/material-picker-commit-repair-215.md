# 素材面板提交退化修复（2026-11-15，dev）

## 用户契约与证据边界

- 手工替换必须真正更换所选录音/变体/区段；完整辅音与已有衔接音保留。
- 用户已允许换源音符的细节音高变化：谱面 MIDI/音符时长/绝对起点/歌词不变，新录音提供细节走势。
- 点击后的耗时、初次索引与锚点卡顿仍需分别优化，不能用“小工程通过”证明大工程 <1 秒。

## 本轮已证实的根因

`MainMaterialSourcePicker.inc` 的 `manual && final` 分支完成水合后，缺少了：

```cpp
appliedReport = model->replaceNotesMaterialSources(choices, model->revisionNumber(), error);
```

后续使用默认 `appliedReport`（`rejected=false, changed=false`），因此并未提交任何换源。日志打印的 `note` 是旧工程当前状态，不是“本次换源成功”的证据。此前把源 ID 与更早不同操作比较，或凭 `srcTrend=1` 认定本次成功，均不能成立。强制音频重同步/重绘无法弥补漏掉的 Model writer。

修复恢复该唯一 Model 提交调用，纠正 `commit done` 日志硬编码 `rejected=0`，增加“请求源 ID/区段/路径”的对应日志，并在 UI 接受结果之前逐项确认实际绑定确实等于所选素材。去掉此前额外强制的全工程 `syncAudio`，依赖 Model 广播驱动原有音频/显示刷新，避免重复同步。

## 回归入口

`--smoke-main-material-cycle OUT` 在实际 MainComponent 中验证：

- Alt+滚轮和素材面板都通过 `chooseMaterialPronunciation` 调用同一 Model writer；
- 真实候选控件连续选择两个不同录音，实际物理源与所选 ID/区段一致；
- 每次一次 Model 事务，两次单步撤销分别恢复正确源；
- 使用解析 F0 已知的自有调制正弦录音，显示曲线读取真正绘制入口 `diagnosticPitchLineAt`；不强行调用 `diagnosticRefresh` 掩盖通知问题；
- 真实 MLD5 引擎输出两份 WAV，验证音频字节不同；
- 原谱面音高、绝对时间、时长与歌词保持。

可选真实工程分支（只改内存复制及 OUT 中的结果快照，不保存输入）：

```powershell
$env:HACHI_TEST_SETTINGS_DIR='G:\test\picker-check\settings'
$env:HACHI_CYCLE_REAL_PROJECT='G:\test\gate7-Main1-01\project\tt11-3C07E467C37E_02_source_mod100_auto_glide.hjpx'
$env:HACHI_CYCLE_REAL_ROOT='D:\hjm\perf215\library'
# 用 Start-Process -Wait -PassThru 等待 GUI EXE 的真实退出码。
# 参数：--smoke-main-material-cycle G:\test\picker-check
```

原有 21 项非 UI 矩阵没有覆盖漏调用的素材面板分支，不能再将这 21 项通过单独作为部署门禁。本次旧 binary 的实际 Main UI 测试已复现多项 FAIL（`G:\test\source-commit-actual-red`）；修复后必须额外通过上述 UI/显示/音频回归。

## 本轮最终验证与部署

- 最终 EXE SHA256：`9D8143FC6B4B92B612BB43EE7A4697B8EB26A5EFF28262F7A9631BAF068B2447`。
- 实际 Main UI 专项 **53/53 PASS，退出码 0**：`G:\test\source-commit-real-e2e-02\wheel-material-c0b56eae9aac4133bc65fc5dd8f56b5b\wheel-material-ui.txt`。
- 自有小录音的连续两次控件选择均提交正确源，显示曲线改变，两份真实 MLD5 WAV 字节不同，两次撤销分别恢复正确前态；实际 Alt+滚轮的逐次/排队换源也通过。
- 真实完整 CVVC 工程在 57.586206896552 秒的长 `ba` 连续换成 `1053_1003_01_01_001_3_1.wav`、`1053_1003_01_01_002_1.wav`：两次请求/实际 audioId、regionId、物理源路径逐项一致，显示线均改变。谱面 MIDI=62、绝对起点、时长 1.724137931034 秒与歌词 `ba` 均不变，输入工程 SHA 不变。结果快照分别保存为 OUT 下的 `real-picker-pass-0.hjpx` / `real-picker-pass-1.hjpx`。
- 原有 21 项矩阵全部退出 0：`G:\test\source-commit-final-matrix-20261115\matrix.json`（记录的 EXE SHA 与部署 binary 相同）。
- 已成套备份部署 D/G EXE+lang，收据：`G:\hjm-perf215\deploy-v41-source-commit-repair\deploy-receipt.json`，未强杀用户进程或改原工程/素材。

**性能边界：** 真实工程两次点击到完成分别约 **6.89 秒 / 5.69 秒**，仍未达到立即切换或 <1 秒。此前“模型写入仅 8ms”的日志来自漏掉 writer 的空操作，不能作为正常提交的性能依据。初次索引、锚点性能也未在本轮修复。不能把删除/弱化旧 F0 校验作为本次修复，不能冒称全量听感验收。
