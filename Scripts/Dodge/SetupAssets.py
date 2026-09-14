"""Install the dodge assets and input wiring inside UE. Run via the UE MCP console.
Existing edited assets are backed up before first modification. Re-running is safe.
"""
import unreal, pathlib, shutil, json
from editor_toolset.toolsets.blueprint import BlueprintTools
ROOT='/Game/Abilities/Player/Dodge'
project=pathlib.Path(unreal.Paths.project_dir()).resolve()
backup=project/'Saved'/'Automation'/'Dodge'/'BeforeDodgeAssets'
report={'saved':[], 'checks':[]}
assets=unreal.AssetToolsHelpers.get_asset_tools()
el=unreal.EditorAssetLibrary

def backup_asset(path):
 src=project/'Content'/(path.removeprefix('/Game/')+'.uasset')
 dst=backup/src.relative_to(project)
 if src.exists() and not dst.exists():
  dst.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(src,dst)

def save(asset):
 assert el.save_loaded_asset(asset,False), asset.get_path_name()
 report['saved'].append(asset.get_path_name())

def duplicate(source,name):
 path=ROOT+'/'+name
 if el.does_asset_exist(path):return unreal.load_asset(path)
 return el.duplicate_asset(source,path)

el.make_directory(ROOT)
seq=duplicate('/Game/Characters/Animations/Dodge_Small_Forward_Roll','AS_DodgeRoll')
unreal.AnimationLibrary.remove_all_animation_notify_tracks(seq)
seq.set_editor_property('enable_root_motion',True)
seq.set_editor_property('rate_scale',1.0)
save(seq)
montage=duplicate('/Game/Characters/Animations/AM_Rolling','AM_Dodge')
slots=montage.get_editor_property('slot_anim_tracks')
for slot in slots:
 track=slot.anim_track;segments=track.anim_segments
 for seg in segments:seg.set_editor_property('anim_reference',seq)
 track.set_editor_property('anim_segments',segments);slot.set_editor_property('anim_track',track)
montage.set_editor_property('slot_anim_tracks',slots)
unreal.AnimationLibrary.remove_all_animation_notify_tracks(montage)
montage.set_editor_property('rate_scale',1.0)
montage.set_editor_property('enable_auto_blend_out',False)
blend=montage.get_editor_property('blend_in');blend.set_editor_property('blend_time',0.04);montage.set_editor_property('blend_in',blend)
save(montage)

matpath=ROOT+'/M_DodgeGhost'
mat=unreal.load_asset(matpath) if el.does_asset_exist(matpath) else assets.create_asset('M_DodgeGhost',ROOT,unreal.Material,unreal.MaterialFactoryNew())
mat.set_editor_property('blend_mode',unreal.BlendMode.BLEND_TRANSLUCENT)
mat.set_editor_property('shading_model',unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property('two_sided',True)
lib=unreal.MaterialEditingLibrary
lib.delete_all_material_expressions(mat)
color=lib.create_material_expression(mat,unreal.MaterialExpressionVectorParameter,-400,0)
color.set_editor_property('parameter_name','GhostColor');color.set_editor_property('default_value',unreal.LinearColor(1.0,0.65,0.18,1.0))
opacity=lib.create_material_expression(mat,unreal.MaterialExpressionScalarParameter,-400,180)
opacity.set_editor_property('parameter_name','GhostOpacity');opacity.set_editor_property('default_value',0.48)
lib.connect_material_property(color,'',unreal.MaterialProperty.MP_EMISSIVE_COLOR)
lib.connect_material_property(opacity,'',unreal.MaterialProperty.MP_OPACITY)
lib.set_material_usage(mat,unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH)
lib.recompile_material(mat);save(mat)

configpath=ROOT+'/DA_DodgeConfig'
if el.does_asset_exist(configpath):config=unreal.load_asset(configpath)
else:
 factory=unreal.DataAssetFactory();factory.set_editor_property('data_asset_class',unreal.RPGDodgeConfig.static_class())
 config=assets.create_asset('DA_DodgeConfig',ROOT,unreal.RPGDodgeConfig.static_class(),factory)
for key,value in {'montage':montage,'ghost_material':mat,'perfect_sound':unreal.load_asset('/Game/Assets/Sounds/Abilities/A_Ability_TimeSlow01_Cue'),
 'duration':0.55,'invulnerable_start':0.03,'perfect_end':0.15,'invulnerable_end':0.28,'melee_cancel_time':0.38,'dodge_cancel_time':0.45,
 'input_buffer':0.12,'distance':300.0,'travel_duration':0.40,'counter_duration':2.0,'counter_multiplier':1.2}.items():config.set_editor_property(key,value)
save(config)

path='/Game/Blueprints/AnimNotifies/WeaponAttackNS';backup_asset(path)
weapon_notify=unreal.load_asset(path)
unreal.BlueprintEditorLibrary.reparent_blueprint(weapon_notify,unreal.RPGAttackWindowNotifyState.static_class())
BlueprintTools.compile_blueprint(weapon_notify);save(weapon_notify)

path='/Game/Blueprints/BP_PlayerCharacter';backup_asset(path)
bp=unreal.load_asset(path)
graph=BlueprintTools.get_graph(bp,'EventGraph')
node_by_name={n.get_name():n for n in BlueprintTools.find_nodes(graph,title='')}
event=node_by_name['K2Node_CustomEvent_179']
existing=BlueprintTools.find_nodes(graph,title='RequestDodge')
if existing:request=existing[0]
else:
 types=BlueprintTools.find_node_types(graph,'RequestDodge')
 assert types, 'Native RequestDodge node missing'
 request=BlueprintTools.create_node(graph,types[0],unreal.IntPoint(3370,-624),unreal.RPGCharacterBase.static_class())

def pin(node,name):
 return next(p for p in node.list_all_pins() if str(p.get_pin_name())==name)

def replace_output(source,name,target,target_name='execute'):
 p=pin(source,name)
 for old in p.list_connected_pins():p.break_single_pin_link(old)
 assert p.try_create_connection(pin(target,target_name))
replace_output(event,'then',request)
# One press is one request; holding the key never refreshes the input buffer.
input_node=node_by_name['K2Node_EnhancedInputAction_1']
for p in pin(input_node,'Triggered').list_connected_pins():pin(input_node,'Triggered').break_single_pin_link(p)
replace_output(input_node,'Started',node_by_name['K2Node_CallFunction_13'])
for name in ['K2Node_IfThenElse_21','K2Node_CallFunction_1549','K2Node_CallFunction_1592']:
 if name in node_by_name:BlueprintTools.delete_node(node_by_name[name])
BlueprintTools.compile_blueprint(bp)
cdo=unreal.get_default_object(unreal.EditorAssetLibrary.load_blueprint_class(path))
cdo.get_editor_property('dodge').set_editor_property('config',config)
save(bp)
report['checks']=[{'player_config':cdo.dodge.config.get_path_name()}, {'input':'IA_Roll.Started -> DoRoll -> RequestDodge'},
 {'notify_parent':isinstance(unreal.get_default_object(el.load_blueprint_class('/Game/Blueprints/AnimNotifies/WeaponAttackNS')),unreal.RPGAttackWindowNotifyState)}, {'montage_auto_blend_out':montage.get_editor_property('enable_auto_blend_out')}]
(project/'Saved'/'Automation'/'Dodge'/'EditorSetup.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
unreal.log('DODGE_SETUP_DONE')


