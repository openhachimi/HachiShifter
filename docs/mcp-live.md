# MCP 连接当前编辑器窗口（0.31）

## 关联一条 Codex 桌面对话

1. 打开右上角「AI 对话」。已关联时可以直接继续提问。要选择其他对话，点击标题下的「切换」。独立模式时点击「关联 Codex 对话」。
2. 从当前账号本机最近 60 条中按标题或 ID 筛选，或粘贴 UUID、codex://threads/… 链接。点击「确认关联」。如已配置工作区预设，可用预设按钮选回该对话。仅选择和浏览时不会向模型发起对话。
3. 标有「桌面」的是从指定对话加载的提问和最终文字答复。首次读取近期 16 轮，点「更早消息」逐页回看。侧栏显示且空闲时约每 15 秒刷新，发送前也会刷新。上下文取合并后最近至多 36 条、约 18,000 字符，单条最多取 5,000 字符。可要求继续回看更早的聊天。这里共享的是文字，不含截图、音频、工具输出或模型内部状态。历史只能帮助理解本轮需求。
4. 侧栏回复后，在对应的 Codex 桌面对话里说「读一下编辑器侧栏刚才的对话，接着处理」。本工作区的 Agent 可执行下面的命令读取已保存的记录。桌面聊天框不会自动插入侧栏消息。桌面会话和编辑器各自保持独立的工具权限、当前任务和撤销状态。

```powershell
& .\HachiAI.ps1 chat -Limit 20
```

脚本优先使用 CODEX_THREAD_ID。有该环境变量时拒绝其他会话 ID。普通 PowerShell 窗口中可通过 -ThreadId 指定目标。编辑器关闭后仍可从本机读取。关联 ID 记录在当前用户的 %APPDATA%\HachiShifter\AI\linked-chat.json。每个对话的侧栏文字独立保存在同目录 shared 下以 UUID 命名的 .jsonl 文件内，最多保留 200 条、总大小 8 MiB。不要随工程配布这些本地文件。桌面端历史按需读取，不复制到该文件。

「独立对话」和「解除关联」会停止共享并断开原有侧栏模型会话，不删除之前保存的记录。切换工程后重置编辑目标，当前关联仍保留，后续消息会继续共享。处理不相关的工程前可切回独立模式。关联时若无法读取指定对话，消息不会自动转往其他对话。

## 在编辑器里聊天

1. 本机安装官方 Windows 版 Codex 桌面包并登录。为防止误启同名程序，编辑器只使用系统登记的官方桌面包。打开 HachiShifter，单击右上角「AI 对话」，或从「视图」菜单打开。左边缘可以拖动，宽度会保存。关闭侧栏时任务仍可在后台继续。再次点击「AI 对话」展开。
2. 在钢琴卷帘选好音符，输入要做的事。按 Enter 发送，Shift+Enter 换行。可先试「检查选中音符的衔接，先别改」，或「把第一个音的增益调到 0.8，生成前后试听」。原生调音试听要求单轨、有原声、范围不超过 30 秒。渲染成功后在侧栏点击 A 或 B，按钮使用本地音频。
3. 默认在侧栏点「允许一次」才会执行对应操作。勾选「本次直接调音」只对当前消息有效，限已选音符的原生调音提交、移调、音高曲线及滑音，改选区、改曲速、撤销、换素材、切换整轨变调算法等仍会确认。操作前检查当前工程和选区，批准前发生变更时，核对后重新发送。已应用的编辑用编辑器撤销。
4. 「停止」会结束当前 Codex 连接，已应用的修改保留，已有文字仍可见。停止、断线后重新发送会开始新的模型上下文。「新对话」清空记录。切换工程或退出编辑器后结束独立会话。聊天不写入工程。关联模式可重新读取先前的文字。
5. 发送时通过本机 Codex 的登录使用在线模型，会向该服务发送输入的文字、已关联的近期聊天文字和工具返回的工程信息（例如歌词、音符、素材名），消耗相应账号额度。侧栏不上传音频文件。常规编辑不启动 Codex。若不可用，请检查登录状态和 Codex 版本。

