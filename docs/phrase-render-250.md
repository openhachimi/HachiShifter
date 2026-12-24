# 250 · 先拼接后合成与乐句并行

新建原生 MLD5、MLD3 Crisp/Smooth 轨道首次采用顺序 2。已保存的顺序、用户明确选择的先合成和同源连续模式保留；旧工程想切换时请在当前轨设置里选顺序 2。不依赖 `HACHI_MLD_ASSEMBLY_ACCEPTANCE`。旧命令行 `--render-project-mld5` 和 `--render-project-mld3` 是强制先合成的对照，拼接优先用带 `-splice` 的形式。NSF 的 `--render-project` 可在第八参数指定 splice；显式 `HACHISHIFTER_INFERENCE=directml` 与 `HACHISHIFTER_DEVICE=0` 传给 CLI 音频引擎，须看实际 backend。

已听验的路径：各素材使用同一 MLD 内核按原 F0 做时间处理，拼接加权后按组统一变调。UV 独立携带，不能被其它素材的有声门重调；不同物理采样率只做固定时基换算。不是先变速读取再补偿共振峰。重型时长处理现在在缓存未命中后由 FileRenderJob 执行，每份素材开始前检查取消。混音结果仍按原时间轴发布。

## 调度和限制

- 逐轨合并未静音录音的完整物理支撑、音符和跨源组的起止范围。纯谱面容器只计音符。不以音量、F0=0 或单字边界判断静音。仅当支撑间隔至少 150 ms 时另起调度组。不会切开已有源会话、VC 或重叠；宁可少并行也不切长录音内部。不是把整段音频拼成一个新的神经网络输入。
- `beginUpdate/endUpdate` 一次释放有效任务，先满足播放头附近请求，再优先无工作线程的独立乐句，空闲线程可取同组中原本独立的请求。缓存键、撤销失效、定位优先和发布顺序不由运行完成先后决定。
- `HACHI_RENDER_WORKERS` 控制工作线程数，正数覆盖，默认物理核心数，最多 32 且尽可能保留一个逻辑线程。`HACHI_RENDER_QUEUE_TRACE=1` 输出领取时间、lane、乐句和活动数。已移除采样级环境变量查询造成的竞争，相关诊断参数须在进程启动前设置。
- 原生 NSF 的 `HACHI_NSF_PHRASE_WORKERS` 默认逻辑线程数 / 4，限制 1–4，可用旧 neural 并发配置作为后备。CPU 特征准备、后处理可重叠；非 CPU 的 NSF 与 HN-SEP 使用同一进程级推理互斥锁，不为每个乐句复制会话。GPU 声码器每批最多 512 核心帧，左右各最多 32 帧上下文。不是动态检测剩余显存的硬上限，不限制其它进程；极长 HN-SEP 输入仍需单独留足显存。

## 实测与回归

7950X（16 核 32 线程）、4070 Ti SUPER，约 121 秒角色版，独立进程串行测墙钟时间，含载入与导出。35 个调度组，MLD 各 130 个任务，NSF 128 个。非多次平均。调度优化前 31 个线程因环境变量竞争曾比单线程慢，不能按线程数推算加速比。

| 后端 | 单工作线程 | 自动 | 最大活动任务 |
|---|---:|---:|---:|
| MLD5 | 11.32 s | 8.14 s | 16 |
| MLD3 Crisp | 8.62 s | 7.39 s | 16 |
| NSF CPU | 86.82 s | 38.92 s | 4 |
| NSF DirectML | 85.92 s | 35.31 s | 4 |

单工作线程指队列并发数，不限制 ONNX 内部线程。另将两种 MLD 强制切回先合成后拼接，与各自 247 角色版基线 SHA-256 也相同。

各行单/多工作线程 WAV 哈希相同。MLD5 与 MLD3 Crisp 也与上次用户认可的 native 角色版整曲分别一致。DirectML 日志确认 gpu0，无回退；另一次同工程 500 ms 间隔采样观察整卡占用峰值约 2.1 GiB，含桌面及其它程序，不等于进程独占或显存保证。

14 个专项退出码 0：track-types、mld5-render-order-ui、mld5-continuous-audio、mld5-continuous-plan、mld5-recovered、mld3-melodic、native-mld5-virtual-owner-mix（含三种 MLD 拼接与表现参数）、native-virtual-multi-split、playback-priority、export-preparation-queue、native-source-assembly、reference-tuning-layers、render-key、native-async-preparation。未部署，未推送。
