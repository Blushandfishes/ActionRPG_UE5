"""Validate directional locomotion in the real PIE player; stop PIE afterwards.

Run: py "D:/ActionRPG_UE5/Scripts/LockOn/VerifyStrafePIE.py"
The callback waits for a living player and enemy, then runs a six-second scenario.
Only transient PIE actors are changed. No assets or editor settings are saved.
Report: Saved/Automation/Strafe/PIEVerification.json
"""
import json
import math
import os
import time
import traceback
import unreal


output = os.path.join(unreal.Paths.project_saved_dir(), "Automation", "Strafe", "PIEVerification.json")
report = {"status": "waiting", "checks": [], "samples": [], "phases": {}, "errors": []}
settings = None
saved_throttle = None
saved_damage = None
saved_walk_speed = None
player = None
pc = None
primary = None
anim = None
callback = None
started = time.monotonic()
phase_started = None
phase_index = -1
origin = None
base_yaw = None
phases = [("right", 90.0), ("left", -90.0), ("forward", 0.0), ("backward", 180.0),
          ("walk_right", 90.0), ("walk_left", -90.0), ("diagonal_right", 45.0), ("diagonal_left", -45.0)]
phase_duration = 1.05
move_begin = 0.15
move_end = 0.98


def save():
    os.makedirs(os.path.dirname(output), exist_ok=True)
    with open(output, "w", encoding="utf-8") as stream:
        json.dump(report, stream, ensure_ascii=False, indent=2)


def check(name, passed, detail=None):
    result = {"name": name, "passed": bool(passed)}
    if detail is not None:
        result["detail"] = detail
    report["checks"].append(result)


def angle_error(a, b):
    return abs((a - b + 180.0) % 360.0 - 180.0)


def local_vector(vector, yaw):
    radians = math.radians(yaw)
    c, s = math.cos(radians), math.sin(radians)
    return [vector.x * c + vector.y * s, -vector.x * s + vector.y * c, vector.z]


def restore():
    # Always attempt both restores, including when PIE was stopped during the run.
    if settings is not None and saved_throttle is not None:
        try:
            settings.set_editor_property("bThrottleCPUWhenNotForeground", saved_throttle)
        except Exception:
            report["errors"].append("Throttle restore: " + traceback.format_exc())
    if player is not None and saved_damage is not None:
        try:
            player.set_editor_property("can_be_damaged", saved_damage)
            if saved_walk_speed is not None:
                player.character_movement.set_editor_property("max_walk_speed", saved_walk_speed)
            player.character_movement.stop_movement_immediately()
        except Exception:
            report["errors"].append("Player restore: " + traceback.format_exc())


def finish(status=None):
    global callback
    restore()
    if callback is not None:
        unreal.unregister_slate_post_tick_callback(callback)
        callback = None
    report["status"] = status or ("passed" if all(c["passed"] for c in report["checks"]) else "failed")
    if report["errors"]:
        report["status"] = "error"
    report["elapsed_seconds"] = round(time.monotonic() - started, 3)
    save()
    unreal.log("Strafe PIE verification " + report["status"] + ": " + output)


def freeze(actor):
    controller = actor.get_controller()
    if controller:
        brain = controller.get_component_by_class(unreal.BrainComponent)
        if brain:
            brain.stop_logic("Strafe animation verification")
        controller.stop_movement()
    actor.character_movement.stop_movement_immediately()
    actor.character_movement.disable_movement()
    enemy_anim = actor.mesh.get_anim_instance()
    if enemy_anim:
        enemy_anim.montage_stop(0.0)


