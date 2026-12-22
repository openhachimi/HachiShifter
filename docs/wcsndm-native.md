# 原生 WCSNDM K0／K1／K2／HF（更新 271）

更新 271：原生模式新增 WCSNDM K0，直接接收浮点音高线和源时间映射，不套 UTAU 时钟。单源和虚拟连接组复用原生响度/交叉权重及缓存，K0 组装参数后一次合成；原生六项 FLAG 同步生效。见 [原生 K0](wcsndm-k0-native.md)。

更新 271 对应 HachiShifter 0.28 和 WCSNDM 0.0803。

在下方调音区左上角选择 **WCSNDM**，再在右侧选择 **K0、K1、K2 或 HF**。首次默认 HF。无选区时设置轨道默认内核，选中一个或多个音符时只设置这些音符的内核。音符内核和 FLAG 可在 WCSNDM 下方输入，两者均随工程保存并支持撤销。明确指定了内核的音符会经过该内核渲染。详见 [音符内核和 FLAG](wcsndm-native-flags.md)。

## 时钟与混音

- 编辑器现有控制点→共享音高线→逐帧目标音高的数据流不变。外部内核接收浮点 Hz 曲线，不经过 UTAU 的半音基准／Base64 pitchbend 编码。
- 原生源时间映射直接进入 K1 的谐波／噪声映射和 K2／HF 的声学参数映射。保留分段映射拐点与同一时刻的源位置跳变；不读 OTO，不套辅音固定区或元音循环。
- 输出按编辑器采样率和目标样本数回收。内核返回浮点 WAV，混音／最终导出负责最终幅度；不逐音符做 UTAU 默认峰值归一化。
- HF 使用现有 `hf_backend/model.ckpt`。原生服务先返回浮点音频，再恢复源录音按时间映射计算的能量，避免模型的全局 Mel 对齐抹掉片段之间的原始响度差。原生 HF 固定推理随机种子，相同输入可复现。
- 响度、气声等原生后处理仍走已有 `applyNativeExpression`；共振峰半音曲线进入内核的声道包络。交叉淡化仍由原生混音器和原有右上角手柄控制，不再额外加一层引擎起落包络。

## 当前范围

已接入 K0、K1、K2、纯 HF 四个内核；HF 不隐式换成 HF2。更新 266 增加原生 FLAG（g/Mo/ME/Mr/NA/Mt），更新 271 K0 也支持这六项；UTAU 辅音分区、HF2／PK／HN 等未开放。详见 [原生 FLAG](wcsndm-native-flags.md)。

**虚拟连接组整组合成现支持 K1／K2／HF**。框选相邻或重叠音符，在「虚拟连接组…」中启用；默认仍关闭。组员保留原音频引用、时间映射、作者包络和共振峰。K1 组装谐波/噪声参数，整组积分一次载波；K2／HF 组装 LLSM 声学帧后分别统一合成／神经解码。各成员共用现有最终音高，不读取第二套控制点。

重叠贡献仍取 `nativeVirtualMemberContribution`，权重和作者增益只进入特征一次；已启用的组默认沿用原有 smoothstep 交接，更新 266 起可在组内重叠处用右上角手柄修改；普通组外混音规则保留。不会再给组输出叠加第二层默认淡化。实际空隙输出严格静音；组外声音仍由原有路径提供。

原录音各源窗口附带 120 ms 上下文（文件边缘截断），映射只覆盖实际音符；分析用的静音隔离和上下文不扩大实际发声区域。允许不同源采样率和最多双声道，逐声道共享同一目标。当前每个整组最多 256 个源贡献；超限明确报错。分量导出、robust pitch、非中性张力/气声仍沿用原有整组限制，不以忽略参数代替支持。

## 实现入口

