"""Read the current PIE session without changing gameplay or assets."""
import json
import os
import unreal

world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
report = {"world": world.get_path_name() if world else None}
if world:
    pc = unreal.GameplayStatics.get_player_controller(world, 0)
    report["controller"] = pc.get_path_name() if pc else None
    pawn = pc.get_controlled_pawn() if pc else None
    report["pawn"] = pawn.get_path_name() if pawn else None
    report["view_target"] = pc.get_view_target().get_path_name() if pc and pc.get_view_target() else None
    report["actors"] = []
    for actor in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.RPGCharacterBase):
        v = actor.get_actor_location()
        target = actor.get_locked_target()
        report["actors"].append({"path": actor.get_path_name(), "health": actor.get_health(),
            "location": [v.x, v.y, v.z], "yaw": actor.get_actor_rotation().yaw,
            "target": target.get_path_name() if target else None,
            "can_be_damaged": actor.get_editor_property("can_be_damaged"),
            "eligible": pawn.target_lock.is_target_eligible(actor) if isinstance(pawn, unreal.RPGCharacterBase) else False})
    if isinstance(pawn, unreal.RPGCharacterBase):
        report["player_state"] = {"locked": pawn.is_target_locked(),
            "assisting": pawn.melee_assist.is_assisting(), "attacking": pawn.melee_assist.is_attack_active(),
            "control_yaw": pc.get_control_rotation().yaw,
            "cursor": pc.get_editor_property("show_mouse_cursor"),
            "input_enabled": pc.get_editor_property("lock_on_input_enabled")}
path = os.path.join(unreal.Paths.project_saved_dir(), "Automation", "LockOn", "PIESnapshot.json")
os.makedirs(os.path.dirname(path), exist_ok=True)
with open(path, "w", encoding="utf-8") as handle:
    json.dump(report, handle, indent=2, ensure_ascii=False)
unreal.log("Lock-on PIE snapshot: " + path)
