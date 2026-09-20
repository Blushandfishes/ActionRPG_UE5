# 第三人称近战目标锁定系统

本文说明 `ActionRPG_UE5` 中的锁定实现、蓝图接入方式和调参方法。项目使用 UE 5.8，现有角色与近战攻击基于 `ARPGCharacterBase`、玩家控制器蓝图和 GAS。

系统提供中键锁定、平滑镜头、面向目标的移动、攻击起手转向、小幅攻击位移修正，以及目标失效后的自动替换。设计借鉴近战动作游戏的操作习惯；具体镜头节奏和攻击手感可通过参数继续调整。

2026-09-20 已补齐锁定移动的八方向步行／慢跑动画，并接入主角动画蓝图。左右移动会使用侧移步态，后退与斜向也按实际移动方向混合，详见 [方向移动动画修复](StrafeLocomotionFix.md)。

当前实现面向**单机、本地玩家**。它没有加入锁定状态复制、服务器校验或移动预测；不能直接视为已经支持联机战斗。本实现使用受限的动画根运动过滤和带碰撞检测的位移吸附，**没有启用 Motion Warping 插件，也没有添加 Warp Target 或动画扭曲通知窗口**。

## 1. 操作方式

| 操作 | 效果 |
| --- | --- |
| 点击鼠标中键 | 未锁定时搜索敌人；已经锁定时主动解除 |
| W / S | 保留现有镜头相对移动，向前接近或向后退开 |
| A / D | 保持大致面向敌人并左右移动；镜头随目标方向平滑跟随 |
| Q / E | 切换到当前目标画面左侧 / 右侧的相邻有效敌人 |
| 向左 / 右甩鼠标 | 短时间内横向位移达到阈值且明显大于纵向位移时切换一次；双轴停顿后可再次触发 |
| 原有近战攻击键 | 启动现有 GAS 近战能力，并在起手阶段辅助朝向 |

锁定目标身上显示一个浅金色小环和白色中心点。标记按屏幕 DPI 缩放，不截获鼠标或键盘输入；目标在背后或标记越出屏幕时不绘制。

切换没有首尾循环：右侧没有合适敌人时，保留当前目标。首次锁定和每次切换后都有短冷却，避免同一手势连跳多个目标。

## 2. 系统架构

四个原生组件作为默认子对象挂在 `ARPGCharacterBase` 上。它们自身不独立 Tick，由本地玩家控制器统一安排更新，减少相机、输入和动画各自更新时产生的顺序冲突。

```mermaid
flowchart TD
    Input[中键 / Q E / 鼠标手势] --> PC[玩家控制器：输入与状态协调]
    PC --> Select[TargetLock：筛选、评分、保留与切换]
    Select --> Target[当前锁定目标]
    Target --> Camera[LockOnCamera：平滑镜头跟踪]
    Target --> Facing[CombatFacing：移动和起手朝向]
    Target --> Reticle[Reticle：屏幕锁定标记]
    GAS[GAS 近战蒙太奇任务] --> Assist[MeleeAssist：攻击窗口和安全位移]
    Target --> Assist
    Assist --> Facing
    Assist --> Movement[CharacterMovement：根运动与碰撞移动]
```

| 模块 | 类 / 文件主名 | 负责内容 | 对外入口 |
| --- | --- | --- | --- |
| 目标选择 | `URPGTargetLockComponent` | 候选搜索、攻击资格、视线检测、评分、目标保留、自动替换、左右切换 | `ToggleLock`、`SwitchTarget`、`UpdateTarget`、`GetTarget`、`OnTargetChanged` |
| 相机跟踪 | `URPGLockOnCameraComponent` | 接管当前相机摇臂的朝向、平滑目标点、角速度限制、近距稳定、退出恢复 | `BeginLock`、`UpdateCamera`、`EndLock` |
| 角色转向 | `URPGCombatFacingComponent` | 锁定时关闭原有自动转向、平滑面向目标、提供镜头相对移动向量、退出恢复 | `BeginLock`、`UpdateFacing`、`GetLockedMovementDirection`、`EndLock` |
| 攻击辅助 | `URPGMeleeAssistComponent` | 冻结当前段目标、在下一段采用手动切换目标、识别起手 / 连段窗口、有限附加位移、过滤冲突根旋转、限制接近距离 | `BeginAttack`、`QueueTargetForNextCombo`、`UpdateAssist`、`EndAttack`、`IsAssisting` |

