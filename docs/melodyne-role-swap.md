# Melodyne Edit/Reference 角色互换

## 当前状态

真实音频角色交换已接入钢琴窗灰色音符的异步双击处理。使用合成录音夹具驱动实际钢琴窗组件，截图显示交换前后灰色参考音符与紫色调音音符互换位置。[交换前](<G:/test/repair-242/reference-role105/workflow/01-audio-role-before.png>) · [交换后](<G:/test/repair-242/reference-role105/workflow/02-audio-role-after.png>) · [专项记录](<G:/test/repair-242/reference-role105/workflow/melodyne-workflow.txt#L26>)

`ProjectModel::swapReferenceTrackRoles` 只接受唯一真实 Hachi 音频配对：编辑轨必须 `compose=true`、`referenceTrackId` 指向 Reference 轨；Reference 轨必须 `referenceOnly=true`，且不是 `scoreReferenceOnly`、伴奏或另一个配对的目标。交换只改角色和配对方向，不改音符、素材、时钟、算法、增益或渲染数据；一次 undo，codec 冷读保留。

## 证据

- [Melodyne workflow 专项](<G:/test/repair-242/separation-type064/workflow/melodyne-workflow.txt>)：纯 Model 角色交换、拒绝／撤销／冷读，以及真实组件异步灰块双击断言全部 PASS。
- [角色交换后的本地监听／渲染对照](<G:/test/repair-242/role-compose067/audio-final/verification.txt#L16-L20>)：普通混音包含新 Edit 轨，Local Monitor 按新配对混合；全部 PASS。
- [23 项回归矩阵](<G:/test/repair-242/separation-type064/matrix/matrix.json>)：全部通过。
- MLD5 recovery、原始 MPD 冷读、本地监听音频和菜单专项均通过。

## 未完成

- 灰色真实音频 blob 的组件级双击已通过异步消息泵专项；尚未做真实桌面声卡／人耳验收。
- 本地监听和渲染角色切换的物理设备／人耳验证未做。
- 只读 `scoreReferenceOnly` 永远不参与真实音频角色交换。
