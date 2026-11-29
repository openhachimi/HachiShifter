# UTAU 首末 CVVC 选材审计与新 Mod100 测试导出（2026-11-15）

用户明确要求：只分析素材选择、OTO标注和音素器选材，不把问题转移到DSP/音高算法。dev-1继续暂停。本次提出计划，不假装已实现新的素材资格过滤。

## 交付

- [完整比较/原因/计划](<G:/test/new100mod/UTAU_CVVC选材审计与改进计划.md>)
- [最终12轨Mod100 MLD5工程](<G:/test/new100mod/tt11_latest_Mod100_CVVC_MLD5.hjpx>)
- [交付验证](<G:/test/new100mod/delivery-verification.json>)
- [历史会话/转换脚本/OTO逐项核验](<G:/test/utau-history-audit-20261115/utau-history-findings.md>)

## 有证据的结论

1. 精确历史UTAU会话为session-3661f946-eaee-4b92-ae2b-31b93d361f79，首版preview27266行/298WAV；末CVVC v7为14600行/278WAV。指定配布OTO与v7完整SHA相同。
2. 原生当前278份WAV与v7引用文件完整SHA全部相同。因此当前差距不是漏掉17文件排除，而是同录音内部的区间资格/边界/可用时长/选中路径。
3. OTO生成器有硬坏元音表、30ms稳定音身、6dB相对能量、70%播放可用比例、VC前V尾60%、末尾30/20ms安全界，以及按辅音类别的offset/overlap/爆破归属规则。硬坏区间不被保底复活；soft holdback可为缺base保底。没有通用静音占比或截断检测器，不能把无F0当静音。
4. 用户定制Japanese_CVVC_Romaji_Phonemizer.dll的真实assembly是MyRomajiPhonemizer，SHA c5b26c62…；不是stock Builtin或AdaptiveRealVcv。已有完整IL与当前DLL SHA核对。一次build base-alias Dictionary，按上下文桶优先顺序选择；桶内voice color优先，再按便宜元数据代价排序。声明长度不足罚3倍，过长罚1倍（单位通过MsToTick(30ms)归一），VC目标时长来自接收CV先行需求，不是整音符长度。运行期无WAV/模型IO。
5. 当前Index的来源/时钟证明不等于发音质量。qualityEligible主要检查弹性预算，风险扣分不等于硬资格；unsafe/phoneticClarity字段存在并不说明正常Index路径实际填充了口齿/静音/截断证据。

## 实际导出状态

12轨（含空Track1），235.747秒；1018原谱音符中1014已绑定。未绑定4个是br3、br2和两个gyu，留在谱面，不造错音补齐。绑定普通音符全Mod100，0 NN。各单轨按本次v50重新生成，合并遇空轨冷读默认策略初始化不一致：已通过原Model setter初始化空默认策略后，复用同一stamped目录中完整SHA/源签名/语义版本/冷读边审计均通过的11轨合并，成功。不弱化原逐轨指纹验证。

交付副本仅选择MLD5并显式保留已有渲染策略，恢复该两项元数据后完整Model指纹与生成源项目一致。未改素材筛选规则/音高曲线/源时钟，不重新分析原库；未做本次完整音频听验。

## 两处导出基础设施入口

- `NativeAutoMaterialProjectBuilder.cpp`：只对新导入且无音符的默认MLD5轨，通过既有setTrackPitchAlgorithm初始化策略，避免保存/冷读自动补字段造成空轨指纹误判；有声音轨选材语义不变。
- `--copy-native-project-mld5 SOURCE NEW_OUTPUT`（NativeAutoMaterialDiagnostics.cpp）：原Model load/save/cold load，拒绝已有目的地，只切渲染器及策略初始化标记，复原两项后要求完整内容指纹相同、输入文件SHA相同；不合成/选材/生成音高。用于本次最终交付，未部署覆盖已安装v50。
