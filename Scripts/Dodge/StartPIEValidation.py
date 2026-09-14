"""Run through the UE MCP console immediately after starting PIE.
Waits for the project's delayed player/enemy spawn, then runs VerifyPIE.py.
"""
import unreal, pathlib, time, runpy
_world=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
assert _world,'Start PIE through UE MCP before running this script'
_settings=unreal.get_default_object(unreal.load_class(None,'/Script/UnrealEd.EditorPerformanceSettings'))
_previous_throttle=_settings.get_editor_property('bThrottleCPUWhenNotForeground')
_settings.set_editor_property('bThrottleCPUWhenNotForeground',False)
_started=time.monotonic()
_script=pathlib.Path(__file__).with_name('VerifyPIE.py')
def _wait_for_spawn(delta):
 try:
  world=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
  pc=unreal.GameplayStatics.get_player_controller(world,0) if world else None
  player=pc.get_controlled_pawn() if pc else None
  ready=player and isinstance(player,unreal.RPGCharacterBase) and player.get_health()>0
  enemies=[a for a in unreal.GameplayStatics.get_all_actors_of_class(world,unreal.RPGCharacterBase) if a!=player and a.get_health()>0] if ready else []
  if ready and enemies:
   unreal.unregister_slate_post_tick_callback(_callback)
   runpy.run_path(str(_script),init_globals={'_dodge_previous_throttle':_previous_throttle})
  elif not world or time.monotonic()-_started>35:
   unreal.unregister_slate_post_tick_callback(_callback)
   _settings.set_editor_property('bThrottleCPUWhenNotForeground',_previous_throttle)
   unreal.log_error('Dodge verification requires a fresh running PIE session with a live player and enemies.')
 except Exception:
  _settings.set_editor_property('bThrottleCPUWhenNotForeground',_previous_throttle)
  raise
_callback=unreal.register_slate_post_tick_callback(_wait_for_spawn)
