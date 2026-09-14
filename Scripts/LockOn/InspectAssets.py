"""Read-only lock-on asset inspection for UE 5.8's editor Python interpreter.

Run in the Unreal console:
    py "D:/ActionRPG_UE5/Scripts/LockOn/InspectAssets.py"

Only the JSON report is written. No asset is changed, compiled, or saved.
Reflected field names below are verified against this project's and UE 5.8's
headers. Unavailable Python bindings are reported rather than guessed.
"""

import datetime
import json
import os

import unreal


COMPONENT_PROPERTIES = (
    "target_lock", "lock_on_camera", "combat_facing", "melee_assist"
)
CHARACTER_ASSETS = (
    "/Game/Blueprints/BP_PlayerCharacter",
    "/Game/Blueprints/BP_EnemyCharacter",
)
CHARACTER_DIRECTORIES = ("/Game/Blueprints/NPC", "/Game/Blueprints/Boss")
MONTAGE_ASSETS = tuple(
    "/Game/Characters/Animations/AM_Attack_" + weapon
    for weapon in ("Axe", "Hammer", "Sword")
)


def object_description(value):
    if value is None:
        return None
    return {"path": value.get_path_name(), "class": value.get_class().get_path_name()}


def read_property(obj, name, errors, context):
    try:
        return obj.get_editor_property(name)
    except Exception as exc:
        errors.append({"context": context, "property": name, "error": str(exc)})
        return None


def json_value(value):
    if value is None or isinstance(value, (str, int, float, bool)):
        return value
    if isinstance(value, unreal.Object):
        return object_description(value)
    return str(value)


def inspect_character(path):
    result = {"asset": path, "errors": []}
    errors = result["errors"]
    try:
        asset = unreal.load_asset(path)
        if not isinstance(asset, unreal.Blueprint):
            result["skipped"] = "Not a Blueprint asset"
            return result
        generated_class = unreal.EditorAssetLibrary.load_blueprint_class(path)
        if generated_class is None:
            raise RuntimeError("Blueprint generated class could not be loaded")
        cdo = unreal.get_default_object(generated_class)
        if not isinstance(cdo, unreal.RPGCharacterBase):
            result["skipped"] = "Not an RPGCharacterBase-derived character"
            result["cdo"] = object_description(cdo)
            return result
        result["cdo"] = object_description(cdo)
        result["can_be_damaged"] = json_value(read_property(cdo, "can_be_damaged", errors, path))
        result["can_be_target_locked"] = json_value(read_property(cdo, "can_be_target_locked", errors, path))
        result["components"] = {}
        for name in COMPONENT_PROPERTIES:
            component = read_property(cdo, name, errors, path)
            result["components"][name] = {
                "present": component is not None,
                "object": object_description(component),
            }
        result["all_four_components_present"] = all(
            item["present"] for item in result["components"].values()
        )
        # A class default is an asset configuration, not a live GAS health value.
        result["note"] = "CDO configuration only; alive/hostile/visibility require a runtime actor."
    except Exception as exc:
        errors.append({"context": path, "error": str(exc)})
    return result


def inspect_sequence(sequence, errors, context):
    result = object_description(sequence)
    if result is None:
        return None
    result["rate_scale"] = json_value(read_property(sequence, "rate_scale", errors, context))
    if isinstance(sequence, unreal.AnimSequence):
        for name in ("enable_root_motion", "root_motion_root_lock", "force_root_lock",
                     "use_normalized_root_motion_scale"):
            result[name] = json_value(read_property(sequence, name, errors, context))
    else:
        result["root_motion_configuration_status"] = (
            "Referenced asset is not AnimSequence; no guessed root-motion flag."
        )
    return result