<a id="allow-all"></a>

### 本对话允许所有操作

批量调音时，在输入框上方勾选「本对话允许所有操作」。如果正在等待确认，开关就在「拒绝」和「允许一次」下方，勾选会立即执行当前请求。此后同一工程、同一侧栏对话中的所有可用操作都会直接执行，包括改选区、画音高线、切换整轨算法、改曲速和撤销。无需每条消息重新勾选。

取消勾选后，尚未执行的修改会重新请求确认。若要终止任务，点「停止」。已执行的修改可用编辑器撤销。收起侧栏不影响任务或勾选状态。新建或更换对话、解除关联、切换工程、停止、断线或退出后自动关闭。授权不会传给桌面会话或其他窗口。

画音高线时，`set_pitch_curve` 的 `time_seconds` 采用音符内秒数。例如连续两个半秒的音符，两条线都从 0 画到 0.5。每个点的 `midi` 是绝对目标音高。

### 后台与前台

编辑器侧栏与外部 PowerShell 脚本默认使用后台方式，不模拟鼠标或键盘。后台选材保留候选查询、试听和采用，手动复核 editor_review_material 返回 FOREGROUND_REQUIRED。确实需要打开手动候选窗时，外部脚本可加 -Interactive。侧栏只提供编辑工具的子集，不能通过它浏览文件、任意导入、保存覆盖工程或运行命令。

## 本机 0.31 的连接方式

先打开 HachiShifter Next 和要处理的工程。AI 可以使用当前安装目录的 `HachiAI.ps1`，也可以把同目录的 `HachiShifter Next.exe` 作为 stdio MCP 服务，启动参数为 `--mcp-live-background`。不需要在电脑上另装模型，也不会自动把音频发往线上。要把音频交给外部服务，先取得用户许可。

在编辑器所在目录打开 PowerShell，以下调用只读。第一条列出窗口，有多个窗口时给后续命令加 `-Session $id` 明确选择。工具不会猜测目标，也不会自动重试写入。

```powershell
& .\HachiAI.ps1 sessions
& .\HachiAI.ps1 editor_status
& .\HachiAI.ps1 native_workflow_status
& .\HachiAI.ps1 editor_selection
& .\HachiAI.ps1 native_tuning_inspect '{"samples":9}'
& .\HachiAI.ps1 tools
& .\HachiAI.ps1 schema '{"name":"native_tuning_preview"}'
```

`HachiAI.ps1` 默认等待后台任务结束，检查嵌套的错误结果。传 `-NoWait` 可先取得任务号，传 `-InputFile 参数.json` 可从 UTF-8 文件读取参数。脚本只使用本机进程，通过程序目录定位 EXE。客户端也可以直接使用下文的配置。配置示例中的路径要指向安装后的程序。

## 用选中的两个音做一次试调

选中一条有原声的原生调音轨上的音符。这个例子把第一个音的线性增益改为 0.8，先试听，不写工程。操作前读取当前选区和修订号。脚本没有替你设置确认参数，过期时应重新读取工程并检查差异。

```powershell
$selection = & .\HachiAI.ps1 editor_selection | ConvertFrom-Json
if ($selection.total -lt 1 -or !$selection.notes[0].native_tuning_note) { throw '请选择原生调音轨上的普通音符' }
$guard = @{
    session_id = $selection.session_id
    document_id = $selection.document_id
    expected_revision = $selection.revision
}
$request = $guard + @{ edits = @(@{ note_id = $selection.notes[0].id; gain = 0.8 }) }
$preview = & .\HachiAI.ps1 native_tuning_preview ($request | ConvertTo-Json -Depth 8 -Compress) | ConvertFrom-Json
$token = $guard + @{ preview_id = $preview.preview_id }
$compare = & .\HachiAI.ps1 native_tuning_audition ($token | ConvertTo-Json -Compress) | ConvertFrom-Json
$compare.before
$compare.proposed
```

