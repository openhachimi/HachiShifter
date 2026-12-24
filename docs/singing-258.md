# 258 · 演唱流程验证

- `--preview-japanese-batch INPUT.tsv JAPANESE_MODELS NEW_REPORT.json`：每行 WAV 绝对路径，Tab 后可给校订的空格分隔读音；否则用 ASR。调用原生 JapaneseAutoAnnotation，不发布。失败行保留诊断，任一失败返回 4。中断时同一输出名通过 `.partial` 下的逐行文件恢复，按模型资源、行文本、音频 SHA 核对成功项。已有最终报告不覆盖。静音、跳音不强行生成发音。只有每个变体都由带 SHA 的原始 SP 标注和无音高 SP 行构成时，允许登记为不带 F0 的静音。
- `--build-native-auto-material-variants` 在单轨、已验证只读库模式可传 `--pin-takes ABSOLUTE.json`。提供 scoreSHA、manifestSHA 和 takes 数组；元素为 startUs（整数）、label、audio（库内相对路径）、audioId、regionId、alias。通过 Index fixedSources 和完整路由重新规划，无法实现则拒绝；不是修改现有用户工程的命令。手动独立替换会保留旧 VC，换辅音长度后应另做 `--audit-native-vc-routes`，不能用试听代替时钟验证。
- 实际素材 349 条，345 份有声学缓存，4 份明确 SP。85ms 同源曲线实测曾被 100ms 校验误拒，现按传入策略重算。混音轨通过 `add_track` accompaniment 和 `import_audio` 导入，零调音音符；MCP A/B 增加 duration_seconds，句尾 270ms 越界已按实际 WAV 校正。回归：注册、原生索引、滑音、应用、MCP schema、主窗口素材变体。没有部署或推送。
