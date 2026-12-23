# 247 · 通用声学修复，等待听验

默认路径：两种 MLD 引擎用原采样率的 UV 颗粒读时钟，时间图只定位颗粒，在有声侧交接。`HACHI_MLD_UV_TRANSPORT=0` 回退旧版，1 为早期试验。混音器不再单独提前播放已合成 PCM；`HACHI_MLD5_TEST_ALIGN_LEAD=1` 仅作反例。新建 MLD3 先合成后拼接策略及相应导出可复用 MLD5 的同源会话证明，不强并独立录音或虚拟组，保留原内核；`HACHI_MLD3_CONTIGUOUS_SOURCE=0` 可关闭。实际歌曲的 MLD3 合并开关未改变本次 PCM，合并本身用合成夹具验证。

试听候选不是安装版默认。用 246 同一只读库及原谱，重新生成至新目录：`HACHI_TEST_VOWEL_COMPRESSION_COST=1`、`HACHI_TEST_MATCHED_CHAIN_COST=1`、`HACHI_MLD_DECAY_RANK=1`。保留原音头，`HACHI_MLD_BODY_BUDGET=0`。降权仅针对非无声化上下文、已有极低有声占比、稳定能量过短和衰减尾部证据的长音；不排除最后候选。726 绑定、474 桥、23 组，15 个音符选材改变，包含后续评分连带变化。缺失音不合成假素材。

试听渲染：`--render-project-mld5` 两版，`--render-project-mld3` 角色版。新进程设 `HACHI_EXPRESSION_BUDGET=character-score-centre`、`HACHI_MLD_PEER_RESCUE=1`、`HACHI_MLD5_PERIOD_SUPPORT=guarded`、`HACHI_MLD_UV_RELEASE=1`、`HACHI_MLD_VC_SHARE=1`。接收方实测发声抑制多余尾补；仅单声道、非连续且周期可靠的 MLD5 突然耗尽尾部尝试补读，限末 6 ms，复核峰值跳变。VC 只在有实际三方重叠时试延前音交接。不改源、谱面和音高锚点。未启用额外 UV 功率补偿、全局短淡化、全面变更 Q 或无条件周期补读。

同一候选关闭预移前后三版音符内 3–50 ms、振幅 <1e-6 的短数字静音分别从 4 到 0；不含所有弱音或闭塞。实际 60.833 s 前的静音来自混音时钟。78.958/79.375 s 为明确 cl。切勿按总静音或一阶差分直接判定听感。检测未能证明完全消除机械感。

验证：MLD3/5 独立测试含 32/44.1/48/96 kHz、立体声、整段 UV 与中间变速、同源和独立演唱、前静音尾部保留。17 项中 16 项退出 0。WORLD 的 native-virtual-peer-waveform 4 项失败，关闭候选开关仍退出 4，未查清原因；另一次 NSF native-virtual-mixer 缺模型包。不能据此称全套通过。无需部署，人工确认之前不进行工作流或 MCP 工作。
