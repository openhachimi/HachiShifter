# 238：异步+增量重建、替换时自动补衔接音

用户决定：**C（异步 + 按轨增量都做）**，并新增一条行为：

> 替换发音时，若旁边的音原本是**直接连接**，自动接入对应衔接音。
> 例：替换 `da re` 的 `da` 或 `re` → 补 `a_r`；替换 `wa ta shi` 的 `ta` → 前补 `a_t`、后补 `a_s`。

## 一、自动补衔接音（新增行为）

### 语义

对刚被替换的音 `N`，看左右邻音 `L`、`R`：

- 若 `L→N` 原本是**直接连接**（无 VC / 连续或直连边界），补一个过渡音，别名 = `L 的元音 + N 的辅音`（`wa ta` → `a_t`）
- 若 `N→R` 原本直接连接，补 `N 的元音 + R 的辅音`（`ta shi` → `a_s`）
- `da re` 换 `da` → `N=da`，`R=re`，`da` 的元音 `a` + `re` 的辅音 `r` = **`a_r`**；换 `re` 则 `L=da`，`a + r` 同样是 `a_r`

### 关键约束（沿用既有契约）

1. **衔接音不是音高目标**：只作为音频；音高线仍由左右两个 CV 直接相连推导，最终线应用到它。
2. **不得伪造素材**：别名必须能在现有库/目录里解析到真实行；解析不到就**不插入**并显式披露，不得拿别的行冒充。
3. **已有衔接音不重复插入**：两侧已有过渡音时只保留原样（配合 v67 的「保留并重算滑音」）。
4. 插入必须是**一次撤销**内的原子提交，与素材替换同一事务。

### 实现路径（复用既有权威，不新写桥）

现有桥（VC）从 `ProjectModel::MaterialBridgeChoice` 进入 `applyAutomaticMaterialSources`，由 `NativeAutoMaterialApply.inc` 统一创建过渡音符（`bridge.notes.front()`），并做完整 CVVC 时钟、C-only 证据、来源 SHA、`prefixBudget` 等校验。

因此**不要**另写一套插入逻辑。正确做法：

1. 在**选择阶段**（`NativeAutoMaterialIndex`）对「本次被替换、且与邻音直连」的边界，追加桥候选枚举——索引已有 `bridgesForPair` 与 `MaterialPronunciationCatalog` 按别名解析的能力；
2. 合成候选时把别名显式设为 `前元音+后辅音`，要求 Catalog 真实命中该别名；
3. 由现有 `applyAutomaticMaterialSources` 一次提交，天然获得时钟/SHA/撤销保证。

### 验收

- `wa ta shi` 场景替换 `ta`：出现 `a_t` 与 `a_s` 两个过渡音，且两者都被解析到真实素材行；
- `da re` 场景替换 `da` 或 `re`：出现 `a_r`；
- 别名在库中不存在时：不插入，报告明确写出「alias 无法解析」；
- 已有过渡音不被重复插入；
- 一次撤销回到替换前；
- 21 项矩阵全绿。

## 二、C：异步 + 按轨增量重建

### 现状（实测，见 [卡顿定位](<edit-freeze-236.md>)）

`syncAudio → syncProject → rebuildLoadedClips` 全量重建。12 轨/1655 音符/81MB：

- `syncProject` 第 1 次 **3411ms**，第 2 次（同内容）**3499ms** → 零复用。

### 明确禁止的走法

**不能**用「内容摘要相同就跳过同步」。源码已有警告：

> `A source-layout-only digest omits audible pitch/expression/late analysis and MUST NOT suppress sync.`

那会吞掉后到的分析结果（该换的音频不换）。

### 正确做法

1. **按轨增量**：在 `rebuildLoadedClips` 内部以「轨内容指纹」为键，只重建指纹变化的轨道；未变化轨道复用其 `loadedClips` 条目与音高线。
   - 指纹必须覆盖**影响音频**的全部字段：音符源绑定、`nativeSegments`、时钟 `sourceTimeMap`、`sourceTimeMap` 派生、音高控制点/`drift`/`modulation`、增益包络、连接/虚拟组、以及**分析完成标志**（`materialSourceAnalysisPending`/`nativeSourcePitchPending`）。缺一不可。
2. **异步化**：重建在后台线程执行，UI 立即返回；完成后在消息线程**原子换入**新的 `loadedClips`，并保证与 `projectDurationSeconds`、播放位置一致。
3. **合并抖动**：连续编辑只触发最后一次（滑动条/画线）。
4. **顺序安全**：换入必须是单一提交点；旧 `loadedClips` 在换入前不得被音频回调读到半成品。

### 验收门槛

- 同内容第二次 `sync` **≤50ms**；
- 单轨编辑后 `sync` **≤300ms**；
- 打开到可编辑 **≤500ms**（不含冷盘读，实测冷盘读入 18.2s 单独优化）；
- 12 轨全部音画同步：编辑后立即播放，音高/时序与界面一致（逐轨抽查若干时间点）；
- 21 项矩阵 + picker-scope 全绿。

## 三、状态

**历史设计，已由239实现取代。** 自动补桥、后台同步和按轨复用已经实现并验证；实际耗时未达到本页原先设想的所有数字，不应把目标当实测。实现、证据及边界见[239实测记录](<material-bridge-async-239.md>)。
