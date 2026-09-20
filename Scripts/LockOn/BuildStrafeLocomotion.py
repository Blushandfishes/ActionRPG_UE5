"""Build directional locomotion from the locally installed UE 5.8 template.

Run in the editor after copying the template Mannequins dependencies into
/Game/Characters/Mannequins. Existing player animations are never overwritten.
The animation Blueprint wiring is separate from this asset preparation step.
"""
import json
import pathlib
import unreal

ROOT = '/Game/Characters/LockOnLocomotion'
SOURCE = '/Game/Characters/Mannequins'
DIRECTIONS = [('Bwd', -180), ('Bwd_Left', -135), ('Left', -90), ('Fwd_Left', -45),
              ('Fwd', 0), ('Fwd_Right', 45), ('Right', 90), ('Bwd_Right', 135), ('Bwd', 180)]
tools = unreal.AssetToolsHelpers.get_asset_tools()
unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([SOURCE], True)
source_mesh = unreal.load_asset(SOURCE + '/Meshes/SKM_Quinn_Simple')
target_mesh = unreal.load_asset('/Game/Characters/Barbarous/SK_CharM_Barbarous')
assert source_mesh and target_mesh

def create(name, folder, cls, factory):
    path = folder + '/' + name
    return unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else tools.create_asset(name, folder, cls, factory)

