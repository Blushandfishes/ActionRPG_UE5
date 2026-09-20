"""UE 5.8 editor: connect directional lock-on locomotion to ABP_Player.

Only adds tagged nodes and replaces the locomotion-to-slot wire. The montage
slot, death state, inventory pose and existing free locomotion remain intact.
Safe to rerun: generated nodes are located by their asset metadata tags.
"""
import json
import pathlib
import unreal

bp = unreal.load_asset('/Game/Characters/ABP_Player')
graphs = unreal.BlueprintEditorLibrary.list_graphs(bp)
event_graph = next(g for g in graphs if g.get_name() == 'EventGraph')
loc_graph = next(g for g in graphs if g.get_name() == 'Idle / Locomotion')
event = unreal.BlueprintGraphEditor.get_graph_editor(event_graph)
loc = unreal.BlueprintGraphEditor.get_graph_editor(loc_graph)
report = {}

def existing(editor, name):
    return next(n for n in editor.list_all_nodes() if n.get_name() == name)

def tagged(editor, label, factory, x, y):
    node = next((n for n in editor.list_all_nodes()
                 if unreal.EditorAssetLibrary.get_metadata_tag(n, 'LockOnStrafeRole') == label), None)
    if node is None:
        node = factory()
        assert node, 'Could not create ' + label
        unreal.EditorAssetLibrary.set_metadata_tag(node, 'LockOnStrafeRole', label)
    node.set_node_pos(unreal.IntPoint(x, y))
    report[label] = node.get_path_name()
    return node

def link(source, output_name, target, input_name):
    output = source.find_output_pin(output_name)
    target_input = target.find_input_pin(input_name)
    assert output.try_create_connection(target_input), output_name + ' -> ' + input_name

def new_anim(fragment):
    names = loc.list_available_nodes([])
    matches = [n for n in names if fragment in n]
    assert len(matches) == 1, str(matches)
    return loc.create_node_from_name(matches[0], unreal.Vector2D(), [])

