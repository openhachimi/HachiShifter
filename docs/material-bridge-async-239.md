# 239：手动替换自动补桥、后台同步和按轨复用

## 实现范围

用户已确认按顺序实施：自动补衔接音 → 后台同步 → 按轨增量。此前多轮“只是设计、未实施”的状态由本轮取代。公开版本仍为 dev / 0.0.0 / WCSNDM 0.0803，dev-1 不动。

### 1. 替换后的真实 CVVC 补桥

- 原关系是 `da→re`，换任一端：构成 `da→a_r→re`。
- 原关系是 `wa→ta→shi`，换 `ta`：构成 `wa→a_t→ta→a_s→shi`（具体别名/音素取库中真实标注，不靠拼写猜测）。
- 只处理替换前已存在的直接连接或已证明的共享物理链，不把单纯时间挨着的独立音符自动连起来。
- 保留已有入向、出向 VC 的音符 ID、素材行、WAV、源区间和源时钟；重复替换不复制桥。
- 滑音使用左右普通 CV 的目标；VC 仅承载音频，不新增第三个音高所有者。只重算受影响 hop，邻音显式控制点保持字节不变。

[NativeManualMaterialBridge](<../juce/src/NativeManualMaterialBridge.cpp>) 复用 Index 的真实桥枚举、音素证明和 Catalog 解析，固定实际绑定的左右 CV，不暗换用户选择。由原 `applyAutomaticMaterialSources` 的 `preserveExistingSources` 模式统一建桥：只增加桥，不重新放置/拉伸两端素材。全部落在手动替换的同一 staged 事务、同一次 undo 内。

替换共用一个物理 owner 的中间音时，旧的按谱面接缝切断会裁掉后音 C。本轮按原 source clock 和每个邻音的完整源区间切出保留 run；C 起点/P/音尾映射不变。

若没有真实可达的桥素材：所选素材仍可替换，但不虚构 VC，并在 diagnostics 中明确披露。已有 VC 若新时钟不能重现旧路由：保留其源与 ID、报告不能重现，不能悄悄删除或谎称滑音有效。

### 2. 后台准备，不在长时间播放锁中重建

[AudioEngine](<../juce/src/AudioEngine.cpp>) 新增 `syncProjectAsync`，Main 的统一 `syncAudio` 改用它。

- 单一 engine-owned worker，latest-only mailbox：新的连续编辑替换旧的待处理快照。
- request 构造、真实源检查、虚拟组投影/共享音高规划在私有 staging 数据上执行；不持有 `renderLock`。
- 只在接受最新 generation 且设置 epoch 仍匹配时，短暂锁定并原子换入播放 clips/meters/警告/时长/preroll；旧大快照在后台回收。
- `renderProgress`、`playbackNeedsRender` 包含 pending preparation，不能把旧工程音频当作新工程已就绪。
- 同步 CLI/离线 `syncProject` 保持精确屏障；导出与后台准备串行，使用同一个 mixer，不另造 renderer。
- 实时 callback 不等待长写锁。设备/模型/选区设置仍是短锁快照；设置改变会让旧计算重试或被最新请求替代。
- Main 关闭前 join owned worker；不使用 detached 线程访问已经销毁的窗口。

### 3. 按轨增量复用

只复用依赖完全相同的原生轨道准备结果：

- 使用完整 Model codec（含 derived 数据），再补齐运行态 grouping/时钟/分析完成与 pending 等字段。
- 真实全文件 F0 内容按**本次请求**的共享参考归并哈希，不用点数、裸指针或 revision 作为跨编辑缓存身份。
- 仅计入本轨相关的图/组/逻辑过渡/辅音记录。换一轨素材、增加局部 VC，不导致其他轨失效。
- 保留现有 render key/cancellation 权威，复用实际 rendered state、虚拟贡献、reader；callback scratch 不与历史播放对象共享写入。
- 源/模型外部变化按现有存在性/mtime/size 参与失效；不冒称缓存能发现“字节被替换且 size/mtime 完全不变”的外部篡改。素材提交的完整 SHA 证明仍独立保留。

### 4. 打开工程的另一处约 0.9s 阻塞

实际 trace 找到自动注册提示会在 UI 线程调用 `registrationMusicSourceFingerprint`，且回调又算一遍只供日志。现在先后台探测未注册源，有待注册源时才在后台计算指纹；提交时的真实性检查不删。常规已绑定工程不再为一个注册提示先序列化整工程。

文件菜单/拖入工程走 Main-owned I/O pool，读入/解析在后台；回到 UI 后检查 document/revision/token，过期打开请求不能覆盖用户新编辑。同步诊断与恢复入口保留原语义。

