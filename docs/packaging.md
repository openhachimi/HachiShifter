# Windows 完整版与轻量版打包规则

**迁移期仅静态核查。** 未验收前禁止打包、安装、上传或改号。仅运行 `python -B tools/audit-profile-policy.py`，不需要真实安装或模型。下文发布流程只适用于另获授权后的干净配布源，禁止以用户安装目录代替。当前 CMake 显示名为 dev，固定版本资源按 0.0.0 核对，不能套用历史标签。正式输出必须是尚不存在的新目录；`--dry-run` 只打印，不写文件。分包前须核对 [第三方声明](external-inputs.md) 和各组件的分发权限。

从 0.28 起，每次正式打包必须先读本文与 `packaging/profiles.json`，默认生成 **full（完整）和 light（轻量）两份**。机器可执行规则以 JSON 为唯一来源，不在临时脚本中另列一套模型清单。

GitHub 正式发布默认使用 light 压缩包作为 Windows 更新包，随附 SHA-256 校验文件。使用与编辑器版本匹配的标签（如 `v0.31`），将该版本设为 Latest。完整包和独立扩展按发布需求另行提供。

唯一现行入口：

```powershell
python tools/package-windows-profiles.py --runtime '本地完整软件目录' --output '发布包目录'
```

先加 `--dry-run` 检查缺失文件、体积与分类。默认 `--profile both`；仅检查特定版本时可指定 full/light。源软件目录不修改，输出不得位于源目录中，已有同名 ZIP 不覆盖。版本读取 `juce/CMakeLists.txt`，Windows 下同时验证 EXE 版本资源。

| 内容 | 完整版 | 轻量版 |
| --- | --- | --- |
| 编辑器、五语文件、运行库、UTAU/WCSNDM、DS 桥接与 Python 依赖 | 保留 | 保留 |
| AstraF0 默认音高检测及其 MIT 声明、FCPE 备选、GAME 原生分段、NSF 声码器、HN-SEP | 保留 | 保留 |
| 日语 ASR + TIFA 模型、词典及元数据 | 保留 | 省略整个 models/japanese_annotation |
| HAMOOD 伴奏节拍、和弦、分离模型 | 保留 | 省略 JSON 中指定的模型路径 |
| 无中生有（IndexTTS 声音生成器） | 提供素材管理器入口及插件安装、桥接文件 | 省略入口及整个 plugins/tts |
| 用户工程、个人设置、缓存、开发日志和备份 | 不随软件配布 | 不随软件配布 |

“完整”指随软件配布的全部功能资源，不打包用户私人音源、工程或开发用 PyTorch 导出环境。轻量版省略已明确归类的可选分析模型和完整版专属插件；禁止按 `.onnx` 扩展名一概删除，也不能删除 DS/UTAU 的共享运行依赖。原生调音离不开的音高检测与分段必须保留。

两版均需保留 `models/astraf0/astraf0.onnx` 与同目录 `LICENSE`。用 `tools/prepare-astraf0.ps1 -Models <模型根目录> -CheckOnly` 离线验证两者；该模式不写文件、不下载。GAME medium 还必须保留 `config.json` 和 `bd2dur.onnx`。详见[外部输入及许可](external-inputs.md)。

未来增加模型时先更新 JSON 分类，再打包。未知顶层模型目录使脚本失败，避免新模型被静默遗漏或误删。共享引擎目录中的新权重也须人工核对功能用途并更新清单。

轻量版可以通过复制同版本完整包的 `models/japanese_annotation` 恢复日语标注，或在标注窗口指定一个已有完整模型目录。缺失资源时提示缺失模型，不产生虚假标注；调音与发声路径不读取这些可选模型。

打包完成执行 ZIP CRC 检查，保存 `package-manifest.json`（文件大小、SHA-256、版本、类型及省略组件）、`packaging-profiles.json` 和中文使用说明；输出旁另存两版体积及整个 ZIP 哈希。发布前分别解压验证启动、调音关键资源和缺失可选模型的处理。模型各自来源与许可必须随对应模型保留。

旧单包工具已移出。GitHub 与 GitLab 的 `no-model` 仅为 CI 构建检查，不等于 `light`，不得作为更新包。两者均保留外部翻译、DS 桥接和发音数据（包括 G2P 的 `checkpoint20.npz`）。GitLab shell runner 需提供 Python 3、可信 TLS 证书和标准 POSIX 工具。历史产物复用不代表本次重新构建。

更新 264：完整与轻量均保留 `engines/WCSNDM-native.exe` 及 HF 后端脚本、模型、配置。它们用于原生调音发声，不能作为可选分析组件排除；`native_input.npy` 为推理临时文件，不打包。

更新 267：full/light 均必须包含 `engines/WCSNDM-K0.exe` 与 `engines/WCSNDM-K0-source.json`。K0 是基础调音发声内核，不属于可省略分析模型。

更新 271：两版均保留 `engines/WCSNDM-K0-native.exe`，这是原生录音和连接组的 K0 合成组件，不属于可选分析模型。

更新 288：两版均保留 `engines/WCSNDM-RE.exe`、`engines/WCSNDM-RE-source.json` 与 `engines/licenses/resampler-MIT.txt`。RE 是合成内核，不属于可选分析组件。

更新 300：“无中生有”的安装及桥接文件仅随完整版发布，素材管理器按照发布清单的 profile 显示入口。本机专用 `*.local.json` 和 `tts-sessions` 不打包。IndexTTS 2.5 的权重、Python 环境、参考录音和生成历史仍留在用户独立安装目录，本次不随编辑器复制。首次使用可选择已部署工作台的 `hachi-tts-plugin.json`，缺失插件时不自动下载模型。

更新 303：轻量版仍默认省略“无中生有”。用户可以另行安装 Windows x64 离线扩展。使用 `tools/tts-plugin/package-portable.py` 制作独立 ZIP，参数及安装方式见 [无中生有插件文档](tts-generator-plugin.md)。ZIP 在编辑器根目录展开，提供 `plugins/tts/index-tts.json`、工作台、独立 Python、模型与许可。更新 302 的轻量编辑器需要同时替换 ZIP 中的主程序，已支持该清单的版本只需安装插件目录。发布前在轻量包的解压副本上验证中文路径下的离线合成、短句截取及回传素材。
