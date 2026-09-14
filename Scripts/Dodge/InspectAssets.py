"""Read-only dodge asset audit; run from the UE editor console via MCP."""
import unreal, json, pathlib
from editor_toolset.toolsets.blueprint import BlueprintTools
out=pathlib.Path(unreal.Paths.project_saved_dir())/'Automation'/'Dodge';out.mkdir(parents=True,exist_ok=True)
r={}
def prop(o,n):
 try:return str(o.get_editor_property(n))
 except Exception as e:return str(e)
m=unreal.load_asset('/Game/Characters/Animations/AM_Rolling')
r['montage']={n:prop(m,n) for n in ['sequence_length','rate_scale','slot_anim_tracks','notifies','enable_auto_blend_out','blend_out','blend_in']}
r['sequences']=[]
for slot in m.get_editor_property('slot_anim_tracks'):
 for seg in slot.anim_track.anim_segments:
  a=seg.anim_reference
  r['sequences'].append({'path':a.get_path_name(),'length':a.get_play_length(),'root_motion':a.get_editor_property('enable_root_motion')})
r['notifies']=[]
for n in unreal.AnimationLibrary.get_animation_notify_events(m):
 r['notifies'].append({k:prop(n,k) for k in ['notify_name','notify','notify_state_class','duration','display_time']})
r['blueprints']={}
reg=unreal.AssetRegistryHelpers.get_asset_registry()
for a in reg.get_assets_by_path('/Game',True):
 if a.asset_name in ['GA_MeleeBase','BP_Weapon','WeaponAttackNS','GA_PlayerMelee','GA_EnemyMelee']:
  bp=a.get_asset();bpinfo={}
  for graph in unreal.BlueprintEditorLibrary.list_graphs(bp):
   nodes=BlueprintTools.find_nodes(graph,title='')
   bpinfo[graph.get_name()]=[{'path':n.get_path_name(),'title':n.get_node_title()} for n in nodes]
  r['blueprints'][bp.get_path_name()]=bpinfo
r['effects']=[str(a.package_name) for a in reg.get_assets_by_path('/Game/Abilities',True) if 'GE_' in str(a.asset_name)]
(out/'EditorAssetAudit.json').write_text(json.dumps(r,ensure_ascii=False,indent=2),encoding='utf-8')
unreal.log('DODGE_AUDIT_DONE')

