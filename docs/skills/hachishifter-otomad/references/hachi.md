# 换机与试唱

从包含 `SKILL.md` 的目录运行下列 PowerShell 命令。复制整个技能文件夹可保留相对引用。脚本与谱例也接受完整路径。安装目录可以只读，工作目录另选用户可写的位置。命令中的 `$py` 是实际解释器路径。

## 选择目标机的解释器和编辑器

**随编辑器分发**。本包位于 `docs/skills/hachishifter-otomad/` 时可直接从这里找到编辑器。优先使用该安装自带、能导入依赖的 Python。

```powershell
$editor = (Resolve-Path -LiteralPath '..\..\..').Path
$py = Join-Path $editor 'engines\python\python.exe'
$env:HACHI_EXE = (Resolve-Path -LiteralPath (Join-Path $editor 'HachiShifter Next.exe')).Path
```

**单独收到 ZIP**。完整解压，在本机确认可信的编辑器位置。将上面第一行换成实际安装目录，或让脚本使用 PATH。可以用 `Get-Command 'HachiShifter Next.exe' -ErrorAction SilentlyContinue` 查看。显式 `--exe` 优先，其次为进程环境变量 `HACHI_EXE`，再查技能所在的 `docs/skills` 对应的安装和 PATH。显式路径失效时先修正它。`hachi.py` 的 `--exe` 和 `--timeout` 写在子命令前。

若自带解释器不存在或缺包，改用独立 Python 3.12 或 3.13。`hachi.py`、`timing.py`、`check_edit.py` 与离线自检仅用标准库。试唱、起声检测和渲染自检另用 `numpy`、`soundfile`。缺少时可在可写工作目录下创建独立环境并用该解释器执行 `& $py -m pip install numpy soundfile`。勿改写编辑器自带环境。只做时序规划时，无需安装软件、模型或音频依赖。

```powershell
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
& $py -B -X utf8 scripts/selftest.py
& $py -B -X utf8 scripts/hachi.py probe
& $py -B -X utf8 scripts/hachi.py probe --schema set_pitch_curve
& $py -B -X utf8 scripts/selftest.py --render
```

离线自检成功时 `scheduled` 为 11，`timing_passed` 为真。`probe` 核对输出的 `editor`、`server`、`native_engines`、`missing_for_phrase`。有 `analysis_status` 的版本还要看 `analysis` 中的 GAME 和 FCPE 是否就绪。缺模型时使用配套资源，按实际引擎检查附加依赖。渲染自检用临时生成的有声测试信号，经过两颗 MLD5 音符的三段映射，重开异地副本并渲染。通过时 `relocated_media` 为真且两音有电平，随后清理临时目录。失败时先看报错与退出码，按本机接口处理。未验证的版本可以用原生编辑界面和时序表继续，避免直接套用二进制模板。

## 区分磁盘工程和当前窗口

`--mcp` 独立子进程在编辑器目录内以标准输入输出收发 JSON-RPC，初始化后枚举工具，串行调用。`--render-project` 渲染已保存副本。二者看不到打开窗口中尚未保存的修改。用户要求编辑已有窗口时，若安装根目录有 `HachiAI.ps1`，先看同一安装的 `docs/mcp-live.md`，用 `& (Join-Path $editor 'HachiAI.ps1') sessions` 找到对应会话，再查 `editor_status` 和 `editor_selection`。修改前核对窗口、文档、选区和修订号。缺少实时接口时使用明确保存的副本。

## 做一段可听的试唱

