# 214：真实素材 CVVC 登记、同音换样与界面响应修复

公开版本仍为 dev，数值 0.0.0，WCSNDM 0.0803；不推送、不复制模型。用户要求先修 dev，再继续 dev-1。

## 真实库问题与修复

- `CommunityDatasetIO` 曾在下一音节的 **后面** 找元音，而非使用该音节的 `firstPhone+nucleusOffset`，导致合法 VC 被跳过。
- 过渡名称曾为两个完整音节（如 `de su`、`u nya`），且起点错误使用整个前元音起点。现在直接使用已验证的源 phone 符号：`e_s`、`u_ny`；使用 CVVC offset 权威，短于 guard 的辅音仅取其内部正跨度，绝不越过 C/V 边界。
- 278 份真实录音的原始 phone/span 独立核对：4629 个合法相邻 V→C 对；旧清单 3700 条，新清单 **4629/4629**，逐录音逐别名数量无缺失。全部 278 原 WAV 的 SHA256 与源标注中的 audioSHA 一致；CSV、MIDI CSV、词典字节保持。
- 每条过渡携带原始 phone 索引 witness。`validateCvvcTransitionEvidence` 根据原始 timeline、音素库存、真实 V/C 顺序、CVVC 位置重新验证，不从别名或 confidence 推断身份。编辑后的过渡不能继续冒充原始物理证明。
- 自动桥接需要右端从 P 起的 V-only 支持，不能把完整 CV 再叠一遍 C。`NativeContextMaterialViews` 增加投影选择开关：本次库只补内部 `vowelBody` 引用，不生成 VCV 或额外独立 VC；这些内部变体不在素材树显示。树仍以原发音与 typed VC 的真实边界穿插显示。
- 真实库先在隔离目录按同一导入器生成，检查全部 WAV SHA 和输入 CSV/dictionary 后原子替换清单，原清单保留精确备份。未用生成的 OTO 作为标注来源。

## 实际拖入音符的推荐切换

- 原根收集只覆盖 voicebankDirectory 与已注册目录，实际拖入的 native pronunciation owner 不在其中。原测试注入根且只用 score，掩盖了这个缺口。
- 现由 Main-owned worker 从被选中的真实绑定 owner 找最近权威 manifest，作为本次临时根；不自动注册、不写偏好。Catalog / Index / ResolutionSession 和末次完整签名仍是唯一索引、排序与身份检查。
- 单击素材选择器、同音分页和 **Alt+滚轮** 继续复用同一推荐顺序；普通滚轮仍滚动，不抢占。
- 非 score 使用原物理源分割/替换入口，显式 preserveLabel，不伪造 score 状态。保留原歌词、时间、manual controls（包括音符外 handles）和独立音高标记；连续 piecewise 曲线使用既有精确 cubic slicer，无法精确表达的布局明确拒绝，不以采样近似冒充保真。
- 公共 `sliceNativePitchCurve` 支持同 X 的有向跳变，保持左右值和坐标；负区间仍拒绝，未裁切曲线保留原 controls。
- 明确未支持边界：某些多音符共享 natural spline 的端点切线依赖邻音符，物理分源后即使原控制点逐字不变，有效目标线也可能变化。preserveLabel 路径对这种会改变上下文的布局原子拒绝，而不是偷偷改 grouping 或宣称所有布局可换；单音符 natural 与不依赖该上下文的常见形状保留可用。

## 异步与 Model 锁边界

- 发音/asset 导入：清单/OTO 读取与音频头探测在 owned worker；错误只回 UI 展示。以 runtime documentIdentity + revision 丢弃过期导入，关闭等待 owned executor，禁止悬空任务。
- 分析调度：消息线程不再全文件 SHA、同步 cache completion 或按每 ticket 深拷贝全工程。同文件请求合并；worker 执行完整源校验、实际分析和既有完成权威。
- exact/trim 完成：只复制匹配的 parent 到 owned stage，源 F0/contour 重映射在 live 锁外；CAS 前再次完整 SHA/size/mtime 校验，修订及派生引用匹配后只交换派生字段，不回灌旧作者状态。
- automatic apply：保留既有 staged 单事务/源签名/late-analysis guards。将旧 live 状态 move 入同一 undo history，丢弃的 redo/历史在锁外析构，避免提交临界区再次深拷贝工程。
- 仍须实际测量 change callback 中的 `syncAudio` 和 generic raw analysis 的剩余代价；仅 dispatch 很快不能证明整段分析期间 UI 一直响应。

## 拉伸边界

