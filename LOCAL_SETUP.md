# ActionRPG 本地 UE 5.8 部署说明

部署日期：2026-09-06。

## 项目与环境

- 项目目录：`D:\ActionRPG_UE5`
- 引擎：UE 5.8.0，`D:\EA Games\UE_5.8`
- 编译工具：Visual Studio 2026，MSVC 14.50，Windows SDK 10.0.22621.0。

## 打开项目

双击 `D:\ActionRPG_UE5\ActionRPG.uproject`，使用 UE 5.8 打开。

也可以在 PowerShell 中明确指定引擎：

```powershell
& 'D:\EA Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe' 'D:\ActionRPG_UE5\ActionRPG.uproject'
```

编辑器默认地图是 `/Game/Maps/ActionRPG_P`；游戏默认入口是 `/Game/Maps/ActionRPG_Main`。
使用 Visual Studio 开发时，打开 `D:\ActionRPG_UE5\ActionRPG.sln`，选择 `Development Editor / Win64`。

重新编译编辑器模块：

```powershell
& 'D:\EA Games\UE_5.8\Engine\Build\BatchFiles\Build.bat' ActionRPGEditor Win64 Development '-Project=D:\ActionRPG_UE5\ActionRPG.uproject' -WaitMutex -NoHotReloadFromIDE -MaxParallelActions=4
```

## 本次适配修改

1. 将项目引擎关联从 5.7 更新到 5.8。
2. 游戏及编辑器 Target 使用 `BuildSettingsVersion.V7` 和 `EngineIncludeOrderVersion.Unreal5_8`，解决与 UE 5.8 共享编译环境的默认设置冲突。
3. 重新生成解决方案及 `.vsconfig`，忽略自动生成的 `.slnx` 文件。
4. 为 `GE_GoblinRange` 添加 Grant Tags to Target Actor 组件及 `Cooldown.Enemy.Goblin.Ranged` 标签，修复 `GA_GoblinRange01` 的冷却效果校验错误；保留原有 2 秒冷却时长。

## 已完成的验证

- UE 5.8 编辑器 C++ 编译通过，两个项目 DLL 已生成。
- 最终解决方案生成通过。
- 检查 182 个项目蓝图：0 个编译错误、5 个编译警告、0 个加载失败。
- `/Game/Maps/ActionRPG_P` 在无界面、无渲染模式下完成 15 秒游戏循环检查，正常退出，退出码为 0。
- `git diff --check` 通过。

上述历史验证日志已迁到项目外备份，不参与项目运行。后续验证可以重新生成日志；不要将旧日志、崩溃转储或临时修复脚本作为项目依赖提交。

## 尚待后续开发验证的内容

这次验证不包含实际画面、键鼠攻击、完整通关或 Windows 成品打包。

蓝图的 5 个编译警告涉及 4 个 UMG 动画绑定及 `GC_PowerBoost` 的生命周期事件配对。加载日志还包含旧 AI 资产的 `PawnActionsComponent` 引用、旧动画的重复骨骼轨道提示。这些未阻止本次编译和地图启动，可在后续改造时逐项清理；不要将当前结果理解为完整玩法已通过测试。
