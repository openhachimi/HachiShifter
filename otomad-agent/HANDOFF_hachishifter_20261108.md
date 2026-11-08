# 交接：HachiShifter / 音MAD agent（2026-11-08）

写给 GPT。按优先级排列。所有改动只提交到本地分支，**不要推送**（尤其不要推到 `origin`）。

## 0. 背景与当前状态

- HCS 仓库 `D:\HachiShifter\HachiShifter-dev-latest-20261105`，HEAD 为 9af96be（你的诊断字段提交），在此之上有**未提交**改动：
  - **修复（要提交）**：
    - `src/Mld5ContinuousSource.h`：`planMld5ContinuousSource` 和 `canAppendMld5ContinuousSource` 两处，新增"时间上恰好首尾相接（`touching`）"也算合并依据。
    - `src/AudioEngine.cpp`：MLD5 连续源分桶的两处预检查（增量分桶和回退分桶），加入同样的 `touching` 条件。
  - **诊断（可以提交）**：`src/AudioEngine.cpp` 中的 `HACHI_MLD5_SESSION_TRACE=<文件>`，默认关闭，把 MLD5 连续源会话的合并结果和拒绝原因写成 JSON。
  - **实验开关（不要提交，确认后删除）**：
    - `src/backend/Mld5Renderer.cpp`：`HACHI_MLD5_FILL_UV`（把无声帧也做移调）。
    - `src/backend/McpServer.cpp`：`HACHI_MATERIAL_FACTS_DIR`（用外部分析替换素材音高分析）。
    - 两者都已证明无效，仅为本次排查保留。
- agent 仓库 `D:\HachiShifter\otomad-agent`，HEAD 为 c3662ba。未跟踪的 `pilot/labels_*.json` 是用户的盲听打分，不要删除。
- 参考工程：
  - ⑪（目前最好的 agent 成品）：`agent/runs/listen_1107_disconnect/Q_edgefade_disconnected.hjpx`，打开时加 `--roots=D:/HachiShifter/otomad-agent/library`。
  - 麦乐迪路径 teio（金标准）：用 `C:\Users\30949\Downloads\teio\teio` 的 mpd 以 MLD5 导入。它的 HCS 渲染与麦乐迪导出 `C:\Users\30949\Downloads\地黄 (2).wav` 逐采样一致。
- 用户分工：HCS 性能和卡顿由 GPT（DeepSeek harness）负责；调音（包括怎么切音符）由 DeepSeek API 负责。用户明确要求：**不要做性能和占用测试，不要打开"雨爱"工程**。

### 今天确认的结论（不要重复验证）

1. **"极短杂音打断发声"的宿主原因：接缝洞。**
   - 同一条录音切开、再断开音源后，片段失去"同属一组"的标识，MLD5 对每段单独渲染，两端各加 2.5 ms 去爆音淡入淡出，每一刀留下 8～27 dB 的音量下陷。
   - ⑪ 有 17 处这样的接缝，修复前下陷中位 15.4 dB，修复后 0.3 dB。
   - 回归：麦乐迪路径 teio 渲染逐采样不变。
   - 用户盲听：修复前 4 分，修复后 5 分。
2. **调音侧原因：小碎片没有压音量。** teio 的人类作者会给辅音残片、气声等加淡入或降音量，例如 30 ms 淡入、音量 0.083 倍；⑪ 的 302 个音全都没有做。
3. **已排除**（都测过，不要再做）：
   - 补无声帧：teio 上听不出区别，ワンダー 上反而变差。
   - 共享音高线：断开前后渲染完全一致。
   - 宿主自动音高过渡：对 agent 素材音符不生效。
   - 音量在 MLD5 内部还是之后相乘：效果等价。
   - 齿音标记：不参与渲染。
   - 用麦乐迪分析替换 HCS 音高分析：没有改善。
   - 两条路径音高线不同的主要来源是时间映射模型（麦乐迪是逐点弯曲映射，HCS 是辅音/元音两段线性拉伸），不是 HCS 的音高分析。
4. **自动检测"短杂音"的两种脚本都无效**：干净的麦乐迪渲染得分一样差甚至更差。需要定位时，请用户给出时间点，不要再写检测器。

---

## 任务 1：审查并提交接缝合并修复（最高优先级）

- 只提交 `src/Mld5ContinuousSource.h` 和 `src/AudioEngine.cpp`；`HACHI_MLD5_SESSION_TRACE` 诊断可以一起提交。删除或还原两个实验开关。
- 修复原理：两个片段在时间上恰好首尾相接（误差 ≤ 1e-9 s）时，接受为同一源会话的候选。源音频是否真的连续，仍由已有的边界时钟检查验证（容差为半个采样），因此只有同一条录音切开的片段会被合并。
- 验收标准：
  - 麦乐迪路径 teio 渲染 md5 不变（参考 `54725da5919fae3836c288ba38dda6a4`，导出设置不变时）。
  - ⑪ 渲染：会话追踪里共 132 个片段，合并后为 115 个会话，其中 32 个片段属于连续会话。
  - ⑪ 17 处首尾相接接缝的下陷均 < 6 dB。测量方法：接缝两侧 ±15 ms 内 2 ms 窗口 RMS 的较小中位数，减去接缝 ±4 ms 内的最低值。
  - 如有 MaterialBinding / Mld5 相关 smoke 测试，跑一遍。

## 任务 2：连音流程改回单轨

