"""Verify manual combo retargeting on real Blueprint/GAS/animation paths in fresh PIE.

Execute through UE MCP after the player has spawned. This creates only temporary
PIE actors and writes Saved/Automation/CombatInput/RetargetPIEVerification.json.
Stop PIE afterward to discard the frozen enemies and temporary collision floor.
"""
import json
import pathlib
import time
import traceback
import unreal


def _run_retarget_verification():
    subsystem = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    world = subsystem.get_game_world()
    assert world, 'Start fresh PIE first'
    pc = unreal.GameplayStatics.get_player_controller(world, 0)
    player = pc.get_controlled_pawn() if pc else None
    assert isinstance(player, unreal.RPGCharacterBase) and player.get_health() > 0, 'Wait for player spawn'
    anim = player.mesh.get_anim_instance()
    assert anim, 'Player animation instance is not ready'
    combat, assist, lock = player.combat_input, player.melee_assist, player.target_lock
    settings = unreal.get_default_object(unreal.load_class(None, '/Script/UnrealEd.EditorPerformanceSettings'))
    saved_throttle = _retarget_previous_throttle
    saved_fps = unreal.SystemLibrary.get_console_variable_float_value('t.MaxFPS')
    saved_damage = player.get_editor_property('can_be_damaged')
    output = pathlib.Path(unreal.Paths.project_saved_dir()) / 'Automation/CombatInput/RetargetPIEVerification.json'
    output.parent.mkdir(parents=True, exist_ok=True)
    report = {'status': 'running', 'checks': [], 'samples': [], 'errors': [],
              'player_class': player.get_class().get_path_name(),
              'fixture': 'Real Blueprint player, hostile Blueprint actors, GAS melee and live montage notifies. '
                         'Enemies stand beyond weapon reach; native tests cover death and invalid target cases.'}
    began = time.monotonic()
    state = {'stage': 'enemy', 'stage_time': 0., 'callback': None, 'frozen': set(), 'finished': False}

    def save():
        output.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')

    def check(name, passed, detail=None):
        report['checks'].append({'name': name, 'passed': bool(passed), 'detail': detail})
        save()

    def now():
        return unreal.GameplayStatics.get_time_seconds(world)

    def enter(stage):
        state['stage'], state['stage_time'] = stage, now()

    def actor_name(actor):
        return actor.get_name() if actor else None

    def finish(status):
        if state['finished']:
            return
        state['finished'] = True
        if state['callback'] is not None:
            unreal.unregister_slate_post_tick_callback(state['callback'])
        try:
            if subsystem.get_game_world() == world and unreal.SystemLibrary.is_valid(player):
                combat.clear_requests()
                lock.clear_lock()
                anim.montage_stop(0.)
                player.set_editor_property('can_be_damaged', saved_damage)
        except Exception:
            report['errors'].append('PIE cleanup: ' + traceback.format_exc())
            status = 'error'
        finally:
            try:
                settings.set_editor_property('bThrottleCPUWhenNotForeground', saved_throttle)
            except Exception:
                report['errors'].append('Throttle restoration: ' + traceback.format_exc())
                status = 'error'
            try:
                console_world = subsystem.get_game_world() or subsystem.get_editor_world()
                if console_world:
                    unreal.SystemLibrary.execute_console_command(console_world, 't.MaxFPS ' + str(saved_fps))
            except Exception:
                report['errors'].append('Frame-rate restoration: ' + traceback.format_exc())
                status = 'error'
        report['status'] = status
        report['duration_seconds'] = round(time.monotonic() - began, 3)
        save()
        unreal.log('COMBAT_RETARGET_PIE_VERIFICATION_DONE: ' + status)

    def freeze_enemies():
        enemies = []
        for enemy in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.RPGCharacterBase):
            if enemy == player or enemy.get_health() <= 0:
                continue
            enemies.append(enemy)
            path = enemy.get_path_name()
            if path in state['frozen']:
                continue
            state['frozen'].add(path)
            controller = enemy.get_controller()
            if controller:
                brain = controller.get_component_by_class(unreal.BrainComponent)
                if brain:
                    brain.stop_logic('Combat retarget PIE verification')
                controller.stop_movement()
            enemy.character_movement.stop_movement_immediately()
            enemy.character_movement.disable_movement()
            enemy_anim = enemy.mesh.get_anim_instance()
            if enemy_anim:
                enemy_anim.montage_stop(0.)
            enemy.set_editor_property('can_be_target_locked', False)
            enemy.set_actor_location(state['start'] + unreal.Vector(6000. + 150. * len(state['frozen']), 0., 0.), False, True)
        return enemies

    def spawn(actor_class, transform):
        gameplay = unreal.get_default_object(unreal.GameplayStatics.static_class())
        actor = gameplay.call_method('BeginDeferredActorSpawnFromClass', args=(world, actor_class, transform,
                                    unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN))
        return gameplay.call_method('FinishSpawningActor', args=(actor, transform))

    def tick(delta):
        try:
            if subsystem.get_game_world() != world:
                raise RuntimeError('PIE was stopped before verification completed')
            if time.monotonic() - began > 25 or now() - state['stage_time'] > 7:
                raise RuntimeError('No expected transition in stage ' + state['stage'])
            enemies = freeze_enemies()
            current = anim.get_current_active_montage()
            section = str(anim.montage_get_current_section(current)) if current else None
            position = anim.montage_get_position(current) if current else None
            stage, elapsed = state['stage'], now() - state['stage_time']
            report['samples'].append({'t': round(now(), 4), 'stage': stage, 'section': section,
                                      'position': position, 'lock': actor_name(player.get_locked_target()),
                                      'attack_target': actor_name(assist.get_attack_target()),
                                      'assisting': assist.is_assisting(),
                                      'combo_open': bool(player.get_editor_property('bEnableComboPeriod'))})
            if stage == 'enemy' and enemies:
                state['primary'] = enemies[0]
                state['secondary'] = spawn(enemies[0].get_class(), unreal.Transform(location=state['start'] + unreal.Vector(550., 220., 0.)))
                freeze_enemies()
                for actor, offset in ((state['primary'], unreal.Vector(450., 0., 0.)),
                                      (state['secondary'], unreal.Vector(550., 220., 0.))):
                    actor.set_editor_property('can_be_target_locked', True)
                    actor.set_actor_location(state['start'] + offset, False, True)
                report['enemy_class'] = enemies[0].get_class().get_path_name()
                enter('settle')
            elif stage == 'settle' and elapsed >= .4:
                pc.toggle_target_lock()
                check('Real controller acquires the primary hostile', player.get_locked_target() == state['primary'])
                assert player.get_locked_target() == state['primary'], 'Fixture failed to acquire the primary hostile'
                enter('locked')
            elif stage == 'locked' and elapsed >= lock.switch_cooldown + .05:
                result = player.call_method('DoMeleeAttack')
                state['montage'] = anim.get_current_active_montage()
                check('Real GAS melee begins against the primary target', bool(result) and state['montage'] is not None
                      and assist.is_attack_active() and assist.get_attack_target() == state['primary'])
                assert state['montage'], 'No attack montage started'
                report['montage'] = state['montage'].get_path_name()
                enter('switch')
            elif stage == 'switch' and elapsed >= .06:
                pc.switch_lock_target_right()
                check('Manual right-switch changes the camera lock during melee', player.get_locked_target() == state['secondary'])
                check('Current swing retains its original target and montage', assist.get_attack_target() == state['primary']
                      and current == state['montage'])
                enter('combo')
            elif (stage == 'combo' and player.get_editor_property('bEnableComboPeriod')
                  and player.get_editor_property('JumpSectionNotify')):
                before = combat.accepted_melee_count
                result = player.call_method('DoMeleeAttack')
                check('Actual combo notify accepts exactly one continuation', bool(result) and combat.accepted_melee_count == before + 1
                      and not player.get_editor_property('bEnableComboPeriod') and not combat.has_buffered_melee())
                check('Registering the continuation does not redirect the current swing', assist.get_attack_target() == state['primary'])
                state['accepted'], state['section'], state['position'] = combat.accepted_melee_count, section, position
                enter('next_section')
            elif stage == 'next_section':
                assert current == state['montage'], 'Original montage ended before a subsequent combo section'
                entered = section != state['section'] or position < state['position'] - .05
                state['position'] = position
                if entered:
                    check('Next actual combo section adopts the manually selected target',
                          assist.get_attack_target() == state['secondary'] and assist.is_assisting(),
                          {'previous_section': state['section'], 'next_section': section})
                    check('Retarget continues the original GAS montage without extra input acceptance',
                          current == state['montage'] and combat.accepted_melee_count == state['accepted']
                          and not combat.has_buffered_melee())
                    enter('retained')
            elif stage == 'retained' and elapsed >= .08:
                check('Following swing retains the chosen target without another command',
                      assist.get_attack_target() == state['secondary'] and combat.accepted_melee_count == state['accepted'])
                finish('passed' if all(item['passed'] for item in report['checks']) else 'failed')
        except Exception:
            report['errors'].append(traceback.format_exc())
            unreal.log_error(report['errors'][-1])
            finish('error')

    try:
        settings.set_editor_property('bThrottleCPUWhenNotForeground', False)
        unreal.SystemLibrary.execute_console_command(world, 't.MaxFPS 60', pc)
        player.set_editor_property('can_be_damaged', False)
        base = player.get_actor_location() + unreal.Vector(0., 0., 1800.)
        state['start'] = base + unreal.Vector(0., 0., player.capsule_component.get_scaled_capsule_half_height() - 48.)
        pad = spawn(unreal.StaticMeshActor.static_class(), unreal.Transform(location=base - unreal.Vector(0., 0., 100.),
                                                                          scale=unreal.Vector(100., 100., 1.)))
        pad.static_mesh_component.set_mobility(unreal.ComponentMobility.MOVABLE)
        pad.static_mesh_component.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Cube'))
        pad.static_mesh_component.set_collision_profile_name('BlockAll')
        lock.clear_lock()
        combat.clear_requests()
        player.dodge.cancel_dodge()
        anim.montage_stop(0.)
        player.character_movement.stop_movement_immediately()
        player.set_actor_location(state['start'], False, True)
        player.set_actor_rotation(unreal.Rotator(0., 0., 0.), True)
        pc.set_control_rotation(unreal.Rotator(0., 0., 0.))
        pc.set_view_target_with_blend(player, 0.)
        player.character_movement.set_movement_mode(unreal.MovementMode.MOVE_WALKING)
        enter('enemy')
        save()
        state['callback'] = unreal.register_slate_post_tick_callback(tick)
    except Exception:
        report['errors'].append(traceback.format_exc())
        finish('error')
        raise