试听文件是临时 WAV，建议在同一窗口仍打开时听取。先比较两份声音，只有用户决定采用方案后才执行下面一行。每次提交可一次撤销，令牌只用一次。出现过期、选择改变或任务失败提示时，检查当前状态再重新规划。

```powershell
& .\HachiAI.ps1 native_tuning_commit ($token | ConvertTo-Json -Compress)
```

<a id="psola"></a>

## 367 · 对比当前算法与 PSOLA

在原生调音轨左侧的算法菜单选择 **PSOLA**，或在「设置 → 文件导入」更改新素材的默认算法。可移动音符和分段线、编辑音高线、颤音、响度、共振峰、呼吸及张力。未调整的原声可以直接回放。想比较效果时，请先在一段有声的素材上移调或修改时长。气声导出取非周期分量，包含清辅音。

实现沿用《鼠鼠江南》制作时的变调方法，由编辑器已有的源音高辅助定位脉冲。旧脚本手工指定的旋律、颤音和漂移不额外写入工程，用户仍能编辑这些参数。

在一条原生轨上选中几个已绑定录音的音符，可以在侧栏说「对比选区现在的声音和 PSOLA，先只试听」。`native_workflow_status` 的 `tracks[].engine`、`editor_selection` 的 `notes[].engine` 可核对当前引擎。PSOLA 的标识符是 `psola`。已经使用 PSOLA 时可以换一个算法比较。

`native_engine_preview` 创建一次性预览。可选 `psola`、`mld5`、`mld3`、`mld3-smooth`、`llsm2` 或 `world`。选区只决定试听区间，**采用方案会切换整条原生轨的算法**，和界面选择共用拉伸与连续源策略。只勾选「本次直接调音」时，切换仍须确认。勾选「本对话允许所有操作」后直接切换。两种情况下都可一次撤销。未选音符时只能明确指定当前聚焦的原生调音轨，不能生成试听文件。

```powershell
$selection = & .\HachiAI.ps1 editor_selection | ConvertFrom-Json
if ($selection.total -lt 1) { throw '请先选择有原声的原生轨音符' }
$guard = @{
    session_id = $selection.session_id
    document_id = $selection.document_id
    expected_revision = $selection.revision
}
$request = $guard + @{ track_id = $selection.notes[0].track_id; pitch_algorithm = 'psola' }
$preview = & .\HachiAI.ps1 native_engine_preview ($request | ConvertTo-Json -Compress) | ConvertFrom-Json
$token = $guard + @{ preview_id = $preview.preview_id }
& .\HachiAI.ps1 native_tuning_audition ($token | ConvertTo-Json -Compress)
```

只有用户明确要求切换整轨时才用此令牌调用上面的 `native_tuning_commit`。再次预览会替换令牌，修改工程或选区后需重新预览。独立工程和实时 MCP 的 `set_track` 也接受 `pitch_algorithm="psola"`，会直接改轨，侧栏不开放这个通用命令。

## 364 新增的 19 个实时工具