1. 建工作目录，复制 [phrase.json](phrase.json) 到工作目录编辑。`bpm` 为恒速 4/4 的速度，`offset_seconds` 为第零拍的起点秒数。`engine` 填探测到的原生引擎键。
2. `cuts` 的每项是 `[录音目录下的相对 WAV 路径, 起点秒, 终点秒, 实听字音]`。示例时间只对应原始两份录音。某一份文件仅剪掉片头 t 秒时，只把它对应的切点减 t，其他录音和谱面拍点保持原样。谱例的 `BL` 来自第二份录音，手头只有一份时要换成可用的长音。若起点变成负数或原字已被剪去，另找完整发音。逐个试听确认。换录音或变速要重新标注。示例会把声道平均成单声道，必要时先另存最清晰的声道。
3. `marks_ms` 每项为 `[切片内元音起点毫秒, 从切片末尾向前量的音尾时长毫秒]`。每个使用的键都要标。例 `"J1": [67,57]`。若仅平移源文件起始时间且切出相同的波形，内部标记可保留。换样或改变切片边界就需要复核。试唱脚本要求三个正时长区域。确实无起声的纯元音可另用编辑器让其直接落拍。
4. `events` 的每项为 `[切片键, 元音起点的绝对拍数, 从元音起点至收尾的期望拍长, MIDI]`，拍数从 0 起。单轨按元音先后排序。`gap_ms` 预留相邻字间空隙。原点 `offset_seconds` 同时写入工程拍网格。首音须留够字头空间。旧谱例的拍长含字头，迁移时用目标元音位置重排并补上标记。
5. 以 `["J1",1,0.7725,76]` 为例，138 BPM、原点 0.12 秒、字头 67 ms。元音约在 0.554783 秒，字头约在 0.487783 秒。实际终点还受下一字头和间隙限制。参见[时长计算](timing.md)。
6. 所有输出选用新文件名。试唱的输出目录也必须尚未存在。原录音和工程不随本技能分发。

```powershell
# 将目录改成目标机的工作区和录音目录
$work = Join-Path $HOME 'HachiWork'
$src = Join-Path $work '录音'
New-Item -ItemType Directory -Path $work -Force | Out-Null
if (Test-Path -LiteralPath "$work\试唱01.json") { throw '请另选新谱例文件名' }
Copy-Item -LiteralPath 'references/phrase.json' -Destination "$work\试唱01.json" -ErrorAction Stop
# 在此处根据本机录音修改试唱01.json，确认切点和拍点后再执行
& $py -B -X utf8 scripts/phrase.py "$work\试唱01.json" $src "$work\试唱01"
$dir = "$work\试唱01"
& $py -B -X utf8 scripts/hachi.py inspect "$dir\phrase.hjpx" --snapshot "$dir\检查.json"
& $py -B -X utf8 scripts/check_onsets.py "$dir\phrase.wav" "$dir\timing.json" --csv "$dir\起声测量.csv"
```

得到 `media/` 内的切片、`phrase.hjpx`、`phrase.wav` 和 `timing.json`。后者含 `src` 和 `dst` 三段时长、`guard` 过渡保护长度以及两个时钟的五个锚点，时长单位为秒。附带的单轨试唱应有 11 个片段、11 个音符、33 个原生区域和 55 个时间锚点。若识别出多个有声区，确认原样确实只有一次咬字。真有两个字就重新切样。复听所有检测疑点和整句。试唱 WAV 默认到末音收尾为止。生成的试唱工程使用相对于工程文件的 `media/` 引用，请将整份试唱目录一起带走。需要循环时，按完整小节长度保留末尾休止，处理首字提前量，把提前的辅音放在循环末尾的对应空拍，再跨边界试听。

若电脑上只有 Python，也能先按谱例声明的起止秒做时长预检。在工作目录已建好的前提下运行 `& $py -B -X utf8 scripts/timing.py "$work\试唱01.json" "$work\预排时序.json"`。该命令只用标准库，检查首字预留、三段长度、抢拍和伸缩幅度。它不读取录音，不能代替实际起声检测。渲染后以按真实采样帧计算的 `timing.json` 为准。

## 在同一乐句上换引擎

```powershell
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
$info = & $py -B -X utf8 scripts/hachi.py inspect "$dir\phrase.hjpx" | ConvertFrom-Json
$voice = @($info.tracks | Where-Object { $_.name -eq '短句试唱' })
if ($voice.Count -ne 1) { throw '请重新核实轨道名和 ID' }
$trackId = $voice[0].id
& $py -B -X utf8 scripts/hachi.py variant "$dir\phrase.hjpx" "$dir\对照.hjpx" --track $trackId --engine psola
& $py -B -X utf8 scripts/hachi.py render "$dir\对照.hjpx" "$dir\对照.wav"
& $py -B -X utf8 scripts/check_onsets.py "$dir\对照.wav" "$dir\timing.json" --csv "$dir\对照测量.csv"
```

`variant` 要求新旧工程在同一目录。用原始试唱分别生成各个版本，核对 `render_log`，排查回退、无效数值和模型缺失。若显示 `native-source-preserved`，原样通过的录音不能代表变调效果。用确实改了音高或时长的片段重试。确认 PCM 长度和电平，再将 WAV 或截取的带上下文片段交给能接收音频的工具实听。听感判断见[引擎比较](production.md)。只看到成功日志、波形或播放进度时，说明只做了技术验证。