另外，`RPGPlayerControllerLockOn.cpp` 负责输入、模块协调及界面 / 暂停条件；`URPGLockOnReticleWidget` 只负责显示目标标记。

一次更新先验证目标，再处理输入和状态变化，然后更新攻击辅助及角色朝向。相机通过控制器的 `UpdateRotation` 更新。控制器在输入可能改变或销毁目标后再次检查状态；弱引用失效时仍保留“此前处于锁定状态”的标志，以便寻找替代目标。

## 3. 目标选择与评分算法

### 3.1 先做硬性筛选

初次锁定、主动切换和自动替换均采用同一套候选资格。先以玩家位置为中心，对 `Pawn` 对象类型进行球形重叠查询，再去重并检查：

1. 目标是 `ARPGCharacterBase`，不是玩家自身，尚未销毁。
2. 目标生命值大于 0，未隐藏，碰撞启用，`Can Be Damaged` 为真。
3. 通过项目的队伍系统判断为敌对。
4. `CanBeLockedOnBy` 返回真。默认实现要求 `bCanBeTargetLocked` 为真，并且没有 `Status.DamageImmune` 标签。
5. 玩家与目标中心之间的三维距离不超过 `MaxLockDistance`。
6. 实际相机前向与“相机到目标瞄准点”方向之间的夹角不超过 `MaxLockAngle`。
7. 目标至少有一个可见采样点。

`MaxLockAngle` 是相机前方的**半角**，不是总视锥角，也不等于相机 FOV。默认 85° 表示前方较宽的搜索锥；因此靠近画面边缘之外的前方敌人也可能成为候选。需要更强调屏幕内选择时，可降低到约 45°～60°，并结合项目的实际 FOV 试玩调整。

视线检测使用 `Visibility` 通道，从相机检查目标的胸部、上部和侧上方三个点。三个点都被环境阻挡才判定完全遮挡。检测忽略所有 Pawn 和其附着物，避免人群及武器遮住彼此时频繁丢锁；墙、门等世界物体仍按该通道的碰撞响应遮挡。墙体必须在碰撞设置中阻挡 `Visibility`。

### 3.2 对合格目标评分

设：

- `d`：玩家到目标中心的距离；`D`：最大锁定距离。
- `θ`：实际相机前向与目标瞄准方向的夹角；`A`：最大锁定半角。
- `wa`、`wd`：角度和距离权重，默认分别为 0.65 和 0.35。

```text
Score = wa × (θ / A)² + wd × (d / D)²
默认：Score = 0.65 × (θ / A)² + 0.35 × (d / D)²
```

**得分越低，越优先锁定。** 先排除不合格目标，得分不能弥补死亡、穿墙或超出范围等问题。角度和距离分别归一化后平方，避免厘米和度数的量纲直接混合。默认更偏向玩家正在看的目标，同时保留距离偏好。

例如，在 `D = 1800 cm`、`A = 85°` 时：

| 候选 | 距离 | 夹角 | 得分约值 |
| --- | --- | --- | --- |
| A | 900 cm | 10° | 0.0965 |
| B | 600 cm | 35° | 0.1491 |

A 虽稍远，但更接近屏幕中心，所以先锁 A。得分完全相同时，以对象路径作为稳定排序依据，避免候选遍历顺序影响结果。权重可独立调整，代码不会自动把自定义权重归一化；保持两者之和为 1 更便于比较。

### 3.3 已锁定目标如何保留

系统不会每帧重新选取最高优先级敌人。当前目标有效时持续保留，仅在玩家主动切换或目标失效时重新搜索。

- 新目标获得距离默认 1800 cm；当前目标的解除距离为 `1800 × 1.2 = 2160 cm`，形成距离缓冲。
- 生命、攻击资格及距离逐帧检查；遮挡默认每 0.1 秒检查一次。
- 短暂遮挡继续保留，连续确认遮挡达到 0.65 秒才替换。实际响应还受采样间隔影响。
- 当前目标不再受初始获得角度限制，避免近身掠过玩家或相机正在追踪时立即脱锁。
- 死亡、销毁、不可攻击、超出解除距离或遮挡超时后，排除原目标并重新搜索；没有候选时解除。

