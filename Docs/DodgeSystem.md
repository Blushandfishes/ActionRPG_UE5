# 精准闪避与无敌帧系统

本文对应当前源码与 `Scripts/Dodge/SetupAssets.py`，验收日期为 2026-09-11。已通过 UE MCP 在编辑器内创建、接线并保存资源；Development Editor 构建成功。最终回归为 **12 / 12 项自动化测试通过**（6 项闪避、6 项锁定），另有 **32 / 32 项 PIE 集成检查通过**。重启编辑器后确认玩家蓝图的配置引用保留。

系统面向当前项目的单机、本地玩家战斗。角色沿输入方向翻滚，在短暂窗口内躲过实际命中；精准窗口内躲过合格攻击后，获得一次有时限的近战伤害奖励。没有新增体力条，也没有实现联机预测、状态复制或服务器输入校验。

## 输入与战斗规则

沿用项目现有 `IA_Roll` 输入映射，安装脚本不增加或重绑按键。当前编辑器中核对到的映射为：空格、鼠标右键、方向键下、手柄正面下方按钮。移动时按闪避键沿移动方向翻滚；锁定敌人且没有移动输入时向后撤。编辑器接线为：

```text
IA_Roll.Started → BP_PlayerCharacter.DoRoll → ARPGCharacterBase.RequestDodge
                                                      ↓
                                             URPGDodgeComponent
                                                      ↓
                                               URPGDodgeAbility
```

`Started` 每次按下只提交一次请求，持续按住不会逐帧刷新闪避缓冲。其他已经调用 `DoRoll` 的入口继续走同一套逻辑。具体键盘、手柄和触摸映射以项目当前 Input Mapping Context 为准。

方向在提交请求时保存为世界空间方向，缓冲期间不随镜头变化。优先读取角色待消费的移动输入，其次读取上一轮移动输入；没有有效移动输入时，锁定状态下朝远离目标的方向翻滚，未锁定时朝角色前方翻滚。移动输入沿用项目已有的镜头相对移动逻辑。

默认时序如下，单位为**游戏时间秒**。区间含起点、不含终点，例如恰好 `0.15` 秒已离开精准窗口，恰好 `0.28` 秒已失去闪避无敌。

| 时间或参数 | 默认行为 |
| --- | --- |
| `[0.00, 0.03)` | 起手，可以受伤 |
| `[0.03, 0.15)` | 精准窗口，同时具有无敌保护 |
| `[0.15, 0.28)` | 普通无敌窗口，不再奖励精准闪避 |
| `[0.28, 0.55)` | 恢复段，可以受伤 |
| `0.38` 起 | 成功通过激活条件预检查的近战请求可提前结束恢复段 |
| `0.45` 起 | 新闪避请求可提前结束恢复段并启动下一次闪避 |
| `0.55` | 正常结束 |
| 输入缓冲 `0.12` | 暂时不能开始时，保留这次请求至到期；到期前条件满足才执行 |
| 距离 `300 cm`、移动时长 `0.40` | 前快后慢的位移，剩余时间用于收势 |

开始闪避要求玩家存活、在地面、确实受当前本地控制器控制、视角仍指向该角色，且没有暂停、过场或显示鼠标的界面状态。空中请求直接拒绝。当前播放的是近战能力自身的蒙太奇时，可以取消近战；受击、技能、药水等其他蒙太奇保留优先级，输入只能在有效缓冲内等待它们结束。

近战和技能通过角色的 `ActivateAbilitiesWithItemSlot`、`ActivateAbilitiesWithTags` 入口检查闪避门限。先运行能力本身的激活检查，再决定是否结束恢复段，避免资源不足或冷却未好时提前收招。闪避中的非近战能力请求被拒绝。新增战斗入口应继续使用这些角色入口，直接调用 ASC 激活能力可能绕过这层门限。

[战斗操作优化](CombatInputSystem.md) 为近战增加独立的 0.15 秒短缓冲，仍等待此处的 0.38 秒门限；能够开始的已缓冲闪避优先执行。新闪避开始时清除之前的近战短缓冲和按住状态，闪避期间的新按下可以重新提交攻击。待换武器请求保留至自身 0.6 秒有效期，但必须等闪避及活动蒙太奇结束后才执行。该轮不修改本系统的动画、无敌时序或反击奖励。2026-09-19 的 24 项原生回归包含全部 6 项闪避测试，均通过；新增交互的 PIE 验收与本文历史结果分开记录，见战斗操作优化文档。

## 位移、镜头与清理

