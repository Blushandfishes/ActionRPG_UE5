"""Read-only locomotion/retarget API inspection in UE editor Python."""
import json
import pathlib
import unreal

out = {}
cdo = unreal.get_default_object(unreal.EditorAssetLibrary.load_blueprint_class('/Game/Blueprints/BP_PlayerCharacter'))
mesh = cdo.mesh.get_editor_property('skeletal_mesh_asset')
out['player_mesh'] = mesh.get_path_name()
out['mesh_rotation'] = str(cdo.mesh.get_editor_property('relative_rotation'))
out['skeleton'] = mesh.get_editor_property('skeleton').get_path_name()
blend = unreal.load_asset('/Game/Characters/BS_Sword_Idle_Run')
out['blend_class'] = blend.get_class().get_path_name()
out['blend_samples'] = str(blend.get_editor_property('sample_data'))
out['blend_parameters'] = str(blend.get_editor_property('blend_parameters'))
for name in ['IKRetargetBatchOperation', 'RetargetBatchContext', 'IKRetargetBatchOptions', 'IKRetargetBatchContext',
             'IKRigDefinitionFactory', 'IKRetargetFactory', 'IKRetargeterController', 'IKRigController',
             'BlendSpace', 'BlendSpaceFactoryNew', 'AnimationLibrary', 'AnimSequence']:
    cls = getattr(unreal, name, None)
    if cls:
        out[name] = {'doc': cls.__doc__, 'methods': [m for m in dir(cls) if any(w in m for w in ['retarget','auto','sample','bone','controller','skeletal'])]}
        if name == 'IKRetargetBatchOperation':
            out[name]['run_batch_retarget'] = cls.run_batch_retarget.__doc__
path = pathlib.Path(unreal.Paths.project_saved_dir()) / 'Automation/Strafe'
path.mkdir(parents=True, exist_ok=True)
(path / 'Inspection.json').write_text(json.dumps(out, ensure_ascii=False, indent=2), encoding='utf-8')
unreal.log('Locomotion inspection completed')