### 3.4 左右切换的算法

切换根据目标在相机空间中的水平有符号角度确定左右方向，优先选择指定方向上与当前目标角度间隔最小的候选，也就是画面中的相邻目标。角间隔相同才比较获得得分和对象路径。

默认忽略间隔小于 3° 的重叠目标；切换冷却为 0.35 秒。鼠标最近 0.15 秒滑动窗口内的横向位移达到 `24 / TargetSwitchSensitivity`，且至少为纵向绝对位移总和的 1.5 倍时，尝试切换一次。上下抖动不会互相抵消纵向位移，明显反向移动会重置手势方向。窗口边缘按时间比例裁剪最旧帧，避免帧率改变有效窗口长度。

一次尝试后，需横、纵两轴均低位移停顿至少 0.16 秒才重新武装。同方向持续移动或只有纵向移动不会重新触发。即使切换失败或尚在冷却，手势也已消费；进入目标搜索但没有合适邻居的失败尝试同样消耗切换冷却。

## 4. 相机和角色如何平滑跟踪

### 相机

锁定开始时读取相机摇臂当前的实际朝向，把它交给控制器作为跟踪起点。锁定期间由该组件统一平滑旋转，暂时关闭摇臂自身的旋转延迟，避免两套旋转插值相互拖拽。摇臂的碰撞缩短功能继续工作。

瞄准点取目标胶囊中心上方约 35% 半高的位置，不直接跟随攻击动画中大幅摆动的骨骼。目标点先平滑，相机再朝玩家摇臂支点到目标点的方向转动：

```text
α = 1 - exp(-CameraTrackingSpeed × Δt)
单帧转角 = clamp(最短角差 × α, -最大角速度 × Δt, 最大角速度 × Δt)
```

计算方向使用稳定的摇臂支点，而非遇墙后突然缩回的相机位置，避免碰撞位置变化反过来扰动相机方向。近距离提高俯仰计算的最小水平距离；目标几乎重合时保持横向朝向。切换目标时不会重置镜头过滤器。

### 移动与朝向

进入锁定后保存并关闭以下自动朝向选项：`Orient Rotation to Movement`、`Use Controller Desired Rotation`、角色的 `Use Controller Rotation Yaw`。角色只绕竖直轴按最短角差及角速度上限转向目标，保留其他姿态分量。小角度误差和目标几乎重合时停止校正。

现有蓝图继续提供镜头相对的前后、左右移动向量；新的转向桥接函数让锁定模块拥有朝向控制权。这样移动方向不会跟着角色每帧转身重新定义，减少“朝向改变 → 移动方向改变 → 再次转向”的反馈。`GetLockedMovementDirection` 也提供规范化的镜头相对移动向量，便于未来统一输入实现。

相机和角色转向的单次计算时间均限制到最多 0.05 秒，长帧不会变成一次大幅跳转。解除锁定时恢复原朝向设置和相机行为，并延续退出时的视角。

移动逻辑支持横移、前进和后退；具体侧步、后退时的腿部表现仍取决于项目现有动画蓝图和混合空间，需要结合动画资源调整。

## 5. 近战起手转向与安全吸附

### 5.1 攻击窗口

GAS 蒙太奇任务成功播放带 `Ability.Melee` 标签的能力后，为本地玩家调用 `BeginAttack`。该次攻击保存目标、蒙太奇实例和独立序号，防止旧任务的取消或结束回调误关闭新攻击，即使两次攻击使用相同蒙太奇也能区分。

默认起手窗口为 0.18 动画秒，实际时长为 `0.18 / abs(实例 PlayRate × 蒙太奇 RateScale)`。例如现有斧头 `RateScale = 1.5`，实例倍率为 1 时窗口为 0.12 秒。窗口内由转向模块以 540°/秒上限朝攻击目标转动；根运动过滤器暂时去除动画根旋转，避免同时有两个来源控制朝向。窗口结束后停止自动起手转向，动画恢复自身的根旋转。

