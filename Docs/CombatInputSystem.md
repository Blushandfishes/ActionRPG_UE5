# 战斗操作优化

本轮优化在现有近战、闪避、锁定和武器系统上增加输入容错，面向单机本地玩家。只修改原生逻辑与现有 `BP_PlayerCharacter` 接线，不新建 `Content` 资产，也不增加动画、音效、材质、模型或界面素材。

本文记录源码及 `Scripts/CombatInput/SetupEditor.py` 定义的行为。2026-09-19 验收：Development Editor 构建成功，UE MCP 编辑器复查通过，原生自动化回归 24 / 24 通过，真实玩家蓝图的 PIE 输入检查 35 / 35、连段改目标检查 9 / 9 通过。本轮结果与已有锁定、闪避系统的历史验收分开记录。

## 四项操作变化

| 优化 | 默认规则 | 保留的限制 |
| --- | --- | --- |
| 攻击衔接短缓冲 | 一次攻击请求保留 0.15 游戏秒，原有连段窗口开放或闪避允许接近战时执行一次 | 不提前开启连段通知，不跳过能力冷却、消耗或闪避的 0.38 秒门限 |
| 连段中主动切换攻击目标 | Q / E 或鼠标成功切换后，保存最后一个手动目标，在下一个实际进入的辅助连段段落起手时采用 | 已挥出的当前一段保持原目标，继续检查目标资格、距离、角度、碰撞和位移预算 |
| 换武器请求暂存 | 保存最后希望装备的武器，最多等待 0.6 游戏秒；闲置安全时机执行 | 闪避或任何蒙太奇仍在播放时不换武器，执行时重新验证武器对象和槽位 |
| 鼠标切目标防误触 | 最近 0.15 秒的横向位移达到阈值，且至少为纵向绝对位移的 1.5 倍，才尝试一次切换 | 一次手势只有一次尝试，双轴停顿 0.16 秒后才可再次触发，原 0.35 秒切换冷却继续生效 |

### 攻击缓冲与按住攻击

`CombatInput` 只保存一个短按攻击意图；再次按下刷新有效期，不累积多段待执行攻击。成功启动能力或成功登记下一连段后，立即消费该意图。到期仍不满足条件就丢弃，不会在很久以后补打一刀。

现有按住连续攻击行为继续保留。`IA_NormalAttack.Started` 设置按住状态并提交首次攻击，`Completed` / `Canceled` 解除按住状态。松开只停止持续请求；本次按下产生、尚未消费且未到期的短按意图仍可执行一次。`Triggered` 不再每帧重新提交按下事件，避免闪避或受击清理后被仍按着的键自动重新激活。

例如，在闪避约 0.30 秒时短按攻击，0.15 秒有效期可覆盖原有 0.38 秒近战门限；约 0.05 秒时短按则会在门限开放前到期。实际执行仍取决于能力可用性。

### 连段内主动改目标

目标锁定和镜头先响应成功的手动切换；`QueueTargetForNextCombo` 只登记下一段的攻击目标。下一次实际进入 `AssistedComboSections` 中的段落时，先验证并消费最后一个登记目标，再计算该段起手的转向和吸附资格。默认段落为 `Combo1`～`Combo5`。检测既包括换到另一段，也包括蒙太奇在同名段落内回绕重播；如果新输入发生前动画已经进入下一段，这次输入会等待再下一次进入，不会追溯修改已开始的一段。

每个段落在一次蒙太奇中只获得一次附加位移预算。重复进入已使用的段落时，仍可采用有效的手动目标并重开转向起手窗口，但这一窗口不添加吸附位移，也不补充预算；没有新手动目标时，不重开重复段落的辅助窗口。

消费时目标必须仍是当前锁定对象且可攻击。目标死亡、离开锁定或自动替换为其他对象时，旧登记不会把攻击导向失效目标。原攻击目标死亡会停止对它的转向和吸附，但保留蒙太奇段落跟踪，使仍有效的手动选择能在下一段生效。单纯的死亡自动换锁不登记主动攻击改向。攻击取消、淡出或结束时清除登记。

### 暂存最终武器选择

`IA_ChangeWeapon.Started` 每次按下提交一次；持续按住不会循环换武器。等待期间再次按下，从已暂存的槽位继续选择下一把有效武器，并刷新有效期。若循环回当前已装备武器，则取消待换请求。

请求同时保存槽位和武器对象弱引用。执行前再次读取 `EquippedWeapons`，只有同一槽位仍对应同一个有效对象才调用现有 `WeaponAttachMethod`。列表重排、武器移除或对象销毁不会导致误换成占据旧槽位的另一把武器。

### 鼠标手势

有效横向阈值为 `MouseSwitchThreshold / TargetSwitchSensitivity`，默认是 24 个输入 delta 单位。识别器保留真正的滑动时间窗口，窗口边缘按时间比例裁掉最旧帧，避免 30 / 60 / 120 FPS 下有效窗口长度不同。纵向使用绝对位移总和，上下抖动不能互相抵消来制造横向占优；明显反向移动重新开始方向判定。

