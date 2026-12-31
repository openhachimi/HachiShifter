# Windows 离线构建依赖核对

在独立构建目录运行 `python -B tools/audit-external-inputs.py <构建目录> <隔离程序输出目录>`。只读现有缓存及文件，不运行依赖。对照 [外部输入快照](external-inputs.tsv)；确认版本及文件变化的原因后才用 `--write` 更新。仓库内源码与声明另见 [构建输入清单](build-inputs.tsv)。

|依赖|来源及用途|交付前核对|
|---|---|---|
|JUCE 8.0.8|`juce-framework/JUCE` 标签；界面、音频设备和 VST3 宿主|模块声明为 AGPLv3 或商业许可，核对适用路径；SDK 及嵌入组件另查相应文件。Windows 配置会修改 JUCE 辅助工具、插件兼容及绘图代码，必须使用独立源码副本，不共用用户安装。|
|yaml-cpp 0.8.0|`jbeder/yaml-cpp` 发布归档；配置解析|保留 MIT 版权和许可声明。|
|AstraF0 FP32|[原版推理定义](https://github.com/KdaiP/AstraF0/tree/f1b4d62dc9e71cae825133b83aad1dfa58d81478)；[固定版 ONNX 与模型许可](https://github.com/KakaruHayate/libastraf0/tree/a37947ab5b85b21d58a174355dad352944125396/models)|保留模型目录 MIT 全文（Copyright (c) 2026 AstraF0 contributors）。`tools/prepare-astraf0.ps1 -CheckOnly` 核对权重与声明的独立 SHA-256。这里不包含 libastraf0 的 MPL-2.0 库源码，不将模型许可套用于该库。|
|Microsoft.ML.OnnxRuntime.DirectML 1.22.0|NuGet；ONNX 推理，含共享提供程序|核对 MIT 和第三方声明，不能代替模型权重、数据或声库的授权。|
|Microsoft.AI.DirectML 1.15.4|NuGet；Windows 加速，版本与 ONNX 包依赖一致|核对微软 DirectML 软件条款、代码许可和第三方声明，不等同于 ONNX 的 MIT。|

**范围限制**：源目录覆盖下载流程，版本来自本地元数据，未证明原始归档来源或签名。快照只比对列出的文件，并非全部间接依赖清单。Linux ONNX 下载分支未固定归档摘要，本次未构建或验证。仓库根许可中的历史“可选 LLSM2”措辞不代表当前可忽略 GPL：WCS 仍实际链接共享 `llsm`，另有 WCS GPL 声明。本地 MLD 来源和转授权、JUCE 授权路径、组合分发兼容性、模型及其他第三方条款仍需人工复核。此表不是许可批准或配布授权。