默认 `Combo1`～`Combo5` 段落在本次蒙太奇中首次进入时分别获得一次起手窗口和小幅位移预算。一个段落重复循环不会反复补充预算。当前已挥出的段落保持起手时的目标；Q / E 或鼠标成功主动切换后，保存最后一次选择，在下一实际进入的辅助连段起手前重新验证并采用，包含返回已用段落和同名段落内回绕重播。该目标必须仍是当前锁定对象且可攻击；新段继续遵守原有转向、距离、角度和位移预算。重复段落只有在采用有效手动目标时重开转向窗口，该窗口不添加吸附位移；新输入前已经进入的段落不会被追溯改向。

死亡后的自动换锁不会登记主动改向。原攻击目标死亡会停止对它的转向和吸附，同时保留蒙太奇段落跟踪，让有效的手动选择仍可在下一段生效。攻击淡出、取消或结束时清除尚未消费的选择。有关输入缓冲和状态清理，参见 [战斗操作优化](CombatInputSystem.md)。

### 5.2 何时允许附加位移

附加吸附需同时满足：

- 处于起手窗口，角色在地面上，攻击目标有效且仍可攻击。
- 玩家与目标的水平中心距离不超过 220 cm，高度差不超过 60 cm。
- 角色前向与目标方向误差不超过 25°。
- 有视线，且两个胶囊之间还有安全接近空间。
- 本段起手时也满足这些条件。大角度起手只允许有限速度转身，不会等转正后突然追加一段冲刺。

停止距离由两个胶囊半径加 12 cm 安全间隙计算。默认每段额外位移总量不超过 45 cm，每帧不超过 8 cm，额外接近速度受 160 cm/秒限制。正常 0.18 秒窗口在速度上限下最多只请求约 28.8 cm，45 cm 是另一层总量上限。

### 5.3 根运动和普通移动的两条路径

| 动画情况 | 实现路径 |
| --- | --- |
| 有动画根运动 | 在 `ProcessRootMotionPostConvertToWorld` 过滤器中合并有限附加接近量，再由 `CharacterMovement` 正常带碰撞移动 |
| 没有动画根运动 | 使用 `SafeMoveUpdatedComponent` 进行带扫掠检测的小步移动 |

两条路径互斥，不会同帧同时推进两次。动画本身已经提供的接近量会从当前帧速度预算中扣除，已经足够快的攻击不会再叠加吸附加速。根运动当帧正在退后或竖直位移超过 2 cm 时，也不会追加向前吸附。过滤器只限制超过胶囊安全距离的正向接近分量，保留退后、切向和竖直运动。

现有角色的根运动模式已在 PIE 核对为 `Root Motion From Montages Only`。斧、锤蒙太奇混合了原地段与根运动段；UE 5.8 对这种蒙太奇的原地段仍传递单位根运动，因此全程使用同一根运动过滤路径。若新动画蓝图明确忽略或禁用根运动，需要另行接入普通移动辅助；当前不宣称兼容这些模式。

蒙太奇淡出或能力取消时立即停止起手转向及额外吸附，但保留对淡出根运动的安全距离限制。蒙太奇结束通知之后保留短暂尾帧保护，覆盖已提取、尚未被移动组件消费的根运动。最终退出由蒙太奇实例状态和攻击序号共同控制。

吸附本身不结算伤害，不放大武器判定体，也不保证所有攻击命中。命中和伤害仍由现有 GAS 事件、武器碰撞及 Gameplay Effect 处理；角色从背对目标开始攻击时不会瞬间转满 180°。

## 6. 与当前蓝图和 GAS 的接入

### 角色

`ARPGCharacterBase` 构造函数创建 `TargetLock`、`LockOnCamera`、`CombatFacing`、`MeleeAssist` 四个组件，因此现有派生角色蓝图会继承它们。角色新增 `IsTargetLocked`、`GetLockedTarget` 和可在蓝图覆盖的 `CanBeLockedOnBy`。

### 玩家控制器

`ARPGPlayerControllerBase` 中绑定中键、Q、E；这些绑定与当前 Enhanced Input 共存。锁定期间普通鼠标视角输入不再叠加相机旋转，横向位移用于识别切换手势。

