# 日语自动标注（0.28）

更新 255：原生素材编辑器的发音总览顶部增加“为当前录音生成日语注音…”。自动带入当前 WAV 与所属标注根目录；有未保存字段或草稿时先提示保存或放弃，打开分析本身不改写标注。确认后打开新标注变体，原有草稿不重定向。

其他入口：文件菜单的“日语 ASR / TIFA 自动注音…”，以及素材管理器中文件夹或录音的右键同名菜单。文件夹入口处理其支持录音，录音入口只处理该录音；支持 WAV、FLAC、AIF/AIFF，每段 0.05–60 秒。

参考 GitHub dev `905c13267adb1eb5ad17a0fdd330914870d54223` 的原生 ONNX 后端、音节分组、批量预览和三模式窗口实现：

- 推理：重新运行 ASR 识别，再由 TIFA 对齐。
- 仅推理识别：只识别并回填罗马音音节，不生成可保存标注。
- 仅推理对齐：按当前录音人工栏中的修正音节进行对齐，不运行 ASR。

默认 CPU、4 个推理线程，也可选 DirectML。识别结果为日语罗马音音节，不是汉字或假名歌词转写。识别与边界需人工复核；失败时不伪造边界，对齐失败后仍保留识别文字供修改。每个录音保留独立的人工输入。

确认标注后复用 `OttoMaterialIO` 原子追加独立标注变体，既有变体、源 WAV 和工程音符不覆盖。当前录音保存后打开共用素材编辑器中的确切新变体继续编辑；已有脏编辑窗口不重定向。项目切换后旧窗口的预览不得登记到新项目。旧 OTO 文件夹需先使用已有迁移入口，不用新的部分 OTTO 遮蔽旧标注。

本地适配保留原有 `PronunciationTiming` 的 P/C/overlap 与相邻音节连接字段，没有移植 dev 的新双边 profile、虚拟连接或整组合成系统；已有本地调音、共享音高线与跨音符颤音行为保持。

默认资源目录为 EXE 旁 `models/japanese_annotation`：

```text
asr/model.onnx
asr/model.meta.json
asr/phoneme_vocab.json
tifa/spectrogram.onnx
tifa/model.onnx
tifa/config.json
tifa/vocabulary.json
tifa/japanese_dict_full.txt
manifest.json
```

[RomajiASR v1.0.0](https://github.com/Xiantaidu/RomajiASR/releases/tag/v1.0.0) 的官方 exp12 ONNX：16 kHz float32 → int64 pred_ids，CTC 合并后经字典合为音节。ASR 帧不冒充精确对齐。

[TIFA 1.0](https://github.com/openvpi/TIFA/releases/tag/v1.0.0) 使用官方源码 `d246be1cc2e202613213ca60a4e5d35e71a2fb6a` 的 deploy.py 导出 opset 18。48 kHz 波形先经过 spectrogram 图，再通过 model 图得到余弦相似度，由对应版本 flat decoder 解码。仅部署实际使用的两张图，未训练或改写模型权重；模型约束和许可见资源目录的 PROVENANCE 与 LICENSE 文件。

软件内推理仅使用现有 ONNX Runtime，不启动 Python。模型按需加载，各阶段结束释放会话，不在启动时常驻；文件夹按录音依次处理。导出环境与原始 PyTorch 模型不打入用户软件。

回归入口：`--smoke-japanese-modes OUTPUT [REAL_AUDIO MODEL_ROOT]`、`--smoke-japanese-safety OUTPUT REAL_AUDIO MODEL_ROOT`、`--smoke-japanese-dialog OUTPUT REAL_AUDIO MODEL_ROOT`。真实录音验证只证明执行、数据与保存流程，不代表普遍识别准确率。双包规则见 [packaging.md](packaging.md)。

### 导入后登记录音的原始语言

在素材管理器中展开文件夹，右键录音，选择「选择原始语言 → 日语」。对已经有 OTTO 登记的 Melodyne 素材，使用该版本已有的音符边界，仅补全未命名的普通发音。尚无分段的录音使用本工程中该源文件的原生音符位置。没有音符时仅登记语言。可以再次执行以补充尚未识别的音符，已命名的别名会保留。

识别使用日语 ASR 模型和发音词典，按每个音符的物理源采样范围读音频。每个范围的推理输入在两端各补 120 ms 静音。结果写到素材的 otto.ini，可以在素材编辑器中人工校正。未安装模型时仍可登记语言，模型补齐后可再次选择日语。菜单操作不会启动整段 TIFA 对齐。