| 任务 | 调用方法 |
| --- | --- |
| 查看工作状态 | `native_workflow_status` 列出含空轨的轨道、引擎、绑定和待分析数。先用 `editor_selection` 确认用户选区。跨轨只读用 `editor_query` 并传 `scope=project` 和 `note_ids`，实际选中须在同一可见轨道。 |
| 从参考谱建调音音符 | `native_materialize_reference` 提供一条其他轨道的音符 ID 和原生目标轨 ID，首次调用建立对应。复用已建音符，保持不同 ID，不复制原音，不改变参考谱。 |
| 检查原生调音 | `native_tuning_inspect` 对音符内 MIDI 曲线采样，给出源音高、手绘和素材风险。曲线不代表渲染后实测 F0。 |
| 生成调音方案 | `native_tuning_preview` 调整 gain、breath、tension、formant_semitones、modulation、drift。增益为线性值。仅本机已有的参数可调。 |
| 生成音高与音量曲线 | `native_curve_preview` 使用音符内秒数、绝对 MIDI 和增益 dB。音高为局部笔画，音量包络为整条替换。`native_glide_preview` 对完整选中的已启用虚拟组生成相邻音符的过渡，使用本机音符曲线，覆盖手绘需明确授权。 |
| 试听与采用 | `native_tuning_audition` 对单条有效原生轨渲染前后 WAV，最长 30 秒。audio_changed 只说明波形有区别。`native_tuning_commit` 校验令牌、文档、修订号与选区。 |
| 选择素材 | `native_material_picker` 打开所选单音的候选框，`native_material_candidates` 查看排名或最终状态，`native_material_action` 用候选 ID 试听、采用或关闭。选后查询 committed 或 unchanged，再核对实际绑定。`editor_review_material` 提供原绑定 ID 供用户手动复核。 |
| 听取与标注 | `material_listen` 读取素材管理器中选中的录音，或对应单个已选音符的原音，最长 30 秒。先听 WAV，按原录音绝对秒数调用 `material_annotation_preview`。只有确认后才调用 `material_annotation_commit`，保存独立的托管版本。能量提示只能辅助找位置。 |
| 跨工程复用 | `material_collection_list` 按名或标签查找，`material_collection_save` 保存原音 raw、分段 segmented 或调音 performance。确认后才保存。默认托管副本，引用文件发生变化时拒绝复用。`material_collection_audition` 导出临时试听，`material_collection_place` 放入指定原生调音轨，可撤销。 |

完整调用参数见 [当前窗口的 92 项工具定义](mcp-live-tools.json)。这是从本机编辑器的 tools/list 导出的实时接口快照。下文的 `--mcp` 为独立工程服务，不能用它替代当前窗口操作。

先启动最新版编辑器，打开需要编辑的工程，再启动 MCP 客户端。此模式操作窗口里的真实工程、选区、撤销历史和音频引擎。连接端是一个独立的 stdio 代理进程，不会另建空白工程。

```json
{
  "mcpServers": {
    "hachishifter": {
      "command": "C:/HachiShifter/HachiShifter Next.exe",
      "args": ["--mcp-live"]
    }
  }
}
```

可将以上配置存入支持该格式的客户端。原 `--mcp` 保留为无界面的独立工程模式，旧批处理脚本不用修改。

## 窗口选择

- 只打开一个窗口时自动连接；多个窗口时不会猜测目标。
- 用 `"HachiShifter Next.exe" --mcp-list-sessions` 获取窗口列表，然后使用 `--mcp-live --session=列表中的session_id`。
- GUI 子系统没有控制台，需要从客户端管道读取输出。PowerShell 可用 `& '完整EXE路径' --mcp-list-sessions | Out-String`。
- 每个代理连接后固定绑定这个窗口。窗口关闭或崩溃后返回连接错误，不会转去修改其他工程。崩溃窗口的心跳最多约 15 秒过期。
- 本地临时目录 `HachiShifter-MCP/<随机会话ID>` 用作进程间邮箱，不开放网络端口。正常关闭自动清理本窗口目录。意外退出留下的目录不参与过期会话连接。

## 推荐调用流程

1. `initialize` → `tools/list`。
2. `editor_status` 获取 `session_id`、`revision`、工程文件、是否未保存、当前选区、播放/渲染状态。上方轨道区的框选通过 `selected_clip_ids` 和 `selected_track_ids` 返回；单数的 `selected_clip_id` / `selected_track_id` 仍表示当前焦点，下方音符选区仍使用 `selected_note_ids`。
3. **优先调用 `editor_selection {}` 读取当前选区**：直接返回歌词、音名（C4 = MIDI 60）、音高、起止时间、时长、所属轨道和稳定音符 ID，以及逐音符文字摘要。只读取真实选区，不会因空选区而返回整轨。`editor_query` 仍默认仅读取选中音符。`scope="project"` 读取工程；可组合 `track_id`、`from_seconds`、`to_seconds`、`offset` 和 `limit`（最多 256）。时间范围使用工程绝对秒数，返回 `project_start_seconds`。`include_curves=true` 才返回密集曲线。
4. 写入时传 `expected_revision`，使用刚读取的修订号；可附 `session_id` 再校验窗口。修订号不符时返回 `STALE_REVISION`，不覆盖新编辑。
5. 耗时命令返回 `job_id`，用 `editor_job_status` 查询到 `completed` / `failed` / `cancelled`。还要检查 `result.isError`。接收任务不代表已完成。
6. 用 `undo` / `redo` 操作窗口的同一份撤销历史。