`ARPGCharacterBase` 持有默认子组件 `Dodge`。`URPGDodgeAbility` 在玩家首次请求时由 ASC 授予，采用每角色一个实例、服务端执行策略；当前使用前提仍是单机本地玩家。生命周期由 `URPGDodgeComponent` 管理，配置由 `URPGDodgeConfig` 提供。

翻滚使用现有动画姿势，原生代码替换其根运动位移，累计位移曲线为 `300 × t × (2 - t)`，其中 `t` 是在移动时长内归一化并限制到 `[0, 1]` 的时间。替换后的根运动由 CharacterMovement 执行正常碰撞移动；不会关闭胶囊碰撞，不使用传送或额外叠加一条位移路径。遇墙、台阶或其他阻挡时，实际走过的距离可以小于配置距离。

根运动接入已有 `URPGMeleeAssistComponent::ProcessRootMotion`，避免争抢 CharacterMovement 的单个根运动处理委托。闪避开始时结束近战辅助；翻滚期间玩家控制器让身体转向服从闪避方向，保留目标锁定、目标更新和锁定镜头。切换或解除锁定不会主动取消闪避。

正常结束与近战收招保留尚未过期的反击机会。死亡、失去控制、成功进入暂停、离开有效游戏状态或 EndPlay 会取消闪避，并清理反击、输入缓冲、命中去重记录和反馈。角色失去控制时还会执行父类的控制权清理并刷新 GAS 角色信息。蒙太奇被外部中断时结束当前闪避；组件不为此提供受击免疫延长。

## 精准判定与伤害标识

按键、靠近敌人和敌人挥空都不会单独触发精准闪避。必须有一次伤害尝试以角色为目标，被当前闪避无敌窗口拦下，并满足精准奖励条件。

`FRPGDodgeHitResolver` 接在两条已有容器应用路径前：能力内的 `ApplyEffectContainerSpec`，以及投射物等使用的 `ApplyExternalEffectContainerSpec`。容器中的伤害效果被识别后，对每个目标统一判断；被闪避的目标会从这次命中的整个效果容器中移除，因此同一命中附带的受击、减益等效果也不会应用。

伤害识别支持带 `Effect.Damage` 资产标签的效果、使用 `URPGDamageExecution` 的效果，以及能够提前求值的静态负向加法 Health 修改。动态负向生命公式应显式标记 `Effect.Damage`，使附带效果也能在容器入口一起拦截。直接绕过容器的项目伤害执行，以及直接负向加法 Health 修改，另有最终伤害保护入口；这种回退不提供完整的容器级攻击身份去重。

| GAS 标签 | 用途 |
| --- | --- |
| `Ability.Dodge` | 原生闪避能力的资产标签 |
| `Status.Dodging` | 闪避生命周期正在进行 |
| `Status.Invulnerable.Dodge` | 当前处于闪避无敌窗口 |
| `Status.Dodge.PerfectWindow` | 当前处于精准窗口 |
| `Status.Dodge.CounterReady` | 反击奖励尚未消费、尚未到期 |
| `Effect.Damage` | 显式声明这是伤害效果 |
| `Effect.Damage.Undodgeable` | 此命中不受闪避保护，也不奖励精准闪避 |
| `Effect.Damage.Continuous` | 持续伤害；可受无敌保护，但不奖励精准闪避、不记为整次攻击永久躲过 |
| `Effect.Damage.NoPerfect` | 仍可被闪避保护，但不能触发精准奖励 |

以上新增标签在原生代码中注册。状态标签由组件同步为松散 GAS 标签，伤害逻辑根据当前游戏时间判断窗口。原项目的 `Status.DamageImmune` 继续用于原有出生、过场等免疫；新闪避不使用它，避免干扰锁定资格。已有免疫也不会额外产生精准奖励。

`FRPGGameplayEffectContainerSpec.AttackId` 使用 GUID 标记一次伤害窗口。安装脚本将原有 `WeaponAttackNS` 的父类改为 `URPGAttackWindowNotifyState`，保留其蓝图武器检测逻辑：窗口开始时生成 GUID，窗口结束时关闭；不同角色、不同窗口各自生成标识。容器在创建时继承当前窗口标识，没有窗口时新建标识。投射物保留容器副本时也保留该标识。

被躲过的非持续攻击标识在角色上缓存 10 游戏秒，避免同一刀的后续检测帧在无敌结束后再次命中。敌人下一段攻击开启新窗口、获得新 GUID，仍可正常伤害玩家。持续效果及具有正数 Period 的周期效果不会利用这一缓存免除未来伤害，也不会获得精准奖励；系统不移除已经挂在角色上的持续伤害效果。

