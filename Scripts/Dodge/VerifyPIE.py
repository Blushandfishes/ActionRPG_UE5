"""PIE-only integration scenario. Start PIE through UE MCP, then run this file.
Uses the real player BP, GAS damage effects and CharacterMovement. Stop PIE to discard test actors.
"""
import unreal, json, pathlib, time, traceback, math
world=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
assert world,'Start PIE first'
pc=unreal.GameplayStatics.get_player_controller(world,0);player=pc.get_controlled_pawn();dodge=player.dodge
assert player.get_health()>0 and dodge.config,'Player must be alive and configured'
output=pathlib.Path(unreal.Paths.project_saved_dir())/'Automation'/'Dodge'/'PIEVerification.json'
report={'checks':[],'samples':[],'errors':[],'status':'running','player_class':player.get_class().get_path_name()}
def save():output.write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
def check(name,value,detail=None):report['checks'].append({'name':name,'passed':bool(value),'detail':detail});save()
def loc(v):return [round(v.x,3),round(v.y,3),round(v.z,3)]
def game_time():return unreal.GameplayStatics.get_time_seconds(world)
settings=unreal.get_default_object(unreal.load_class(None,'/Script/UnrealEd.EditorPerformanceSettings'))
saved_throttle=globals().get('_dodge_previous_throttle',settings.get_editor_property('bThrottleCPUWhenNotForeground'));settings.set_editor_property('bThrottleCPUWhenNotForeground',False)

def freeze(a):
 c=a.get_controller()
 if c:
  b=c.get_component_by_class(unreal.BrainComponent)
  if b:b.stop_logic('Dodge PIE verification')
  c.stop_movement()
 a.character_movement.stop_movement_immediately();a.character_movement.disable_movement()
 if a.mesh.get_anim_instance():a.mesh.get_anim_instance().montage_stop(0.)

others=[a for a in unreal.GameplayStatics.get_all_actors_of_class(world,unreal.RPGCharacterBase) if a!=player and a.get_health()>0]
assert others,'Wait for enemy spawn'
for a in others:freeze(a)
enemy=others[0]
# Temporary flat collision pad above the level eliminates unrelated dungeon edges from measurements.
origin=player.get_actor_location();base=unreal.Vector(origin.x,origin.y,origin.z+1800.)
spawn=unreal.get_default_object(unreal.GameplayStatics.static_class())
def actor(cls,position,scale=unreal.Vector(1,1,1)):
 transform=unreal.Transform(location=position,scale=scale)
 a=spawn.call_method('BeginDeferredActorSpawnFromClass',args=(world,cls,transform,unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN))
 return spawn.call_method('FinishSpawningActor',args=(a,transform))
def cube(position,scale):
 a=actor(unreal.StaticMeshActor.static_class(),position,scale)
 a.static_mesh_component.set_mobility(unreal.ComponentMobility.MOVABLE)
 a.static_mesh_component.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Cube'))
 a.static_mesh_component.set_collision_profile_name('BlockAll')
 return a