现有 `BP_PlayerController` 的移动 Tick 链原来直接调用 `SetActorRotation`。该节点已替换为控制器上的 `ApplyFreeMovementFacing(NewRotation)`，保留了原执行线和旋转值输入；新函数默认作用于控制器自身，不连接旧的 Pawn `self` 引脚。该桥接仅在未锁定时执行原自由移动转向，防止蓝图逐帧覆盖锁定模块控制的朝向。

本次编辑器接入通过 UE MCP 完成该节点替换；具体保存及编译结果见第 10 节验收记录。

当玩家死亡、切换 Pawn、视角对象不再是当前角色、显示鼠标光标、暂停或显式关闭 `bLockOnInputEnabled` 时，控制器清理锁定状态并恢复组件设置。自定义界面或过场如继续使用同一角色镜头且不显示鼠标，可在进入时将该开关设为假，退出时恢复。

### 近战能力

接入点为项目已有 `RPGAbilityTask_PlayMontageAndWaitForEvent`，不是额外复制一套攻击能力。任务成功开始蒙太奇后检查 `Ability.Melee` 标签及本地锁定状态，调用辅助组件；淡出、结束、取消和任务销毁通知对应的辅助状态。

`BP_PlayerCharacter` 的 `DoMeleeAttack` 通过 `RequestCombatMelee` 提交短缓冲请求，`TryExecuteBufferedMelee` 负责实际启动当前武器能力或在原有通知窗口内调用 `JumpSectionForCombo`。成功登记连段与成功启动能力都返回成功，避免已接段的请求残留。辅助组件通过实际蒙太奇实例观察 `Combo1`～`Combo5` 的进入，不需要每帧从蓝图重复调用 `BeginAttack`。具体接线见 [战斗操作优化](CombatInputSystem.md)。

## 7. 可调参数

在编辑器打开 `BP_PlayerCharacter` 或用于玩家的派生角色蓝图，在组件列表选择对应的继承组件，再在 Details 中修改参数。修改类默认值后编译并保存蓝图。也可以对场景中的角色实例覆盖参数；运行期间使用蓝图设置 `BlueprintReadWrite` 属性只影响该次实例。

控制器参数位于 `BP_PlayerController` 的 Class Defaults → `Combat | Lock On`。下表默认值为 C++ 初始值；如果蓝图已有覆盖值，以蓝图及实例实际值为准。