新增多段攻击时，每一段独立伤害应使用独立窗口或新的容器标识。不要将一个非持续攻击容器无限复用于独立攻击；特殊持续地面区域应声明 `Effect.Damage.Continuous`。

## 反击与表现

每次闪避最多奖励一次精准闪避。成功时设置 2 游戏秒的反击有效期；再次成功刷新有效期，不叠加倍率。奖励在下一次带 `Ability.Melee` 的能力，通过项目 `URPGDamageExecution` 对仍存活的角色执行正伤害时消费，使该次伤害乘以 `1.2`。挥空、没有目标、非近战伤害不会消费。奖励只使用一次，并不放大整个后续连招或同时命中的全部目标。

表现由 `URPGDodgeFeedbackComponent` 提供：一次金色定格残影、短提示音，以及英文 “Perfect Dodge / Counter Ready” 提示。闪避界面文字固定使用英文，不随游戏语言切换为中文。默认残影持续 0.32 实际时间秒，文字持续 1.05 实际时间秒；重复反馈替换残影并刷新提示。组件不改变全局时间流速，当前版本没有实现额外慢动作、震屏或震动。所复用音效的资源名包含 TimeSlow，并不代表程序会开启慢动作。

## 配置资源

安装脚本在 `/Game/Abilities/Player/Dodge` 下生成或更新以下资产，并将 `DA_DodgeConfig` 赋给玩家蓝图默认对象的 `Dodge.Config`：

| 资源路径 | 内容 |
| --- | --- |
| `/Game/Abilities/Player/Dodge/DA_DodgeConfig` | 全部时序、距离、反击倍率与表现资源引用 |
| `/Game/Abilities/Player/Dodge/AS_DodgeRoll` | 从 `Dodge_Small_Forward_Roll` 复制的动画，开启根运动、移除原通知 |
| `/Game/Abilities/Player/Dodge/AM_Dodge` | 从 `AM_Rolling` 复制的蒙太奇，改用新动画并移除原通知 |
| `/Game/Abilities/Player/Dodge/M_DodgeGhost` | 无光照透明残影材质，参数为 `GhostColor` 与 `GhostOpacity` |
| `/Game/Assets/Sounds/Abilities/A_Ability_TimeSlow01_Cue` | 配置引用的现有精准提示音 |

新动画与蒙太奇的 `RateScale` 均为 1；新蒙太奇关闭自动 Blend Out，由组件的 Duration 控制结束，Blend In 为 0.04 秒。这些设置保证蒙太奇自动淡出不会提前结束恢复段。替换蒙太奇时，应保持根运动可用、默认播放速率和自动淡出设置与组件时序一致，且不要重新加入旧的护盾或移动通知来重复控制新系统。

时序配置必须满足：

```text
0 ≤ InvulnerableStart < PerfectEnd ≤ InvulnerableEnd
  ≤ MeleeCancelTime ≤ DodgeCancelTime ≤ Duration
0 < TravelDuration ≤ Duration
```

Duration 至少 0.1 秒，InputBuffer 范围为 0 至 0.3 秒，距离不能为负，反击倍率至少为 1。日常调参应直接编辑 `DA_DodgeConfig` 并保存。重新运行安装脚本会把这些参数和残影材质重新写成脚本中的默认值。

## 通过 UE MCP 安装

先完成包含新原生类的 `ActionRPGEditor` 编译并重新打开编辑器。安装前停止 PIE，保存当前希望保留的资源编辑；脚本备份的是磁盘上的 `.uasset`，不会捕获尚未保存的编辑器改动。编辑器必须已启用 Python 和本项目当前使用的 UE MCP / Editor Toolset。

通过 UE MCP 的 `SlateInspectorToolset` 观察编辑器界面，打开“输出日志”，在其 Cmd 输入框执行：

```text
py "D:/ActionRPG_UE5/Scripts/Dodge/SetupAssets.py"
```

这是在编辑器内执行安装脚本。不要用普通外部 Python 解释器直接执行该脚本，因为它依赖 `unreal` 和编辑器对象。项目移动到其他目录后，应替换命令中的项目路径。

脚本会创建配置、动画和材质资源，修改玩家蓝图的翻滚接线与默认配置，重设 `WeaponAttackNS` 父类，编译并保存相关蓝图。完成后输出 `DODGE_SETUP_DONE`，并写出：

```text
D:\ActionRPG_UE5\Saved\Automation\Dodge\EditorSetup.json
```

检查报告中的 `player_config`、`input`、`notify_parent` 和 `montage_auto_blend_out`，再进入 PIE。脚本可重新执行以修复同一版资源，但会重写默认参数、残影材质及指定接线；它并不是不影响人工调参的只读检查。脚本针对当前蓝图节点名称编写，蓝图结构有重大变更后需要重新核对，不能直接假设仍兼容。

