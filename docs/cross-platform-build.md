# macOS 与 Linux 跨平台构建

`dev` 分支的桌面版本现在可以在 macOS 和 Linux 上原生编译并打包：

| 平台 | 产物 | 架构 | 最低系统 |
| --- | --- | --- | --- |
| macOS | `dist/HachiShifter-Next-dev-macOS-universal.dmg` | `arm64` + `x86_64` | macOS 13.3 |
| macOS | `dist/HachiShifter-Next-dev-macOS-amd64.dmg` | `x86_64` | macOS 13.3 |
| macOS | `dist/HachiShifter-Next-dev-macOS-aarch64.dmg` | `arm64` | macOS 13.3 |
| Linux | `dist/HachiShifter-Next-dev-Linux-amd64.AppImage` | `x86_64` | 使用构建机 glibc 2.44 内核基线 3.10 |
| Linux | `dist/HachiShifter-Next-dev-Linux-aarch64.AppImage` | `aarch64` | 使用构建机 glibc 2.44 内核基线 3.10 |

这些包都不包含模型权重、Python 运行时或用户音源库；它们仍按原有方式作为
可选外部资源提供。ONNX Runtime 1.22.0 CPU 运行时和 DiffSinger 适配脚本
包含在安装包内。macOS 的 ONNX Runtime 使用官方 `universal2` 归档。

## macOS DMG 外观

打开 DMG 时是 Finder 图标视图：自定义的奶油色、金色弧线背景对应应用图标的
配色，应用图标居中偏左、`Applications` 位于右侧，并以金色箭头引导拖入安装。
小尺寸中文安装提示、英文副标题、版本兼容范围和项目地址都直接排版在背景中。
`licenses` 和 `BUILD-INFO.txt` 仍在镜像内，但已设为 Finder 隐藏，不占用主画面。

![macOS DMG 预览](images/macos-dmg-preview.png)

背景由 `tools/render_macos_dmg_art.py` 生成（Pillow + macOS 系统字体），
输出到 `resources/dmg/background.png` 与 `background@2x.png`。Finder 图标位置、
隐藏项、窗口尺寸和卷图标由 `tools/dmgbuild_settings.py` 描述，
`tools/package-macos-dmg.sh` 通过 `dmgbuild` 写入 `.DS_Store` 并生成 DMG。
预览图是 Finder 风格的合成示意；实际 DMG 的窗口/标题栏由 Finder 绘制。

## GitHub Actions

`.github/workflows/cross-platform-build.yml` 在 `dev` 分支的 push 或手动
`workflow_dispatch` 时构建三个作业：

- macOS DMG `amd64` 与 `aarch64`：`macos-26-intel` runner 一次构建 Universal
  (arm64 + x86_64)，随后由 `tools/split-macos-universal.sh` 裁为两个单架构
  DMG。这样只需一个 Intel macOS runner，不依赖容量紧张的 macOS arm64 runner。
- Linux AppImage `amd64`：`ubuntu-24.04` runner
- Linux AppImage `aarch64`：`ubuntu-24.04-arm` runner

`.github/workflows/windows-build.yml` 在 `dev` push 或手动 `workflow_dispatch`
时构建两个作业：`windows-latest` 的 x64（amd64）和 `windows-11-arm` 的
arm64（aarch64）。两者都使用上游的 MSVC + Ninja 流程；Windows amd64 使用
DirectML，Windows arm64 使用 CPU 版 ONNX Runtime 和静态 MSVC 运行库。
每个作业都会上传 30 天有效的 zip、DMG 或 AppImage 以及对应 SHA-256 文件；
Linux AppImage 作业会在 Xvfb 下运行九项内置 smoke，Windows arm64 作业也运行
同一组 smoke。

## macOS DMG

需要装有 Xcode Command Line Tools、CMake 3.24 或更高版本，并能访问
GitHub 下载 CMake 依赖。当前 CMake 源目录是 `juce/`，下面的脚本和 CI
都已经使用 `-S juce`。

```bash
python3 -m pip install -r tools/requirements-dmg.txt
./tools/build-macos-universal.sh
```

脚本默认用 `arm64;x86_64` 构建，设置 `CMAKE_OSX_DEPLOYMENT_TARGET=13.3`、
`HACHI_ENABLE_ONNX_ANALYSIS=ON`，然后调用
`tools/package-macos-dmg.sh` 生成并验证 UDZO DMG。输出及 SHA-256 位于
`dist/`。

单架构构建可通过 `HACHI_MACOS_ARCHITECTURES` 指定：

```bash
HACHI_MACOS_ARCHITECTURES=arm64 HACHI_MACOS_BUILD_DIR=build/macos-aarch64 \
  ./tools/build-macos-universal.sh
HACHI_MACOS_ARCHITECTURES=x86_64 HACHI_MACOS_BUILD_DIR=build/macos-amd64 \
  ./tools/build-macos-universal.sh
```

打包脚本会按目标架构校验主程序，并验证 ONNX Runtime 依赖包含所需 slice，重新签名，
用 `hdiutil verify` 校验镜像，再只读挂载并验证应用包。默认使用 ad-hoc
签名；如果要分发给其他用户，可以设置自己的签名身份：

```bash
HACHI_CODESIGN_IDENTITY='Developer ID Application: Example (TEAMID)' \
  ./tools/build-macos-universal.sh
```

脚本未实现 notarization。由于 ONNX Runtime 的 universal2 动态库本身要求
macOS 13.3，本包的最低系统版本也设为 13.3。

可调整的环境变量：

- `HACHI_JOBS`：并行编译数。
- `HACHI_DISPLAY_VERSION`：包版本标签，默认 `dev`。
- `HACHI_MACOS_ARCHITECTURES`：`arm64;x86_64`（默认，Universal）、
  `arm64` 或 `x86_64`。