回退本轮尚未验证的固定 bell 权重实验。不能把任意非线性 warp 称为 Melodyne 算法，也不能仅由 UI 卡顿、数值保真或元音长度推断跑调已修。保留既有可信源稳态 evidence / 作者 zones / 单一源时钟，跑调需进一步用实际源 F0、目标线与输出 F0 定位。

## 验证入口与证据范围

- `--smoke-cvvc-position OUT`：几何 + 实际 CSV 导入/投影/发布 + Index 真实 VC 选择 + Model 实际桥接；编辑 witness 负例。
- 设置 `HACHI_CVVC_LIBRARY_ROOT=真实库` 后同命令另验真实库 Index/Model/冷读。
- `--smoke-main-material-picker-scope OUT [真实库]`：新增未注册嵌套目录、140 个同音候选的真实非 score 导入与实际组件事件；分页、Alt+wheel、undo/redo、冷读、作者目标和源字节不变。
- `--smoke-material-source-replacement OUT`：公共 cubic crop 与项目身份/迟到分析保护。
- `--smoke-main-auto-material-ui OUT`：实际 modeless preview/apply、owned worker、发布 gate、cache 排程、心跳。
- `--profile-material-performance BANK OUT`：实际素材树 JSON/PNG 与索引/打开计时，非绘制假图。
- `--profile-material-operations BANK OUT`：只读真实库的 actual Main 导入 → 实际 GAME/FCPE → 自动预览/应用 → 实际分析/同步收尾，25ms 心跳覆盖全过程，独立记录 syncAudio 次数/耗时和源全 SHA。默认 `de shi` 是原始库中没有现成相邻连读的跨上下文场景，不通过强改 chooser 优先级制造桥接。`de su` 在库中有真实连续链，优先完整连读而无需额外 VC 是合法结果，不能把“每一对都必须单独插 VC”当验收。

## 最终已运行的结果

- 集中构建成功；`release214-regressions/matrix.json` 中 31 项全部 exit 0。包括带真实库的 CVVC 和 picker、公共 source replacement、迟到分析/项目身份、方向性步阶精确裁切、自动选择各阶段、dataset 无损/物理末尾/独立 C、最终 F0、mod、持续核、缓存、组装支持、接缝与冷读等。
- 真实库 CVVC Index 重验 4629 条合法桥；`de→su` 的有桥候选/Model 提交/冷读通过。
- 真实库 picker 的实际组件所有页与独立 Index 控制组的有序 source identity SHA 一致。新增140候选的未注册、非score真实导入，选择、Alt+wheel、undo/redo、冷读与源字节保护均通过。
- `de→shi` 使用未经改优先级的 GUI 自动选择，实际 2 普通音符 + 1 VC、3 个源文件完整 GAME+FCPE (`directml:gpu0`) 分析完成。原始285个BANK文件名/字节全部不变，采用源的完整SHA与Model一致。
- 同一真实场景25ms消息心跳：导入/真实分析/同步全过程最大间隔 **28.084ms**；自动应用/分析/同步 **30.136ms**；预览启动阶段 **102.568ms**（dispatch 96.336ms）。导入和自动应用的直接派发分别0.013ms、1.693ms。后台首次inventory/catalogue、导入/分析、预览、应用/分析仍各需约18s、15s、20s、16s，**响应不阻塞不等于后台任务瞬间完成**。
- 最后成套更新 dev 的D/G EXE+lang，备份在 `D:/hjm/perf212/deploy214/`。安装版另跑CVVC（含真实库）、picker、source replacement、cycle、auto UI、translation六项，全部exit 0。EXE SHA256：`9DA5212EAB4973EBF6783A446CEA7D55095A5571FF1D27624E1F9C99B86BA4B0`。
- 修复后真实素材树由实际组件截图/JSON保留；没有绘制假界面。现有官方注册根仍包含 `D:/hjm/teio_full_v1`。

证据目录：[集中回归](<D:/hjm/perf212/release214-regressions/matrix.json>)、[安装版回归](<D:/hjm/perf212/installed214/matrix.json>)、[真实全过程响应/源SHA](<D:/hjm/perf212/real-cross-source214/material-operations-f00d7abca8374da28eef7210d7e33e42/material-operations-profile.txt>)、[覆盖与原始WAV完整性](<D:/hjm/perf212/cvvc-source-integrity.json>)、[实际素材树](<D:/hjm/perf212/tree214/material-tree.png>)、[部署收据](<D:/hjm/perf212/deploy214/receipt.json>)。

范围：以上全过程计时是实际大库、短原生工程，不代表218clip或任意大工程上同步 `syncAudio` 已被全面异步化；NN内部不支持强制取消，关闭仍join而非detach。没有用这组结构/响应结果声称全曲听感或跑调已通过。dev-1仍按用户要求暂停，待这些dev修复后再继续移植/验证。