- 现状：`tools/legato.py` 和 Skill 流程仍把相邻音交替放在两条轨上，以便尾巴重叠。这是旧结论的残留。现已证明同一轨内可以重叠：轨道开启 `native_audio_overlap=true`（MCP `set_track`），宿主让尾巴保持自己的音高（`applyNativeSharedPitch` 里的 `holdOwnPitch`）。
- 双轨的副作用：MLD5 连续源合并只在同一轨内部生效，跨轨接缝仍会留洞。
- 要做的事：
  1. 连音流程改为单轨，轨道开启 `native_audio_overlap`，保留尾巴长度规则（tail_ratio 0.35 和 +15% 元音延伸，以现有实现为准）。
  2. 流程顺序保持 c3662ba 的约定：先拟合，再连音，再切分，最后断开音源。
- 验收：用 ⑪ 的选字和参数重做；会话追踪里不再出现跨轨接缝；用任务 1 的方法测接缝下陷；给用户做一个盲听页。盲听页可以照 `pilot/listen_wonder_seam.html` 做，音频以 blob 方式加载（label_server 不支持 HTTP Range）。启动 `pilot/label_server.py` 前先确认 8765 端口没被占用。

## 任务 3：WORLD 接缝与不同素材之间的接缝

- WORLD 渲染的同类接缝下陷更严重（⑪ 中位 27.5 dB），这次没有修。
- 不同素材首尾相接（例如两个不同音节）不能合并成连续会话，两边仍各自淡到零。
- 方向：在这种接缝处做真正的交叉淡化。让前一段多渲染约 5 ms 的尾巴（目标时长、源时长和最后一个音的时长一起延长），与后一段的淡入重叠，用 `AudioEngine::fadeEnvelope` 的 smoothstep 互补淡化。
  - 只对没有作者淡入淡出、不在连续会话内部、不是原声直出的片段生效。
  - 延长时注意源文件剩余长度。
- 验收：麦乐迪路径 teio 逐采样不变；⑪ 用 WORLD 渲染时接缝下陷 < 6 dB。

## 任务 4：给 DeepSeek 的碎片音量工具

- 人调习惯：很短的碎片（辅音残片、气声、切分出来的小段）要加淡入淡出或降低音量。
- 实现：用 `set_note` 的 `amplitude_envelope`（格式 `[[秒, dB], ...]`，从音符起点算，下限 −60 dB）。这个包络会进入 MLD5 的 noteGain，所以生效。
- **坑**：相连（未断开）的音符共用一条音量线。最后一个 −60 dB 点会一直延续，把后面的音也静音。必须在断开音源之后再设置，或者在包络末尾补一个回到 0 dB 的点。
- 在 `agent/tools.py` 的 Session 中加工具，并更新 Skill（`agent/skill/SKILL.md`），说明何时使用：时长 < 40 ms 的碎片、辅音或气声残片。
- 参考：teio 作者的片段淡入淡出和音量可从 teio 快照的片段字段读出（`fade_in_seconds`、`fade_out_seconds`、`gain`）。

## 任务 5：复现"拉伸丢辅音并报错"

- 现象：用户在 GUI 中拉伸 ⑪ 的部分素材音符，辅音丢失，并弹出 "No usable pronunciation was found. Register a material folder or a supported voicebank first."
- 已知：这条消息来自 `MainComponent.cpp` 中的素材读音选择流程（约 6607 行）。原因是 `MaterialPronunciationCatalog::index(roots)` 没有找到任何条目。agent 的素材库只在 agent 启动的进程里通过 `--roots` 注册，GUI 里没有注册。
- 推测（未验证）：拉伸素材音符时 GUI 需要按读音重新绑定素材，查不到就失败，辅音段也跟着丢失。
- 要做的事：
  1. 在 GUI 中注册 `D:\HachiShifter\otomad-agent\library` 后重试，确认报错是否消失、辅音是否保留。
  2. 如果注册后仍然丢辅音，查拉伸素材音符时的重新绑定和分段重排逻辑。可对照 MCP 的 `resize_note`：已知它不会延长素材音频，agent 侧用 `Session._rebind_extended` 补救。
  3. 至少应改为：查不到读音时保留原有绑定和辅音，不要静默丢失。

## 任务 6：选字分析的准备工作

- 用户判断：宿主问题解决后，剩下的主要是选字的质量和审美。
- 把 ⑪ 每个字导出成一张表：歌词、所选素材和片段、候选列表及各自得分、预筛结果（±4 半音和拉伸后的可用性）、移调量、拉伸比、最终音高参数（中心、漂移、颤音）。
- 输出 CSV 或 JSON，放在 `agent/runs/listen_1107_disconnect/` 下。等用户标出不满意的字后，可以直接对照。
- 参考：teio 人调的选字习惯已经整理进 picker 规则（偏好往上移调、同一个词连续取材等），见 `agent/auto_pick.py` 和 `HANDOFF_hachishifter_20261107.md`。

---

## 通用注意事项

- 构建命令：

  ```
  D:/HachiShifter/otomad-agent/tools/cmake/cmake/data/bin/cmake.exe --build build-integrated --config RelWithDebInfo --target HachiShifterNext --parallel
  ```

  如果 exe 被占用（链接错误 LNK1168），只结束自己启动的 HCS 进程。
- 渲染诊断：`HACHI_MLD5_DUMP=<目录>` 会输出每个请求的 `_req.json`、`_in.wav`、`_out.wav`、`_final.json`。
- 测试 GUI 时用 `HACHI_TEST_SETTINGS_DIR` 隔离设置，避免弹出恢复对话框。
- 每次请用户盲听前，先确认各版本的音频确实不同（md5 不同、差值足够大）。
- 结论以用户盲听为准，频谱距离等客观指标只作参考。
