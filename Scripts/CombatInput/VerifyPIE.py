"""Exercise the real player Blueprint adapters in a fresh running PIE session.

Run through UE MCP after SetupEditor.py and PIE startup. The scenario changes
only PIE actors and restores editor performance settings. Stop PIE afterward to
discard its temporary collision pad and actor positions. Do not provide manual
game input while the scenario runs.
"""
import json
import pathlib
import time
import traceback
import unreal


world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
assert world, 'Start a fresh PIE session first'
pc = unreal.GameplayStatics.get_player_controller(world, 0)
player = pc.get_controlled_pawn() if pc else None
assert player and isinstance(player, unreal.RPGCharacterBase), 'Wait for player spawn'
combat = player.combat_input
dodge = player.dodge
anim = player.mesh.get_anim_instance()
assert player.get_health() > 0 and combat and dodge.config and anim
weapons = list(player.get_editor_property('EquippedWeapons'))
assert len(weapons) >= 2 and all(weapons), 'The scenario requires the existing equipped weapons'
original_index = int(player.get_editor_property('CurWeaponIndex'))
assert 0 <= original_index < len(weapons)

output = pathlib.Path(unreal.Paths.project_saved_dir()) / 'Automation/CombatInput/PIEVerification.json'
output.parent.mkdir(parents=True, exist_ok=True)
report = {
    'status': 'running', 'checks': [], 'errors': [], 'samples': [],
    'player_class': player.get_class().get_path_name(),
    'weapons': [w.get_path_name() for w in weapons],
    'initial_weapon_index': original_index,
    'fixture': 'Real player, GAS abilities, animation notifies and weapon adapters; transient PIE floor. '
               'The expiry/ordering cases pause a live melee montage while game time continues.',
}


def save():
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')


def check(name, value, detail=None):
    report['checks'].append({'name': name, 'passed': bool(value), 'detail': detail})
    save()


def now():
    return unreal.GameplayStatics.get_time_seconds(world)


def index():
    return int(player.get_editor_property('CurWeaponIndex'))


def montage():
    return anim.get_current_active_montage()


def melee():
    return bool(player.call_method('IsUsingMelee'))


def combo_open():
    # The Blueprint flag can start true before the first notify has ever run.
    # The actual adapter requires both the gate and its live notify object.
    return bool(player.get_editor_property('bEnableComboPeriod')
                and player.get_editor_property('JumpSectionNotify'))


def idle():
    return not dodge.is_dodging() and not montage() and not melee()


settings = unreal.get_default_object(unreal.load_class(None, '/Script/UnrealEd.EditorPerformanceSettings'))
saved_throttle = globals().get('_combat_previous_throttle', settings.get_editor_property('bThrottleCPUWhenNotForeground'))
saved_fps = unreal.SystemLibrary.get_console_variable_float_value('t.MaxFPS')
settings.set_editor_property('bThrottleCPUWhenNotForeground', False)
unreal.SystemLibrary.execute_console_command(world, 't.MaxFPS 60', pc)

# Freeze existing and subsequently spawned hostiles. They remain real actors but
# cannot interrupt the input timing measurements or die to incidental attacks.
frozen = set()


def freeze_enemies():
    for enemy in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.RPGCharacterBase):
        if enemy == player or enemy.get_path_name() in frozen:
            continue
        frozen.add(enemy.get_path_name())
        controller = enemy.get_controller()
        if controller:
            brain = controller.get_component_by_class(unreal.BrainComponent)
            if brain:
                brain.stop_logic('Combat input PIE verification')
            controller.stop_movement()
        enemy.character_movement.stop_movement_immediately()
        enemy.character_movement.disable_movement()
        enemy_anim = enemy.mesh.get_anim_instance()
        if enemy_anim:
            enemy_anim.montage_stop(0.)
        enemy.set_actor_location(start + unreal.Vector(6000. + 150. * len(frozen), 0., 0.), False, True)


