"""Read-only audit of the saved Blueprint wiring; run in UE after reopening the project."""
import json
import pathlib
import unreal
from editor_toolset.toolsets.blueprint import BlueprintTools as BT

bp = unreal.load_asset('/Game/Blueprints/BP_PlayerCharacter')
graphs = {g.get_name(): g for g in BT.list_graphs(bp)}
required = ['TryExecuteBufferedMelee', 'ReadCombatWeaponState', 'ApplyBufferedWeapon', 'DoMeleeAttack']
assert all(name in graphs for name in required)
nodes = {n.get_name(): n for n in BT.find_nodes(graphs['EventGraph'], '')}


def pin(node, name):
    return next(p for p in node.list_all_pins() if str(p.get_pin_name()) == name)


attack = nodes['K2Node_EnhancedInputAction_0']
weapon = nodes['K2Node_EnhancedInputAction_5']
links = {}
for action_name, action, pin_names in [('attack', attack, ['Started', 'Completed', 'Canceled', 'Triggered']),
                                      ('weapon', weapon, ['Started', 'Triggered'])]:
    for name in pin_names:
        linked = pin(action, name).list_connected_pins()
        links[action_name + '.' + name] = len(linked)
        assert len(linked) == (0 if name == 'Triggered' else 1), (action_name, name)
cdo = unreal.get_default_object(bp.generated_class())
assert abs(cdo.combat_input.melee_buffer_duration - .15) < .0001
assert abs(cdo.combat_input.weapon_buffer_duration - .6) < .0001
report = {'status': 'passed', 'asset': bp.get_path_name(), 'graphs': required, 'input_links': links,
          'melee_buffer': cdo.combat_input.melee_buffer_duration,
          'weapon_buffer': cdo.combat_input.weapon_buffer_duration}
output = pathlib.Path(unreal.Paths.project_saved_dir()) / 'Automation/CombatInput/EditorAudit.json'
output.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
unreal.log('COMBAT_INPUT_EDITOR_AUDIT_PASSED')