| 参数 | 默认值 | 所在位置 | 调整效果 |
| --- | --- | --- | --- |
| 最大锁定距离 `MaxLockDistance` | 1800 cm | TargetLock / Selection | 新目标搜索半径 |
| 最大锁定半角 `MaxLockAngle` | 85° | TargetLock / Selection | 初次获得及切换的相机方向范围 |
| 角度权重 `AngleWeight` | 0.65 | TargetLock / Selection | 增大后更偏向屏幕中心 |
| 距离权重 `DistanceWeight` | 0.35 | TargetLock / Selection | 增大后更偏向近敌 |
| 解除距离倍率 `BreakDistanceMultiplier` | 1.2 | TargetLock / Retention | 已锁目标的距离缓冲 |
| 遮挡容忍时间 `OcclusionTolerance` | 0.65 s | TargetLock / Retention | 更大时更能容忍短暂绕柱 |
| 视线检查间隔 `VisibilityCheckInterval` | 0.1 s | TargetLock / Retention | 响应速度与检测开销的平衡 |
| 切换冷却 `SwitchCooldown` | 0.35 s | TargetLock / Switching | 防止短时间内连续切换 |
| 最小切换间隔 `MinimumSwitchSeparation` | 3° | TargetLock / Switching | 排除几乎叠在一起的目标 |
| 相机跟踪速度 `CameraTrackingSpeed` | 6 | LockOnCamera | 指数平滑响应速率，越大越快 |
| 相机最大横向速度 `MaxCameraYawSpeed` | 150°/s | LockOnCamera | 镜头横向转动上限 |
| 相机最大俯仰速度 `MaxCameraPitchSpeed` | 90°/s | LockOnCamera | 镜头上下转动上限 |
| 俯仰范围 `MinPitch` / `MaxPitch` | −40° / 25° | LockOnCamera | 防止近身时过度俯视或仰视 |
| 相机角度死区 `CameraDeadZoneDegrees` | 0.5° | LockOnCamera | 忽略微小角度波动 |
| 目标点平滑 `TargetPointSmoothingSpeed` | 12 | LockOnCamera | 对目标位置变化的响应速率 |
| 最小瞄准距离 `MinimumAimDistance` | 250 cm | LockOnCamera | 缓解极近距离的俯仰变化 |
| 近身横向冻结距离 `YawFreezeDistance` | 35 cm | LockOnCamera | 位置接近重合时保持镜头朝向 |
| 角色转向速度 `CharacterTurnSpeed` | 420°/s | CombatFacing | 普通锁定移动转向上限 |
| 角色转向死区 `TurnDeadZone` | 1.5° | CombatFacing | 避免轻微左右摇摆 |
| 最小转向距离 `MinFacingDistance` | 35 cm | CombatFacing | 重合附近保持角色朝向 |
| 攻击吸附距离 `AttackAssistDistance` | 220 cm | MeleeAssist | 附加位移的水平中心距离门槛 |
| 攻击吸附最大角 `AttackAssistMaxAngle` | 25° | MeleeAssist | 大角度攻击禁用附加位移 |
| 每段最大额外位移 `MaxAssistDisplacement` | 45 cm | MeleeAssist | 附加吸附的总量上限 |
| 吸附速度 `AssistSpeed` | 160 cm/s | MeleeAssist | 接近速度预算 |
| 起手时长 `WindupDuration` | 0.18 动画秒 | MeleeAssist | 按播放速率换算辅助窗口 |
| 起手转向速度 `AttackFacingSpeed` | 540°/s | MeleeAssist | 起手阶段的转向上限 |
| 胶囊安全间隙 `CapsuleSafetyGap` | 12 cm | MeleeAssist | 与目标胶囊保持的额外空间 |
| 吸附最大高差 `MaxAssistHeightDifference` | 60 cm | MeleeAssist | 避免跨层或悬空吸附 |
| 辅助连段列表 `AssistedComboSections` | Combo1～Combo5 | MeleeAssist | 哪些段落首次进入时重开辅助窗口 |
| 切换灵敏度 `TargetSwitchSensitivity` | 1 | BP_PlayerController | 越大，甩鼠触发所需位移越小 |
| 鼠标累计阈值 `MouseSwitchThreshold` | 24 | BP_PlayerController | 以输入系统的鼠标 delta 累计计量 |
| 鼠标手势窗口 `MouseSwitchGestureWindow` | 0.15 s | BP_PlayerController | 达到横向位移阈值的滑动时间窗口 |
| 鼠标横向占比 `MouseSwitchHorizontalRatio` | 1.5 | BP_PlayerController | 横向位移相对纵向绝对位移的最小倍数 |
| 鼠标重新触发停顿 `MouseSwitchRearmTime` | 0.16 s | BP_PlayerController | 两轴都静止后允许新手势的停顿时间 |
| 锁定输入开关 `bLockOnInputEnabled` | 真 | BP_PlayerController | 为自定义 UI / 过场显式禁用锁定 |

建议先调整搜索距离和半角，再调整镜头跟踪速度与角速度上限，最后逐武器观察起手窗口和吸附幅度。吸附太强时先减小 `AssistSpeed` 或 `WindupDuration`；不要通过放大角度门槛来补偿缺少转身动画。

## 8. 已采取的稳定措施

| 风险 | 对应处理 |
| --- | --- |
| 近身镜头上下抖动 | 胶囊固定瞄准点、目标点平滑、最小俯仰距离、俯仰范围 |
| 遇墙后镜头方向反复纠正 | 从摇臂支点计算跟踪方向，保留摇臂碰撞 |
| 角色一边移动一边无意绕圈 | 统一朝向控制权；移动基于镜头方向；替换蓝图直接转向节点 |
| 瞬间 180° 转身 | 最短角差、角速度限制、长帧步长限制 |
| 攻击穿入目标 | 胶囊半径加安全间隙、根运动接近量限制、移动碰撞扫掠 |
| 大角度强制冲向敌人 | 每段起手冻结吸附资格；大偏角只进行有限转向 |
| 多敌之间来回跳 | 当前目标保留、获得与解除距离分离、稳定排序、切换冷却和手势重新触发 |
| 人群短暂遮挡导致丢锁 | 环境遮挡三点采样；忽略 Pawn 及其附着物；遮挡容忍 |
| 攻击中切目标导致挥击急转 | 当前攻击保存目标，新的攻击再读取当前锁定目标 |
| 蒙太奇取消后仍继续吸附 | 淡出立即关起手辅助；保留必要尾帧接近保护；任务序号隔离 |