## 从录音分析到多轨工程

分析整段 WAV 用 `& $py -B -X utf8 scripts/hachi.py analyse "$src\对白.wav" "$work\分析.hjpx" --bpm 138`。用 `inspect` 加 `--snapshot` 保存轨道、片段、音符、轮廓和路径。此处的 CPU 分析只建立素材工程，旋律来自之后的编排。

扩展时在本机工作脚本中导入随附的 `scripts/hachi.py`，参照 [phrase.py](../scripts/phrase.py) 的 `build`。先通过 `probe --schema 工具名` 查看字段。一次 `with Hachi() as h` 中完成一轮编辑，`h.open(路径)` 开现有工程并返回快照，`h.call("工具名", **参数)` 执行调用，`h.save_check(新路径)` 另存并重新打开。切换工程前先保存。

| 目标 | 在 0.31 上的操作 |
|---|---|
| 建人声轨 | `project_new` 后用 `set_tempo`，再 `add_track(name="主唱", compose=True)`。从新快照取 ID，用 `set_track` 写 `pitch_algorithm`、音量和声像。和声和应答各建一轨。 |
| 切片复用 | 每种录音只分析一次，按独立 ID 复用。目标开始时间为拍点减字头时长。直接向密集区复制长样会触发避让，先在空白时间线上准备分段映射，再移动到目标位置并重读快照。`resize_clip` 单独使用只做整体拉伸。 |
| 写旋律 | 仅对有声区域调用 `edit_notes_pitch(action="set", midi=…)`，用 `set_note` 调字音和漂移。`set_pitch_curve` 的点按时间递增，每个音符从局部 0 秒重新算，`midi` 是绝对值。保留源 F0 和清声。检查重开的 `pitch_control_points` 或 `contour` 中的 `has_manual_target`，再听实际渲染。 |
| 加伴奏和效果 | `add_track(name="伴奏", accompaniment=True)` 后按轨道 ID 导入伴奏，`start_seconds` 对齐工程原点。对白与预渲染湿声可独立放置。更新湿声前将旧回送静音，防止混响叠加。 |

### 0.31 的工程写入和兼容性

[phrase.py](../scripts/phrase.py) 只生成一条类麦试唱轨。先用本机 `import_audio` 分析每种新切片，将分析工程暂存为 HJPX。该版本单靠 `set_clip` 和 `resize_clip` 不能写齐三段、五个锚点，因此脚本在新建的临时模板中组装原生音符，再交给 HachiShifter 打开、另存并核对。在确认每个录音都位于本次新建的媒体目录后，仅对这个新模板清空绝对源文件名，写入相对路径。之后再次重开、核对并渲染。

- [hjpx.py](../scripts/hjpx.py) 只处理这里新生成的 JUCE ValueTree 模板，先检查 `HachiShifterProject`、`version=19`、`nativeSchemaVersion=2` 和未修改字节往返。快照 JSON 不能直接当作 HJPX。兼容性检查失败时按本机接口或图形编辑器设置各段。不要在现有用户工程上试写二进制，也不要把整段缩放当作三段调音已经完成。
- 此模板每个片段对应一份完整切片，`sourceOffsetSeconds=0`。`Note.nativeSourceStartSeconds/EndSeconds` 对应完整源区间。`NativeSourcePitchReference` 保留原始 F0。`Note.consonantSeconds` 写目标字头时长，`vowelSplitsExplicit=true`。三个 `NativeSegment` 用源时钟，`alignmentSeconds` 对准源元音起点，角色依次为 `consonant/vowel/ending`，只有 `vowel` 的 `stretchable` 为真。
- `Clip` 直接持有五个 `SourceTimePoint`。每点的 `sourceSeconds`、`targetSeconds` 都是片内秒。后者加片段起点才是工程秒。`PitchPoint` 同时保留反查到的源轮廓和手绘目标。`PitchControlPoint` 时间相对音符，目标为绝对 MIDI。含偏移、合并片段或多个音符的旧工程，应先核实它们的源区间与局部时钟。
- 重开后检查 `source_time_map`、`native_segments`、轨道引擎和采样路径。已做三段映射的片段后续再缩放时，重新检查所有锚点。打包试验要确认程序读取的是解压目录内的录音，原盘的绝对路径仍可用时容易掩盖缺失文件。
