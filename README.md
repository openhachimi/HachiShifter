<p align="center"><img src="juce/resources/icon-small.png" width="72" alt=""></p>

# HachiShifter Next

HachiShifter 是一款多轨歌声编辑器。你可以对录音逐音调音、用 UTAU 或 DiffSinger 音源合成歌声，再把各轨混音或分轨导出为 WAV。项目在 [HiFiShifter](https://github.com/ARounder-183/HiFiShifter) 的基础上继续开发，使用 C++20 和 JUCE。

[下载已发布版本](https://github.com/openhachimi/HachiShifter/releases) · [五音名称](#辅伴赋曲与五音) · [Windows 构建](#windows-构建) · [macOS 构建](#macos-构建) · [Linux 构建](#linux-构建) · [开发文档](#开发文档)

> `dev` 是开发分支。这里提供源码，已发布的安装包可能尚未包含下文的改动。音源库、大型模型和外置重采样器需要另外准备。

## 选择工作方式

| 我想做什么 | 从哪里开始 |
| --- | --- |
| 给录音调音 | 将音频拖入原生轨道。GAME 划分音符，FCPE 提供连续音高。用钢琴卷帘调整音高、时长、颤音和响度。详见 [录音分析](docs/game-analysis.md)。 |
| 拼接或重排录音 | 在调音或拼接视图选择音符，复制、剪切或粘贴对应的音频。用 F6 调整软硬分界，用扳手编辑切出的片段。 |
| 导入 MIDI 或新建 UTAU 轨道 | 整份导入、拖入文件和单轨导入都默认使用**谋•UTAU**。每条有音符的 MIDI 轨直接成为一条可编辑轨。新建 UTAU 轨道也默认使用谋•UTAU，之后可手动切换。 |
| UTAU 与 DiffSinger 互换 | 右键左侧轨道头，选「切换为 DiffSinger 轨道」或「切换为 UTAU 轨道」。保留音符、歌词和音高曲线。首次切到 UTAU 默认使用谋•UTAU。两边分别选择音源，切回时恢复上次的音源和模式。 |
| 使用 UTAU 音源 | 选择 UTAU、界•UTAU 或谋•UTAU，再设置音源和[输出引擎](docs/utau-output-engine.md)。可编辑 [中文 CVVC](docs/chinese-cvvc.md)、辅音速度和[逐音符线性 FLAG](docs/utau-linear-flags.md)。 |
| 使用 DiffSinger | 新建或切换到 DiffSinger 轨道，选择含 `dsconfig.yaml` 的音源目录，输入歌词，生成音高和参数曲线。详见 [DiffSinger 音源与调音](docs/diffsinger.md)。 |
| 让 AI 协助编辑 | 通过[实时 MCP](docs/mcp-live.md)连接当前编辑器窗口，读取选区、调整音符或混音。也可以用[独立 MCP](docs/mcp.md)处理工程文件。 |

**绘制 UTAU 音符**　选择 UTAU、界•UTAU 或谋•UTAU 轨道，点击扳手和箭头之间带「＋」的长方体。在钢琴卷帘里按住鼠标左键向右拖动，松开即生成空音符。拖动时按 Esc 可取消。新轨道上也可直接画，原画笔的设置会保留。

## 辅伴赋曲与五音

**辅伴赋曲（FBFQ）** 是原生模式中原 MLD 系列的显示名称。原编号 1 至 5 依次对应 **宫、商、角、徵、羽**。当前变调菜单提供以下三项。

| 变调菜单 | 轨道短名称 | 工程和 AI 接口标识 |
| --- | --- | --- |
| 辅伴赋曲·羽 | FBFQ·羽 | `mld5` |
| 辅伴赋曲·角 清脆 | FBFQ·角 清脆 | `mld3` |
| 辅伴赋曲·角 平滑 | FBFQ·角 平滑 | `mld3-smooth` |

旧工程可直接打开。脚本和 MCP 客户端继续使用表中的原标识。此次改名保留原有算法、缓存标识和音符数据。显示规则集中在 [FbfqLabels.h](juce/src/FbfqLabels.h) 和[翻译表](resources/lang/translations.tsv)。

## 近期编辑改进

- **拼接与换轨** 在拼接区框选后拖动或用方向键一起移动，按住 Tab 可追加选择。右键「移到音轨」可切换整个片段所在的音轨。切碎的辅音可以右键「并入相邻音符（合并辅音）」，保留主体音节的发声点和音高。
- **素材轨** 直接拖入录音即可在本轨调音。选中素材轨播放时单独试听，切回普通轨再播放时素材轨静音。删除人声音符会保留伴奏。在时间轴右键片段开启提示，可跨模式查看音符位置。
- **PSOLA 与念白** 在原生轨的「轨道设置 → 变调算法」选择 PSOLA 调音，或选择念白来剪辑对白。念白锁定音高，仍可拖动、切分和缩放时长。切回调音模式可继续编辑原来的音高线。
- **音高与时长** 画线时保留完整的实测音高采样。旁边的录音没有测出音高时，仍可调整符合条件的独立素材时长。
- **分割与拼接** 支持在嵌套录音中软分割、硬分割。移动硬分割后的音符时，相邻音符保持原时长，手绘滑音也会保留。
- **跨视图编辑** 扳手、调音和拼接视图同步选区、边界与撤销。导入或切分拼接录音后自动分析音高，旧工程中的 C4 占位会按条件修复。
- **播放与混音** 静音、独奏、音量和声像一次同步，单独调整混音时无需重新合成。实时 MCP 使用同一条更新路径。
- **原生 DiffSinger** 在编辑器进程内运行 ONNX 推理，Windows 支持 CPU 和 DirectML。运行 DiffSinger 无需单独启动 Python。源码中的 [Python 桥](juce/engines/diffsinger/bridge.py)用于[新旧实现对照](tools/diffsinger-native/compare.py)。

## Windows 构建

安装 Git、CMake 3.24 或更高版本、Ninja、Visual Studio 2022 的 C++ 桌面开发工具和 Windows SDK。在已加载 x64 MSVC 环境的开发者 PowerShell 中运行以下命令。

```powershell
git clone --branch dev https://github.com/openhachimi/HachiShifter.git
Set-Location HachiShifter
cmake -S juce -B build-windows -G Ninja -DCMAKE_BUILD_TYPE=Release -DHACHI_ENABLE_ONNX_ANALYSIS=ON
cmake --build build-windows --target HachiShifterNext --parallel 16
$app = Join-Path $PWD 'build-windows/HachiShifterNext_artefacts/Release'
& (Join-Path $app 'HachiShifter Next.exe')
```

首次配置会获取 JUCE、yaml-cpp、ONNX Runtime 和 DirectML。配置过程会调整 JUCE 的部分源码，请使用独立的依赖副本。内存有限时可调低 `--parallel` 后的数值。已有离线依赖可参阅[依赖核对](docs/external-inputs.md)，使用 clang-cl 与 xwin 时参阅[另一套 Windows 工具链](docs/windows-build.md)。

### 运行资源

下表中的路径均相对于可执行文件所在目录。移动程序时请保留相邻的 DLL、`lang` 和 `engines` 目录。

| 功能 | 文件或操作 |
| --- | --- |
| GAME 分音与 FCPE 音高 | 默认查找 `models/game/medium/` 和 `models/fcpe/fcpe.onnx`。也可在「设置 → 算法」指定路径。 |
| NSF-HiFiGAN | 按[声码器安装说明](docs/nsf-hifigan-model.md)准备 `models/nsf_hifigan/`。 |
| UTAU | 在编辑器中选择音源。可使用内置 HiFisampler，或配置 WCSNDM 等外置重采样器。 |
| DiffSinger | 构建时复制 `engines/diffsinger/pronunciation-data/`。另需兼容的 ONNX 音源和对应声码器。 |
| 可选功能 | HAMOOD 的部分分析工具需要额外的 Python 依赖。「无中生有」为独立插件，见[插件说明](docs/tts-generator-plugin.md)。 |

## macOS 构建

需要 macOS 13.3 或更高版本、Xcode Command Line Tools、CMake 3.24 或更高版本，以及首次配置时联网下载 JUCE、yaml-cpp 和 ONNX Runtime 的权限。DMG 的背景、图标布局和校验依赖 Python 的 `dmgbuild`。

```bash
git clone --branch dev https://github.com/openhachimi/HachiShifter.git
cd HachiShifter
python3 -m pip install -r tools/requirements-dmg.txt
./tools/build-macos-universal.sh
```

默认构建 `arm64;x86_64` Universal 应用并生成 `dist/HachiShifter-Next-dev-macOS-universal.dmg`。也可以只构建单架构：

```bash
HACHI_MACOS_ARCHITECTURES=arm64 HACHI_MACOS_BUILD_DIR=build/macos-aarch64 ./tools/build-macos-universal.sh
HACHI_MACOS_ARCHITECTURES=x86_64 HACHI_MACOS_BUILD_DIR=build/macos-amd64 ./tools/build-macos-universal.sh
```

脚本使用 `-S juce`，自动处理 ONNX Runtime、应用签名与 DMG 验证。完整依赖、签名、最低系统和裁剪 Universal 流程见[macOS 与 Linux 跨平台构建](docs/cross-platform-build.md)。

## Linux 构建

以下以 Ubuntu 24.04 为例；其他发行版需安装同等的 ALSA、FreeType、Fontconfig、OpenGL、X11 与 libxkbcommon 开发包。还需要 CMake、Ninja、GCC/Clang、Python 3、`patchelf`、`file`、`curl` 和 `xvfb`（用于冒烟测试）。

```bash
sudo apt-get update
sudo apt-get install -y cmake ninja-build g++ pkg-config patchelf file xvfb xauth curl \
  libasound2-dev libfreetype-dev libfontconfig1-dev libgl1-mesa-dev \
  libx11-dev libxext-dev libxcursor-dev libxinerama-dev libxrender-dev \
  libxrandr-dev libxfixes-dev libxi-dev libxxf86vm-dev libxss-dev \
  libxkbcommon-dev libxcomposite-dev
mkdir -p .cache/tools
arch="$(uname -m)"
curl -L --retry 5 "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-${arch}.AppImage" -o .cache/tools/appimagetool.AppImage
curl -L --retry 5 "https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-${arch}" -o .cache/tools/appimage-runtime
chmod +x .cache/tools/appimagetool.AppImage
APPIMAGETOOL="$PWD/.cache/tools/appimagetool.AppImage" \
APPIMAGE_RUNTIME_FILE="$PWD/.cache/tools/appimage-runtime" \
  ./tools/build-linux-appimage.sh
```

脚本按 `uname -m` 自动选择 amd64 或 aarch64，构建并生成 `dist/HachiShifter-Next-dev-Linux-<arch>.AppImage`。没有 FUSE 的环境可以用 `APPIMAGE_EXTRACT_AND_RUN=1` 运行。依赖包、构建脚本和 aarch64 注意事项见[macOS 与 Linux 跨平台构建](docs/cross-platform-build.md)。

## 验证

2026-12-28 的 Windows x64 构建通过了 31 组专项检查中的 23 组。其余 8 组在更新前的本地构建中也有相同失败，包括强制滑音测试进程异常退出。详见[验证结果与已知问题](docs/MIGRATION-031.md#splice-19)。

2026-12-25 的 Windows x64 构建通过 88 项编辑器回归和 84 项 DiffSinger 对照检查。两套真实音源完成了合成和 WAV 导出。测试环境、输入范围和未覆盖项记录在[验证记录](docs/MIGRATION-031.md#fbfq-1225)。

如已安装 Python 3.11，可在仓库根目录执行以下命令。第一条核对接口索引，第二条检查五音选择、撤销和保存重开。每次执行请使用新的结果目录。

```powershell
python -B tools/generate-interface-reference.py --verify-index
python -B tools/run-editor-smoke.py --exe "$app/HachiShifter Next.exe" --runtime "$app" --output qa/fbfq-01 --only mld5-picker,translation-file --verify-index --strict
```

完整回归使用 `--profile all` 替换 `--only mld5-picker,translation-file`。运行前请按[测试脚本](tools/run-editor-smoke.py)准备所需模型和外部引擎。严格模式下，缺少依赖而跳过的检查也会使测试失败。

## 开发文档

- [代码总览](docs/AI_CODE_GUIDE.md) · [逐文件索引](docs/AI_SOURCE_INDEX.md) · [接口与架构](docs/AI_INTERFACE_ARCHITECTURE.md) · [公开接口清单](docs/AI_API_REFERENCE.md)
- [当前改动与历史记录](docs/CHANGELIST-031.md) · [源码状态](docs/SOURCE_STATUS.md) · [维护交接](docs/AGENT_HANDOFF.md) · [协作说明](AGENTS.md)
- [运行资源与打包](docs/packaging.md) · [跨平台构建](docs/cross-platform-build.md) · [实时 MCP 工具参数](docs/mcp-live-tools.json)

## 来源与许可

保留仓库原有作者、提交历史及 [LICENSE](LICENSE)。自有源文件保留原有 MIT 声明；启用 libllsm2 的组合构建适用 GPL v3-or-later 条款。JUCE、WORLD、Signalsmith、ciglet、HiFisampler、OpenUtau 规则及其他第三方内容按各自许可使用，完整许可和来源说明位于 `juce/third_party/`、`third_party/` 与相应资源目录。模型、音源和外置引擎的许可需分别核对。
