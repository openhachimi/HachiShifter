# 原生素材选择改进：PCM音身资格与非对称长度（实施中）

## 本轮范围与不变项

按用户2026-11-15要求开始实施上一轮UTAU生成器/DLL审计结论。只改自动素材选择的资格/排序证据，不修改DSP、F0、音符音高、原始WAV、OTTO标注或源时钟。仍是完整CV→真实VC→完整CV。dev-1继续暂停。

这是一项有限、可验证的首阶段实现，不声称已经实现完整口齿清晰度分类器、爆破重新标注器或文件首尾截断检测器。历史OTO生成器的所有规则不能未经校准照搬：无F0不等于静音，真实气声和日语自然无声化不得被硬删。

## 当前实现

### 1. 不再用声明时长等同有效音身

- `NativeMaterialAudibilityCache.h`：在原有有界准备worker上对源PCM建立约5ms RMS能量轮廓，双声道用较大通道能量（不因相位抵消丢失真实声音）。完整源SHA为缓存身份，进程内最多64MB/512源，未写sidecar或源标注。
- `NativeMaterialAudibility.h`：在候选普通音身P..end测量近静音占比、有效音身时长、最长连续相对能量稳定区及两端静音。没有F0参数，不调用NN。
- 近静音相对门是域内峰RMS的-40dB，最低1e-7；稳定门为非静音帧中位数-6dB。两者只是能量支持，不是识别出正确音素或客观清晰度。
- 原有弹性预算仍决定源时钟/可伸缩部分。`usableSourceSeconds`沿同一`nativeSustainSegmentsFor`、同一canonical sustain判定，仅积分实际stretchable V与当前score窗口的交集；不能把protected attack/release的有声时间当作可伸缩音身。
- 5ms边缘bin带来最多约一个bin量级的近似；不能声称sample-exact时域静音证明。边界外声音只会保守保留一个候选，不会用于证明域内没有声音。

### 2. 硬资格与保守soft分层

- 只有>=20ms语义元音域的所有重叠能量bin均<=1e-7时，才证明近数字零声而硬排除。与声调、F0/UV、目标音高完全无关。
- 普通音身有效占比<70%为弱支持tier；占比足够但连续稳定能量音身<30ms为次弱tier。tier在合格范围内优先于匹配适配项，而不是扣一点分后被更近的音高买回来。
- 相对能量不足本身不升级为hard reject；95ms真实轻声+5ms响click反例仍可选，不会静音化误杀。
- nativeUnpitched不做普通元音硬删除。VC先解真实时钟：只有实际消费前V尾时才可因该前缀缺音而拒绝；legacy zeroPrefix路线不消费前V，不能提前删除合法C-only桥。
- 主候选/chain/fallback和最终Plan均检查unsafe；VC消费域在桥时钟证明后检查。保留手动替换全部同音列表原契约，本轮不向手动列表新增PCM全库IO或自动过滤。

### 3. 合格池内非对称有效长度排序

- 对已测`usableSourceSeconds`与原时钟`targetElasticSeconds`的对数时长差，不足项乘3、过长项乘1。只改变选材排序，不改变拉伸器、已有源音高或实际C速度。
- 普通CV和VC角色不同：普通音符按可伸缩音身；VC前元音按接收CV时钟算出的真实prefix需求，不按整个音符长度适配。
- `bridgeSelectionRank/bridgeSelectionLess`由Index局部桥归约与Plan最终桥选择共用；排序增量与DP路径消耗一致。防止只留一条桥时用不同overrun/scalar顺序提前丢掉正确候选。
- 新producer版本`native-auto-215-cvvc-full-syllable-v10-pcm-audible-qualification`，不能重用旧v9或本轮被中止试跑的交付结果。

### 4. 来源证明和失效

- PCM轮廓保存独立完整SHA到`EntryFacts::pcmSourceSHA`，不要假设所有classic/普通OTTO注释里都有audioSHA。
- retarget只读取不可变snapshot证据；它不是实时文件真实性声明。resolve对最终选中源必须`expectAudioSHA(pcmSourceSHA)`，沿原ResolutionSession终检；同长/同mtime换成静音文件也拒绝。
- 源PCM读后完整SHA核验，进程缓存共享不可变轮廓。未声称能对恶意并发修改又恢复的ABA提供OS级原子文件快照保证。
- 完整模型签名与已有GAME/FCPE源事实沿用，未触发NN；新做的是源PCM能量准备，不应冒称“没有任何音频读取”。

## 检验与发现过程

首轮独立审查查出并修复：

1. 前置TopK先fit会剪掉正常音身：已改为materialSupport先比较。
2. 统计整个V再取min会把protected音身伪装成elastic：改为原权威stretchable分段积分。
3. 只有annotation audioSHA的部分来源被复验：新增独立pcmSourceSHA并在resolve强制重验。
4. 单个峰值可把气声误判为hard坏：hard改为独立近数字零门，relative weakness只soft。
5. VC donor前V全静音但zeroPrefix不实际消费时不应误杀：推迟到clock之后判断。
6. bridge局部归约与DP顺序不一致：新增共用rank/less，对抗测试覆盖overrun与quality相反、scalar更低但material更差。

`--smoke-native-material-audibility OUT`覆盖22项，包括真实WAV/真实Catalog、静音硬拒、轻声/no-F0保留、click反例、crop/边缘保守性、3倍非对称长度、hard fallback不复活、SHA缓存、retarget与同长同mtime源变更拒绝、bridge排序对抗。最终22项全部通过。

已有21项原生矩阵及实际自动面板/手动picker-scope/连续换源回归通过。最终完整tt11重生成与选材对照输出在`G:\test\new100mod_improved`，正式交付取`qualified-final`而不是早期`generated`中止试跑。

## 仍待后续的工作

- 把历史v7的坏元音人工/证据区间映射到原生全部derived views，区分可用/不可用/待审，不能从能量独自断言音素正确。
- 边界准确性/爆破归属/下个音素串入检查，需要原始phone证据与PCM反例校准；本轮没改原始边界。
- 通用截断与含混判据，以及盲听评价，不可用RMS或一项比例代替。
- 首次索引<10秒与全工程即时生成仍不是本轮已达到的指标；新选择缓存复用/手动路径不引入全库PCM读取。
