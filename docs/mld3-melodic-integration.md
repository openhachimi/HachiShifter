# 原生 MLD3 和 MLD5 的使用与接缝诊断

## 切换算法

选中原生调音轨，在下方调音区左上角选择 **MLD**。右侧的 **MLD5**、**MLD3 清脆**、**MLD3 平滑** 三项只能勾选一项。首次使用默认勾选 MLD5。切换到其他算法再切回时，每条轨道恢复上次的选择。保存再打开工程也会保留。已有工程按原来保存的算法打开。

导入 Melodyne 的默认选项可在 **设置 → 文件导入** 单独选择。导入修复只影响新导入的音符，不会清除历史包络。

两种 MLD3 模式都使用音符的时间映射、源音高、目标音高和共振峰。清音随原始素材时间读取。响度、呼吸、张力由编辑器处理。虚拟连接组保留原来的音高线和用户淡化。交接已经由另一边接手时取消额外淡化，零宽交接的自动保护最多 0.6 毫秒，外露边缘仍保留保护。

| 界面 | 工程与 MCP 键 | 导入设置编号 | 内核 |
| --- | --- | --- | --- |
| MLD5 | `mld5` | 1 | MLD5 |
| MLD3 清脆 | `mld3` | 5 | Case 5 |
| MLD3 平滑 | `mld3-smooth` | 13 | Case 6 |

本次参考 openhachimi/HachiShifter dev 提交 6ffd3f3。本地工程使用独立的内核编号。工程 A4 在原生轨投影阶段换算，渲染器按 440 Hz 基准读取投影结果。未加入复音分离、倒放或波表处理。

## 从编辑器诊断

1. 在原生调音轨选中接缝两侧音符，右键选 **MLD5 接缝诊断…**，也可从 **编辑** 菜单进入。未选音符时，窗口取播放位置附近的范围。一次只检查当前原生轨道。
2. 确认工程时间的起点、终点，点 **开始诊断**。单次最长 10 秒。重新框选后点 **使用当前选区** 更新范围，再运行一次。切换对照引擎或试验项后也要重新运行。标题栏下的轨道名、引擎和时间显示上次成功的结果。
3. 在 **接缝位置** 切换相邻片段。金色区域代表实际重叠，单线代表直接相接。切换 **试听内容** 可听区间混音、各片段混音前和增益后的声音。点波形可从指定位置播放。播放诊断音频时停止工程播放。
4. **导出诊断文件…** 在所选目录新建独立的 MLD5-Seam 文件夹，包含 WAV、JSON 和日志。另一次导出会另建文件夹。工程快照不会随界面导出。报告可能包含音源绝对路径、歌词和录音片段，分享前请核对内容。

**怎样读结果**　相关性接近 −1 时两侧可能互相抵消。叠加增益是实际叠加能量相对两路独立能量之和的分贝差。直接相接时，边界跳变取前音末样本与后音首样本的绝对差。接缝前后电平取各自最多 5 毫秒，窗口外缺少样本时会显示 −inf。建议结合波形和试听判断。整段只有一个合成片段时仍可试听，内部音符边界没有独立混音数据。

**怎样做对照**　默认勾选 MLD5。在 MLD 下可另选 MLD3 清脆或 MLD3 平滑。也可从引擎列表选择 WORLD 或跟随工程。严格清音保护、合并连续源、VC 浊音对照和采样率改变此次诊断的基准。相位对照、交接延续对照只有在存在合适接缝时才多生成一份试验混音。建议一次只改一个选项。相位试验依据周期证据限定修改范围，并复查实际立体声的跳变和短时能量。被拒绝的试验不会出现在试听列表。

运行时采集当前工程内存中的编辑内容，在独立进程中渲染。取消保留上一次已完成的结果。工程发生修改后按提示重新运行。切换工程或关闭窗口会清理这次的临时文件。诊断不修改音符、合成设置或原始 WAV。

## 比较同一交接

在编辑器目录里打开 PowerShell。下面的工程和目录请替换成实际绝对路径。诊断区间使用工程时间，最长 10 秒。每次指定一个新的输出目录，命令不会保存或覆盖工程。

```powershell
$editor = Join-Path (Get-Location) 'HachiShifter Next.exe'
$project = 'D:\歌曲\示例.hjpx'
$env:HACHI_SEAM_TRACK = '主唱'
& $editor --render-native-seam $project 3.5 4.5 'D:\检查\MLD5' off mld5
& $editor --render-native-seam $project 3.5 4.5 'D:\检查\清脆' off mld3
& $editor --render-native-seam $project 3.5 4.5 'D:\检查\平滑' off mld3-smooth
Remove-Item Env:HACHI_SEAM_TRACK
```

