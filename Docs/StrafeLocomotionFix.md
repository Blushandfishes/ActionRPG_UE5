# 锁定状态下的方向移动动画修复

修复日期：2026-09-20；引擎：UE 5.8。

## 原因与效果

原来的 `ABP_Player` 只把速度传给一维 `BS_Sword_Idle_Run`，没有计算或使用 `Direction`。该混合空间包含待机、前进步行、前进跑步和冲刺，不能表现角色面向敌人时的横向移动。

现在锁定时使用八方向步行／慢跑动画。方向根据**实际速度相对角色朝向**计算：前进 0°、右移 90°、左移 −90°、后退 ±180°，斜向在相邻样本之间混合。碰墙停止时也会根据实际速度回到待机。

## 动画蓝图接入

`ABP_Player` 的更新事件在设置 `Speed` 后计算 `CalculateDirection(Velocity, ActorRotation)`，更新原有 `Direction`，并从角色的 `IsTargetLocked()` 更新 `bLockedLocomotion`。

`Idle / Locomotion` 中的姿势流为：

```text
锁定：BS_LockedLocomotion（Direction、Speed）
        + 独立的 BS_Sword_Idle_Run 上身播放器
        → 从 spine_01 开始分层混合
自由：原来的 BS_Sword_Idle_Run
        → 按 bLockedLocomotion 选择，过渡时间 0.15 秒
        → 原有 DefaultSlot → 原有状态输出
```

上身分层的深度为 3，启用网格空间旋转混合，保留持剑姿势。两个 `BS_Sword_Idle_Run` 播放器分别服务自由移动和锁定上身；不能让同一个姿势输出连接两个消费者，否则 UE 会断开前一条姿势连线。

分支放在 `DefaultSlot` 之前，原有攻击、翻滚等蒙太奇继续覆盖移动姿势。外层死亡、背包展示分支及角色转向／相机逻辑未改动。

## 资源与参数

| 资源 | 作用 |
| --- | --- |
| `Content/Characters/ABP_Player.uasset` | 方向计算、锁定分支和上身分层 |
| `Content/Characters/LockOnLocomotion/BS_LockedLocomotion.uasset` | 二维方向／速度混合空间 |
| `Content/Characters/LockOnLocomotion/Animations/LS_Walk_*.uasset` | 八方向步行动画 |
| `Content/Characters/LockOnLocomotion/Animations/LS_Jog_*.uasset` | 八方向慢跑动画 |
| `Content/Characters/LockOnLocomotion/Retarget/` | 源／目标 IK Rig 及重定向配置 |
| `Content/Characters/Mannequins/` | 官方模板源动画及重定向所需依赖 |

方向轴为 −180°～180°并开启循环，两端使用同一后退动画，避免跨越角度边界时跳到前进。速度样本为 0、300、600、1200 cm/s；1200 使用慢跑动画的 2 倍播放速度，匹配项目已有冲刺速度范围。样本权重平滑速度为 8。

重定向动画关闭根运动提取并开启根骨锁定，由现有 `CharacterMovement` 控制位移。动画来源是本机安装的 Epic Games UE 5.8 Characters 模板：`TemplateResources/High/Characters/Content/Mannequins/Anims/Unarmed`。源 Quinn 骨架经 IK Retargeter 烘焙到项目主角骨架，不需要运行时重定向或 Animation Warping 插件。

## 维护和验证

- `Scripts/LockOn/BuildStrafeLocomotion.py`：创建重定向配置与混合空间。已有动画不会重新导出；需要重新烘焙时应明确处理对应输出资产。重建操作栈前清空旧操作，避免重复累积。
- `Scripts/LockOn/ConnectStrafeLocomotion.py`：接入蓝图，通过节点元数据识别本脚本生成的节点，可重复执行；检查上身／自由分支连接、编译错误及保存结果。
- `Scripts/LockOn/VerifyStrafePIE.py`：在实际关卡中检查八种移动情形，包括左右慢跑、前后移动、左右步行和左右前斜向；验证方向、锁定状态、实际双脚运动以及解除后的恢复。

UE 5.8 仅写入 BlendSpace 的样本属性不会自动生成运行时三角插值数据。生成脚本会打开原生混合空间编辑器触发重采样，再强制保存；遗漏此步会导致参数正确而下身停在参考姿势。验证脚本同时检查脚部轨迹，可以识别这种滑行问题。

已完成动画蓝图编译、保存和 71 项 PIE 移动检查，全部通过。左右步行／慢跑的双脚横向运动幅度大于前后幅度，确认播放的是侧移步态。报告位于 `Saved/Automation/Strafe/PIEVerification.json`；资源生成和蓝图接入报告分别为同目录的 `Build.json`、`BlueprintIntegration.json`。

重新打开编辑器后再次运行，71 项检查仍全部通过，确认蓝图和混合空间插值数据已持久保存。另完成 15 项原有锁定／近战回归检查，覆盖 GAS 攻击启动、攻击起手平滑转向、锁定侧移、切换冷却、目标失效替换、主动解锁及暂停恢复，全部通过；报告位于 `Saved/Automation/LockOn/PIEVerification.json`。测试结束后已停止 PIE。

复测时启动 `ActionRPG_P` 的 PIE，在编辑器控制台运行：

```text
py "D:/ActionRPG_UE5/Scripts/LockOn/VerifyStrafePIE.py"
```

脚本会等待玩家及敌人初始化。运行时会临时冻结 AI 和调整测试位置，不保存关卡；结束后恢复玩家受伤开关、最大移动速度及编辑器节流设置。检查报告后停止 PIE，丢弃临时测试场景。