触发后立即消费手势，即使没有可切目标或目标切换正在冷却，也不会持续重试。重新触发要求横、纵两轴都低于按帧时长换算的静止阈值，连续保持 0.16 秒。持续纵向移动不算停顿。单帧长于手势窗口的大卡顿不用于判定一次新的甩鼠。

## 调度与状态清理

`ARPGCharacterBase` 持有不独立 Tick 的 `URPGCombatInputComponent`，本地玩家控制器在输入处理后调用 `UpdateInput`。一次更新按以下顺序处理：

1. 检查角色存活、本地控制权、当前 Pawn 和视角，以及暂停、光标界面、过场和互斥动作状态。
2. 优先尝试能够开始的已缓冲闪避。
3. 丢弃过期请求；若没有闪避且没有活动蒙太奇，执行有效的暂存换武器请求。
4. 原有近战门限允许时，尝试短按缓冲或按住攻击；成功后消费短按请求。

尚不能执行的换武器请求不会阻塞合法的近战续段。两者同时在闲置时可执行时，先换武器，再用新武器尝试攻击。

暂停、显示鼠标光标、过场、失去控制、视角离开角色、死亡、组件结束，以及技能或非近战蒙太奇占用动作时，清除攻击缓冲、按住状态和待换武器。角色实际受到正伤害时也会清除它们。自定义界面若不使用光标、暂停或过场标志，需要在进入时显式调用 `CombatInput.ClearRequests`。

新闪避开始时清除之前的攻击缓冲和按住状态，保留仍未到期的换武器请求。闪避期间的新攻击按下可以重新提交，并等待原有接近战门限。主动解除锁定本身不会清除普通攻击或换武器意图。

## 蓝图接入和参数

| 蓝图适配入口 | 职责 |
| --- | --- |
| `DoMeleeAttack` → `RequestCombatMelee` | 保留脚本和触摸调用入口；返回真表示请求已执行或已进入短缓冲，不代表伤害已经命中 |
| `TryExecuteBufferedMelee` | 检查 `CanUseAnyAbility`；空闲时激活当前武器能力，近战中只在 `bEnableComboPeriod` 且 `JumpSectionNotify` 有效时调用 `JumpSectionForCombo`；两种成功均返回真 |
| `ReadCombatWeaponState` | 读取现有 `CurWeaponIndex` 与 `EquippedWeapons`，供原生代码解析和复核选择 |
| `ApplyBufferedWeapon` | 设置经验证的 `CurWeaponIndex`，再以该槽位调用现有 `WeaponAttachMethod` |
| `SwitchWeapon` → `RequestCombatWeaponSwitch` | 保留原事件入口，交给组件管理立即执行或暂存 |

| 参数 | 默认值 | 编辑位置 |
| --- | --- | --- |
| `MeleeBufferDuration` | 0.15 s，范围 0.01～0.3 | 玩家蓝图继承组件 `CombatInput` |
| `WeaponBufferDuration` | 0.6 s，范围 0.01～1 | 玩家蓝图继承组件 `CombatInput` |
| `MouseSwitchGestureWindow` | 0.15 s | 玩家控制器 `Combat \| Lock On` |
| `MouseSwitchHorizontalRatio` | 1.5 | 玩家控制器 `Combat \| Lock On` |
| `MouseSwitchThreshold` / `TargetSwitchSensitivity` | 24 / 1 | 玩家控制器 `Combat \| Lock On` |
| `MouseSwitchRearmTime` | 0.16 s | 玩家控制器 `Combat \| Lock On` |
| `SwitchCooldown` | 0.35 s | 玩家蓝图继承组件 `TargetLock` |

现有连段通知、辅助起手时长和闪避参数仍由原系统管理，参见 [锁定系统](LockOnSystem.md) 与 [闪避系统](DodgeSystem.md)。

## 通过 UE MCP 接入

编译原生代码并重启编辑器后，停止 PIE，通过 UE MCP 的 `SlateInspectorToolset` 打开输出日志，在 Cmd 执行：

```text
py "D:/ActionRPG_UE5/Scripts/CombatInput/SetupEditor.py"
```

脚本在编辑器内修改并保存现有玩家蓝图，创建上述适配函数和输入接线。首次运行前备份磁盘上的玩家蓝图到 `Saved/Automation/CombatInput/BeforeAssets/Content/Blueprints/BP_PlayerCharacter.uasset`，不覆盖已有备份。尚未保存的人工编辑不包含在该备份中。

成功执行会输出 `COMBAT_INPUT_SETUP_DONE`，并写出 `Saved/Automation/CombatInput/EditorSetup.json`。重新运行会重建本轮适配函数及指定输入接线；这些函数中的人工修改需要先保留。不要用外部普通 Python 解释器直接运行此安装脚本。