def summarize_phase(name, expected):
    samples = [s for s in report["samples"] if s["phase"] == name and 0.4 < s["phase_t"] < move_end
               and s["horizontal_speed"] > 40.0]
    check(name + ": enough moving animation samples", len(samples) >= 5, len(samples))
    if not samples:
        return
    direction_errors = [angle_error(s["direction"], s["local_velocity_angle"]) for s in samples]
    expected_errors = [angle_error(s["direction"], expected) for s in samples]
    actual_errors = [angle_error(s["local_velocity_angle"], expected) for s in samples]
    summary = {
        "sample_count": len(samples), "expected_direction": expected,
        "mean_direction_error_vs_velocity": sum(direction_errors) / len(samples),
        "mean_direction_error_vs_requested_axis": sum(expected_errors) / len(samples),
        "mean_velocity_error_vs_requested_axis": sum(actual_errors) / len(samples),
        "speed_min": min(s["speed"] for s in samples),
        "speed_max": max(s["speed"] for s in samples),
        "feet": {},
    }
    check(name + ": lock locomotion remains active", all(s["locked_locomotion"] for s in samples))
    check(name + ": target remains locked", all(s["locked_target"] for s in samples))
    check(name + ": input produces requested local movement", summary["mean_velocity_error_vs_requested_axis"] < 25.0,
          summary["mean_velocity_error_vs_requested_axis"])
    check(name + ": animation Direction follows local velocity", summary["mean_direction_error_vs_velocity"] < 20.0,
          summary["mean_direction_error_vs_velocity"])
    check(name + ": animation uses expected direction", summary["mean_direction_error_vs_requested_axis"] < 25.0,
          summary["mean_direction_error_vs_requested_axis"])
    check(name + ": animation Speed is nonzero", summary["speed_min"] > 1.0)
    # Per-foot covariance gives a compact view of the stride's horizontal axis.
    # Keep this as evidence rather than asserting an arbitrary artistic gait threshold.
    for foot in ("foot_l", "foot_r"):
        points = [s["feet_local"][foot] for s in samples]
        mx = sum(p[0] for p in points) / len(points)
        my = sum(p[1] for p in points) / len(points)
        vx = sum((p[0] - mx) ** 2 for p in points) / len(points)
        vy = sum((p[1] - my) ** 2 for p in points) / len(points)
        cov = sum((p[0] - mx) * (p[1] - my) for p in points) / len(points)
        summary["feet"][foot] = {
            "x_range_cm": max(p[0] for p in points) - min(p[0] for p in points),
            "y_range_cm": max(p[1] for p in points) - min(p[1] for p in points),
            "variance_x": vx, "variance_y": vy,
            "major_axis_degrees_from_forward": math.degrees(0.5 * math.atan2(2.0 * cov, vx - vy)),
        }
    foot_motion = sum(f["x_range_cm"] + f["y_range_cm"] for f in summary["feet"].values())
    check(name + ": evaluated feet actually animate", foot_motion > 5.0, foot_motion)
    if name in ("left", "right", "walk_left", "walk_right"):
        forward_range = sum(f["x_range_cm"] for f in summary["feet"].values())
        lateral_range = sum(f["y_range_cm"] for f in summary["feet"].values())
        check(name + ": stride moves sideways rather than forward", lateral_range > forward_range and lateral_range > 10.0,
              {"forward_range_cm": forward_range, "lateral_range_cm": lateral_range})
    report["phases"][name] = summary


def begin_phase(index):
    global phase_started, phase_index
    phase_index = index
    phase_started = time.monotonic()
    player.character_movement.stop_movement_immediately()
    player.character_movement.set_editor_property("max_walk_speed", 300.0 if phases[index][0].startswith('walk_') else saved_walk_speed)
    # Reset the small test lane between directions so each case has equal room.
    player.set_actor_location(origin, False, True)
    player.set_actor_rotation(unreal.Rotator(yaw=base_yaw), False)
    pc.set_control_rotation(unreal.Rotator(yaw=base_yaw, pitch=-10.0))


