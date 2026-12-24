# 先拼接后变调：去掉拼接阶段的重采样（249）

> 历史对照，不是当前实现。这里的 sinc、formant 抵消和 uvc 结果已被 [250 原生时钟与并行调度](phrase-render-250.md) 取代。频带占比接近不能证明没有重采样；旧版未指定比例时空字符串解析为 0，而非下述 1。

## 根因

`prepareMldSourceAssemblyTrial` 把每个 owner 通过自己的时间图铺到**共同目标时钟**上，再做周期合成与变调。旧实现直接线性插值取样：

1. 线性插值是**一级重采样**。压缩时把超过新 Nyquist 的能量折回，得到周期被抹平、带金属感的噪音。
2. 取样速率 s 同时把频谱包络整体乘上 s。随后周期引擎按 `sourceMidi = 原F0 + 12·log2(s)` 再变调，F0 虽然对上了，**包络却多了一级 s 的缩放**：s>1 变薄变亮（小孩音），s<1 变闷变粗（老人音）。

因此这不是"再修一次变调"，而是拼接阶段本身就多了一次 resample。

## 修法（只改拼接烘焙）

- `mldBakeSinc`：带限窗 sinc 取样，12–24 tap 随速率自适应，截止频率跟随读取速率（`1/max(1,s)`），压缩时先限带再抽取，消除折叠；不再用线性插值。
- 包络抵消：在既有 `formantSemitones` 通道上写入 `-12·log2(s)`（钳制 ±12 半音，即速率 0.5–2×；超出范围本就该由素材选择避免），把烘焙造成的包络缩放还回去。**没有新增第二级重采样，也没有新增音高阶段**：音高仍由周期引擎在拼接结果上完成，与先合成后变调同一套路径。
- 环境开关只用于对照：`HACHI_MLD_ASSEMBLY_FORMANT=none|plus`、`HACHI_MLD_ASSEMBLY_FORMANT_SCALE=0..2`。默认即"抵消、正号比例 1"。

### 辅音／UV 的第二处重采样（同轮补齐）

包络修好之后辅音仍然"有感觉"，因为拼接烘焙把**整段**（含清音）都做了插值。清音本该走 MLD 自己的颗粒时钟：`MldUvTransport` 只移动整颗粒，颗粒内部保持 1:1 采样间距，因此摩擦音不会随拉伸改变音色。两处补丁：

1. `prepareMldSourceAssemblyTrial` 的 voiced 烘焙跳过 `sourceMidiAt(t)<=0` 的帧，改由第二遍 per-part 连续扫描调用 `MldUvTransport::read`，从**原始采样**重建每个 UV 段，再按该 part 的增益写回。这样清音既不插值也不丢颗粒。
2. `allowUv` 原来要求时间图非恒等。拼接缓冲的时钟恰好**就是恒等**的，于是清音退回映射干读＝又一次重采样。改为 `!allVoiced && (!controls.identity() || request.forceUvClock)`，`forceUvClock` 由 `RenderService` 在 `sourceAssembly` 存在时置位；MLD3 同步新增 `Mld3RenderRequest::forceUvClock`。

### 辅音实测（与已验收先合成后变调比较，38 个噪声帧，2.5–9 kHz 占比）

| 输出 | 平均绝对差 | p90 | 系统偏差 |
|---|---:|---:|---:|
| 仅包络修正（清音仍插值） | 5.27 dB | 13.09 | **−4.41 dB（发闷）** |
| 加清音颗粒时钟 | 0.49 dB | 1.26 | 0.00 |
| 再加恒等时钟放行 | 0.48 dB | 1.25 | 0.01 |

系统偏差由 −4.41 dB 归零，说明清音不再被重采样；先合成后变调整曲复核仍与 247 验收版逐字节相同。

## 实测

同一工程（`raa_02_source_mod100`）与已验收的先合成后变调整曲逐帧比较频谱质心，取 195 个有声帧：

| 拼接烘焙 | 质心中位差 | 平均差 | p90 绝对差 |
|---|---:|---:|---:|
| 旧线性插值、无抵消 | 48.7 Hz | 138.2 | 510.4 |
| 带限 sinc、无抵消（scale 0） | 与上行同义（仅改插值） | — | — |
| 带限 sinc、半抵消（scale 0.5） | 22.7 Hz | 91.2 | 336.3 |
| **带限 sinc、全抵消（默认）** | **9.7 Hz** | **60.8** | **258.5** |

先合成后变调的整曲 SHA-256 与 247 验收版逐字节相同，说明改动只在拼接烘焙内。MLD3 两种模式走同一段代码；NSF-HiFiGAN 的拼接口不走这个烘焙（时间处理在其神经渲染器内），六份对照音频一并产出以便比较。

## 交付（`G:\test\raa-splice-1217`）

六份整曲，均为 5,805,000 帧 / 34,830,104 字节 / 48 kHz 立体声 24-bit，先拼接后变调。以下 `uvc-*.wav` 为含清音颗粒时钟的最终版（`final-*.wav` 是仅修包络的旧烘焙，留作对照）：

| 文件 | SHA-256 |
|---|---|
| `uvc-02_source_mod100-mld5.wav` | `F61D08A2574B426FAD481558FFD5D4DD7DF3FE5256C88090BFABDE9575A1D340` |
| `uvc-02_source_mod100-mld3.wav` | `5938D39F4DC8ED246C1D049B803E2DB148A595EC84D99DD8CA789F36B950712A` |
| `uvc-02_source_mod100-nsf-hifigan.wav` | `68CB19D882F4B3997025CEBABDEA8BF3A916D68E28277BD20967BDCEB7039675` |
| `uvc-01_utau_pitch-mld5.wav` | `26FC6E629FFDA6E01CD96CC37F55C179D83E6B8E323318AA8A37A119CB7A84EF` |
| `uvc-01_utau_pitch-mld3.wav` | `8CB837AA3040818B50014088F90A53EE5BBD71F64A46D6DC79A61D7AEE8C44BF` |
| `uvc-01_utau_pitch-nsf-hifigan.wav` | `D28C70B341C633DFEB19EDB05977AA1830968AE99D3ABF526DB2A48B4F0B7C72` |

NSF-HiFiGAN 两份与上一版哈希相同：它的拼接口不走这个烘焙（时间处理在神经渲染器内），只作对照。

播放用环境与 247 一致：`HACHI_MLD_ASSEMBLY_ACCEPTANCE=1`、`HACHI_MLD_VC_SHARE=1`、`HACHI_MLD_PEER_RESCUE=1`、`HACHI_MLD5_PERIOD_SUPPORT=guarded`、`HACHI_MLD_UV_RELEASE=1`、`HACHI_EXPRESSION_BUDGET=character-score-centre`。

## 回归与边界

`mld5-recovered`、`mld3-melodic`、`mld5-continuous-audio`、`native-virtual-multi-split`、`native-virtual-shared-pitch-gesture`、`native-mld5-virtual-owner-mix` 退出码 0。

尚未做人工听验；未测全部 UTAU/DiffSinger/WORLD 后端的拼接顺序（本次只交付 MLD3/5/NSF）；速率超出 0.5–2× 时抵消被钳制，包络补偿不完全，这类极端拉伸仍应由选材避免。