## 备份与回滚

首次修改已有资产前，脚本只在备份不存在时复制磁盘文件。备份不会被后续运行覆盖，路径为：

```text
D:\ActionRPG_UE5\Saved\Automation\Dodge\BeforeDodgeAssets\Content\Blueprints\BP_PlayerCharacter.uasset
D:\ActionRPG_UE5\Saved\Automation\Dodge\BeforeDodgeAssets\Content\Blueprints\AnimNotifies\WeaponAttackNS.uasset
```

回退本次蓝图接入时，先停止 PIE、关闭编辑器并另存安装后希望保留的编辑，再将上述两个备份文件复制回项目中各自同名的 `Content` 路径。重新打开编辑器检查玩家蓝图与武器通知；旧翻滚入口、输入触发方式和通知父类会随备份恢复。新建的 Dodge 目录资产可以先保留，确认没有引用后再处理。

这两份备份只恢复安装脚本修改的已有资产，不会恢复 C++ 源码，也不包含安装后的人工修改。若需要完全移除原生系统，应按本次功能的代码变更逐项回退并重新编译，保留此前的目标锁定系统和其他项目改动。不要以清空整个工作区代替功能回滚。

## 验证结果与范围

源码中的 `Source/ActionRPG/Private/Tests/RPGDodgeTests.cpp` 定义下列 6 项自动化用例，筛选前缀为 `ActionRPG.Dodge`；均已通过。使用 UE MCP 的 `AutomationTestToolset` 先 `DiscoverTests`，再执行 `RunTestsByFilter`，筛选 `StartsWith:ActionRPG.` 可同时运行已有的 6 项锁定回归。

| 用例 | 检查内容 |
| --- | --- |
| `Config.HalfOpenWindows` | 时间边界与无效配置 |
| `World.FrameRateIndependentRootMotion` | 30 / 60 / 120 FPS 的累计根运动与大时间步 |
| `World.DamageWindowsAndStrikeIdentity` | 真正命中、单次奖励和攻击窗口去重 |
| `World.HitPoliciesAndDirectHealth` | 不可闪避、持续伤害、无精准奖励与直接生命修改 |
| `World.CounterConsumedBySuccessfulMeleeOnly` | 挥空与非近战保留奖励、有效近战消费及过期 |
| `World.EndPlayClearsAllProtection` | 结束生命周期后清除状态和奖励 |

`Scripts/Dodge/VerifyPIE.py` 在当前 PIE 会话创建临时碰撞平台和墙体，使用真实玩家蓝图、角色移动组件、敌方伤害效果与当前近战技能完成 32 项检查。无障碍位移实测约 **300.000 cm**；指定墙体前停止距离约 **125.899 cm**。已验证专用动画启动与结束、金色姿势残影创建、精准奖励与恢复受伤、锁定后撤、0.12 秒缓冲、0.45 秒续闪、0.38 秒后接近战、暂停以及失去控制时清理。

实机伤害检查由测试脚本向真实 GAS 链注入敌方效果，便于准确控制命中时间；攻击 GUID 去重与反击消费由原生自动化另行验证。30 / 60 / 120 FPS 验证的是根运动计算的一致性，未将三种帧率下的全套 Boss 战斗逐一录制。视效、音量与战斗节奏仍可按游玩反馈调整。

验证报告：

- `Saved/Automation/Dodge/FinalAutomationResults.json`：12 项最终自动化结果，0 失败。
- `Saved/Automation/Dodge/PIEVerification.json`：32 项实机检查及逐帧样本，0 失败。
- `Saved/Automation/Dodge/EditorSetup.json`：编辑器安装与接线结果。

实机验证应在新 PIE 会话启动后尽早执行。可通过 UE MCP 控制台运行 `py "D:/ActionRPG_UE5/Scripts/Dodge/StartPIEValidation.py"`，等待角色和第一批敌人就绪后自动检查。测试结束后停止 PIE，临时平台、墙体、敌人位置和测试状态均会丢弃，不会写入关卡资产。测试会暂时关闭编辑器后台降频并在结束后恢复原值。

调试时可观察组件的 `IsDodging`、`IsInvulnerable`、`IsPerfectWindow`、`IsCounterReady`、`GetDodgeElapsed`，以及实例上的 `PerfectDodgeCount`、`AvoidedHitCount`、`DodgeDirection`。窗口状态与伤害结算应结合实际扣血和攻击结果核对，不能仅凭提示文字判定成功。