with unreal.ScopedEditorTransaction('Fix locked directional locomotion'):
    variables = [str(v) for v in unreal.BlueprintEditorLibrary.list_member_variable_names(bp, False)]
    if 'bLockedLocomotion' not in variables:
        assert event.add_member_variable('bLockedLocomotion', unreal.BlueprintEditorLibrary.get_basic_type_by_name('bool'), 'false')
        unreal.BlueprintEditorLibrary.compile_blueprint(bp)

    pawn = existing(event, 'K2Node_VariableGet_81')
    velocity = existing(event, 'K2Node_CallFunction_11990')
    speed_set = existing(event, 'K2Node_VariableSet_24')
    rotation = tagged(event, 'ActorRotation', lambda: event.add_call_function_node('/Script/Engine.Actor.K2_GetActorRotation'), 2900, -800)
    calculate = tagged(event, 'CalculateDirection', lambda: event.add_call_function_node('/Script/AnimGraphRuntime.KismetAnimationLibrary.CalculateDirection'), 3140, -800)
    direction_set = tagged(event, 'SetDirection', lambda: event.add_set_member_variable_node('Direction'), 3360, -576)
    locked = tagged(event, 'IsTargetLocked', lambda: event.add_call_function_node('/Script/ActionRPG.RPGCharacterBase.IsTargetLocked'), 3360, -720)
    locked_set = tagged(event, 'SetLockedLocomotion', lambda: event.add_set_member_variable_node('bLockedLocomotion'), 3590, -576)
    link(pawn, 'PlayerCharacter', rotation, 'self')
    link(pawn, 'PlayerCharacter', locked, 'self')
    link(velocity, 'ReturnValue', calculate, 'Velocity')
    link(rotation, 'ReturnValue', calculate, 'BaseRotation')
    link(calculate, 'ReturnValue', direction_set, 'Direction')
    link(speed_set, 'then', direction_set, 'execute')
    link(direction_set, 'then', locked_set, 'execute')
    link(locked, 'ReturnValue', locked_set, 'bLockedLocomotion')

    directional = tagged(loc, 'DirectionalBlend', lambda: new_anim('混合空间播放器“BS_LockedLocomotion”'), -550, 200)
    direction_get = tagged(loc, 'GetDirection', lambda: loc.add_get_member_variable_node('Direction'), -800, 180)
    speed_get = tagged(loc, 'GetSpeed', lambda: loc.add_get_member_variable_node('Speed'), -800, 260)
    locked_get = tagged(loc, 'GetLockedLocomotion', lambda: loc.add_get_member_variable_node('bLockedLocomotion'), 160, 20)
    upper = tagged(loc, 'PreserveSwordUpperBody', lambda: new_anim('Animation|Blends|每个骨骼的分层混合'), -150, 170)
    sword_upper = tagged(loc, 'SwordUpperBodyBlend', lambda: new_anim('混合空间播放器“BS_Sword_Idle_Run”'), -550, 430)
    choose = tagged(loc, 'SelectLockedLocomotion', lambda: new_anim('Animation|Blends|按布尔混合姿势'), 370, 160)
    original = existing(loc, 'AnimGraphNode_BlendSpacePlayer_45')
    slot = existing(loc, 'AnimGraphNode_Slot_1')
    # Mesh-space rotation keeps the sword posture independent from directional pelvis motion.
    layer = upper.get_editor_property('Node')
    filter_bone = unreal.BranchFilter()
    filter_bone.set_editor_property('bone_name', 'spine_01')
    filter_bone.set_editor_property('blend_depth', 3)
    setup = unreal.InputBlendPose()
    setup.set_editor_property('branch_filters', [filter_bone])
    layer.set_editor_property('layer_setup', [setup])
    layer.set_editor_property('mesh_space_rotation_blend', True)
    upper.set_editor_property('Node', layer)

    link(direction_get, 'Direction', directional, 'X')
    link(speed_get, 'Speed', directional, 'Y')
    link(speed_get, 'Speed', sword_upper, 'X')
    link(directional, 'Pose', upper, 'BasePose')
    # A pose output only supports one consumer; use an independent player here.
    link(sword_upper, 'Pose', upper, 'BlendPoses_0')
    link(upper, 'Pose', choose, 'BlendPose_0')  # FAnimNode_BlendListByBool: true -> index 0.
    link(original, 'Pose', choose, 'BlendPose_1')
    link(locked_get, 'bLockedLocomotion', choose, 'bActiveValue')
    assert choose.find_input_pin('BlendTime_0').set_pin_value('0.15')
    assert choose.find_input_pin('BlendTime_1').set_pin_value('0.15')
    link(choose, 'Pose', slot, 'Source')
    upper_input = upper.find_input_pin('BlendPoses_0').list_connected_pins()
    assert len(upper_input) == 1 and upper_input[0].get_owning_node() == sword_upper
    free_input = choose.find_input_pin('BlendPose_1').list_connected_pins()
    assert len(free_input) == 1 and free_input[0].get_owning_node() == original
    slot.set_node_pos(unreal.IntPoint(730, 160))
    existing(loc, 'AnimGraphNode_StateResult_24').set_node_pos(unreal.IntPoint(1020, 160))
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    errors = [n.get_path_name() for g in graphs for n in unreal.BlueprintGraphEditor.get_graph_editor(g).list_nodes_with_errors()]
    assert not errors, str(errors)
    report['saved'] = unreal.EditorAssetLibrary.save_loaded_asset(bp)
    assert report['saved'], 'Blueprint compiled but could not be saved'
    report['errors'] = errors

out = pathlib.Path(unreal.Paths.project_saved_dir()) / 'Automation/Strafe'
out.mkdir(parents=True, exist_ok=True)
(out / 'BlueprintIntegration.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
unreal.log('Directional lock-on locomotion connected and saved')
