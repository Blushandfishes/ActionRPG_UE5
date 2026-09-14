"""Temporary PIE-only lock-on integration scenario; stop PIE afterwards to discard it.

Run with `py "D:/ActionRPG_UE5/Scripts/LockOn/VerifyPIE.py"` while ActionRPG_P is playing.
Uses the real player Blueprint, enemy Blueprint and GAS attack, with AI stopped for repeatability.
No content asset or editor setting is saved. Results: Saved/Automation/LockOn/PIEVerification.json.
"""
import json
import math
import os
import time
import traceback
import unreal

world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
assert world, "Start PIE in ActionRPG_P first"
pc = unreal.GameplayStatics.get_player_controller(world, 0)
player = pc.get_controlled_pawn()
assert isinstance(player, unreal.RPGCharacterBase) and player.get_health() > 0
try:
    settings = unreal.get_default_object(unreal.load_class(None, "/Script/UnrealEd.EditorPerformanceSettings"))
    saved_throttle = settings.get_editor_property("bThrottleCPUWhenNotForeground")
    settings.set_editor_property("bThrottleCPUWhenNotForeground", False)
    saved_damage = player.get_editor_property("can_be_damaged")
    player.set_editor_property("can_be_damaged", False)
    report = {"checks": [], "samples": [], "errors": [], "status": "running"}
    output = os.path.join(unreal.Paths.project_saved_dir(), "Automation", "LockOn", "PIEVerification.json")

    def save():
        os.makedirs(os.path.dirname(output), exist_ok=True)
        with open(output, "w", encoding="utf-8") as f:
            json.dump(report, f, indent=2, ensure_ascii=False)

    def check(name, value):
        report["checks"].append({"name": name, "passed": bool(value)})

    def freeze(actor):
        controller = actor.get_controller()
        if controller:
            brain = controller.get_component_by_class(unreal.BrainComponent)
            if brain:
                brain.stop_logic("LockOn verification")
            controller.stop_movement()
        actor.character_movement.stop_movement_immediately()
        actor.character_movement.disable_movement()
        if actor.mesh.get_anim_instance():
            actor.mesh.get_anim_instance().montage_stop(0.0)

    enemies = [a for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.RPGCharacterBase)
               if a != player and a.get_health() > 0]
    assert enemies, "Wait until an enemy has spawned"
    for enemy in enemies:
        freeze(enemy)
        enemy.set_editor_property("can_be_target_locked", False)
    primary = enemies[0]
    primary.set_editor_property("can_be_target_locked", True)
    origin = player.get_actor_location()
    yaw = pc.get_control_rotation().yaw
    radians = math.radians(yaw)
    forward = unreal.Vector(math.cos(radians), math.sin(radians), 0)
    right = unreal.Vector(-math.sin(radians), math.cos(radians), 0)
    primary.set_actor_location(origin + forward * 260, False, True)
    transform = unreal.Transform(location=origin + forward * 360 + right * 220)
    gameplay = unreal.get_default_object(unreal.GameplayStatics.static_class())
    # Internal Blueprint spawn functions have no generated Python wrapper; use their reflected UFunctions.
    secondary = gameplay.call_method("BeginDeferredActorSpawnFromClass", args=(world, primary.get_class(), transform,
        unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN))
    secondary = gameplay.call_method("FinishSpawningActor", args=(secondary, transform))
    freeze(secondary)
    secondary.set_editor_property("can_be_target_locked", True)
    player.target_lock.clear_lock()
    pc.toggle_target_lock()
    check("Real controller acquires visible enemy", player.get_locked_target() == primary)
    report["root_motion_mode"] = str(player.mesh.get_anim_instance().get_editor_property("root_motion_mode"))
    report["player_class"] = player.get_class().get_path_name()
    report["enemy_class"] = primary.get_class().get_path_name()
    started = time.monotonic()
    stage = 0
    last_yaw = player.get_actor_rotation().yaw
    last_time = started
    save()

    def tick(delta_seconds):
        global stage, last_yaw, last_time, callback
        try:
            now = time.monotonic()
            t = now - started
            current_yaw = player.get_actor_rotation().yaw
            target = player.get_locked_target()
            report["samples"].append({"t": round(t, 3), "yaw": current_yaw,
                "control_yaw": pc.get_control_rotation().yaw, "target": target.get_name() if target else None,
                "assisting": player.melee_assist.is_assisting(), "attacking": player.melee_assist.is_attack_active()})
            if 0.25 < t < 0.6:
                player.add_movement_input(right, 1.0, False)
            if stage == 0 and t > 1.0:
                check("Lock is retained during movement", target == primary)
                displacement = player.get_actor_location() - origin
                check("Locked character can strafe on the actual level floor", displacement.x * right.x + displacement.y * right.y > 2.0)
                before = player.get_actor_rotation().yaw
                pc.apply_free_movement_facing(unreal.Rotator(yaw=before + 120))
                check("Legacy movement facing bridge cannot override lock-on", abs(player.get_actor_rotation().yaw - before) < 0.01)
                pc.switch_lock_target_right()
                check("Q/E right-switch entry selects adjacent enemy", player.get_locked_target() == secondary)
                pc.switch_lock_target_left()
                check("Immediate reverse switch is blocked", player.get_locked_target() == secondary)
                stage = 1
            elif stage == 1 and t > 1.6:
                pc.switch_lock_target_left()
                check("Left switch after cooldown selects original enemy", player.get_locked_target() == primary)
                # Temporary pose setup tests the real BP attack path from a 65-degree facing error.
                direction = primary.get_actor_location() - player.get_actor_location()
                attack_yaw = math.degrees(math.atan2(direction.y, direction.x))
                player.set_actor_rotation(unreal.Rotator(yaw=attack_yaw + 65), False)
                result = player.call_method("DoMeleeAttack")
                check("Existing DoMeleeAttack Blueprint activates GAS attack", result)
                check("GAS montage task starts assistance", player.melee_assist.is_attack_active())
                report["attack_start_yaw"] = player.get_actor_rotation().yaw
                stage = 2
            elif stage == 2 and t > 2.0:
                check("Attack startup changes character facing smoothly", abs((player.get_actor_rotation().yaw - report["attack_start_yaw"] + 180) % 360 - 180) > 1)
                stage = 3
            elif stage == 3 and t > 3.0:
                primary.set_editor_property("can_be_target_locked", False)
                stage = 4
            elif stage == 4 and t > 3.3:
                check("Untargetable enemy automatically replaced", player.get_locked_target() == secondary)
                pc.toggle_target_lock()
                check("Second toggle releases lock", not player.is_target_locked())
                primary.set_editor_property("can_be_target_locked", True)
                pc.toggle_target_lock()
                check("Reacquisition succeeds", player.is_target_locked())
                unreal.GameplayStatics.set_game_paused(world, True)
                check("Pause clears lock immediately", not player.is_target_locked())
                unreal.GameplayStatics.set_game_paused(world, False)
                pc.toggle_target_lock()
                stage = 5
            elif stage == 5 and t > 4.0:
                check("Lock works after resuming", player.is_target_locked())
                report["status"] = "passed" if all(c["passed"] for c in report["checks"]) else "failed"
                settings.set_editor_property("bThrottleCPUWhenNotForeground", saved_throttle)
                player.set_editor_property("can_be_damaged", saved_damage)
                save()
                unreal.unregister_slate_post_tick_callback(callback)
                unreal.log("Lock-on PIE verification " + report["status"] + ": " + output)
                return
            last_yaw, last_time = current_yaw, now
        except Exception:
            report["errors"].append(traceback.format_exc())
            report["status"] = "error"
            settings.set_editor_property("bThrottleCPUWhenNotForeground", saved_throttle)
            player.set_editor_property("can_be_damaged", saved_damage)
            save()
            unreal.unregister_slate_post_tick_callback(callback)

    callback = unreal.register_slate_post_tick_callback(tick)

except Exception:
    if "settings" in globals() and "saved_throttle" in globals():
        settings.set_editor_property("bThrottleCPUWhenNotForeground", saved_throttle)
    if "saved_damage" in globals():
        player.set_editor_property("can_be_damaged", saved_damage)
    raise