- 轨道筛选可用名称或 ID。省略环境变量时检查工程里的原生调音轨。最后两个参数省略时按工程原设置运行。支持 .hjpx 和能找到原始音频的旋律 .mpd。区间只截取输出音频。准备时保留完整源片段和通过音高连接、虚拟连接组关联的片段。
- `render.wav` 是实际混音。每个 `owner-数字.wav` 的左声道为片段混音前的单声道信号，右声道为实际淡化、音量和声像处理后取的单声道信号。两个声道供对比，不是左右声场。分量取自在总线限幅之前。
- `report.json` 包含工程校验值、采样率、算法、片段、淡化和音高控制点。`mixer-owner-taps.json` 给出每份 WAV 的相对起点。帧表各列对应工程时间、素材时间、源 MIDI、目标 MIDI 和音符增益。
- `mixer-edge-gains.json` 每毫秒记录时间、增益、处理前后 RMS 和周期判定。1 表示相邻控制帧都可用周期合成，0 表示不满足，-1 表示没有周期证据。原声直通与真正的清音需要结合算法标记区分。
- `mixer-overlap-correlation.json` 记录重叠区相关性、相对能量和前后 5 毫秒电平。负相关可能导致相消，应同时查看两侧电平。零宽交界报告波形跳变量。相位候选仅用于评估。
- `stages.txt` 最后一行为 OK 表示完成。缺失素材、无可渲染轨道或无效区间会报告失败。生成文件可能含有源文件绝对路径和人声，分享前请核对内容。

## Melodyne 导入检查与整轨对照

```powershell
& $editor --inspect-mpd 'D:\歌曲\示例.mpd'
& $editor --inspect-mpd-joins 'D:\歌曲\示例.mpd' 'D:\检查\连接.json'
& $editor --render-project-mld3 $project 'D:\检查\清脆.wav'
& $editor --render-project-mld3-smooth $project 'D:\检查\平滑.wav'
& $editor --render-project-mld5 $project 'D:\检查\MLD5.wav'
```

MPD 连接记录按原始对象区分同源、不同源与无法解析的接缝，同时保留来源路径、文件时间和淡化边界。工程里的连接记录与实际播放是否采用这段连接需要分别核对。

## 离线试验

以下环境变量仅供单独启动的诊断进程使用。以下对照均需显式启用。试验后关闭该 PowerShell 窗口即可清除本次设置。

- `HACHI_SEAM_ENGINE_PHASE_TRIAL=all` 会在两侧都有周期证据的重叠内测试有界相位偏移。也可使用值 `1` 并用 `HACHI_SEAM_OWNER_TAP_AT` 指定交接时间。只有存在可试验区段时才额外生成 `trial.wav`，原始对照仍为 `render.wav`。
- `HACHI_SEAM_TEST_HANDOVER_SUPPORT=1` 评估三段虚拟连接中过渡音后的短时支撑。满足几何和声音条件时才产生试验对照。两项试验建议分开运行。
- `HACHI_SEAM_MLD5_GRID=native` 或 `legacy` 可分别试用源采样率与旧时钟。`HACHI_MLD5_TEST_STRICT_UV=1`、`HACHI_MLD5_TEST_SHORT_RECOVERY=1`、`HACHI_SEAM_TEST_PIECEWISE_PITCH=1` 可用于单独检查清音起点、短窗恢复、连续片段分段音高。保留工程连续源策略时使用后端参数 `project`。
- 仅当启用 `HACHI_MLD_ASSEMBLY_ACCEPTANCE=1` 并使用 `--render-project-mld3-splice` 或 `--render-project-mld5-splice` 时，才试验在指定的虚拟连接组内先拼接再合成。平滑模式不参与此试验。该功能不改变工程存档。

## 进一步核查

- `scope.json` 记录保留的完整片段、音符数和连接组。`source-sessions.json` 包含每个合成分量的来源、时间映射、音符包络和输入控制。帧表末列为相同时间点的原始参考音高，null 表示缺少参考。重新导入有有效主成分记录的 MPD 后，原始周期和幅度分析随工程保存。诊断报告中的 `originalAnalysis` 仅说明导入时的来源，不能用作当前音频的音高。旧工程缺少该数据时不补造。
- `HACHI_SEAM_EDGE_EVIDENCE=1` 允许命令行额外保存 `scoped-diagnostic.hjpx`。在同一目录用 `HACHI_SEAM_OWNER_TAP_AT` 指定工程秒数后，`mixer-owner-taps.json` 聚焦该接缝，后沿可用 `HACHI_SEAM_OWNER_TAP_POSTROLL_SECONDS` 设为 0.004 至 0.075 秒。原始分量的完整起点继续保存在 `report.json`。
- `HACHI_SEAM_VC_TAPS=1` 导出区间内至多 16 个长度 25 至 100 毫秒的 VC，见 `vc-owner-taps.json`。指定 `HACHI_SEAM_VC_FACTOR_NOTE` 为单个短 VC 音符 ID 可单独对比原控制、原音高、线性时钟和重新测周期。仅限可读取的短源片段。命令行 `HACHI_MLD5_TEST_VOICED_OVERLAP=1` 对有连续参考音高证据的虚拟交接补充浊音提示。
- `HACHI_SEAM_FIXED_PHASE=1` 测试固定位置偏移。`HACHI_SEAM_PHASE_PITCH_GUARD` 和 `HACHI_SEAM_PHASE_BACKOFF` 在相位试验内默认启用，设为 0 可分别关闭偏移斜率限制或降低强度重试。`installed-phase-pairs.json` 记录试验接缝，混音实际采用的强度见 `report.json`。
- `HACHI_SEAM_TEST_CONTINUOUS=1` 开启同源连续合成，`HACHI_SEAM_MLD5_PROCESS_FIRST=1` 强制先合成后拼接。`HACHI_SEAM_TEST_NEUTRAL_NOTE_ENV` 指定一个音符 ID 可将它的响度包络临时置于 0 dB。整轨对照支持 `--render-project-world`，也可给 `--render-project-mld5` 单独开启交接延续试验。