这些措施约束的是本系统发起或处理的移动。其他系统直接传送角色、关闭 Pawn 阻挡、重写根运动代理，仍可能改变结果；接入新功能时需要沿用统一移动与转向入口。

## 9. 新敌人、新动画与后续扩展

### 新敌人

新敌人使用 `ARPGCharacterBase` 派生类时，确认生命属性正确初始化、Pawn 碰撞查询有效、可以受伤并且队伍关系为敌对，即可参与搜索。需要临时禁用锁定时设置 `bCanBeTargetLocked = false`，恢复时设回真；需要更细规则时覆盖 `CanBeLockedOnBy`，例如在钻地、无敌转场或特定阶段返回假。

完全不继承 `ARPGCharacterBase` 的可破坏物、机关或大型 Boss 部位当前不会自动加入候选。要支持它们，应把生命 / 可攻击 / 队伍 / 瞄准点 / 碰撞边界抽成统一接口，并同步扩展候选对象类型和吸附停止距离计算。

### 新武器与动画

使用现有蒙太奇能力任务并保留 `Ability.Melee` 标签，可以复用开始和结束接入。段落名不同的连段，在 `AssistedComboSections` 中填写实际名称；空列表表示每个首次进入的非空段落都能重开窗口，应只在确有需要时使用。

目前同一个角色组件共享一组起手参数。若不同武器的起手时长差异较大，可增加每攻击的数据资产，或通过动画通知精确控制每次窗口，并在能力结束时恢复默认值。不要在持键或每帧 Tick 中重复 `BeginAttack`，否则会不断刷新本次攻击状态。

未来采用 Motion Warping 时，建议由动画通知窗口限定扭曲阶段，以胶囊外的安全落点设置 Warp Target，并保留本文的角度、距离、速度和目标冻结规则。需将当前附加位移路径与 Motion Warping 明确互斥，避免双重吸附。

### 规模与网络

当前获得目标时使用空间重叠查询；视线检测会收集场景中的 Pawn 及其附着物作为忽略对象。普通近战遭遇可直接使用。大规模人群场景应考虑目标注册表、缓存忽略列表或专用遮挡通道，并实际测量开销后再优化。

联机扩展需要同步目标身份，由服务器验证攻击目标和位移边界，并将辅助移动纳入 `CharacterMovement` 的预测 / 重放流程。现有 GAS 本身支持网络，不代表新增的本地锁定与吸附已经具备完整网络预测能力。

## 10. 验证与验收记录

以下为原锁定系统的历史验收。2026-09-19 的战斗操作优化已通过 24 项原生自动化回归，其中包含 5 项连段主动改目标、3 项鼠标手势测试以及原有锁定测试；本轮报告、编辑器接入及 PIE 状态见 [战斗操作优化](CombatInputSystem.md)。

**验证日期：2026-09-10。UE 5.8 完整编译通过，6 项原生自动化测试和 15 项实际关卡集成检查全部通过。**

原生自动化测试入口为 `ActionRPG.LockOn`，源码位于 `Source/ActionRPG/Private/Tests`，覆盖评分策略、方向切换、保留与失效替换、遮挡容忍、切换冷却、转向速度、攻击安全距离及相机近距稳定。最终版本已完整编译并重启编辑器验证，结果为 6 项成功、0 项失败、0 项带警告。