## 实测与验证

对象：[12轨 OFF 工程](<G:/test/mode-258/OFF/tt11_258_OFF_Mod100_MLD5.hjpx>)，1641 音符、235.747 秒。

### 新增功能测试

`--smoke-native-manual-material-bridge OUT`：真实 WAV、词典、raw phone ledger、签名 Catalog 生成；验证上述三个替换场景、语义顺序、真实行绑定、一次 undo、重复/已有桥不复制、VC 目标独立性，以及邻音/保留 VC 在 C/P/尾部的实际 clock。邻音高精度 Bezier 和同-X跳点逐字段序列化后字节一致。不是 NN 或听验。

`--smoke-native-async-preparation OUT [HJPX]`：验证只重建改动轨、同点数 Y 变化、无音乐 revision 的 late F0/reference 内容变化、撤销恢复 waveform identity、局部图变化、最新请求胜出、同步屏障、controls/callback 不等长准备锁、实际导出。

`--smoke-main-async-project-open PROJECT OUT`：真实 Main 命令、事件循环、后台 I/O、音频准备与过期打开防覆盖。

原21项矩阵、picker-scope、Main material-cycle、virtual pitch request/plan 都通过。

### 耗时（不同测试条件分别列出，不混称）

- 实际 Main 编辑通知：旧安装版约 **4074–4083ms**；新约 **166–188ms**。这测的是提交后消息线程处理与 enqueue，不是后台所有音频已渲染完成。
- 实际 Main 打开命令返回约 **0.02ms**；打开/后台准备期间事件循环最长一批处理约 **240ms**。修复注册提示前同一测试约1173ms。
- 真实大工程重复同步：**11个有内容轨复用、0个轨重建**。精确同步 API 的准备时间仍约 **1.9s**（完整依赖摘要、投影和快照仍有开销），它运行于 GUI 后台，不冒称50ms或恒定时间。
- 小型异步压力测试：enqueue约0.045ms，control查询最大约0.004ms，audio callback最大约0.018ms；这是测试 fixture 数值，不外推为整曲渲染时间。

### 实际音频等价

同一冻结的12轨工程，旧v67和本轮程序均从原 `--render-project` 导出24-bit WAV：

`3DD84D5594E081E05888D5980AE65AF72C67EC3AA6CB35E62482601A953D0EA7`

两份文件完整SHA相同。证明未改工程时准备/复用重构没有改变最终PCM，不代表新补桥的主观听感已验收。

### 既有测试边界

调制 inspector 7条失败在原安装v67上完全相同，记录在对照目录，未作为本轮通过项。真实 native-peer 交互 profile 新旧都存在首次锚点命中/graph拖动的不稳定，以及部分p95超过100ms；不把它标为全通过或宣称稳定60fps。新增的确定性 request/graph/undo 和当前21项矩阵均通过。

## 工程与磁盘

本轮不重生成用户的两个模式工程，也不改用户音频、OTTO或原HJPX。渲染对照时G盘剩余14MB导致一次WAV写入失败，已查明是磁盘满；将自己早期失败试跑的 generated 目录移到D盘归档（保留证据日志），未删除用户交付/素材。重新在D盘导出成功并取得上述完整SHA。

## 部署与安装版复测

已备份部署 D/G，内部构建记录 v68，EXE SHA256：

`6CA6CD41634C5E705BB4383E205462BEE464ACC49B764B0CE414845084440BCB`

[部署收据](<G:/hjm-perf215/deploy-v68-bridge-async/deploy-receipt.json>)；[最终21矩阵](<D:/hjm/perf239/final-matrix>)及[最终专项](<D:/hjm/perf239/release-tests>)。安装版补桥/异步/picker-scope/material-cycle复测通过。[安装版真实打开报告](<D:/hjm/perf239/installed-v68/real-open/main-async-open.json>)：命令返回0.024ms，事件循环最长批约255ms；完整后台准备约7.76s，不是“音频瞬间已就绪”。

## 证据目录

- [新增补桥与各专项](<G:/test/repair-239/final-smokes>)
- [21项原生矩阵](<G:/test/repair-239/matrix>)
- [实际准备/复用指标](<G:/test/repair-239/real-performance-final/native-async-preparation.json>)
- [最终打开指标](<G:/test/repair-239/open-final-273/main-async-open.json>)
- [实际PCM对照](<D:/hjm/perf239/render-equivalence>)

本轮消除了长时间同步准备占用消息线程的结构性原因，但不能保证任何机器、任意工程、任意绘制负载下“绝对零卡顿”。未做新的主观演唱听验。