普通编辑在草稿上执行，成功后一次写入工程；校验失败不产生部分修改。`editor_batch` 将最多 128 个普通工程编辑合并成一个撤销步骤，任何子命令失败则整批不写入。批量命令不接受导入导出、文件操作、播放或长时间推理。

```json
{
  "name": "editor_batch",
  "arguments": {
    "expected_revision": 12,
    "commands": [
      {"name": "set_note", "arguments": {"note_id": "实际音符ID", "label": "bang"}},
      {"name": "transpose_note", "arguments": {"note_id": "实际音符ID", "semitones": 2}}
    ]
  }
}
```

## 按选区读取（029）

在钢琴卷帘中点选一个音符，或按原有方式多选/框选，然后让模型“读取现在选中的音符”。模型应调用 `editor_selection`，无需打开或解析 `.hjpx` 文件。每次调用读取当时窗口中的真实选区，包括未保存的修改。

```json
{"name":"editor_selection","arguments":{}}
```

默认最多返回 64 个音符，按工程时间排列，同起点按轨道/片段/音符顺序排列。`total` 是选区总数，`returned_count` 是当前页数量；如 `next_offset` 非 null，用相同工具带上该 offset 继续读取，直到为 null。最多可设置 `limit=256`。`range` 是所有返回范围内音符的起止包络，`tracks` 列出涉及的轨道；它们不是连续框选区域，范围内未选中的音符不会被带出。

`notes` 每行包含 `id`、`lyric`/`label`、`pitch_name`、`midi`、`duration_seconds`、`track_id`/`track_name`、`clip_id`、`project_start_seconds`、`project_end_seconds`、DS 标记与读音覆盖。`summary` 提供当前页逐音符文字摘要。`start_seconds` 是相对片段的时间，工程绝对时间请使用 `project_start_seconds` / `project_end_seconds`。需要选中音符的 pitch、参考线、FLAG 等细节时，传 `include_curves=true`；曲线横轴是音符内秒数。

资源 `hachishifter://editor/selection` 提供同样的默认第一页；超过 64 个时继续用工具分页。资源与工具列表均优先展示选区入口。工程整体读取保留为显式 `project_snapshot` 或 `editor_query {"scope":"project"}`，不改变旧接口含义。

读取不会改变选区、工程、撤销历史或播放状态；`revision` / `session_id` 可用于随后的编辑校验。选区变化不会改变工程修订号，因此用户重新选择后应再次读取，不要沿用旧的音符列表；分页期间也应保持选区不变。

## 窗口与文件

`editor_select` 更改真实选区和焦点；`note_ids: []` 清空选区。空选区查询不会变成全轨查询。旧 `utau_render_selection` 只选择渲染范围，保留旧接口含义。

`project_save` 同步收集已完成的 DS 预测，更新 Ctrl+S 的文件路径与已保存状态，并迁移工程旁 DS 缓存。打开工程、新建工程和替换工程的 Melodyne 导入会重置选区、播放位置和缓存会话。工程未保存时，先保存，或在明确放弃当前修改时传 `discard_unsaved=true`。

导入在后台处理，完成后校验修订号；如果你在导入期间继续编辑，过期草稿会被丢弃。任务取消保证不再提交草稿，但已完成的外部文件写入不自动回滚。不要自动重试结果未知的写操作，先查询工程/文件状态。

活动模态对话框存在时拒绝编辑指令，避免与对话框中的编辑冲突。普通读操作、停止播放与取消任务仍可使用。