def prepare(world, enemies):
    global primary, anim, saved_damage, saved_walk_speed, origin, base_yaw, phase_started
    saved_damage = player.get_editor_property("can_be_damaged")
    saved_walk_speed = player.character_movement.get_editor_property("max_walk_speed")
    player.set_editor_property("can_be_damaged", False)
    for enemy in enemies:
        freeze(enemy)
        enemy.set_editor_property("can_be_target_locked", False)
    primary = enemies[0]
    primary.set_editor_property("can_be_target_locked", True)
    origin = player.get_actor_location()
    base_yaw = pc.get_control_rotation().yaw
    r = math.radians(base_yaw)
    primary.set_actor_location(origin + unreal.Vector(math.cos(r), math.sin(r), 0.0) * 600.0, False, True)
    player.set_actor_rotation(unreal.Rotator(yaw=base_yaw), False)
    anim = player.mesh.get_anim_instance()
    assert anim, "Player animation instance is not initialized"
    anim.montage_stop(0.0)
    for foot in ("foot_l", "foot_r"):
        assert player.mesh.does_socket_exist(foot), "Player skeleton has no " + foot
    # Fail here with a useful message if the animation Blueprint patch is absent.
    anim.get_editor_property("Direction")
    anim.get_editor_property("bLockedLocomotion")
    anim.get_editor_property("Speed")
    player.target_lock.clear_lock()
    pc.toggle_target_lock()
    check("Controller acquires the visible test enemy", player.get_locked_target() == primary)
    report["player_class"] = player.get_class().get_path_name()
    report["anim_class"] = anim.get_class().get_path_name()
    report["enemy_class"] = primary.get_class().get_path_name()
    report["status"] = "running"
    report["scenario_started_after_seconds"] = round(time.monotonic() - started, 3)
    begin_phase(0)
    save()


def tick(delta_seconds):
    global player, pc, phase_index, phase_started
    try:
        now = time.monotonic()
        world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
        assert world, "PIE ended before the verification completed"
        if phase_started is None:
            pc = unreal.GameplayStatics.get_player_controller(world, 0)
            player = pc.get_controlled_pawn() if pc else None
            if player is not None and isinstance(player, unreal.RPGCharacterBase) and player.get_health() > 0:
                enemies = [a for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.RPGCharacterBase)
                           if a != player and a.get_health() > 0]
                if enemies and pc.get_view_target() == player and not pc.get_editor_property("show_mouse_cursor"):
                    prepare(world, enemies)
                    return
            assert now - started < 25.0, "Timed out waiting for an initialized playable character and living enemy"
            return
        elapsed = now - phase_started
        if phase_index >= len(phases):
            if elapsed > 0.35:
                check("Unlock clears the target", not player.is_target_locked())
                check("Unlock returns animation to free locomotion", not anim.get_editor_property("bLockedLocomotion"))
                finish()
            return
        name, expected = phases[phase_index]
        if elapsed >= phase_duration:
            summarize_phase(name, expected)
            if phase_index + 1 < len(phases):
                begin_phase(phase_index + 1)
            else:
                player.character_movement.stop_movement_immediately()
                pc.toggle_target_lock()
                phase_index = len(phases)
                phase_started = now
            return
        yaw = player.get_actor_rotation().yaw
        velocity = player.get_velocity()
        local_velocity = local_vector(velocity, yaw)
        location = player.get_actor_location()
        feet = {foot: local_vector(player.mesh.get_socket_location(foot) - location, yaw)
                for foot in ("foot_l", "foot_r")}
        report["samples"].append({
            "t": round(now - started, 4), "phase": name, "phase_t": round(elapsed, 4),
            "direction": anim.get_editor_property("Direction"),
            "locked_locomotion": anim.get_editor_property("bLockedLocomotion"),
            "speed": anim.get_editor_property("Speed"),
            "horizontal_speed": math.hypot(velocity.x, velocity.y),
            "local_velocity": local_velocity,
            "local_velocity_angle": math.degrees(math.atan2(local_velocity[1], local_velocity[0])),
            "actor_yaw": yaw, "actor_location": [location.x, location.y, location.z],
            "locked_target": player.get_locked_target() == primary, "feet_local": feet,
        })
        if move_begin <= elapsed < move_end:
            r = math.radians(yaw + expected)
            player.add_movement_input(unreal.Vector(math.cos(r), math.sin(r), 0.0), 1.0, False)
    except Exception:
        report["errors"].append(traceback.format_exc())
        finish("error")


try:
    settings = unreal.get_default_object(unreal.load_class(None, "/Script/UnrealEd.EditorPerformanceSettings"))
    saved_throttle = settings.get_editor_property("bThrottleCPUWhenNotForeground")
    settings.set_editor_property("bThrottleCPUWhenNotForeground", False)
    save()
    callback = unreal.register_slate_post_tick_callback(tick)
except Exception:
    report["errors"].append(traceback.format_exc())
    finish("error")
