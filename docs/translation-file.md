# 五种语言的外置翻译

程序从 EXE 同目录的 `lang/translations.tsv` 读取简体中文、繁体中文、日语、韩语和英语。五种语言集中在同一个 UTF-8 表格中，均不编译进 EXE。源码文件为 `juce/resources/lang/translations.tsv`。

本次以本地 0.27 的简体中文为准；其他四语优先使用 GitHub dev `905c13267adb1eb5ad17a0fdd330914870d54223` 的译文。本地独有功能保留已有翻译，缺失提示补齐五语。此操作只迁移翻译机制及显示层，不合并 dev 的音频、虚拟连接或编辑行为。

设置 → 界面提供“打开翻译文件”和“重新载入翻译”。编辑后重新载入会刷新主界面及设置；已打开的其他工具窗口可关闭重开。换语言沿用原有应用按钮。重新载入不会保存设置输入框中尚未应用的值。

列顺序：`key`、`zh-CN`、`zh-TW`、`ja-JP`、`ko-KR`、`en-US`、`note`、`aliases`，以制表符分隔。不要用逗号代替制表符，也不要修改稳定 key 或 aliases 映射。单元格换行写作 `\n`，制表符写作 `\t`，反斜杠写作 `\\`；保留 `{count}` 等占位符及其数量。

空翻译只回退到同一文件中的英语。缺词显示 `[key]`；损坏或缺失文件保留本进程上次有效的文件目录，首次启动无有效文件时没有内置语言表兜底。重复 key 首行生效并报告；占位符不匹配的单元格被拒绝。导出不会覆盖未知格式的已有文件。歌词、素材名称、路径、用户自定义预设和工程数据不参与翻译。

CMake 每次构建都会同步语言文件，Windows 打包流程要求包含它。复制或更新程序时必须同时复制 `lang` 文件夹；请先备份自己的译文修改。本次公开版本仍为 0.27。

检查命令：

```text
python tools/validate-translations.py juce/resources/lang/translations.tsv
python tools/generate-ui-literals.py
HachiShifterNext.exe --smoke-translation-file <输出目录>
HachiShifterNext.exe --smoke-translation-no-file <输出目录>
HachiShifterNext.exe --smoke-file-only-translation-ui <输出目录>
```

三个测试各自使用独立进程。界面测试应设置 `HACHI_TEST_SETTINGS_DIR` 为独立测试目录，避免改变日常设置。静态扫描检查翻译入口，真实窗口检查覆盖设置各页、发音素材选择器、DS 发音和 HAMOOD；不把这些检查等同于所有音源和后端错误的完整运行验收。
