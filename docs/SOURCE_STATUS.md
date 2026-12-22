# HachiShifter Next 0.31 · 更新 375

本分支包含 0.31 编辑器截至更新 375 的源码，延续 [v0.28](https://github.com/openhachimi/HachiShifter/tree/v0.28) 的历史。新增的[时间锚点](updates.md)可在原生音符内局部调整咬字。使用说明和后续修改入口见[代码指南](AI_CODE_GUIDE.md#handles375)，原作者授权见 [HS-TimeHandles 许可](TimeHandles-LICENSE.txt)。

## 源码范围

包含 JUCE 编辑器、内置后端、外置引擎适配、AI 与 TTS 桥接工具、测试、构建脚本及第三方源码。模型权重、外置 WCSNDM 0.0803 程序、用户素材和已编译编辑器另行提供。Windows 构建方法见[仓库首页](../README.md)，变更按编号列在[更新记录](updates.md)。

[SOURCE-MANIFEST.json](../SOURCE-MANIFEST.json) 按 Git 中保存的文件字节记录大小和 SHA-256，清单自身除外。若本地 Git 自动转换行尾，请用 Git 归档或禁用自动转换的检出副本核对。

## 本机验证范围

Windows x64 的维护回归共 23 项通过，包含时间锚点专项测试。该专项覆盖 40 个检查点，包括撤销、重开工程、分割合并和发音时间变化。使用 48 kHz 测试音对 11 个可用后端分组导出，拖动锚点后发音提前，输出采样数保持不变。

旧版和本版的独立 `--smoke-native-pitch-seam` 检查均在 `rises_across` 断言处失败。当前构建未启用 VocalShifter 原生后端。
