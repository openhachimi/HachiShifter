# 迁移源码状态与逐文件核验

当前验收范围见[修改清单](CHANGELIST-031.md)。本页不沿用旧版本测试计数、安装程序摘要或打包日期。`juce/CMakeLists.txt` 保留 dev 的 `0.0.0` 和显示标识 `dev`；历史 0.31 分支保持原位。历史构建记录不代表当前程序已通过完整验收。

## 复核指定层

先按[交接手册](AGENT_HANDOFF.md)核对相邻链并在新目录恢复需要的层。`tools/source-inventory.py` 读取历史清单中的目标树，不以当前分支 HEAD 或目录扫描代替。示例从迁移工作树运行，指定已存在的外部证据目录，输出文件必须不存在：

```powershell
$py = uv python find --offline
$history = '../new-031-history'
& $py -B tools/source-inventory.py $history 74 ../inventory-74.json
& $py -B tools/source-inventory.py $history 74 ../inventory-74.json --check
```

将 74 换为待核对层号。0 表示原始 0.31（含当时历史文件），1 为纯 dev。若树对象已被回收，用 `restore --to 层号` 在全新副本恢复，再向上述两条命令附加 `--repo <恢复副本>`。生成器核对外部链的基线、保护表及补丁摘要，读取文件对象的原始字节，逐项列出路径、模式、Git blob、字节数和 SHA-256。输出在源树之外，不打包、不改索引。它验证已记录的树，不会替你确认工作目录没有新改动；用交接手册的 `append` 预览另行核对。

## 仍需验收

本机离线增量构建、依赖指纹及专项结果见[迁移台账](MIGRATION-031.md)。其他平台、外部模型、组合许可、真实音频及用户工程仍应独立验收。未经确认不提交、推送、安装或配布。