origin = player.get_actor_location()
base = origin + unreal.Vector(0., 0., 1800.)
start = base + unreal.Vector(0., 0., player.capsule_component.get_scaled_capsule_half_height() - 48.)
spawner = unreal.get_default_object(unreal.GameplayStatics.static_class())
transform = unreal.Transform(location=base - unreal.Vector(0., 0., 100.), scale=unreal.Vector(100., 100., 1.))
pad = spawner.call_method('BeginDeferredActorSpawnFromClass', args=(world, unreal.StaticMeshActor.static_class(), transform,
                                                                  unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN))
pad = spawner.call_method('FinishSpawningActor', args=(pad, transform))
pad.static_mesh_component.set_mobility(unreal.ComponentMobility.MOVABLE)
pad.static_mesh_component.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Cube'))
pad.static_mesh_component.set_collision_profile_name('BlockAll')
player.target_lock.clear_lock()
combat.clear_requests()
dodge.cancel_dodge()
anim.montage_stop(0.)
player.character_movement.stop_movement_immediately()
player.set_actor_location(start, False, True)
player.set_actor_rotation(unreal.Rotator(0., 0., 0.), True)
pc.set_control_rotation(unreal.Rotator(0., 0., 0.))
pc.set_view_target_with_blend(player, 0.)
player.character_movement.set_movement_mode(unreal.MovementMode.MOVE_WALKING)
freeze_enemies()

check('Default melee buffer is 0.15 seconds', abs(combat.melee_buffer_duration - .15) < .0001)
check('Default weapon buffer is 0.60 seconds', abs(combat.weapon_buffer_duration - .6) < .0001)
stage = 'settle'
stage_time = now()
began = time.monotonic()
baseline_count = combat.accepted_melee_count
baseline_weapon_count = combat.applied_weapon_count
original_montage = None
state = {}
save()


def enter(name):
    global stage, stage_time
    stage = name
    stage_time = now()


def finish(status):
    # Unregister before touching PIE objects: stopping PIE may already have
    # destroyed them, and an exception must not leave this callback running.
    unreal.unregister_slate_post_tick_callback(callback)
    try:
        live_world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
        if live_world == world and unreal.SystemLibrary.is_valid(world):
            if unreal.SystemLibrary.is_valid(combat):
                combat.clear_requests()
            if unreal.SystemLibrary.is_valid(dodge):
                dodge.cancel_dodge()
            if unreal.SystemLibrary.is_valid(anim):
                anim.montage_stop(0.)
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
            subsystem = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
            console_world = subsystem.get_game_world() or subsystem.get_editor_world()
            if console_world:
                unreal.SystemLibrary.execute_console_command(console_world, 't.MaxFPS ' + str(saved_fps))
        except Exception:
            report['errors'].append('Frame-rate restoration: ' + traceback.format_exc())
            status = 'error'
    report['status'] = status
    report['duration_seconds'] = round(time.monotonic() - began, 3)
    save()
    unreal.log('COMBAT_INPUT_PIE_VERIFICATION_DONE: ' + status)


