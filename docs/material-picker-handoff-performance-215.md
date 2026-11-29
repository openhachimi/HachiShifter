# 手动换源：音高分析前空档优化（2026-11-15，dev）

## 已复现的等待

用户已人工确认 v41 的换源和显示音高线变化正常，本轮只优化点击选择后的交接等待。

在配置真实 GAME medium / FCPE 模型后，用同一 Main UI 路径替换自有小录音：

- `long.wav`：水合约 8164.6 ms；
- `middle.wav`：水合约 8041.4 ms；
- `tiny.wav`：水合约 8238.2 ms。

这三个已完成操作的 Model 提交只需数毫秒。等待来自手动选择分支在每一次点击前调用 `MaterialSourceAnalysisCache::signature`，重新读取并 SHA256 全部 GAME/FCPE 模型。六个文件合计约 239 MB，尚未开始对所选素材做任何新音高推断。基线记录位于 `G:\test\source-speed-baseline-models\material-trace.txt`；该次全套 UI 运行退出 4，不能称整套基线通过，只引用上述三次已完成操作的计时。

## 改动范围

1. 素材面板手动选择改用 Index/缓存 codec 原有的显式 **stored-facts mode**（`registeredAnalysisSignature` 为空）。这是消费录音已有的音高事实，不是要求当前 detector 权重重新分析，不再在提交之前计算当前模型字节签名。
2. 来源音频 SHA、分析载荷 SHA、schema/epoch、既有 GAME variant 检查保留。不宣称保存的事实与当前模型字节等价；真正需要新分析时仍由既有 `scheduleAnalysis` 在自己的 batch 中计算当前模型签名。
3. 复用 Prepared 中已计算过的不可变清单 SHA；水合再次核对清单时使用与捕获字节逐字节比较，避免对同一份约 50 MB 清单重复计算摘要。来源与行身份仍由原 Catalog resolver 验证。
4. 当没有旧目标需要冻结或比较时，跳过最终音高投影的无用构建；保留共享成员闭包和有目标时的逐点校验。
5. 保留光谱/波形/DSP 路线，不改已确认的完整 CVVC、谱面音高、辅音与衔接音语义。Model 实际 writer 和选中源后验绑定检查保持。

## 验证入口

- `--smoke-main-material-cycle OUT` 新增“已知源点击 <1秒”专项，使用原有解析事实与真实 MLD5 输出，不用延时或减少候选伪装提速。
- 可同时设置 `HACHISHIFTER_GAME_MODEL_DIR`、`HACHISHIFTER_FCPE_ONNX`，确保测试是在配置模型的真实交接路径上运行。
- 设置 `HACHI_CYCLE_REAL_PROJECT` / `HACHI_CYCLE_REAL_ROOT` 再验证真实完整 CVVC 工程两次不同素材替换、显示曲线变化和谱面不变；输入只读，结果保存到 OUT。
- 异步候选控件功能测试使用已有 peerless parent seam，不受桌面焦点偶然隐藏 CallOutBox 的影响；不据此声称物理前台鼠标已验收。
- `HACHI_MATERIAL_TRACE` 追加 Model 分阶段与 `[ui-sync]` 计时，`HACHI_NATIVE_REQUEST_TRACE` 可细分引擎准备成本。

## 最终验证与剩余成本

最终 binary SHA256：`8822E03F9FA87673B2E5EBB1D51CA22BC01DC3A6A898219A7A00F11AD66A2F95`。

- 真实模型配置下实际 UI 专项 **56/56 PASS、退出 0**，原 21 项矩阵全部退出 0。
- 去掉大量逐 clip 引擎日志后，小录音三次点击完成：**17.005 / 18.015 / 17.023 ms**（包括控件回调、实际 Model 写入和正常通知刷新），不再付出先前每次 8.0–8.2 秒模型文件签名成本。
- 同一真实完整 CVVC 工程的两次换源总耗时：**6383.371 / 4668.056 ms**。两次所选/实际源 ID、区段、物理路径均一致，显示音高线变化，MIDI=62、歌词 `ba`、绝对起点和时长保持，输入工程字节不变。
- 证据：`G:\test\source-speed-final-light-trace\wheel-material-3affbc96fe3a4059aef05b1ea18f3246\wheel-material-ui.txt`；矩阵 `G:\test\source-speed-final-matrix-02\matrix.json`；带逐 clip 引擎细节的独立运行 `G:\test\source-speed-final-models-02` 也退出 0，但这种详细日志有自身开销，不与轻量日志混算。
- 已备份并成套部署 D/G EXE+lang，收据：`G:\hjm-perf215\deploy-v42-source-handoff\deploy-receipt.json`。

**未达标部分：** 大工程并非已经立即换源；当前真实场景水合约 0.24–0.26 秒，旧目标保全/投影约 0.5–0.8 秒、末端媒体核验约 1.1 秒、完整状态指纹两次合计约 0.45 秒，整轨音频准备/同步还约 2 秒。后续应按这些数据优化，不再把整段等待一概称为“音高分析慢”。首次索引与锚点编辑未在本轮完成，不能把小录音 <1 秒外推为大型工程的响应保证。
