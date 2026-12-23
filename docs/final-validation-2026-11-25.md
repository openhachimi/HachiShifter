# 2026-11-25 当前开发验证

当前开发二进制（Reference Pitch 已传播到 track codec/MLD5 请求并接入音高网格菜单）：`FF0F05FC434F0218CE36B9A7778AD77ED03FDAD34CA73D92FCEB599E731DC384`。23/23 矩阵通过：[矩阵](<G:/test/repair-242/reference-pitch-menu057/matrix/matrix.json>)；音高网格实际菜单含 Reference Pitch 项：[专项](<G:/test/repair-242/reference-pitch-menu057/clicks/native-note-click-bf2aedddfcf44ca98b21ab1eca70008f/verification.txt#L96>)。23/23 矩阵通过：[矩阵](<G:/test/repair-242/mld5-reference-pitch056/matrix/matrix.json>)；NativeNoteClick（项目值同步到轨道及保存冷读）通过：[专项](<G:/test/repair-242/reference-pitch-track055/pitch/native-note-click-ed43766489bc4bad91d833b2d75c3621/verification.txt>)；6 个 MLD5 采样率 fixture 均证明 442 Hz 会进入周期换算且输出不同：[MLD5 专项](<G:/test/repair-242/mld5-reference-pitch056/mld5/verification.txt#L4-L56>)。

- 当前 Reference Pitch 构建仍通过 23/23 原生回归：[matrix.json](<G:/test/repair-242/reference-pitch-display051/matrix/matrix.json>)。
- F6 有限音符分割、撤销/重做、素材保护、F1 返回通过：[verification.txt](<G:/test/repair-242/final-current044/f6/native-note-click-0c39a05107cd4bdcb680801f742dc6fb/verification.txt>)。
- 本地监听三档、连续推子、背景双击、普通播放/导出隔离、参考静音通过：[editing menu](<G:/test/repair-242/final-current044/edit-menu/verification.txt>)、[audio](<G:/test/repair-242/final-current044/edit-audio/verification.txt>)。
- MLD5 recovery、MPD 原始分析冷读、View 菜单及 Melodyne workflow 通过：见同目录对应输出。
- No Snap 音高网格、稀疏和弦吸附、Alt 保留偏移、垂直拖动吸附及冷读/撤销通过：[pitch gesture output](<G:/test/repair-242/pitch-no-snap048/clicks/native-note-click-7d99a306c7804faa8a947730ee931db6/verification.txt>)。
- Reference Pitch/A4 数据模型已加到项目 codec；300–600 Hz 校验、单次撤销和冷读通过：[reference pitch output](<G:/test/repair-242/reference-pitch050/clicks/native-note-click-b5bc1c0f481e4bd4b9bb521c70274f25/verification.txt#L75-L78>)。当前音高轴/旧 anchor 显示仍固定 440 Hz，尚未声称 UI/渲染已完全换算。

仍未完成：软/硬分割切换、拖动分割线、颤音分割、多编辑角色互换、Reference Pitch/master tuning、普通 MPD 导入自动启用原始缓存分支、物理声卡/人耳听验。未部署、未修改两首工程。
