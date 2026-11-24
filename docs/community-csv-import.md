# 社区 CSV 标注导入（0.28，更新 255）

在顶部“文件”菜单选择“导入社区 CSV（DiffSinger）…”。也可在右侧“素材文件夹”下拉菜单或文件夹右键选择同一项。文件夹右键会预填该根目录。

选择含 `transcriptions.csv` 和录音的目录；通过双列发音字典或显式 JSON 分组指定发音与元音位置。确认将元音起点作为 P/C，明确 SP/AP 处理方式，然后点击“只读预览”，检查路径、分组、别名和边界，再确认导入到 `otto.ini`。

复用 CommunityDatasetIO 的 CSV 解析、冲突检查、源文件指纹检查与原子写入。原始 WAV、CSV 不改写。成功后登记到当前工程素材列表，不创建或改写轨道音符。当前工程正在引用待覆盖的登记时拒绝发布，需使用独立登记或先关闭相关工程。

预览可取消；预览后切换工程，必须重新打开向导。实际写入期间暂时阻止关闭、切换工程和冲突编辑，结束后恢复。保存到磁盘成功但素材登记失败时保留文件，沿用“重试登记已保留的素材文件夹”。

实现入口：`AssetManagerComponent::showFolderActions/rowClicked` → `MainComponent::showCommunityDatasetImport` → `CommunityDatasetImportDialog` → `CommunityDatasetIO`。后台任务由主窗口持有并在关闭时取消／等待完成。
