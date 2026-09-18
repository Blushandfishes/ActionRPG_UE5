"""Run via the UE MCP console after PIE starts; wait for the actual player loadout."""
import json
import pathlib
import runpy
import time
import traceback
import unreal

_world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
assert _world, 'Start PIE through UE MCP before running this script'
_settings = unreal.get_default_object(unreal.load_class(None, '/Script/UnrealEd.EditorPerformanceSettings'))
_previous_throttle = _settings.get_editor_property('bThrottleCPUWhenNotForeground')
_settings.set_editor_property('bThrottleCPUWhenNotForeground', False)
_started = time.monotonic()
_script = pathlib.Path(__file__).with_name('VerifyPIE.py')
_output = pathlib.Path(unreal.Paths.project_saved_dir()) / 'Automation/CombatInput/PIEVerification.json'
_output.parent.mkdir(parents=True, exist_ok=True)
_output.write_text(json.dumps({'status': 'waiting_for_player', 'checks': [], 'errors': []}), encoding='utf-8')


def _wait_for_player(delta):
    try:
        world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
        pc = unreal.GameplayStatics.get_player_controller(world, 0) if world else None
        player = pc.get_controlled_pawn() if pc else None
        ready = player and isinstance(player, unreal.RPGCharacterBase) and player.get_health() > 0
        if ready:
            weapons = list(player.get_editor_property('EquippedWeapons'))
            ready = len(weapons) >= 2 and all(weapons) and player.mesh.get_anim_instance() and player.dodge.config
        if ready:
            unreal.unregister_slate_post_tick_callback(_callback)
            runpy.run_path(str(_script), init_globals={'_combat_previous_throttle': _previous_throttle})
        elif not world or time.monotonic() - _started > 35:
            raise RuntimeError('Combat input validation requires a fresh PIE session with a live player and at least two equipped weapons')
    except Exception:
        unreal.unregister_slate_post_tick_callback(_callback)
        _settings.set_editor_property('bThrottleCPUWhenNotForeground', _previous_throttle)
        message = traceback.format_exc()
        _output.write_text(json.dumps({'status': 'error', 'checks': [], 'errors': [message]}, indent=2), encoding='utf-8')
        unreal.log_error(message)


_callback = unreal.register_slate_post_tick_callback(_wait_for_player)