def inspect_montage(path):
    result = {"asset": path, "errors": []}
    errors = result["errors"]
    try:
        montage = unreal.load_asset(path)
        if not isinstance(montage, unreal.AnimMontage):
            raise RuntimeError("Asset is missing or is not an AnimMontage")
        result["object"] = object_description(montage)
        result["sections"] = [
            {"index": index, "name": str(montage.get_section_name(index))}
            for index in range(montage.get_num_sections())
        ]
        result["montage_settings"] = {
            name: json_value(read_property(montage, name, errors, path))
            for name in ("rate_scale", "blend_out_trigger_time", "enable_auto_blend_out")
        }
        result["root_motion_note"] = (
            "UE 5.8 AnimMontage::HasRootMotion checks its slot animation tracks. "
            "The legacy montage translation/rotation switches are deprecated; "
            "the referenced AnimSequence enable_root_motion settings below are authoritative configuration. "
            "This report does not evaluate runtime AnimInstance RootMotionMode or extracted displacement."
        )
        result["slots"] = []
        slots = read_property(montage, "slot_anim_tracks", errors, path)
        if slots is not None:
            for slot_index, slot in enumerate(slots):
                context = path + ":slot[" + str(slot_index) + "]"
                slot_result = {
                    "slot_name": json_value(read_property(slot, "slot_name", errors, context)),
                    "segments": [],
                }
                result["slots"].append(slot_result)
                track = read_property(slot, "anim_track", errors, context)
                segments = read_property(track, "anim_segments", errors, context) if track is not None else None
                if segments is None:
                    continue
                for segment_index, segment in enumerate(segments):
                    segment_context = context + ":segment[" + str(segment_index) + "]"
                    segment_result = {
                        name: json_value(read_property(segment, name, errors, segment_context))
                        for name in ("start_pos", "anim_start_time", "anim_end_time", "anim_play_rate", "looping_count")
                    }
                    reference = read_property(segment, "anim_reference", errors, segment_context)
                    segment_result["animation"] = inspect_sequence(reference, errors, segment_context)
                    slot_result["segments"].append(segment_result)
    except Exception as exc:
        errors.append({"context": path, "error": str(exc)})
    return result


def inspect_melee_ability(path):
    result = {"asset": path, "errors": []}
    errors = result["errors"]
    try:
        generated_class = unreal.EditorAssetLibrary.load_blueprint_class(path)
        if generated_class is None:
            raise RuntimeError("Ability Blueprint generated class could not be loaded")
        cdo = unreal.get_default_object(generated_class)
        if not isinstance(cdo, unreal.GameplayAbility):
            result["skipped"] = "Not a GameplayAbility-derived Blueprint"
            return result
        result["cdo"] = object_description(cdo)
        # UE 5.8 GameplayAbility.cpp: GetAssetTags() returns AbilityTags.
        # GetAssetTags itself is not a UFUNCTION, so use that reflected backing
        # property, including defaults inherited by migrated ability Blueprints.
        result["tag_source"] = "AbilityTags backing property returned by UE 5.8 GetAssetTags()"
        container = read_property(cdo, "ability_tags", errors, path)
        result["ability_tags_raw"] = json_value(container)
        if container is not None:
            tags = unreal.GameplayTagLibrary.break_gameplay_tag_container(container)
            names = sorted(str(unreal.GameplayTagLibrary.get_tag_name(tag)) for tag in tags)
            result["explicit_asset_tags"] = names
            result["has_ability_melee_exact"] = "Ability.Melee" in names
            result["has_ability_melee_including_children"] = any(
                name == "Ability.Melee" or name.startswith("Ability.Melee.") for name in names
            )
    except Exception as exc:
        errors.append({"context": path, "error": str(exc)})
    return result


def run():
    report = {
        "generated_at_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "engine_version": unreal.SystemLibrary.get_engine_version(),
        "inspection_mode": "read-only assets; JSON output only",
        "errors": [],
        "characters": [],
        "montages": [],
        "melee_abilities": [],
    }
    paths = set(CHARACTER_ASSETS)
    for directory in CHARACTER_DIRECTORIES:
        try:
            paths.update(unreal.EditorAssetLibrary.list_assets(directory, recursive=True, include_folder=False))
        except Exception as exc:
            report["errors"].append({"context": directory, "error": str(exc)})
    report["characters"] = [inspect_character(path) for path in sorted(paths)]
    report["montages"] = [inspect_montage(path) for path in MONTAGE_ASSETS]
    try:
        ability_paths = unreal.EditorAssetLibrary.list_assets("/Game/Abilities", recursive=True, include_folder=False)
        report["melee_abilities"] = [
            inspect_melee_ability(path) for path in sorted(ability_paths)
            if path.rsplit("/", 1)[-1].startswith("GA_") and "Melee" in path.rsplit("/", 1)[-1]
        ]
    except Exception as exc:
        report["errors"].append({"context": "/Game/Abilities", "error": str(exc)})
    report["error_count"] = len(report["errors"]) + sum(
        len(item["errors"]) for group in ("characters", "montages", "melee_abilities") for item in report[group]
    )
    output_path = os.path.abspath(os.path.join(
        unreal.Paths.project_saved_dir(), "Automation", "LockOn", "AssetInspection.json"
    ))
    os.makedirs(os.path.dirname(output_path), exist_ok=True)
    with open(output_path, "w", encoding="utf-8") as stream:
        json.dump(report, stream, ensure_ascii=False, indent=2)
        stream.write("\n")
    unreal.log("Lock-on asset inspection written to " + output_path)
    unreal.log("Inspection recorded " + str(report["error_count"]) + " unavailable fields/errors; see JSON.")


run()
