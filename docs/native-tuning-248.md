# 原生音符工作流与 AI 辅助调音 · 248

适用于当前 dev 构建的原生轨。安装版未更新。已验收声音的工程生成和试听环境见 [247](acoustic-247.md)，不要将其与无环境开关的默认音色混淆。

## 编辑器中的一条完整路径

1. 在素材管理器登记素材文件夹，检查录音、发音名和区间。工程素材注册是另一项显式操作：复制已有录音并建立可复用标注，不把每一次调音复制成全库标注。相同录音的相同源标注可共享；不同标注按音频变体 ID 加区间 ID 区分。未确认的分组不推断成发音。
2. 导入谱面到原生轨。灰色谱面参考层只读且不发声，调音轨可编辑。音频参考轨是另一种角色，可用于编辑时比听，受静音/独奏限制，不要把谱面参考当作有声轨。
3. 在调音轨钢琴窗右击参考音符，选择“放入调音轨并选择素材…”。复用已有调音音符或新建，试听候选后确认；取消选材保留已放置的音符。放置与选材是两次独立操作，各自可撤销。批量操作用参考音符菜单的自动选材，选定登记目录后核对候选。不要用改歌词代替换源。
4. 在钢琴窗编辑音高中心、漂移、调制、力度或局部曲线。仅本音的标注覆盖与素材库原标注分开；手动拆分 VC 的两个物理片段使用同一逻辑目标。需要保留原作者曲线时，不要自动重建整组滑音。
5. 对照试听，确认后另存工程，重开核对参考配对、音符与素材身份，最后导出 WAV。

## Live MCP

打开编辑器后以同一构建的 `--mcp-live --session=<session_id>` 连接指定窗口，不是离线 `--mcp`。先 `initialize`、`tools/list`。读 `editor_status`，对写操作传当时的 `expected_revision`，对本节 native 写操作也传 `document_id`。不要用刷新版本号强行重试过期预案。

- `native_workflow_status` 列出轨道角色、配对、绑定、未解析和待分析计数，包括空调音轨。`editor_selection` 只读选区，`next_offset` 翻页；无选区不扩张。仅获准查询全谱时用 `editor_query` 的 `scope=project` 和 `track_id`。
- `native_materialize_reference`：传调音轨 `track_id` 和 1–128 个对应参考 `note_ids`，返回可复用的目标 ID。`editor_select` 单选目标后 `native_material_picker` 传 `note_id`。这是非模态的选材会话，不是 `editor_review_material` 人工换源弹窗。
- `native_material_candidates` 传 `document_id,picker_id`，等 `ready`，用 `offset,limit` 翻页。`annotated_pitch_semitones` 是标注，不是实测 F0。`native_material_action` 携同一 picker 和 `candidate_id`，`action=audition` 试听源，确认后 `choose`，或 `close` 退出。`applying` 不是成功；复查候选会话直到 `committed/closed/failed`，重新查询绑定。不要传任意磁盘路径代替候选。
- `native_tuning_inspect`：当前选区的音符自身音高、清浊节点证据、移调提示、局部覆盖及连接组。`own_pitch_midi` 为共享滑音与表达预算之前的音符曲线，不能当作实际音频 F0。`groups[].selected_member_ids` 不泄露未选音符。
- `native_tuning_preview`：1–128 个不重复的已选原生音符。`edits` 例如 `[{"note_id":"<id>","gain":0.9,"breath":0.08}]`。线性增益 0–4，气声 0–1，紧张度 −1–1，共振峰 `formant_semitones` ±12，`drift` 和 `modulation` 0–2，`body_residual_scale` 0–1。保护手绘音高。未列出的字段不改。
- `native_curve_preview`：1–64 音符，每条曲线 2–256 点，总计最多 4096 点。`edits` 示例 `[{"note_id":"<id>","pitch":[[0,60],[0.1,60.25],[0.2,60]],"amplitude_db":[[0,-4],[0.2,-1]]}]`。严格递增、音符局部秒数、绝对 MIDI；音高局部笔画保留原边界，力度包络为完整替换，−60 至 +12 dB。不可用此工具覆盖 VC 或参考轨。
- `native_glide_preview`：只选一个完整已启用虚拟组，含 VC，传 `group_id,amplitude`（大于 0 且不超过 1）。已有连接控制点需用户同意后才可传 `replace_controls=true`。此项不授权覆盖受保护的音符曲线。分组过长需分开审核，不能强制穿过无声区。
- 三类预览共用一个 `preview_id`，新预览替换旧预览。`native_tuning_audition` 带该 ID 和可选 `context_seconds`（每侧默认 0.3 秒），返回 `job_id`；以 `editor_job_status` 查询，检查 `state`、`result.isError` 后解析 `result.content[0].text`。结果含临时目录下的 `before` 和 `proposed`。只渲染单条未静音 MLD3/5 调音轨，含上下文最多 30 秒，不含伴奏。可用 `editor_cancel_job` 请求取消。不要并行发起其它重型任务。
- 听验批准后，`native_tuning_commit` 传同一 `document_id,expected_revision,preview_id`。单次撤销，不能重放；文件、修订、选区改变则重新预览。复查 `editor_selection` 和 `native_tuning_inspect`。`undo/redo`、`render_prepare`、`transport_play/stop`、`project_save`、`export_wav` 走现有窗口入口。预案不是永久存档，临时试听不会自动替换工程。

## 测试与边界

Windows Node 测试：`node juce/tests/native_tuning_live.mjs EXE 原生片段工程 新目录 小型ka测试库 手绘多跳测试工程`。后两项可选；完整验收使用 `main-material-cycle` 的三个 ka 候选副本和 `native-virtual-hop-curve` 的手绘三音组。原生片段需有两个可编辑的已绑定音符及受保护的手绘组。仅启动自己的窗口，临时设置、文件及会话隔离。

实测两音混合曲线预案与提交后同范围导出为 38800 帧，PCM SHA-256 同为 `9f67fdbf18539a732f1abd3f79b648d73fca135223d25a5048643f148aa84b7a`，与修改前不同。另测重复提交、越界编辑、空选区、手绘保护、撤销、重开、素材选择、分组滑音；注册缓存用受控测试载荷验证复用，不代表重新分析整库。只核实了源试听请求成功及离线波形，不替代人工设备听验。开发过程中对 247 三份验收音频做过同开关整曲哈希复核，三份一致。
