# WCSNDM PK 合成模式（更新 258）

编辑器公开版本保持 0.28，WCSNDM 保持 0.0803。PK 是与 K1、K2、V1/V2、M1、HF、HN1 并列的内核选择。它以 LF 声门模型重建的声源相位替换录音分析所得的声源相位，继续使用完整的 LLSM2 合成与 K2 FLAG 处理链。

## 使用

在 WCSNDM 的音符 FLAG 或全局 FLAG 中填写 `PK`（兼容 `PK1`）。例如 `PKg15Mt20Mv30`。使用当前配套引擎；旧版 EXE 不认识 PK。

内核按第一个有效选择生效：`PKK2` 使用 PK，`K2PK` 使用 K2。音符 FLAG 在全局 FLAG 前，因此音符可覆盖全局内核。`PK0`、`PK2` 等非 1 数值忽略且不占用选择位置；只有这些无效值时仍按原默认 HF2 处理。推荐使用无数值的 `PK`。

PK 属于整段内核选择，不能通过分区 FLAG 或线性曲线在一个音符内部切换。音色参数仍可按原有范围使用分区及曲线。空 FLAG 的默认内核仍为 HF2。

## 声源相位与处理顺序

参考 [UtauPocket_Synth_Core](https://github.com/haofanurusai/UtauPocket_Synth_Core) 在加载压缩参数时，用 libllsm2 解码器生成的声源相位覆盖对应参数的做法。这里直接使用本地同一 LF 数学实现，没有把声道包络和噪声送入有损编解码流程。

1. 按原路径分析或读取 `.llsm2` 缓存，得到声道包络、Rd、源 F0、声源相位及噪声参数。
2. 在既有 `llsm_chunk_phasepropagate(chunk, -1)` 移除载波之后，对每个有声帧计算 `lfmodel_from_rd(Rd, 1/F0, 1)`，用 `lfmodel_spectrum` 在原谐波频率上取得相位，替换 `LLSM_FRAME_VSPHSE`。
3. 继续执行原有 Mv/Ms 平滑、时间映射、目标音高、逐帧 FLAG 编辑、谐波重建、载波恢复和合成。

不额外减去 π/2；使用解码器的声门流导数相位约定。清音帧、声道包络、谱残差和全部噪声参数在这一步保持不变。PK 不回写分析缓存，K2 可安全复用原缓存。

相位替换发生在 Mv 之前，因此 Mv 仍能平滑 LF 相位。Rd/Mt 继续沿用 K2 的输出谱编辑语义，**不会在所有 FLAG 执行后再强行覆盖一次相位**；否则会抹掉 Mv 的作用。这是参考加载阶段替换方式，而不是每个目标帧重新执行完整 LF 相位解码。

## K2 FLAG 兼容范围

PK 直接复用 K2 的解析与处理实现，包括音色、气声、归一化、后处理、PB、Mm、Mx、缓存以及线性／分区参数。含义、范围、优先级、资源依赖和条件限制与 K2 一致；K2 本来不使用的其他内核专属 FLAG 不会因此获得新效果。

- `PB` 仍是可选的逐脉冲路径；PK 本身不是 PB 的别名。
- `Mm` 继续使用原混合路径，其 LLSM2 端采用 PK 参数；`Mm0` 的 LLSM1 端仍遵循原行为。
- `Mx1/Mx2` 可输出谐波／噪声分量。编辑器已允许纯 PK 的高级分量导出；含 `Mm` 或 `u` 时仍按原规则禁用。
- `u` 仍优先走原音直通；DN/JZ、BX、TM、Mi 等仍要求其原有资源和生效条件。
- 二／三／四段时间映射、辅音处理和长音循环继续使用本地 WCSNDM 逻辑。本次没有引入 UtauPocket 的时间轴系统或新分段识别。

## 源码与验证

外置引擎源码：工作区 `WCSNDM-0.0803-Windows-x64/src/llsm_utau.c` 负责选择和调用；`pk_phase.h` 是唯一相位替换实现。`tests-pk.c` 直接覆盖生产静态函数，`test-pk.py` 调用实际 EXE。编辑器 `backend/UtauRenderer.cpp::supportsComponentExport` 识别 PK；`tests/ComponentExportSmoke.h` 检查选择规则和实际分量导出。

验证记录保存在本源码 `test-output/update258-pk/`：

- `unit-tests-final.log`：86 项检查，包含真实 coder 解码相位比较、谐波幅度逐位一致、清音／声道／噪声不变及 Mv 有效。单精度频率轴乘除顺序导致相位最大差约 6.78×10⁻⁵ rad（0.004°），阈值为 10⁻⁴ rad。
- `renders/verification.json`：125 次实际渲染、320 项检查，覆盖原 K1/K2/V1/V2/M1/u 输出逐采样一致、PK 不同于 K2、缓存隔离、常用 FLAG、18 类曲线、二／三／四段分区以及高低音、长短音。
- `editor-export-final/report.json`：编辑器导出冒烟，包含 K2／PK 的真实气声与非气声导出。
- `installed/verification.json`：部署后使用本地 EXE 的复验。

这些测试证明实现与路由符合约定，不代表所有音源上听感都会更好。DN/BX/TM/Mi 等资源依赖功能验证了参数继承，未使用各自专属模型逐一试听。外置翻译中本次修改的两行五语已检查；全表校验受原有重复 `virtual.title` 键阻塞，该重复不属于 PK 改动。

构建引擎：在引擎 `src` 中设置 `VCVARSALL` 后运行 `build.ps1`。数值测试使用 `build.ps1 -Main tests-pk.c -ExeName tests-pk.exe`。实际渲染测试参数为 `test-pk.py --sample WAV --out OUTPUT --before OLD_EXE`；部署复验另加 `--engine INSTALLED_EXE --quick`。编辑器导出测试设置 `HACHI_COMPONENT_TEST_ENGINE` 指向引擎，再运行 `--smoke-wav-export-options OUTPUT`。
