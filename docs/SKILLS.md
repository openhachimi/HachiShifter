# HachiShifter 的 AI 调音技能

## [类麦乐迪鬼畜调音 · hachishifter-otomad](skills/hachishifter-otomad/SKILL.md)

用原生人声轨做音 MAD。保护字头和音尾，把元音起点放在拍点上。包含试唱、比较变调算法、定点修音、分轨混音与走带说明。

[换机和自检](skills/hachishifter-otomad/references/hachi.md) · [三段伸缩](skills/hachishifter-otomad/references/timing.md) · [选样和编排](skills/hachishifter-otomad/references/production.md) · [定点修音](skills/hachishifter-otomad/references/revision.md) · [混音与走带](skills/hachishifter-otomad/references/mix-video.md)

### 交给另一台电脑的 AI

把 `docs/skills/hachishifter-otomad/` 整个文件夹打成 ZIP，保留同名顶层目录。对方解压后可让支持本地文件的 AI 从 `SKILL.md` 开始。只给入口 Markdown 会缺少脚本和参考文件。可以把下面这段话和技能包一起交给 AI。

> 请先读 `hachishifter-otomad/SKILL.md`，用当前电脑上的路径和环境。先做离线时序自检，有 HachiShifter 时再做渲染自检。根据我提供的录音和曲目工作，交付可重开的工程和听得见的试唱。说明哪些步骤已经实测、哪些还需试听。

本技能不包含角色录音、商业插件、编辑器、模型或专用走带录制器。实际渲染需要兼容的本机编辑器和模型。测试信号可临时生成。

### 在编辑器右上角的「AI 对话」里用

0.31 的侧栏可调用编辑器提供的工具，不能自行打开磁盘上的技能文档或执行 Python。选好一条原生轨上的音符后，可直接粘贴下段，再补充具体要求。

> 请按类麦乐迪原生录音方式处理所选音符。先检查当前工程、轨道和选区。每个演唱音节分成字头、可延长元音和音尾，保护元音刚起声的过渡。字头提前，元音起点对齐目标拍位，伸缩主要放在稳定元音上。保留未选部分和原有节奏。同一长音多起了一次时，先判断能否合成一次起声。先给预览和可用的前后试听。若工具不能设置时间锚点，请列出需要手工调整的位置。只在我要求应用时提交。

侧栏的可用操作和实时连接方式见[编辑器 AI 对话说明](mcp-live.md)。