## 验证范围与复现

新增原生测试位于 `Source/ActionRPG/Private/Tests`。攻击请求、清理和鼠标手势的测试前缀分别为 `ActionRPG.CombatInput`、`ActionRPG.LockOn.Mouse`；连段改目标测试同属 `ActionRPG.LockOn`。可通过 UE MCP 自动化工具先发现测试，再运行 `StartsWith:ActionRPG.`，同时回归现有锁定与闪避。

PIE 应使用真实玩家蓝图和现有武器，重点复现：

- 在连段通知开放前 0.15 秒内轻点后松开：只接下一段；过早轻点到期后不补打。按住仍可连攻，松开后停止持续请求。
- 闪避约 0.30 秒时轻点攻击可等待 0.38 秒门限；约 0.05 秒时轻点应过期。新闪避不会继承此前按住的攻击状态。
- 当前段攻击 A 时主动切到 B：当前段仍保持 A，下一实际连段起手采用 B。多次成功切换只保留最后目标；目标失效和自动替换不能伪造手动改向。
- 攻击或闪避中按换武器：仅在 0.6 秒内出现安全闲置时执行。连续按下应按最终槽位选择；超过有效期或武器对象改变则丢弃。
- 缓冲后受伤、暂停、进入光标界面或失去控制，再恢复时不自动攻击或换武器。
- 鼠标慢移、纵向移动、斜移、持续横移及无邻居切换均不反复触发；静止后新甩鼠可触发。30 / 60 / 120 FPS 下检查临界横向速度和一次手势一次尝试。

原生数值测试不能替代不同武器、镜头构图与实际鼠标手感的试玩确认。

### 2026-09-19 验证记录

报告均位于项目的 `Saved/Automation/CombatInput` 目录：

| 报告 | 已核实结果 |
| --- | --- |
| `BuildFinal.log` | `ActionRPGEditor Win64 Development` 构建成功 |
| `EditorSetup.json` | UE MCP 在编辑器中完成玩家蓝图适配与保存 |
| `EditorAudit.json` | `status: passed`；四个适配函数存在，攻击 Started / Completed / Canceled 已连接，换武器 Started 已连接，两者 Triggered 均未连接；默认缓冲为 0.15 / 0.6 秒 |
| `NativeFinalRun.json` | 24 / 24 通过，0 失败、0 跳过；覆盖 4 项输入状态测试、5 项连段改目标测试、3 项鼠标手势测试，以及 12 项已有闪避和锁定回归 |
| `PIEVerification.json` | `status: passed`；35 / 35 检查通过，0 脚本错误；使用真实玩家、GAS、连段通知和武器适配函数，验证短按消费、按住与松开、闪避恢复攻击、换武器暂存与过期、闲置时先换武器再攻击 |
| `RetargetPIEVerification.json` | `status: passed`；9 / 9 检查通过，0 脚本错误；真实近战中手动从 A 切锁到 B，当前 `Combo1` 仍攻击 A，进入 `Combo2` 后采用 B，保持原 GAS 蒙太奇且不重复接受输入 |

原生回归中的 `ActionRPG.Dodge.World.CounterConsumedBySuccessfulMeleeOnly` 载入现有动画时产生 4 条 `upperarm_twist_01_l` 轨道已存在警告；该测试成功，报告无错误。本轮未修改这些动画资源。

连段重复进入、目标死亡与失效等边界由原生世界测试覆盖；鼠标 30 / 60 / 120 FPS 手势边界由数值测试覆盖。两组 PIE 验证使用真实蓝图与运行中的蒙太奇，并不代表逐一录制了不同武器的完整战斗或物理鼠标试玩。

PIE 复现时先通过 UE MCP 开始新会话，再在输出日志 Cmd 执行 `py "D:/ActionRPG_UE5/Scripts/CombatInput/StartPIEValidation.py"`。脚本等待真实玩家就绪，在该次 PIE 的 GameInstance 中关闭存档写入，再通过真实库存回调加入项目已有的斧和锤，确保只有一把初始武器的存档也能验证切换。此操作不创建 Content 资源，也不改写用户存档。等待期间关闭测试玩家受伤，随后运行 `VerifyPIE.py`，报告写入上述 `PIEVerification.json`；编辑器后台降频设置会在完成时恢复。

连段改目标检查使用另一轮新 PIE 会话，在玩家生成后执行 `py "D:/ActionRPG_UE5/Scripts/CombatInput/VerifyRetargetPIE.py"`。脚本使用真实敌方蓝图、临时碰撞平台和冻结 AI 的测试场景，让敌人站在武器命中范围之外，观察实际连段通知和目标变更；目标死亡等边界另由原生测试验证。

验证结束或中途失败后都应停止 PIE，丢弃测试库存、受伤开关和该次 GameInstance 的临时状态，不保存测试世界，也不要继续用这个测试会话正常游玩。