pad=cube(base-unreal.Vector(0,0,100),unreal.Vector(50,50,1))
start=base+unreal.Vector(0,0,player.capsule_component.get_scaled_capsule_half_height()-48.)
wall=cube(start+unreal.Vector(180,0,100),unreal.Vector(0.4,20,8))
wall.set_actor_enable_collision(False);wall.set_actor_hidden_in_game(True)
player.target_lock.clear_lock();player.character_movement.stop_movement_immediately();player.set_actor_location(start,False,True)
player.set_actor_rotation(unreal.Rotator(0,0,0),True);pc.set_control_rotation(unreal.Rotator(0,0,0))
player.character_movement.set_movement_mode(unreal.MovementMode.MOVE_WALKING)
enemy.set_actor_location(start+unreal.Vector(800,0,0),False,True)
enemy_asc=enemy.get_component_by_class(unreal.RPGAbilitySystemComponent)
damage_class=unreal.load_class(None,'/Game/Abilities/Enemies/Goblin/GE_GoblinMelee.GE_GoblinMelee_C')
assert damage_class,'Runtime damage class failed to load'
effect=enemy_asc.make_outgoing_spec(damage_class,1.0,enemy_asc.make_effect_context())
container=unreal.RPGGameplayEffectContainerSpec();container.set_editor_property('target_gameplay_effect_specs',[effect])
container=unreal.RPGBlueprintLibrary.add_targets_to_effect_container_spec(container,[],[player])
assert unreal.RPGBlueprintLibrary.does_effect_container_spec_have_effects(container),'Invalid damage spec'
def hit():unreal.RPGBlueprintLibrary.apply_external_effect_container_spec(container)
check('Config persisted after editor restart',dodge.config.get_path_name()=='/Game/Abilities/Player/Dodge/DA_DodgeConfig.DA_DodgeConfig')
check('Gold ghost material and sound assigned',bool(dodge.feedback.ghost_material) and bool(dodge.feedback.perfect_sound))
check('Real animation root motion enabled',str(player.mesh.get_anim_instance().get_editor_property('root_motion_mode')).find('MONTAGES_ONLY')>=0)
stage=0;stage_time=game_time();roll_start=None;health_before=None;perfect_before=dodge.perfect_dodge_count;sampled_hit=False;wall_start=None;buffer_count=0
began=time.monotonic();save()

