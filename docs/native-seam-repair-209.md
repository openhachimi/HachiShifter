# 209 · 用户实际反馈后的原生接缝修正（已部署，整曲听感待验）

208的结构、文件SHA和全长导出通过，不等于用户听感通过。用户已明确报告大量跨素材/滑音噪声、source-mod100跑调、MLD5无声、打开慢，并提供UTAU/HifiSampler正常参考。本轮优先修实际问题，不归咎素材、不宣称已与UTAU/Melodyne听感持平。

## 独立功能权威

- HNSEP是独立显式`nsfHnsepEnabled=false`，缺字段旧工程也OFF；UV保护/音高平滑/局部decoder缓存不随关HNSEP暗改。原`nsfNoiseProtection`新track默认true、旧缺字段仍历史false。新UI五语，原UV开关文案不再误称HNSEP。
- 画笔的note与track scope共用原`planTrackPitchStroke`→`previewPointCurves`/`setPointCurves`，graph-covered底线点不再作为有效编辑柄；graph/virtual owner的draw/drag/delete不旁路最终域。GUI滑音与MCP用同一Model动作；仅连接动作不强加滑音。单用户笔划一次undo，原source facts保留。
- MLD5继续真实MLD5逐owner DSP，但不再把529个虚拟成员的直路抑制后交给不支持的source assembly空输出。render-only `processedOwnerMix`复用既有最终F0和虚拟贡献，支持外的同owner未选音不被吞；独立于NSF/WORLD single-decoder source assembly，不偷切后端、不冒称跨源相位音质已通过。
- `nativeSourceAssemblyGainAt`区分显式契约：生产callback已含原absolute半开支持/贡献时，不再用`global-origin`所得local边界重复门禁。实际89.79−89.64>.15但89.64+.15已属于incoming，旧实现把非零NN样点硬归零。普通外部part默认仍有原local半开门禁；不放大epsilon、不扩样本、不是输出EQ/declick。NSF/WORLD共用，内部缓存epoch4。
- source-mod100自动滑音选择有时间支持的普通音身可靠锚，拒绝无证Hermite过冲；保留原残差幅度与UV、不将bridge自带pitch当第三个音符。V1保留全部原UTAU PB/VBR/真实step，手工saved V2不被悄悄覆盖。已交付固定SHA坏Mod100从已实测source阶段生成NEW工程，不覆写可能有用户新编辑的原文件。
- 每次`syncProject`栈上的preparation context复用同一snapshot的canonical原字节、作者展开轨和request模板；不按旧revision/pointer持久缓存，不删完整F0/降低精度。新/旧canonical keys、peer/sourceF0无revision的新snapshot、文件metadata、HNSEP依赖均有专项。

## 实际证据（并非主观听感验收）

- 真实参考`tt.wav`为44.1kHz/16bit/mono/166.130317秒，原SHA `fc45d75aaebb4d9a4ffe9d64bf9f245c8510bf0ab8622cbbdd5b7a67166aac04`。与两旧native输出10ms包络对齐lag0，相关约.9166；不因此声称每个样本选择完全相同。
- 同一实际140.79秒接缝、其它设置不变：HNSEP ON波形与旧全曲窗一致；6–20kHz能量占比约.52843→OFF .02210，UTAU参考.00512。此为HNSEP重大影响的数值证据，不等于剩余跨源衔接已合格。
- actual source-mod100 ka39.7–39.84秒原输出比参考高约783.9音分，可靠锚修复新输出约+11.4音分；te50.02–50.16原+752.0音分，新约−20.9音分。由同一生产FCPE/GAME服务测量真实WAV，不用内部target替代actual输出。
- 旧bad hop把ka本来63.008的音身拉到70.884，实际输出70.8吻合；unsafe短起音锚+Hermite过冲是首因。新window也严格检查body范围，而非只验证window外就声称100%通过。
- 全库4544个原音素证据VC均已是真实transition及精确V-C中界，不是alias猜中点；常规GUI contextViews构造默认ON，不能仅凭Input字段缺省false断言GUI漏登记。原HJPX首桥有全有声/部分UV两类，不得一概当纯UV。
- 完整原HJPX同步准备实测：读Model约.84秒，原sync约31.23秒；operation-local复用后sync约11.94秒。这是有界原生产函数的fresh-process/profile，不冒称cold磁盘或包含所有GUI初始化。
- 实际MLD5 source phrase17.45–19.15已输出MLD5后端WAV，无NSF fallback；合成fixture另验证+3st实际输出频率、UV原PCM、partition、作者gain/fade、cache/peaks/同owner未选片段。
- 原source file、CSV/dict、USTX和208工程/参考只读保留。new209工程、每个局部输出、诊断与不可变SHA放在独立validation/native-seam-fix209；源码public dev、numeric0.0.0、WCSNDM0.0803不变，不推送。