rigs = []
for name, mesh in [('IK_Template', source_mesh), ('IK_Player', target_mesh)]:
    rig = create(name, ROOT + '/Retarget', unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    controller = unreal.IKRigController.get_controller(rig)
    assert controller.set_skeletal_mesh(mesh)
    assert controller.apply_auto_generated_retarget_definition()
    controller.apply_auto_fbik()
    rigs.append(rig)

retarget = create('RTG_TemplateToPlayer', ROOT + '/Retarget', unreal.IKRetargeter, unreal.IKRetargetFactory())
rc = unreal.IKRetargeterController.get_controller(retarget)
src, dst = unreal.RetargetSourceOrTarget.SOURCE, unreal.RetargetSourceOrTarget.TARGET
rc.set_ik_rig(src, rigs[0])
rc.set_ik_rig(dst, rigs[1])
rc.set_preview_mesh(src, source_mesh)
rc.set_preview_mesh(dst, target_mesh)
rc.remove_all_ops()
rc.add_default_ops()
rc.auto_map_chains(unreal.AutoMapChainType.EXACT, True)
pose = rc.get_current_retarget_pose_name(dst)
rc.reset_retarget_pose(pose, [], dst)
rc.auto_align_all_bones(dst, unreal.RetargetAutoAlignMethod.CHAIN_TO_CHAIN)
rc.reset_retarget_pose(pose, ['foot_l', 'foot_r'], dst)
# Match UE's automatic batch export: use retargeted FK, without an uncalibrated FBIK solve.
for index in range(rc.get_num_retarget_ops()):
    op = rc.get_op_controller(index)
    if op and op.get_class().get_name() == 'IKRetargetRunIKRigController':
        rc.set_retarget_op_enabled(index, False)
for asset in rigs + [retarget]:
    unreal.EditorAssetLibrary.save_loaded_asset(asset)

inputs = unreal.IKRetargetBatchOperationInputs()
sources = [SOURCE + '/Anims/Unarmed/' + mode + '/MF_Unarmed_' + mode + '_' + direction
           for mode in ['Walk', 'Jog'] for direction in dict(DIRECTIONS)]
inputs.assets_to_retarget = [unreal.EditorAssetLibrary.find_asset_data(path) for path in sources
    if not unreal.EditorAssetLibrary.does_asset_exist(ROOT + '/Animations/' + path.split('/')[-1].replace('MF_Unarmed_', 'LS_'))]
inputs.source_mesh = source_mesh
inputs.target_mesh = target_mesh
inputs.ik_retarget_asset = retarget
inputs.target_path = ROOT + '/Animations'
inputs.use_source_path = False
inputs.include_referenced_assets = False
inputs.overwrite_existing_files = False
inputs.search = 'MF_Unarmed_'
inputs.replace = 'LS_'
if inputs.assets_to_retarget:
    results = unreal.IKRetargetBatchOperation.run_batch_retarget(inputs)
    assert len(results) == len(inputs.assets_to_retarget), 'Incomplete retarget batch'

report = {'animations': [], 'ops': [str(rc.get_op_name(i)) for i in range(rc.get_num_retarget_ops())]}
for path in sources:
    animation = unreal.load_asset(ROOT + '/Animations/' + path.split('/')[-1].replace('MF_Unarmed_', 'LS_'))
    assert animation and animation.get_editor_property('skeleton') == target_mesh.get_editor_property('skeleton')
    animation.set_editor_property('enable_root_motion', False)
    animation.set_editor_property('force_root_lock', True)
    animation.set_editor_property('root_motion_root_lock', unreal.RootMotionRootLock.ANIM_FIRST_FRAME)
    animation.set_preview_skeletal_mesh(target_mesh)
    unreal.EditorAssetLibrary.save_loaded_asset(animation)
    report['animations'].append(animation.get_path_name())

old = unreal.load_asset('/Game/Characters/BS_Sword_Idle_Run')
report['original_samples'] = [{'animation': s.get_editor_property('animation').get_path_name(),
    'speed': s.get_editor_property('sample_value').x, 'rate': s.get_editor_property('rate_scale')}
    for s in old.get_editor_property('sample_data')]
factory = unreal.BlendSpaceFactoryNew()
factory.set_editor_property('target_skeleton', target_mesh.get_editor_property('skeleton'))
factory.set_editor_property('preview_skeletal_mesh', target_mesh)
blend = create('BS_LockedLocomotion', ROOT, unreal.BlendSpace, factory)
parameters = list(blend.get_editor_property('blend_parameters'))
for parameter, name, minimum, maximum, grid in [(parameters[0], 'Direction', -180, 180, 8),
        (parameters[1], 'Speed', 0, 1200, 8)]:
    parameter.set_editor_property('display_name', name)
    parameter.set_editor_property('min', minimum)
    parameter.set_editor_property('max', maximum)
    parameter.set_editor_property('grid_num', grid)
parameters[0].set_editor_property('wrap_input', True)
blend.set_editor_property('blend_parameters', parameters)
samples = []
idle = unreal.load_asset('/Game/Characters/Animations/Anim_Sword_Idle')
for direction, angle in DIRECTIONS:
    # Template root travel is 300 cm/s for Walk and 600 cm/s for Jog.
    # Match the existing player's walk/run/sprint speed bands.
    for mode, speed in [('Idle', 0), ('Walk', 300), ('Jog', 600), ('Jog', 1200)]:
        animation = idle if mode == 'Idle' else unreal.load_asset(ROOT + '/Animations/LS_' + mode + '_' + direction)
        sample = unreal.BlendSample()
        sample.set_editor_property('animation', animation)
        sample.set_editor_property('sample_value', unreal.Vector(angle, speed, 0))
        sample.set_editor_property('rate_scale', 2.0 if speed == 1200 else 1.0)
        samples.append(sample)
blend.set_editor_property('sample_data', samples)
blend.set_editor_property('target_weight_interpolation_speed_per_sec', 8.0)
blend.set_editor_property('interpolate_using_grid', False)
# Property writes alone do not run UBlendSpace::ResampleData in UE 5.8.
# The native blend-space editor builds the runtime triangulation on construction.
asset_editors = unreal.get_editor_subsystem(unreal.AssetEditorSubsystem)
asset_editors.close_all_editors_for_asset(blend)
assert asset_editors.open_editor_for_assets([blend])
assert unreal.EditorAssetLibrary.save_loaded_asset(blend, only_if_is_dirty=False)
report['blend_space'] = blend.get_path_name()
report['samples'] = len(blend.get_editor_property('sample_data'))
out = pathlib.Path(unreal.Paths.project_saved_dir()) / 'Automation/Strafe'
out.mkdir(parents=True, exist_ok=True)
(out / 'Build.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
unreal.log('Directional locomotion assets created: ' + str(len(report['animations'])) + ' animations')
