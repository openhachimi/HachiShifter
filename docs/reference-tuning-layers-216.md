# 参考层驱动调音层：默认分层与自动选素材

## 当前契约（2026-11-16 用户纠正）

- Hachi 原生 UST/USTX/MIDI 的 GUI 导入默认分层，旧 `import.scoreReferenceLayers=false` 不再关闭此行为。多声部导入对每个新原生声部分别配对；不隐式迁移已有 HJPX、不改变 UTAU/DiffSinger 目标。
- 参考层只读、不发声，但**不是失去作用**：参考音符的右键保留“自动选素材”。参考谱面的歌词、音高、时间、时长驱动选材，结果只写配对调音层。
- 参考右键不再落入左键输入路径；仅打开菜单不生成音符。参考菜单不提供删除、切分等修改参考内容的命令。
- 调音层初始为空；不为打开面板、预览或取消提前创建可编辑谱面。

## 唯一选材/提交路径

`ProjectModel::projectScoreReferenceTargets` 是纯快照投影：验证参考/调音配对，将参考 ID 映射为稳定调音 ID，只在传入快照中创建必要的 score-only 目标。显式子集只物化子集；空范围使用完整参考谱面；不靠歌词或相同几何合并不同参考音符。重复生成复用同一目标 ID，已有调音编辑不被重新复制覆盖。

Main 自动选材控制器在 worker 使用投影快照调用既有 `NativeAutoMaterialIndex::prepare/resolve`，不另写推荐器、音频放置器或来源证明逻辑。

既有 `applyAutomaticMaterialSources` 接收可选调音层上下文，在自己的 staged.project 中执行同一投影，再复用现有源替换、缺音、CVVC bridge、虚拟连接、完整 SHA/clock 校验与一次 live publish。预览不改 live/history，不调度 tickets；确认后目标音符、材料绑定与桥接一并提交，一次撤销恢复。

原生物理素材、完整 CV→真实 VC→完整 CV、MLD5、来源检查保持原权威。参考层本身依旧不传给 native writer 当可编辑轨。

## 测试入口与证据

- `--smoke-reference-tuning-layers OUT`：基础保存/冷读、配对、投影、子集/整轨、只读参考指纹、preflight 不写入、一次撤销、歧义配对拒绝及参考菜单路由。
- `--smoke-main-auto-material-ui OUT`：真实 Main 菜单、已注册根、worker、模型预览、取消、stale、publication gate、实际材料绑定及一次 undo/redo；本次改为从只读参考层驱动空调音层。
- 本次最终结果：分层专项 **43/43 PASS**；实际 Main 自动选材 UI、main-material-cycle、main-material-picker-scope、native-material-audibility 全 exit 0；原生 **21项矩阵全 exit 0**。输出 `G:/test/reference-auto-v54-final` 与 `G:/test/reference-auto-v54-matrix`。
- 已备份部署 D/G，EXE SHA256 `19DE15FDDFF1CD3725F8C9FFC08F7EAB93734CC2E71D8304537C4B30C50C2CE3`；收据 `G:/hjm-perf215/deploy-v54-default-reference-auto/deploy-receipt.json`。安装版分层专项及真实 Main 自动 UI 复测 exit 0，输出 `G:/test/installed-v54-reference-auto`。

## 撤销此前错误测试结论

此前反复运行的 `--smoke-main-native-score-replacement-ui` **不是已注册命令**，缺参数或错误拼写会进入普通 GUI，而非测试。正确入口是：

```text
--smoke-native-score-replacement-ui OUT NSF_MODEL
```

因此此前“在 v51 基线也挂起，属于既有测试缺陷”的结论撤销；没有执行到测试就不能判定测试缺陷，也不能把那些运行计作通过。原 29 项测试未驱动真实 Main 点击回调，不能代替本次端到端自动选材验证。

## 范围

本次修复默认分层与参考驱动自动选材；不改源 PCM、CSV、OTTO、字典、DSP 或 F0 算法，不声明全曲主观听感通过。历史 v52/v53 的“默认关闭/参考右键禁用”不再是当前契约。