## DS 专用接口

先用 `editor_select` 聚焦音源轨道与音符。

| 工具 | 含义 |
|---|---|
| `ds_capabilities` | 后台读取当前 DS 音源能力、参数范围和支持状态 |
| `ds_query_phonemes` | 在完整乐句上下文中预测音素，但默认只返回选中音符；`whole_track=true` 返回整轨 |
| `ds_generate_pitch` | 调用与界面相同的局部 pitch 重生成；保留偏移及未选区域 |
| `ds_generate_parameters` | 调用与界面相同的预测实参重生成；保留 FLAG 偏移 |
| `ds_set_pitch_offset` | `points=[[音符内秒数,半音偏移],…]`；空数组恢复零偏移，不改变原始虚线 |
| `ds_set_parameter` | `flag` 如 BREC；`layer=actual/offset`；`points=[[音符内秒数,值],…]` |
| `ds_set_pronunciation` | `note_id` 和 `text` 设置读音覆盖，空字符串恢复自动转换，清除旧时长上下文 |
| `ds_set_timing` | 写入音素起点覆盖；使用查询返回的 `context`、`tokens` 和对应 `starts`，null 恢复预测 |

局部重生成要求实际选中音符；只有显式 `whole_track=true` 才重生成整轨。选择必须属于当前 DS 轨道的有效片段。完成后可 Ctrl+Z 撤销。

实参支持 ENE/BREC/TENC/VOIC 中音源实际支持的项目。偏移使用音源暴露的 DS 参数；实际值和偏移单位不同，例如气声实参是 dB，气声偏移是 -100..100。不会把偏移曲线写成实参，也不会覆盖预测参考。参数超出内部有效范围时按编辑器规则限制。

音素查询每行有 `note_id`、`context`、`tokens`、`index`、`note_start`、`start`、`end` 等。写入的 `timing` 为 `{context,tokens,starts}`；`starts` 长度对应 tokens，数值是相对音符起点的秒数，某项为 null 表示保留预测。修改歌词或读音后必须重新查询上下文。此接口只能调节音源本身的音素划分，不会将 ang 强制拆成 a/ng。

## 试听与导出

`render_prepare`、`transport_play`、`export_wav` 返回后台任务 ID，播放准备仍校验试听选区。导出在独立会话中准备，改变当前选区不影响导出。若渲染期间工程内容发生相关变化，旧任务仍会报告版本冲突。`transport_stop` 立即停止并取消待开始的 MCP 播放。

`export_wav` 支持 `channels`（1/2）、`sample_rate`（8000..192000；0 跟随设备）、`bit_depth`（16/24 PCM、32 浮点），以及原有轨道和起止范围。默认双声道、设备采样率、24 bit。

`editor_cancel_job` 取消等待或拒绝尚未提交的草稿；DS 推理使用现有可取消任务机制。已导出的文件不自动删除。

## 验证

自动化测试：`juce/tests/mcp_live_smoke.py <EXE> <测试输出目录> [DS测试工程] [测试音源目录]`。测试创建独立窗口并按 session_id 连接，不操作用户已有窗口；覆盖选区、修订号保护、批量原子提交、撤销、保存重开、多窗口隔离、播放和 WAV 格式，以及可选的真实 DS 功能。


028 验证：62 个窗口模式工具；38 项窗口与真实 ZhiBin DS 联调检查通过（另含 100 次连续邮箱请求）；旧模式 schema 检查无问题，文件范围检查 16 项通过，导入/编辑/撤销/保存重开 12 次调用通过。

旧的 `juce/tests/mcp_smoke.py` 全量脚本在 `add_note` 步骤返回 `No compose clip accepts the note`；修改前的配布 EXE 与本次 EXE 均复现。该已有失败不记为本次通过项，另以上述独立模式回归验证本次改动。

