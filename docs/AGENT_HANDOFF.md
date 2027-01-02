# 合作者交接：比较、修改和回退

## 2027-01-02 · 音源入口与音高编辑

检查三种 UTAU 模式的标题和音源选择。原生轨切换检测器后核对目标音高、手绘曲线和撤销。「借刀杀人」通过[插件脚本](../tools/flatpitch-plugin/build.ps1)单独构建，模型目录和安装路径见[说明](../tools/flatpitch-plugin/README.md)。[验证记录](MIGRATION-031.md#public-plugin-39)

## 2026-12-28 · 原生录音范围与解码

拖动受阻时先检查录音实际占用的时间段。普通原生录音在工程打开、分段和删除音符时，按保留音符覆盖的范围裁切。保留明确标注的无音高音符，避免把伴奏和未分析录音当作空片段删除。

处理压缩源的文件渲染时请复用 `backend::openProjectReader`。波形预览、音高检测和渲染应从同一份顺序解码的样本取值，各自维护读取位置。入口见[逐文件索引](AI_SOURCE_INDEX.md#recording-audio)，复测步骤见[验证记录](MIGRATION-031.md#recording-alignment)。

## 2026-12-28 · 素材轨、拼接与原生变调

在 dev `b23112c` 上保留拼接换轨、多选、辅音合并以及未测音高邻音旁的时长调整。素材轨支持独立调音，检查编辑权限时请区分 `referenceOnly` 与 `scoreReferenceOnly`。共用播放逻辑的改动也要核对编辑混音与导出。

原生轨已恢复 PSOLA 并新增念白。当前构建清单要求注册 `PsolaRenderer`，仍排除独立 LLSM2。早期排除 PSOLA 的记录仅反映当时的实现。改动入口见[逐文件索引](AI_SOURCE_INDEX.md)，测试输入和已知问题见[验证记录](MIGRATION-031.md#splice-19)。

## UTAU 与 DiffSinger 轨道互换

两个编辑器共用原来的片段和音符，按轨道保存另一侧音源和原 UTAU 模式。首次转 UTAU 默认用谋。验证菜单与工程往返用 `--smoke-track-editing-interfaces-ui`，验证手绘偏移用 `--smoke-diffsinger-pitch-offset`。两个命令分别指定独立输出目录。详见[迁移台账](MIGRATION-031.md#score-switch)。

## MIDI 默认谋•UTAU

整份 MIDI 和单轨导入会直接创建可编辑轨。新建 UTAU 轨沿用同一默认模式。检查界面用 `--smoke-midi-track-import`，模型用 `--smoke-native-midi-material` 和 `--smoke-track-types`（后两项各带独立输出目录）。保留旧工程读取和 UST／USTX 目标模式规则。详见[改动记录](MIGRATION-031.md#midi-mou)。

## UTAU 绘制音符

三个 UTAU 模式在调音视图中共用独立的「绘制音符」按钮。核对空轨、已有片段、切轨和撤销时，运行 `--smoke-track-views` 并传入新的输出目录，检查其中的 `utau-draw-toolbar.png`。再用 `--smoke-unified-draw-action` 检查原画笔。详见[改动记录](MIGRATION-031.md#utau-draw-note)。

## 五音版的维护入口

`dev` 已通过 `fc04513` 合入 `0.32-rc1` 的 `65eb666`。开发者可以直接从仓库构建当前源码，步骤见 [README](../README.md#windows-构建)。下文保留早期迁移与交接记录，其中的工作目录、待推送范围和当时的发布计划仅供追溯。

[辅伴赋曲名称](../juce/src/FbfqLabels.h)按历史引擎编号映射。请保留 `mld5`、`mld3`、`mld3-smooth` 的工程、缓存与自动化标识。变更后按[本次验证范围](MIGRATION-031.md#fbfq-1225)复测。

## 历史交接记录

**114 后最新约定优先**：第 114 层以 `funnymdzz` 身份推送到 `openhachimi/HachiShifter` 新分支 `0.32-rc1`，提交 `acb6b23bea41aebf774e3ae399a8e8648cdc2041` 直接继承 `0.31`。本地迁移工作树仍在原基线。下文构建、逐层回放及验收命令等所有功能完成再统一运行；用户已授权统一验证修复完成后以相同身份追加到该分支，不提前推送或改写历史。

**最新发布**：2026-12-25 用户明确要求后，124 层（树 `aeeba78f1900b02d41f9ad0b29f7786b5d449e2b`）推送为 `0.32-rc1` 的 `65eb666cf23f8ca853d4fc2fd1d511e51828ca8d`（父 `b5b6511`）和 `dev` 的合并提交 `fc04513f1b82f0e1b4a09eeb0ea2163068e1319b`（父 `d4fae18`、`65eb666`），两者树相同。dev 源码目录由根目录改为 `juce/`；旧布局的云构建工作流未带入，推送 dev 不再自动构建。后续推送：rc1 以 `65eb666` 为父，dev 以 `fc04513` 和新 rc1 提交为父，用 `git commit-tree` 追加，须用户另行授权。真实 DiffSinger 歌手仍未验收。

先看[修改清单](CHANGELIST-031.md)、[迁移台账](MIGRATION-031.md)和 [AGENTS](../AGENTS.md)。源目录 `new-031` 与同级 `new-031-history` 必须一起交接；后者在 Git 仓库外，单独复制源码或拉远端分支拿不到未提交历史。原 0.31 分支是基线；01 是实际本地 dev，而非线上 dev。原开发目录、用户工程、在用二进制均只读。旧方向归档及个人路径日志不作为复现输入。

## 1. 先检查，再操作

在两目录的父目录执行 PowerShell，需 Git 和 Python 3.10+。`$py` 也可设为现有 Python 解释器路径。只使用可信来源的脚本和清单，交接双方另行核对 manifest 的 SHA-256；哈希用于一致性检查，不是数字签名。

```powershell
$py = uv python find --offline
$h = (Resolve-Path .\new-031-history).Path
$tool = Join-Path $h migration_history.py
Get-FileHash "$h\manifest.json"
& $py -B $tool $h list
git -C new-031 status --short --untracked-files=all
git -C new-031 rev-parse HEAD 0.31
git -C new-031 diff --cached --stat
```

每条命令非零即停。两个引用都应为 `6c9180a0a2de38332e24ec9b077dfa63112778f8`，工作分支 `migration/native-276`，正式索引为空。工作树应有迁移改动。只看 `git diff HEAD` 会漏掉未跟踪的 dev 文件。每个 `NN.tsv` 可用表格软件打开：A/M/D、路径、前后模式、前后 blob，零值代表该侧不存在。`manifest.json` 给出相邻树、文件数和补丁/表格 SHA-256。树对象不是 commit；对象被清理后先在副本恢复，不能假设另一台机器认识这些树。

## 2. 回到任意一层，或完整回退演练

```powershell
# 以下目标都必须不存在，每次重跑换新目录；不要指向当前工程。
& $py -B $tool $h restore .\review-dev --to 1
& $py -B $tool $h restore .\review-before-export --to 3
& $py -B $tool $h restore .\review-latest
& $py -B $tool $h roundtrip .\verify-all
```

`--to 0` 是纯 0.31。`restore` 在新目录从离线基线检出 detached HEAD，正向应用至指定层；修改留在副本索引中，`git write-tree` 即目标树，HEAD 仍是基线。`roundtrip` 对每步先 `git apply --check` 再实际应用，校验树和工作区，随后从末层逐层 `-R`，最后要求状态干净、树 `0298f240875ff1257a7baa836f01f522800ccfb8`。不要向原工作树运行这些命令。失败时保留现场，在另一个新目录重新验证；禁止强制套用或忽略冲突。

## 3. 对比与选择性修改

第 75 层起可按[源码状态](SOURCE_STATUS.md)导出指定树的完整逐文件清单。该清单独立于各层差分表，不能替代相邻补丁、正式索引检查或双向验证。输出请放在源码树之外。

以恢复出的最新副本为准。复现 00、01、当前三个版本的入口、编辑步骤、撤销、保存重开、导出/预听副作用。定位 UI → 模型 → 缓存/请求 → 文件/MCP；区分功能缺失、同名实现更好、dev 已更好、无关历史。不要因为 0.31 代码较新就整体覆盖。例：

```powershell
$m = Get-Content -Raw -Encoding utf8 "$h\manifest.json" | ConvertFrom-Json
$layer = $m.layers[4] # 05
git -C review-latest diff $layer.before $layer.after -- juce/src/ProjectModel.cpp
git -C review-latest diff $m.layers[0].after $m.layers[-1].after -- juce/src/MainComponent.cpp
Import-Csv -Delimiter "`t" "$h\05.tsv" | Where-Object path -like '*Material*'
```

只想撤销某项时，在最新副本先查后续层是否改动相同接口、测试或格式；`git -C review-latest apply --check -R "$h\05.patch"` 仅做检查，不代表语义独立。若只撤一个行为或有依赖，在副本按差异编辑并补反向测试，保留其他层，审查后把选择性差异作为新修订层。不要直接删中间补丁或改旧清单。整层回退优先 `restore --to 前一层`，会同时排除后续层。切换实际工作树须另获确认。

## 4. 追加可修改的新层

一个人串行维护历史目录。改动前先用下面的预览命令确认上一层；若显示 `No changes`，表示与末层一致；若存在未知差异先请持有人确认。上一层树对象缺失时，脚本从基线按相邻补丁在临时索引重建，不改正式索引。生成前同步两份记录和必要导航，审核所有新文件，尤其禁止本地缓存、密钥、用户样本、构建产物和逆向记录。不要用发布包代替补丁。

```powershell
& $py -B $tool $h append .\new-031 '本批标题'
# 复核预览列出的所有路径及 Candidate 最后一个树号；手工填入，不自动确认。
& $py -B $tool $h append .\new-031 '本批标题' --expect '<审核过的完整40位树号>'
& $py -B $tool $h roundtrip .\verify-next
```

追加检查 141 项保护表、基线和暂存状态，用临时索引生成相邻差异并在发布清单前正反验证。历史目录保留 `before-NN.json`。若有残留半成品或 SHA 失败，停止追加，在独立目录核实最后完整清单，不要覆盖旧文件。将 `roundtrip` 输出保存到历史目录 `roundtrip-NN.txt`，记录命令、构建日志、专项结果及负例。严禁把 `since02.patch` 或 `full.patch` 叠加到相邻链。

<a id="qa112"></a>
## 5. 验证与报告

115 的统一结果为 76 通过、5 跳过，严格模式未通过。外部报告 `qa115c-all.json`，不能替代真实设备验收。恢复首次推送快照时，在父目录以全新目标执行 `& $py -B $tool $h restore .\review-rc1 --to 114`。只回到该层，不覆盖本地开发树。114 树为 `7118bdd1072c1718af1dd8a648a19a10e63aef49`。

115 统一验收：用 `--profile all --strict --verify-index` 记录本层所有注册项目，不拼接旧程序的报告。另需经授权的隔离输入：GAME 模型目录、FCPE ONNX、同一单录音的分析工程及源录音（`--smoke-full-source-fcpe <工程副本> <模型> <新目录>`）；日语模型与录音（`--smoke-main-japanese-annotation <新目录> <模型目录> <录音副本>`）；UTAU/DS、工作台自有模型和测试工程副本。真实音频输出、跨屏、外部 MCP 仅在授权的测试会话操作。缺少输入或无法实操的项保持未验收。不得以本机在用安装代替独立运行目录。

112 层 Check05 的 SHA-256 为 `6D4303175F8044C758CB95F522907247DB8C8BDD27E0F457DCB6A8876A364901`。仓库外的 `qa112-{maintenance,extended,wcsndm,nsf}.json` 保存逐项状态和程序标识；`source-112.json` 是本层文件散列，可在父目录执行 `& $py -B new-031/tools/source-inventory.py new-031-history 112 new-031-history/source-112.json --check` 核查。交接使用第 2 节的独立副本命令，不以当前 HEAD 代替第 112 层。

补测必须传独立、授权的 `--runtime`，不能使用在用安装。`wav-export-options` 和 `flag-curve-mode` 要求 `engines/WCSNDM.exe`，`nsf-regions`、`native-incremental`、`chinese-cvvc` 要求 `models/nsf_hifigan/pc_nsf_hifigan.onnx` 和 `config.json`，后者还要 `engines/WCSNDM-0.0803.exe`。同一验收程序运行 `--only wav-export-options flag-curve-mode nsf-regions native-incremental chinese-cvvc --strict --verify-index`，指定全新外部输出目录。无模型的设置页、TTS 模拟传输、DS 夹具不等于真实推理、工作台或混轨；真实输入和设备见修改清单未勾选项。

第 100 层起按用户新要求：以下 CLI 校验、隔离构建和专项/维护测试合并到所有诊断入口完成后统一执行。各层仍生成目录和指纹，做差异及可逆补丁核对；不得将生成目录数量当成运行结果。后续顺序见修改清单 G1c52–55。

第 81 层起，修改 CLI 必须同步生成 `ApplicationCommandIndex.inc` 和接口文档，运行 `python -B tools/generate-interface-reference.py --verify-index` 与 `python -B tools/test-interface-index.py`，再构建并执行 `python -B tools/run-editor-smoke.py --exe <隔离程序> --output <外部新目录> --profile maintenance --strict --verify-index`。不要直接向旧程序传未知参数。查询表是编译期快照，不自动发现漏登记的新语法；参数和副作用仍查实际处理分支。

独立复现可按 [Windows 离线构建](windows-build.md#build) 使用 `-Offline -Jobs 16`、本地 yaml-cpp 源目录和不存在的新目录。该目录的 Release 仅属本次新构建，不与在用 Release 或 Check05 共用。先检查依赖快照，回归务必显式指向新生成的程序。

本机迁移构建请先用 `tools/build-isolated.ps1 -BuildDirectory <build> -Profile Check05 -CheckOnly`，确认输出隔离后去掉 `-CheckOnly`。它使用已经核对的 `check05.ninja`，不自动生成；后文通用 Ninja 命令只适用于整个构建目录均为全新独立副本的情形。不可直接在共享构建目录使用默认清单。旧版脚本只作参考，切勿覆盖在用程序。

每 5–10 项相关功能合批，隔离 Release 目录，用 `ninja -C <build> -j16 HachiShifterNext`。如程序正在使用，换输出目录，不结束进程。`HACHI_TEST_SETTINGS_DIR` 和临时目录必须独立，CLI 入口按本树 `Main.cpp` 核实；例如 `--smoke-save-point <新目录>`、`--smoke-project-safety <新目录>`。禁止性能测试；中间合成仅 MLD5，其他引擎最终验收。报告每项成功、失败、未测、需要用户验收的边界。用户验收前禁提交、暂存到正式索引、stash、推送、安装、打包、修改原分支和用户文件。
