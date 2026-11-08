# ds-agent 分支：DeepSeek 音MAD 调音 agent + HachiShifter 适配

这个分支给队友看和试用，基于上游 `dev`（0e0f913），包含两部分：

- **`src/`**：为自动调音补的 HachiShifter 改动，包括 MCP 接口、MLD5 宿主适配修复和素材编辑交互改进。
- **`otomad-agent/`**：用 DeepSeek API 驱动 HachiShifter 调人力/音MAD 的 agent，以及配套的标注、选字、实验工具。

上游原有的 `README.md` 未改动，其他分支没有修改。

---

## 这个 agent 做什么

输入一段旋律（MIDI 或 USTX，带歌词）和一个已经标注好的单字/多字素材库，agent 会：

1. 用 HachiShifter 建立乐谱轨；
2. 为每个字选素材：按移调幅度、拉伸倍数、初审得分、辅音占比、录音噪声打分，能用同一条录音里连续说出的词时优先整段取用；
3. 把素材绑定到音符：元音起点对齐音符，辅音提前进入；
4. 定音高（默认中心按谱面、保留素材自然起伏）、平衡音量、用 MLD5 渲染、自检。

agent 循环由 DeepSeek 完成选字和调整决策；也可以完全不调用模型，用确定性规则选字，做对照实验。

## 推荐流程："最简"做法

经过两首歌、十几轮盲听，结论是：**处理越少越好**。

- 只放素材、中心按谱面、保留素材自然的音高起伏，不切分、不连音尾巴、不断开。
- ワンダー 上用户打 5 分（满分）；快歌 サイエンス 上，"最简"也优于加入任何一个额外步骤。
- 音高线建议由作者自己画，或以后用音高模型生成后套用。

其他试过但不推荐的做法，结论记录在 `otomad-agent/HANDOFF_*.md` 里：连音尾巴、按音高线复杂度切分、Melodyne 式拟合、辅音前收元音、套用 SV 的辅音时长和音高线、MLD5 噪声分离。

## 环境搭建

1. **构建 HachiShifter**：
   ```
   cmake --build build-integrated --config RelWithDebInfo --target HachiShifterNext --parallel
   ```
   源文件是 CRLF 换行，提交时请保持。
2. **模型**：GAME / FCPE 等模型使用 HachiShifter 完整运行包里的 `models` 目录，用环境变量 `OTOMAD_MODELS` 指定；程序路径用 `OTOMAD_EXE` 指定。默认值见 `otomad-agent/otomad_config.py`。
3. **素材库**：仓库不含任何音频。把自己的素材放到 `otomad-agent/library/<子目录>`，用 `otomad-agent/annotator/` 的脚本标注：
   - `annotate_ja.py`：日语单字素材，用 HubertFA 对齐出辅音和元音的分界（P 点），并测音高；
   - `annotate_ja_multi.py`：多字素材按音拍切分；
   - `prescreen.py`：初审，测试素材在移调和拉伸后是否仍然干净，同时测响度；
   - `repair_p.py`：修复对齐失败的 P 点（P 落在文件末尾，或辅音短于同类常见长度的一半），会先备份；修完后用 `prescreen_fixed.py` 重测这些条目。
   - 在 HachiShifter 界面里注册素材目录，否则界面上拉伸素材时会报 "No usable pronunciation"。
4. **DeepSeek**：设置环境变量 `DEEPSEEK_API_KEY`，运行 `otomad-agent/agent/runner.py`。
5. **只做对照实验**：
   - `otomad-agent/agent/auto_pick.py`：确定性选字；
   - `otomad-agent/agent/replay_render.py`：同一套选字只改一个变量重新渲染，带 `--pitch source`、`--mute-parity` 等诊断开关；
   - `otomad-agent/pilot/`：盲听页的打分和答案。

## HachiShifter 这边改了什么

### MCP 接口（给 agent 用）

| 工具 | 作用 |
|---|---|
| `material_query` | 按歌词查询素材候选和词链 |
| `replace_note_material` | 把乐谱音符绑定到素材；`vowel_fit=trim` 裁掉过长的元音，而不是硬压缩 |
| `split_note` / `merge_notes` | 切分、合并音符 |
| `disconnect_notes` | 断开相连的素材音符 |
| `move_native_notes` | 移动素材音符 |
| `set_track native_audio_overlap` | 允许同一轨里的素材重叠 |
| 导入时的 `pitch_algorithm` | 导入时直接指定算法 |

### MLD5 宿主适配

- **接缝修复**：同一条录音切开、再断开的片段，原先会各自单独渲染，每个接缝出现 8～27 dB 的音量洞，听起来像极短的杂音打断发声。现在首尾相接、源音频连续的片段会合并成一段连续渲染。
- **重叠尾巴的音高**：重叠的尾巴保持自己的音高，不被下一个音拉走。
- **性能**：音频重建改到后台；连续源会话增量规划；缓存标识修正；实时 MCP 的音频任务改为异步。
- **诊断**（默认关闭）：
  - `HACHI_MLD5_DUMP=<目录>`：导出每个渲染请求的输入、输出和控制量；
  - `HACHI_MLD5_SESSION_TRACE=<文件>`：记录连续源会话的合并结果和被拒绝的原因。
- **回归**：麦乐迪导入的 teio 工程，渲染结果与麦乐迪导出逐采样一致。

### 素材编辑交互

- **淡入淡出把手**：素材块左上角和右上角的小把手，拖动即可淡入、淡出。只影响这一个音，相连的邻居音量不变。
- **拉伸分区**：
  - 没有选中音符时，拖前端只伸缩辅音，拖后端只伸缩元音；
  - 选中音符后整体拉伸，元音起点仍对齐 MIDI 音符。
- **断开音频**：只作用于选中的音符；断开后拉伸，辅音不再在显示上消失。
- **粘连音频**：同一条录音切开的片段重新粘连后，音高线和声音保持不变。

### 测试

```
"HachiShifter Next.exe" --smoke-native-fade-handles <dir>        # 19 项，全过
"HachiShifter Next.exe" --smoke-native-audio-disconnect <dir>    # 33 项，全过
"HachiShifter Next.exe" --smoke-native-audio-link <dir>          # 2 项待定（见下）
"HachiShifter Next.exe" --smoke-native-note-move <dir>           # 3 项原有失败
```

**已知问题**：
- 粘连后拉伸中间音，邻居音是被压缩还是整体平移，尚未定论。当前是压缩，与麦乐迪同一音频块的行为一致。
- `native-note-move` 有 3 项原有失败，测的是普通录音音符前端拉伸的旧行为，在本次改动之前就存在。
- 界面手感（拖动跟手等）只经过自动测试，还需要在真实界面里验收。

## 素材侧的经验（选字和标注质量比流程更重要）

- 杂音的主要来源是**辅音被标得太短**：HubertFA 对齐失败，P 点太早或落在文件末尾。用 `repair_p.py` 修复。
- **录音本身嘶哑或气声重**的素材，渲染后必有杂音。选字时按元音段的谐波噪声比（`hnr_db`）扣分。
- **WORLD 不适合说话类素材**，很多发音只剩气声；用 MLD5。

## 仓库里没有的东西

素材音频、渲染结果、模型、素材库镜像、本地任务文件（含绝对路径），以及他人的 SV 工程和渲染。见 `otomad-agent/.gitignore` 白名单。