_retarget_settings = unreal.get_default_object(unreal.load_class(None, '/Script/UnrealEd.EditorPerformanceSettings'))
_retarget_previous_throttle = _retarget_settings.get_editor_property('bThrottleCPUWhenNotForeground')
_retarget_settings.set_editor_property('bThrottleCPUWhenNotForeground', False)
_retarget_started = time.monotonic()


def _retarget_wait_for_player(delta):
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
    pc = unreal.GameplayStatics.get_player_controller(world, 0) if world else None
    player = pc.get_controlled_pawn() if pc else None
    if isinstance(player, unreal.RPGCharacterBase) and player.get_health() > 0 and player.mesh.get_anim_instance():
        unreal.unregister_slate_post_tick_callback(_retarget_wait_callback)
        # All modifications remain in this disposable test game instance.
        unreal.GameplayStatics.get_game_instance(world).set_saving_enabled(False)
        _run_retarget_verification()
    elif not world or time.monotonic() - _retarget_started > 35:
        unreal.unregister_slate_post_tick_callback(_retarget_wait_callback)
        _retarget_settings.set_editor_property('bThrottleCPUWhenNotForeground', _retarget_previous_throttle)
        unreal.log_error('Retarget verification requires fresh PIE with a living player')


_retarget_wait_callback = unreal.register_slate_post_tick_callback(_retarget_wait_for_player)
