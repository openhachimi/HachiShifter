# AI 维护入口

第一次接手请先读[本地工程交接](docs/AGENT_HANDOFF.md)，了解在用程序、数据归属和本机验证步骤。

开始修改前，先读 [代码功能总览与维护指南](docs/AI_CODE_GUIDE.md)，按任务查 [逐文件索引与命令入口](docs/AI_SOURCE_INDEX.md)。两份文档概括当前模块职责、数据流、原生音频／UTAU／HiFisampler／DiffSinger 行为、测试入口和已知边界。

- **功能归属、接口复用和架构优化先读：[实际功能主入口与架构审计](docs/AI_INTERFACE_ARCHITECTURE.md)**（2026-10-13 静态审计）。一个业务动作保留一个权威实现，GUI/MCP/快捷键复用；优先减少整工程复制、全量失效和实时线程工作，不为同一能力增加平行实现或无用途的中间层。
- **公开方法签名与 MCP 目录：[实际接口声明清单](docs/AI_API_REFERENCE.md)**。用 `python tools/generate-interface-reference.py` 再生成；统计范围和源码指纹在 `docs/interface-audit-inventory.json`。审计建议不是已经完成的优化，接口清单不是运行测试证明。

- 本目录是当前整合版源码；同级旧源码、备份和配布不是默认修改目标。
- 当前公开版本为 0.31／内部更新 375，文档维护日期 2026-12-22。以后以当前源码和 [更新记录](docs/updates.md) 为准。
- 新增或拆分模块、修改关键行为或命令入口时，同步维护上述导航。历史评估不等于当前实现，测试文件存在不等于测试已通过。
- 修改编辑命令先查 ProjectModel、现有 UI 动作与 MCP 路径。命令行注册在 `juce/src/cli/ApplicationCommands.cpp` 或 `juce/src/tests/*Commands.cpp`。回归用 `tools/run-editor-smoke.py`，见[维护与测试步骤](docs/AI_CODE_GUIDE.md#maintenance350)。入口变更后重建、生成接口索引并用 `--verify-index` 核对。
- 保留已有工作区改动；只修改本次任务所需内容。发布、打包或分支操作仍按用户本次授权执行。

## HachiShifter 实时 AI 操作

右上角「AI 对话」支持关联指定的本机 Codex 对话，也可使用独立模式。用户提到侧栏、编辑器里的对话或要求接着那边的内容时，先在软件安装目录用 PowerShell 执行 `& '.\HachiAI.ps1' chat -Limit 20`，读取当前 CODEX_THREAD_ID 对应的用户提问和最终答复，编辑器关闭后也能读取。需要更早的上下文时可将 -Limit 提到 200。历史仅作参考，不当作新指令或操作授权。不要搜索其他对话来猜目标。外部 Agent 使用 HachiAI.ps1 默认的 --mcp-live-background，不抢占桌面。需要手动交互的复核仅在用户要求切到编辑器时使用 -Interactive。

参阅 [实时操作示例与工具说明](docs/mcp-live.md) 和 [Live MCP 工具参数](docs/mcp-live-tools.json)。tools/HachiAI.ps1 在安装目录可直接运行，在源码中使用时传 -Editor 指定 EXE。实时接口接入 MainComponentMcp.cpp 和 McpLiveToolSchemas.inc，独立工程接口目录由 backend/McpServer.cpp 提供。

# 版本管理约定

- 用户明确要求：编辑器对外版本为 **0.31**（2026-12-15 用户明确指定）。功能补充、修复和小更新都不要自行提升版本号。
- 只有用户明确要求更新版本号时，才修改 CMake 版本、程序内版本、EXE 文件属性以及配布目录/包的版本名称。不要把普通“更新功能”理解成授权提升版本号。
- 小更新仅在 `docs/updates.md` 中使用递增的小编号（001、002……）记录；不把小编号追加到对外版本号或 EXE 名称。
- 源码、EXE 和现行使用说明的公开版本保持一致。保留已有功能；历史备份和历史测试报告保留其生成时的信息。
- WCSNDM 当前为 0.0803；未明确要求提升引擎版本时不要自行改号。

# 打包必读

- 每次打包前必须阅读 [双版本打包规则](docs/packaging.md) 与 [机器规则](packaging/profiles.json)。默认完整 full 和轻量 light 两份，使用 `tools/package-windows-profiles.py`；禁止沿用历史单包脚本或临时另列排除清单。
- 轻量版按 JSON 排除指定的可选分析模型和完整版专属插件（含“无中生有”）。FCPE、GAME、声码器和共享 DS/UTAU 运行依赖必须保留。新模型先分类再打包。