- `HACHI_MACOS_BUILD_DIR`：构建目录，默认 `build/macos-universal`。
- `HACHI_FETCHCONTENT_BASE_DIR`：CMake FetchContent 缓存目录。
- `HACHI_DMG_BACKGROUND`：覆盖 DMG 背景图，默认
  `resources/dmg/background.png`（同目录会优先使用 `@2x` 版本）。
- `HACHI_DMGBUILD_PYTHON`：带 `dmgbuild` 的 Python，默认 `python3`。
- `HACHI_ONNXRUNTIME_SOURCE_DIR`、`HACHI_JUCE_SOURCE_DIR`、
  `HACHI_YAML_CPP_SOURCE_DIR`：已有依赖源码目录，可避免重新下载。

## Linux AppImage

需要 CMake、Ninja、GCC/Clang、`patchelf`、`file`、`appimagetool`，以及
JUCE 所需的开发库：ALSA、FreeType、Fontconfig、libGL、X11/Xext/Xcursor/
Xinerama/Xrender/Xrandr/Xfixes/Xi/Xxf86vm/Xss 和 libxkbcommon。可用发行版包
安装，也可在 NixOS 上通过 `nix-shell` 提供。

```bash
APPIMAGETOOL=/path/to/appimagetool.AppImage \
  ./tools/build-linux-appimage.sh
```

脚本调用 `tools/package-linux-appimage.sh`，后者会把二进制、翻译、
DiffSinger 脚本、ONNX Runtime、X11 运行库和 glibc 动态加载器一起放入
AppDir。`AppRun` 显式使用包内加载器与其 `lib/` 目录，因此不依赖构建机的
`/nix/store` 路径。`APPIMAGE_RUNTIME_FILE` 可传入
[AppImage type2 runtime](https://github.com/AppImage/type2-runtime/releases)
文件，避免打包工具临时联网下载。

在 NixOS 等非 FHS 环境，CMake 不会把 `dlopen` 的 X11 库写入可执行文件
的 `DT_NEEDED`，需要用 `HACHI_LINUX_EXTRA_LIBRARY_DIRS` 传入以冒号分隔的
库目录；打包脚本会把其中的 X11/libGL 依赖及其传递依赖放进 AppDir。
在普通 FHS 发行版上不设置该变量时，脚本会用 `ldconfig -p` 找到这些库。
`HACHI_ONNXRUNTIME_SOURCE_DIR`、`HACHI_JUCE_SOURCE_DIR`、
`HACHI_YAML_CPP_SOURCE_DIR` 与 macOS 脚本含义相同。

没有 FUSE 用户态挂载环境的系统（例如未启用 AppImage 支持的 NixOS）可以
直接运行解包模式，不需要额外安装 FUSE：

```bash
APPIMAGE_EXTRACT_AND_RUN=1 ./dist/HachiShifter-Next-dev-Linux-amd64.AppImage
```

## 已做的跨平台源代码修复

- 用 `std::atomic_load_explicit`/`std::atomic_store_explicit` 取代 Apple
  libc++ 尚未实现的 `std::atomic<std::shared_ptr<T>>`。
- 将 `<syncstream>` 诊断输出改为互斥锁保护的缓冲输出。
- 浮点字符串解析改为严格的 `strtod` 整串解析（不依赖 macOS 26 才开始提供
  的浮点 `std::from_chars`）。
- 修正 macOS 大小写敏感编译时的相对头文件路径。
- ONNX Runtime 模型路径在 Windows 使用宽字符、在 macOS/Linux 使用 UTF-8。
- 修复 GCC 16 下 `juce::var` 到 `std::int64_t` 的歧义转换，以及 C 文件在
  C23 默认模式下的 `bool` 定义冲突。
- yaml-cpp 0.8.0 在 GCC 16 下补上 `<cstdint>`，并把 C 语言标准固定为 C11。
- macOS 构建使用指向可执行文件目录的 `@executable_path` rpath，并把
  ONNX Runtime universal2 动态库放到应用包内。
- 非 Windows 的文件选择器可以选择无扩展名的 UTAU 渲染器，AI 会话记录
  使用 JUCE 的跨平台应用数据目录。

Windows 专用的可选集成（例如 MSIME、Melodyne 和本地 AI CLI 进程管理）
保持原有行为；在没有对应 Windows 服务的平台上，它们会显示原有不可用
提示，而不会阻止核心编辑器启动。

## 本分支验证

- macOS：`lipo -archs` 确认主程序与 ONNX Runtime 均为 `arm64 x86_64`；
  `codesign --verify --deep --strict`、`hdiutil verify` 和只读挂载通过。
- macOS DMG 外观：只读挂载后确认 `.DS_Store` 写入自定义背景（`backgroundType`
  为 2）、136 px 图标尺寸、`HachiShifter Next.app` 位于 `(200, 230)`、
  `Applications` 位于 `(600, 230)`；`licenses` 与 `BUILD-INFO.txt` 带 Finder
  hidden 标志，`.VolumeIcon.icns` 使用应用图标；amd64 与 aarch64 裁切后均通过
  主程序/ONNX 依赖 `lipo` 与签名校验。
- Linux：在 `192.168.1.8` 的 NixOS x86_64 上，通过虚拟 X 显示从打包后的
  AppImage 运行了以下 smoke，全部退出码为 0：
  `smoke-track-types`、`smoke-engine-view-capabilities`、`smoke-focused-defaults`、
  `smoke-transition-pair-import-options`、`smoke-translation-file`、
  `smoke-translation-no-file`、`smoke-mld5-false-uv-audio`、
  `smoke-mld5-continuous-audio`、`smoke-mld5-render-order-ui`。