## 可信实测源的通用兼容性重选

源F0估计不是绝对声学真值：原47秒ho的参考估计跨度约12半音，但原CSV该音只声明单C#5+45且slur=0，不能把它当已证天然滑音或强行改源中心。新Index可在显式完整ref与物理SHA一致时，使用原V域P..end的实测median作选样tone、P95-P05跨度与原note_seq跨度作可配置软成本；不改SourceMidiCenter、F0幅度、UV或原注释。过大跨度仍是候选而非悄悄硬删。未知数据仍明确unknown，不伪造quality/stable。

`VerifiedSourcePitch`是调用方经Model票据/原生产者缓存收据确认的完整源事实；Index再验当前File SHA、stat稳定性、catalog音频SHA与ref有限/有序/冲突。`ClipData::materialSourceFingerprint`已是显式素材分析票据的整文件SHA；GUI仅当complete且无pending时传入此SHA+不可变ref，不能仅因裸pointer存在就信任。无票据的旧音频依旧未知，不假造证明。

离线重建另可显式限定在已验证文件池，报告为有界候选池而非全库绝对最优；真正UV域不要求伪造有声。它复用同一Index/DP/Model，从原score重新绑定一次素材路径，再供两种音高策略共享，不手换某一秒的某一音。原库只读时必须匹配原CSV/dict/WAV aggregate签名及manifest SHA，否则拒绝，不能重写原library。所有旧工程与源数据保留。

```text
--smoke-native-material-pitch-compatibility OUT
--build-native-compatible-variants SCORE DATASET DICTIONARY NEW_OUTPUT READ_ONLY_LIBRARY_RECEIPT VERIFIED_PITCH_CACHE
```

## 入口与边界

`NativeSeamDiagnostics`复用现有Model、AudioEngine、AnalysisService；whole-owner及已有graph closure只是诊断选择范围，source/乐谱clock不重定时。

```text
--render-native-seam PROJECT FROM TO OUT [off|on|project] [project|mld5]
--audit-native-output-pitch AUDIO OUTPUT_JSON
--audit-native-vc-registration OTTO OUTPUT_JSON
--profile-native-open PROJECT OUT
--smoke-native-hnsep-default OUT [NSF_MODEL]
--smoke-native-final-pitch-editing OUT
--smoke-native-mld5-virtual-owner-mix OUT
--smoke-native-auto-glide-pitch-guard OUT
--smoke-native-preparation-cache OUT
--smoke-native-assembly-support-clock OUT
```

有界真实render最多导出10秒，但保留完整物理owner与必要连接闭包来提供原DSP上下文。可选worker诊断`HACHI_NSF_ASSEMBLY_DIAGNOSTIC_DIR`记录实际gain/UV/F0/残差/NN混合，不是生产常开日志。`HACHI_NSF_ASSEMBLY_CONTEXT_MS`仅受限分析上下文实验，默认0，不改变真实可听source支持或原始clock；尚不能把实验当默认修复。

所有新增核心专项已实际运行通过；真实NSF/WORLD source assembly有实际模型回归。旧native-vibrato的三个toolbar几何/硬编码中文dialog-title断言在已部署208和新209均相同失败，其余颤音数据/曲线/undo/cold断言通过，不能冒称全旧测试绿，也不能借机抹掉旧WIP布局。完整全曲209导出/用户新听验仍进行中。
