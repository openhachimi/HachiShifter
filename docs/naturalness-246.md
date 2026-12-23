# 246 · 自然度实验与适用范围

只在进程级启用；不更改原工程、声库、已存控制点或默认渲染。实验项目用新目录，不复用历史轨道。先合成再拼接。以下为单一歌曲证据，不是其它歌手或曲目的保证。

## 选材

用 `--build-native-auto-material-variants SCORE BANK DICTIONARY NEW_OUT --all-tracks --read-only-library-receipt RECEIPT --preserve-source-expression`，沿用 245 的 278 录音库，以 `--render-project-mld5` 分别验证 01 和 02。以匹配音符的实际弹性元音源时长除以目标时长，不用整段 WAV 比率；极短弹性区间不代表整个元音（例如 26 ms 弹性段仍可有 208 ms 总元音）。

|按顺序叠加、每步只开一项|绑定|弹性压缩 >3 倍|连续组 / 组内音符|选定桥数|
|---|---:|---:|---:|---:|
|原报告|726|11|10 / 20|477|
|HACHI_TEST_VOWEL_COMPRESSION_COST=1|726|5|7 / 14|480|
|再开 HACHI_TEST_MATCHED_CHAIN_COST=1|726|6|23 / 46|474|

压缩项是上限有限的排序代价，非淘汰；连续奖励仅作用于已证实、两端有可用音核、时长比和移调距离达标的内部连接。链数不是自然度。26.67/93.33 s 同元音接缝两侧各取相距中心 55 ms 的 40 ms 窗，按 150/900/1800/3500/6000/10000 Hz 分带，以总带能量归一后计算各带 dB 差的绝对值均值。角色 5.92→2.15 dB、UTAU 5.91→2.16 dB，但新长音稳定区约弱 2.4 dB，听感仍有换声。两处为重复唱段，不作为独立样本。

`HACHI_TEST_LOCAL_FIT_BANDS=1`：仅在强制屏障后清空比较用的累计 fit，保留成本和回溯。原实现把前句小数余量带入下一句，改变取整后的同档关系。合成夹具正反例通过，未用它生成表中工程。所有选材实验均默认关闭。

## 角色表达

`HACHI_EXPRESSION_BUDGET=character-score-centre` 仅让受锁定的自动源趋势普通音改用谱面中心；不改显式参考、手动编辑、清浊掩码、已有滑音及限制器参数。未设置则保留导入弯音参考。不要与 `off`（关闭限制）混用。每次更改后以新进程重载。UTAU 实验前后 SHA-256 均 F09867DF50445C0ECDE95E5A06CFDBF2FF44B34E8A58AC3D64107DE5C962A69C。

在连续组选材上，角色模式 723 个请求音身中位偏差 >100 cents 从 41 到 0。实际 WAV 另测：40 ms 窗、5 ms 步长，12 kHz 低通抽取，归一化自相关峰 ≥0.8，取达最高峰 94% 的首个合格峰，抛物线精化；只比音长 ≥100 ms、音身中间一半至少 5 帧且三版共同有声 ≥70% 的 334 音，排除 cl 和未绑定音。对谱面中位绝对偏差 9.28→7.19 cents，P95 149.62→42.61，>100 cents 25→9；相对 UTAU 实际音身 P95 则 53.37→182.30。自相关仍会误判泛音、重叠和音头。这是表达取舍，不是音准全面提高。

78.85 s 的 ba 原谱定义在 126.7 ms 仍低 291 cents、140 ms 才回正；自动连接窗已于 78.792 s 结束。角色 own/shared/finalSingle 均 72.946，最后预算参考导致请求约 70.39；不能定性为自动滑音错误。两个 pu 的实测请求中位 −15.58、−12.58 半音；另一个候选距离超过八度的 shu 是纯 UV，不能按移调统计直接惩罚。原库与上游 298 条标注均缺 hy o，字典含 hyo，不把 hy a 或 hy u 冒充该音。

## 工程复核与回归

工程专属降权入口已移除。live MCP：从 `editor_status` / `editor_query` 读取 `document_id`、`expected_revision`（取 revision）、`note_id`（取 id）、`material_audio_id`、`material_region_id`，传 `editor_review_material`，只打开现有换源器，`committed=false`。未授权自动换音；不更新库。已验工具声明与缺参拒绝，完整交互仍需人工复核。

最终默认构建 12 个专项退出码 0：自动选材计划/索引/推荐、音身校准/音高模式、虚拟音高计划/跳转、render-key、score-baseline、MLD5 recovered/continuous、MCP schema。新参考开关另测校准/模式/虚拟计划通过；245 冻结工程默认 SHA-256 仍为 518182A266FD4C23BA9FAE4EAFE5C49AE1956CAE7EDA8E3E8D8520EEB7D92A45。