| 验收项 | 记录 |
| --- | --- |
| UE 5.8 Editor 完整编译 | `ActionRPGEditor Win64 Development` 通过，包含最终蒙太奇 RateScale 修正 |
| 原生 `ActionRPG.LockOn` 自动化测试 | 6 / 6 通过；报告见 `Saved/Automation/LockOn/index.json` |
| `BP_PlayerController` 节点替换、编译、保存 | 已用 `ApplyFreeMovementFacing` 替换原直接旋转节点，编译并保存；PIE 验证锁定时旧移动朝向无法覆盖新系统 |
| 继承角色蓝图与关键默认值 | 7 个角色蓝图默认对象均包含 4 个组件；3 种武器蒙太奇及 6 个近战能力配置检查无错误 |
| 实际关卡锁定、解除及标记 | 使用实际控制器入口验证获得、解除、重新获得；截图确认标记绘制。中键物理输入及甩鼠手感未单独自动验收 |
| PIE 移动与攻击 | 实际地面侧移通过；从 65° 朝向偏差启动现有 `DoMeleeAttack` / GAS 攻击，辅助启动及朝向修正通过 |
| 连段与近距离安全 | 已检查连段命名和根运动配置；原生世界测试覆盖大角度限制、根运动接近边界、淡出尾帧及攻击序号隔离；不同武器完整连招的视觉节奏未逐项试玩验收 |
| 多目标切换及失效 | PIE 左右切换、立即反向冷却、不可锁定后的自动替换通过；死亡、距离和遮挡边界由原生世界测试覆盖 |
| 暂停及恢复 | PIE 暂停立即解除、恢复后重新锁定通过；临时场景已停止，测试中的编辑器节流设置与玩家受伤开关已恢复 |

实际关卡验证使用 `BP_PlayerCharacter`、`BP_PlayerController` 与 `NPC_Goblin_Level_01`，根运动模式为 `Root Motion from Montages Only`。脚本只在 PIE 世界中冻结 AI、调整敌人位置和生成第二个敌人，调用真实控制器及攻击入口；它不保存内容资产。最终报告 `Saved/Automation/LockOn/PIEVerification.json` 为 15 / 15 通过、无脚本错误，截图为 `Saved/Automation/LockOn/LockOnPIE.png`。

复查时可在编辑器控制台运行 `py "D:/ActionRPG_UE5/Scripts/LockOn/InspectAssets.py"` 做只读资产检查。要复现集成检查，运行 `ActionRPG_P`，等待开场结束、玩家生命初始化且敌人出现，再运行 `py "D:/ActionRPG_UE5/Scripts/LockOn/VerifyPIE.py"`；约 4 秒后查看报告并停止 PIE，丢弃临时测试场景。若项目位于其他目录，替换脚本路径。

手动验收应同时包含：单敌、左右各一敌、几乎重叠的敌人、柱子边缘、窄墙角、极近距离、不同地面高度；以正常帧率与低帧率分别观察。原生逻辑测试能验证数值边界，镜头构图、侧移脚步和不同武器的视觉节奏仍需实际试玩确认。

## 11. 实现文件索引

以下均为项目根目录下的路径：

| 路径 | 用途 |
| --- | --- |
| `Source/ActionRPG/Public/Targeting/` | 四个组件、纯评分数学和标记控件的公开声明 |
| `Source/ActionRPG/Private/Targeting/` | 四模块、标记绘制和玩家控制器协调实现 |
| `Source/ActionRPG/Public/RPGCharacterBase.h` | 角色锁定组件和可锁定接口 |
| `Source/ActionRPG/Private/RPGCharacterBase.cpp` | 组件创建及默认资格判断 |
| `Source/ActionRPG/Public/RPGPlayerControllerBase.h` | 输入、参数和蓝图转向桥接声明 |
| `Source/ActionRPG/Private/Abilities/RPGAbilityTask_PlayMontageAndWaitForEvent.cpp` | GAS 近战任务接入与生命周期通知 |
| `Source/ActionRPG/Private/Tests/RPGLockOnTests.cpp` | 评分及切换数学测试 |
| `Source/ActionRPG/Private/Tests/RPGLockOnWorldTests.cpp` | 引擎世界中的目标、遮挡、移动和相机测试 |
| `Content/Blueprints/BP_PlayerController.uasset` | 现有自由移动转向节点的编辑器接入 |
| `Scripts/LockOn/InspectAssets.py` | 只读检查角色继承组件、蒙太奇和近战能力配置 |
| `Scripts/LockOn/VerifyPIE.py` | 实际关卡中的 15 项锁定与攻击集成检查 |

核心实现以 C++ 为准，蓝图用于项目接入、默认参数及游戏特定可锁定规则；不需要在每个敌人身上复制一套锁定图表。