def tick(delta):
 global stage,stage_time,roll_start,health_before,perfect_before,sampled_hit,wall_start,callback,buffer_count
 try:
  t=game_time();elapsed=dodge.get_dodge_elapsed()
  if time.monotonic()-began>40:raise RuntimeError('PIE scenario timed out')
  report['samples'].append({'t':round(t,4),'stage':stage,'dodge':dodge.is_dodging(),'elapsed':round(elapsed,4),'invulnerable':dodge.is_invulnerable(),'perfect':dodge.is_perfect_window(),'location':loc(player.get_actor_location()),'health':player.get_health()})
  if stage==0 and t-stage_time>0.25:
   roll_start=player.get_actor_location();health_before=player.get_health();perfect_before=dodge.perfect_dodge_count
   player.call_method('DoRoll');check('Existing DoRoll input path starts native dodge',dodge.is_dodging())
   stage=1;stage_time=t
  elif stage==1:
   if dodge.is_perfect_window() and not sampled_hit:
    hit();sampled_hit=True
    check('A real hostile damage GE is stopped in perfect window',player.get_health()==health_before)
    check('A real would-hit grants exactly one perfect reward',dodge.perfect_dodge_count==perfect_before+1)
    hit();check('Multiple hits in same dodge grant one reward',dodge.perfect_dodge_count==perfect_before+1)
    check('Counter ready after perfect dodge',dodge.is_counter_ready())
    ghosts=player.get_components_by_class(unreal.PoseableMeshComponent)
    check('Perfect feedback creates a visible pose ghost',any(g.is_visible() for g in ghosts))
    # Capture the actual runtime scene and feedback. The normal scenario is never slowed.
    unreal.SystemLibrary.execute_console_command(world,'HighResShot 1',pc)
   if t-stage_time>0.65:
    end=player.get_actor_location();distance=math.hypot(end.x-roll_start.x,end.y-roll_start.y)
    check('Unobstructed real character travels 300 cm',abs(distance-300.)<8.,distance)
    check('Total duration completes and invulnerability clears',not dodge.is_dodging() and not dodge.is_invulnerable())
    check('Perfect window was sampled at runtime',sampled_hit)
    health_before=player.get_health();hit();check('Damage resumes after dodge',player.get_health()<health_before)
    dodge.cancel_dodge();player.mesh.get_anim_instance().montage_stop(0.)
    player.set_actor_location(start,False,True);player.set_actor_rotation(unreal.Rotator(0,0,0),True)
    wall.set_actor_enable_collision(True);wall.set_actor_hidden_in_game(False);stage=2;stage_time=t
  elif stage==2 and t-stage_time>0.2:
   wall_start=player.get_actor_location();player.request_dodge();stage=3;stage_time=t
  elif stage==3 and t-stage_time>0.65:
   distance=math.hypot(player.get_actor_location().x-wall_start.x,player.get_actor_location().y-wall_start.y)
   check('Wall sweep stops dodge without tunnelling',0.<distance<160.,distance)
   check('Blocked dodge still cleans up',not dodge.is_dodging() and not dodge.is_invulnerable())
   wall.set_actor_enable_collision(False);wall.set_actor_hidden_in_game(True)
   player.set_actor_location(start,False,True);player.mesh.get_anim_instance().montage_stop(0.)
   enemy.set_actor_location(start+unreal.Vector(600,0,0),False,True)
   for a in others:a.set_editor_property('can_be_target_locked',a==enemy)
   pc.toggle_target_lock();stage=4;stage_time=t
  elif stage==4 and t-stage_time>0.2:
   check('Lock acquired before retreat test',player.get_locked_target()==enemy)
   roll_start=player.get_actor_location();player.request_dodge()
   check('Idle locked dodge freezes direction away from target',dodge.dodge_direction.x<-.9,loc(dodge.dodge_direction))
   stage=5;stage_time=t
  elif stage==5 and t-stage_time>0.65:
   check('Dodge retains target lock',player.get_locked_target()==enemy)
   check('Locked retreat moved away from target',player.get_actor_location().x<roll_start.x-250.)
   player.request_dodge();check('Can dodge again after recovery',dodge.is_dodging())
   dodge.cancel_dodge();check('Forced cancellation clears all protection',not dodge.is_dodging() and not dodge.is_invulnerable() and not dodge.is_counter_ready())
   check('No collision disabling on the character',str(player.capsule_component.get_collision_enabled()).find('NO_COLLISION')<0)
   player.request_dodge();stage=6;stage_time=t;buffer_count=0
  elif stage==6:
   if buffer_count==0 and elapsed>=0.10:
    check('Early dodge recovery blocks melee',not dodge.can_start_melee())
    player.call_method('DoMeleeAttack');check('Early melee input cannot interrupt dodge',dodge.is_dodging());buffer_count=1
   if buffer_count==1 and elapsed>=0.35:
    player.request_dodge();buffer_count=2
   if buffer_count==2 and t-stage_time>=0.49:
    check('Buffered dodge starts at the 0.45 second cancel window',dodge.is_dodging() and dodge.get_dodge_elapsed()<0.15,dodge.get_dodge_elapsed());buffer_count=3
   if t-stage_time>1.15:
    check('One buffered press produces only one extra dodge',not dodge.is_dodging())
    player.request_dodge();stage=7;stage_time=t
  elif stage==7 and elapsed>=0.40:
   check('Melee opens after 0.38 seconds',dodge.can_start_melee())
   result=player.call_method('DoMeleeAttack')
   check('A real melee ability cancels late dodge recovery',bool(result) and not dodge.is_dodging())
   player.mesh.get_anim_instance().montage_stop(0.)
   stage=8;stage_time=t
  elif stage==8 and t-stage_time>0.3:
   player.request_dodge();check('Dodge active before pause test',dodge.is_dodging())
   unreal.GameplayStatics.set_game_paused(world,True)
   check('Pausing clears dodge and counter',not dodge.is_dodging() and not dodge.is_invulnerable() and not dodge.is_counter_ready())
   unreal.GameplayStatics.set_game_paused(world,False)
   player.request_dodge();pc.un_possess()
   check('Possession loss clears dodge and controller ownership',not dodge.is_dodging() and player.get_controller() is None)
   check('Unpossessed pawn rejects dodge input',not player.request_dodge())
   pc.possess(player);pc.set_view_target_with_blend(player,0.)
   report['status']='passed' if all(c['passed'] for c in report['checks']) else 'failed'
   settings.set_editor_property('bThrottleCPUWhenNotForeground',saved_throttle)
   unreal.unregister_slate_post_tick_callback(callback);save();unreal.log('DODGE_PIE_VERIFICATION_DONE')
 except Exception:
  report['errors'].append(traceback.format_exc());report['status']='error';save()
  settings.set_editor_property('bThrottleCPUWhenNotForeground',saved_throttle)
  unreal.unregister_slate_post_tick_callback(callback);unreal.log_error(report['errors'][-1])
callback=unreal.register_slate_post_tick_callback(tick)