def tick(delta):
    global baseline_count, baseline_weapon_count, original_montage
    try:
        if not unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world():
            raise RuntimeError('PIE was stopped before validation completed')
        if time.monotonic() - began > 55:
            raise RuntimeError('PIE scenario timed out at ' + stage)
        if now() - stage_time > 6:
            raise RuntimeError('No expected transition in stage ' + stage)
        freeze_enemies()
        t = now()
        elapsed = t - stage_time
        current_montage = montage()
        report['samples'].append({
            't': round(t, 4), 'stage': stage, 'dodge': dodge.is_dodging(),
            'dodge_elapsed': round(dodge.get_dodge_elapsed(), 4),
            'montage': current_montage.get_name() if current_montage else None,
            'combo_open': combo_open(), 'weapon_index': index(),
            'melee_buffered': combat.has_buffered_melee(), 'weapon_buffered': combat.has_buffered_weapon(),
            'accepted_melee': combat.accepted_melee_count, 'applied_weapon': combat.applied_weapon_count,
        })

        if stage == 'settle' and elapsed > .25 and idle():
            baseline_count = combat.accepted_melee_count
            result = player.call_method('DoMeleeAttack')
            original_montage = montage()
            check('Existing DoMeleeAttack adapter activates one real idle melee',
                  bool(result) and combat.accepted_melee_count == baseline_count + 1 and melee() and original_montage is not None)
            check('Accepted idle melee consumes the one-shot request', not combat.has_buffered_melee())
            assert original_montage, 'Idle melee did not start a montage'
            report['initial_weapon_montage'] = original_montage.get_path_name()
            enter('combo_window')
        elif stage == 'combo_window' and combo_open():
            before = combat.accepted_melee_count
            result = player.call_method('DoMeleeAttack')
            check('Real combo notify opens an acceptance window', melee() and current_montage is not None)
            check('Combo adapter reports successful registration and consumes it once',
                  bool(result) and combat.accepted_melee_count == before + 1 and not combo_open() and not combat.has_buffered_melee())
            state['combo_accepted'] = combat.accepted_melee_count
            state['combo_start_section'] = str(anim.montage_get_current_section(current_montage))
            state['combo_previous_position'] = anim.montage_get_position(current_montage)
            state['combo_changed_section'] = False
            enter('combo_finish')
        elif stage == 'combo_finish':
            if current_montage:
                position = anim.montage_get_position(current_montage)
                if (str(anim.montage_get_current_section(current_montage)) != state['combo_start_section']
                        or position < state['combo_previous_position'] - .1):
                    state['combo_changed_section'] = True
                state['combo_previous_position'] = position
            if elapsed > .1 and idle():
                check('Registered combo reaches a subsequent montage section', state['combo_changed_section'])
                check('One combo press never registers another combo or idle attack', combat.accepted_melee_count == state['combo_accepted'])
                baseline_count = combat.accepted_melee_count
                player.set_combat_melee_held(True)
                player.set_combat_melee_held(False)
                check('Held input press starts one attack before release', combat.accepted_melee_count == baseline_count + 1 and melee())
                enter('held_release')
        elif stage == 'held_release' and elapsed > .1 and idle():
            check('Releasing attack prevents held-input repetition', combat.accepted_melee_count == baseline_count + 1 and not combat.has_buffered_melee())
            baseline_count = combat.accepted_melee_count
            player.set_combat_melee_held(True)
            check('Sustained-hold fixture starts one real melee', combat.accepted_melee_count == baseline_count + 1 and melee())
            state['held_montage'] = montage()
            assert state['held_montage'], 'Sustained-hold fixture did not start a montage'
            state['held_start_section'] = str(anim.montage_get_current_section(state['held_montage']))
            state['held_previous_position'] = anim.montage_get_position(state['held_montage'])
            state['held_changed_section'] = False
            enter('held_sustain')
        elif stage == 'held_sustain' and combat.accepted_melee_count >= baseline_count + 2:
            check('Holding attack registers the next combo without another press',
                  combat.accepted_melee_count == baseline_count + 2 and current_montage == state['held_montage']
                  and melee() and not combo_open() and not combat.has_buffered_melee())
            player.set_combat_melee_held(False)
            state['held_accepted_at_release'] = combat.accepted_melee_count
            enter('sustained_release')
        elif stage == 'sustained_release':
            if current_montage == state['held_montage']:
                position = anim.montage_get_position(current_montage)
                if (str(anim.montage_get_current_section(current_montage)) != state['held_start_section']
                        or position < state['held_previous_position'] - .1):
                    state['held_changed_section'] = True
                state['held_previous_position'] = position
            if elapsed > .1 and idle():
                check('A held combo reaches its next section after release', state['held_changed_section'])
                check('Releasing a sustained hold prevents additional combo registrations',
                      combat.accepted_melee_count == state['held_accepted_at_release'] and not combat.has_buffered_melee())
                enter('sustained_idle')
        elif stage == 'sustained_idle' and elapsed >= .2:
            check('Released hold remains idle without a later extra attack',
                  idle() and combat.accepted_melee_count == state['held_accepted_at_release'] and not combat.has_buffered_melee())
            baseline_count = combat.accepted_melee_count
            check('Early-buffer test starts a real dodge', player.request_dodge() and dodge.is_dodging())
            enter('early_press')
        elif stage == 'early_press' and dodge.get_dodge_elapsed() >= .06:
            result = player.call_method('DoMeleeAttack')
            check('Early dodge melee press is temporarily queued', bool(result) and combat.has_buffered_melee() and combat.accepted_melee_count == baseline_count)
            enter('early_expire')
        elif stage == 'early_expire' and elapsed >= .22:
            check('Early melee expires before the dodge recovery gate', not combat.has_buffered_melee() and dodge.is_dodging() and combat.accepted_melee_count == baseline_count)
            enter('early_finish')
        elif stage == 'early_finish' and elapsed > .1 and idle():
            check('Expired melee never fires after recovery', combat.accepted_melee_count == baseline_count)
            check('Late-buffer test starts a real dodge', player.request_dodge() and dodge.is_dodging())
            state['late_dodge_started'] = t
            enter('late_press')
        elif stage == 'late_press' and dodge.get_dodge_elapsed() >= .28:
            state['late_press_elapsed'] = dodge.get_dodge_elapsed()
            result = player.call_method('DoMeleeAttack')
            check('Press just before recovery is buffered without early interruption',
                  bool(result) and combat.has_buffered_melee() and dodge.is_dodging() and combat.accepted_melee_count == baseline_count,
                  {'dodge_elapsed': round(state['late_press_elapsed'], 4)})
            enter('late_accept')
        elif stage == 'late_accept' and combat.accepted_melee_count != baseline_count:
            accepted_at = t - state['late_dodge_started']
            check('Buffered melee activates at the existing 0.38-second recovery gate',
                  .375 <= accepted_at <= .46 and combat.accepted_melee_count == baseline_count + 1 and not dodge.is_dodging() and melee(),
                  {'accepted_at': round(accepted_at, 4)})
            check('Recovery acceptance consumes the attack buffer', not combat.has_buffered_melee())
            enter('late_finish')
        elif stage == 'late_finish' and elapsed > .1 and idle():
            check('A buffered recovery press produces exactly one attack', combat.accepted_melee_count == baseline_count + 1)
            baseline_weapon_count = combat.applied_weapon_count
            state['weapon_from'] = index()
            state['weapon_to'] = (index() + 1) % len(weapons)
            check('Weapon-deferral test starts a real dodge', player.request_dodge() and dodge.is_dodging())
            enter('weapon_press')
        elif stage == 'weapon_press' and dodge.get_dodge_elapsed() >= .05:
            for _ in range(len(weapons) + 1):
                player.request_combat_weapon_switch()
            check('Repeated weapon requests retain the final desired slot',
                  combat.has_buffered_weapon() and combat.get_pending_weapon_index() == state['weapon_to'])
            check('Requests never switch a weapon during the active dodge montage',
                  index() == state['weapon_from'] and combat.applied_weapon_count == baseline_weapon_count and montage() is not None)
            state['weapon_changed_while_busy'] = False
            enter('weapon_finish')
        elif stage == 'weapon_finish':
            if (dodge.is_dodging() or current_montage) and index() != state['weapon_from']:
                state['weapon_changed_while_busy'] = True
            if elapsed > .1 and idle():
                # Slate can first see idle after the dodge tick, before the
                # controller has had a frame to consume the pending weapon.
                # Do not inject the next melee until that frame has elapsed.
                state.setdefault('weapon_first_idle_time', t)
                if index() == state['weapon_to'] and combat.applied_weapon_count == baseline_weapon_count + 1:
                    state.setdefault('weapon_first_applied_time', t)
                if t - state['weapon_first_idle_time'] >= .025:
                    applied_time = state.get('weapon_first_applied_time')
                    apply_delay = applied_time - state['weapon_first_idle_time'] if applied_time is not None else None
                    check('Pending weapon applies once at the first idle safe point',
                          index() == state['weapon_to'] and combat.applied_weapon_count == baseline_weapon_count + 1
                          and not combat.has_buffered_weapon() and not state['weapon_changed_while_busy']
                          and apply_delay is not None and apply_delay <= .06,
                          {'first_idle_time': round(state['weapon_first_idle_time'], 4),
                           'first_applied_time': round(applied_time, 4) if applied_time is not None else None,
                           'observed_apply_delay': round(apply_delay, 4) if apply_delay is not None else None,
                           'observation_delay': round(t - state['weapon_first_idle_time'], 4)})
                    baseline_weapon_count = combat.applied_weapon_count
                    state['expiry_index'] = index()
                    assert player.call_method('DoMeleeAttack') and montage() and melee(), 'Expiry fixture failed to activate real melee'
                    anim.montage_pause(montage())
                    check('Weapon request remains deferred behind real active melee',
                          player.request_combat_weapon_switch() and combat.has_buffered_weapon() and index() == state['expiry_index'])
                    enter('weapon_expire')
        elif stage == 'weapon_expire' and elapsed >= .72:
            check('Weapon intent expires after 0.6 seconds without a safe point',
                  not combat.has_buffered_weapon() and index() == state['expiry_index']
                  and combat.applied_weapon_count == baseline_weapon_count and montage() is not None)
            anim.montage_stop(0.)
            enter('expiry_cleanup')
        elif stage == 'expiry_cleanup' and elapsed > .1 and idle():
            check('Expired weapon intent never applies when the montage finally ends',
                  index() == state['expiry_index'] and combat.applied_weapon_count == baseline_weapon_count)
            assert player.call_method('DoMeleeAttack') and montage() and melee(), 'Ordering fixture failed to activate real melee'
            enter('ordering_fixture')
        elif stage == 'ordering_fixture' and current_montage and melee() and not combo_open():
            anim.montage_pause(montage())
            baseline_count = combat.accepted_melee_count
            baseline_weapon_count = combat.applied_weapon_count
            for _ in range((original_index - index()) % len(weapons)):
                player.request_combat_weapon_switch()
            assert combat.has_buffered_weapon() and combat.get_pending_weapon_index() == original_index, 'Ordering fixture has no pending target weapon'
            result = player.call_method('DoMeleeAttack')
            check('A closed combo window holds the new melee tap alongside the weapon intent',
                  bool(result) and combat.has_buffered_melee() and combat.accepted_melee_count == baseline_count and not combo_open())
            anim.montage_stop(0.)
            enter('safe_order')
        elif stage == 'safe_order' and combat.accepted_melee_count != baseline_count:
            active_path = montage().get_path_name() if montage() else None
            check('Safe-point weapon change precedes the buffered melee activation',
                  combat.applied_weapon_count == baseline_weapon_count + 1 and index() == original_index
                  and combat.accepted_melee_count == baseline_count + 1 and active_path == original_montage.get_path_name(),
                  {'weapon_index': index(), 'active_montage': active_path, 'expected_montage': original_montage.get_path_name()})
            check('Both intents are consumed after ordered execution', not combat.has_buffered_weapon() and not combat.has_buffered_melee())
            enter('ordered_finish')
        elif stage == 'ordered_finish' and elapsed > .1 and idle():
            check('Ordered execution has no later duplicate attack or weapon change',
                  combat.accepted_melee_count == baseline_count + 1 and combat.applied_weapon_count == baseline_weapon_count + 1)
            finish('passed' if all(item['passed'] for item in report['checks']) else 'failed')
    except Exception:
        report['errors'].append(traceback.format_exc())
        unreal.log_error(report['errors'][-1])
        finish('error')


callback = unreal.register_slate_post_tick_callback(tick)