029 验证：63 个窗口工具；54 项实际窗口与 ZhiBin DS 联调检查通过（另含 100 次邮箱请求）。覆盖选区优先发现、单选、多选、空选区、实时更新、跨轨道排序、非零片段起点、范围过滤、分页、资源读取、无副作用、DS 曲线精确读取与局部重生成；同一工程的旧模式完整 JSON 与更新前配布 EXE 完全一致。

## HAMOOD（030）

新增 `hamood_preview`（只读）与 `hamood_generate`（一次撤销的生成操作）。默认当前轨道选区，整轨需显式 `whole_track=true`；支持自动/分段/手动调性、多声部和 DS 唱法保留。参数说明见 [HAMOOD 使用说明](hamood.md)。

032：手动模式支持 `manual_sections: [{start_bar:1,end_bar:8,tonic:0,minor:false}, ...]`，按标尺小节指定独立调性。结束小节包含在范围内，必须覆盖目标音符起点且不能重叠。参数类型及每行必填字段先校验，失败不修改当前工程。自动分析使用整条源轨上下文，选区仍只限制生成音符；输出新增小节范围、候选分数、`analysis_note_count` 与 `mixed_tonality`，存在歧义时应结合用户意图确认调性。


## 伴奏音频分析（036）

新增 `hamood_analyse_audio`（异步分析与缓存）、`hamood_audio_context`（按选区 / 范围读取）、`hamood_alignment_preview`（只读拍点相位对齐预览）。`hamood_preview` / `hamood_generate` 支持 `audio_clip_id` 与 `minimum_chord_score`，在当前片段位置参考伴奏和弦生成独立声部。需要本机分析运行时，详见 [伴奏分析说明](hamood-audio.md)。


## HAMOOD 工程资料（055）

`hamood_get_context` 读取当前工程保存的调性设置、手动调性分段、和弦、段落及人工确认状态；`hamood_set_context` 提交完整资料对象，需要 `expected_revision`，支持一次撤销。先读取并保留无关条目，再修改所需内容。资料随工程保存，GUI 与 MCP 共用。

`hamood_preview` / `hamood_generate` 的省略参数继承已保存设置，显式参数优先；整轨处理仍须明确 `whole_track=true`。已确认和弦不会被重新分析覆盖。详细字段与时间单位见 [HAMOOD 使用说明](hamood.md#工程资料055)。

`editor_status` 同时返回 `selected_note_count` 和 `selected_region_count`，用于检查当前多区域音符选区。


## OTO 高级包络（056）

`set_note` 的 `tail_fade` 字段可设为 `off`、`linear`、`smooth`，作用于普通 UTAU / 界·UTAU / 谋·UTAU 的 OTO 最后分区。`editor_selection`、`editor_query`、工程快照返回该设置；DS 无 OTO，不接受此效果。原手绘包络和 FLAG 保持独立，多音符修改可通过 `editor_batch` 合并为一次撤销。详见 [高级包络使用说明](advanced-envelope.md)。


## 尾段淡出细节（057）

`set_note` 增加五个可选数值字段：`tail_fade_start_percent` / `tail_fade_end_percent`（在 OTO 尾段内的起止比例，0–100，间隔至少 0.1%）、`tail_fade_start_gain_percent` / `tail_fade_end_gain_percent`（相对原包络的振幅倍率，0–200，结束倍率不得大于起始倍率）、`tail_fade_curve_power`（0.25–4，默认 1）。省略的字段保留当前值，单独设置细节不改变开关和形状；`off` 保留细节以便重启。模式和细节在同一请求中整体校验，失败不会部分修改音符，选区与工程快照返回全部字段。


### 058 · UST 编码与保真交换

`import_ust` 增加可选 `encoding`。新增 `export_ust(path, track_id, encoding?)`，保持原编码为默认行为；支持 auto、UTF-8、Shift-JIS、GBK、Big5、GB18030。当前窗口写入类接口仍需要 expected_revision，导出本身不修改工程。支持原始未知字段、空值及未启用音高数据随 HJPX 留存；完整规则见 [UST 保真说明](ust-fidelity.md)。