- `ProjectModel`：新增末尾枚举和 `wcsndm-k1`／`wcsndm-k2`／`wcsndm-hf` 保存键，不改变已有枚举。
- `MainComponent`／`TrackListComponent`／`McpServer`：算法选择、轨道显示和远程设置；共用 ProjectModel 修改入口。
- `AudioEngine::makeRenderRequest` 及整组 sourceAssembly 请求：沿用原生最终音高/时间映射，只增加内核路由和 WCS 源分析上下文。
- `backend/WcsNativeRenderer`：源 PCM 缓存、精确时间映射、独立子进程、取消、错误反馈及采样率转换。只寻找配套 `engines/WCSNDM-native.exe`，不拿旧 UTAU EXE 或其他算法兜底。
- `backend/RenderService`：统一调度、后处理和结果发布；不在实时音频线程分析／写盘／启动进程。
- 工作区 `WCSNDM-0.0803-Windows-x64/src/native_timeline.{h,inc}`／`llsm_utau.c`／`llsm1_src/l1_path.c`：原生协议与原有内核共用处理流程。
- `WCSNDM-0.0803-Windows-x64/hf_backend/hf_daemon.py`：`--native` 独立本机端口 51767，`NW1` 握手；保留原 HF／HN 端口及行为。仅首次使用 HF 时加载现有 CPU 模型，后台隐藏运行。

引擎编译：`src/build.ps1 -ExeName WCSNDM-native.exe`。部署此文件到 `engines/`，同时部署对应 `hf_daemon.py`；原 `WCSNDM.exe` 保留。开发测试可用 `HACHI_WCS_NATIVE_ENGINE` 指定新引擎。原生分析缓存位于系统临时目录 `HachiWcsNative-v1`，音频内容与采样率决定身份，同源任务跨进程互斥；每次请求与输出临时目录在任务结束后清理。

## 整组协议

`WCS_NATIVE_GROUP_1 duration step frameCount partCount`：先写公共逐帧 Hz/零占位共振峰；每个成员写支持范围与映射点数、公共时间网格上的 gain/formant/voicing、精确 target→source 节点。`--native-v1` 入口同时识别旧单源格式和新组格式，旧 UTAU 调用不变。PCM atlas 只串存原采样时钟的源音频，未拉伸、未淡化；每个源的声学参数在目标时钟上参与组装。所有临时文件和参数组装在后台工作线程/独立进程完成。

## 验证

- `--smoke-wcs-native <输出目录> <现有工程.hjpx>`：从已有工程提取相邻原生录音片段，在测试副本中升高 3 半音、拉长到 1.4 倍、制造实际重叠并逐采样核对混音。包括三内核路由、保存重开、完整浮点音高输入和精确输出长度。
- 引擎 `src/test-native.py --engine 新引擎 --old 原UTAU引擎 --out ASCII输出目录`：实际合成随时间变化的已知音高，检查时间映射、非法输入、浮点输出及 K1／K2 旧 UTAU 输出一致性。
- 原生点优先音高编辑和交叉淡化回归分别使用 `--smoke-native-point-first`、`--smoke-native-crossfade-handle`。
- 更新 265 扩充相同 smoke：三内核组启用/保存、整组目标对共享线、渲染波形、组内拉伸、真实空隙、关闭恢复。引擎 `src/test-native-group.py` 实测随时间音高、接缝、直线/曲线权重、增益和空隙；单源/旧 UTAU 回归仍运行 `src/test-native.py`。
- 本机证据分别放在 `test-output/update264/`、`test-output/update265/`。声学数值检查和现有工程样本通过，不代表所有录音上听感完全相同；K1／K2／HF 本身会产生不同音色。

更新 265 本机验证：111 项编辑器检查（真实工程 6 个组成员）、49 项整组协议/音频检查、26 项单源与旧 UTAU 检查通过；交叉手柄 30 项、点优先回归通过。合成目标对共享线误差为零，关闭/重开组 PCM 复现。真实工程接缝可测有声帧中位误差 K1/K2/HF 约 7.56/0.57/4.17 音分；K2 部分噪声/过渡帧测量不稳定，不能把此统计等同于所有帧均准确。详情与试听见 `test-output/update265/verification.json` 和 `试听对比.html`。

更新 266：声音/波形共同依赖作者音高、响度、片段包络/淡化及交叉设置；新增逐源六项 FLAG，协议 v2 兼容 v1。详见 [FLAG 与缓存说明](wcsndm-native-flags.md)。
