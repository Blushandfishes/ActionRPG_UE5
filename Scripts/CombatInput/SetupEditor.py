"""Run inside UE via MCP: py "D:/ActionRPG_UE5/Scripts/CombatInput/SetupEditor.py".

Uses existing assets only. Backs up the player Blueprint before changing it.
Re-running rebuilds only this integration's adapter graphs and input links.
"""
import json
import pathlib
import shutil
import unreal
from editor_toolset.toolsets.blueprint import BlueprintTools as BT

PROJECT = pathlib.Path(unreal.Paths.project_dir()).resolve()
OUT = PROJECT / 'Saved/Automation/CombatInput'
OUT.mkdir(parents=True, exist_ok=True)
PATH = '/Game/Blueprints/BP_PlayerCharacter'
src = PROJECT / 'Content/Blueprints/BP_PlayerCharacter.uasset'
dst = OUT / 'BeforeAssets/Content/Blueprints/BP_PlayerCharacter.uasset'
if not dst.exists():
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)
bp = unreal.load_asset(PATH)
assert bp and hasattr(unreal, 'RPGCombatInputComponent'), 'Build the native input component first'


def pin(node, name):
    matches = [p for p in node.list_all_pins() if str(p.get_pin_name()) == name]
    assert matches, (node.get_name(), name, [str(p.get_pin_name()) for p in node.list_all_pins()])
    return matches[0]


def link(a, ap, b, bp_name):
    assert pin(a, ap).try_create_connection(pin(b, bp_name)), (a.get_name(), ap, b.get_name(), bp_name)


def disconnect(node, name):
    p = pin(node, name)
    for other in p.list_connected_pins():
        p.break_single_pin_link(other)


def replace(a, ap, b, bp_name='execute'):
    disconnect(a, ap)
    link(a, ap, b, bp_name)


def graph(name):
    g = BT.add_function_graph(bp, name)
    ed = unreal.BlueprintGraphEditor.get_graph_editor(g)
    nodes = BT.find_nodes(g, '')
    entry = next(n for n in nodes if isinstance(n, unreal.K2Node_FunctionEntry))
    results = [n for n in nodes if isinstance(n, unreal.K2Node_FunctionResult)]
    result = results[0] if results else ed.add_return_node()
    for n in list(BT.find_nodes(g, '')):
        if n not in (entry, result):
            BT.delete_node(n)
    for n in (entry, result):
        for p in n.list_all_pins():
            for other in p.list_connected_pins():
                p.break_single_pin_link(other)
    entry.set_node_pos(unreal.IntPoint(0, 0))
    result.set_node_pos(unreal.IntPoint(1400, 0))
    return g, ed, entry, result


def call(ed, name, x=400, y=0):
    n = ed.add_call_function_node(name)
    assert n, 'Missing function: ' + name
    n.set_node_pos(unreal.IntPoint(x, y))
    return n


def getter(ed, name, x=100, y=180):
    n = ed.add_get_member_variable_node(name)
    assert n, 'Missing variable: ' + name
    n.set_node_pos(unreal.IntPoint(x, y))
    return n


def branch(ed, x, y):
    n = ed.add_branch_node()
    n.set_node_pos(unreal.IntPoint(x, y))
    return n


# Immediate execution reports accepted combo registration as success. Keep the
# existing JumpSectionForCombo notify window and section choices intact.
g, ed, entry, fail = graph('TryExecuteBufferedMelee')
pin(fail, 'ReturnValue').set_pin_value('false')
gate = branch(ed, 260, 0)
allowed = call(ed, 'CanUseAnyAbility', 0, 180)
link(entry, 'then', gate, 'execute')
link(allowed, 'Result', gate, 'Condition')
link(gate, 'else', fail, 'execute')
is_melee = call(ed, 'IsUsingMelee', 260, 180)
split = branch(ed, 520, 0)
link(gate, 'then', split, 'execute')
link(is_melee, 'Result', split, 'Condition')
start = call(ed, 'ActivateAbilitiesWithItemSlot', 780, 400)
slot = getter(ed, 'CurrentWeaponSlot', 520, 550)
link(split, 'else', start, 'execute')
link(slot, 'CurrentWeaponSlot', start, 'ItemSlot')
activated = ed.add_return_node()
activated.set_node_pos(unreal.IntPoint(1120, 400))
link(start, 'then', activated, 'execute')
link(start, 'ReturnValue', activated, 'ReturnValue')
combo = branch(ed, 780, 0)
enabled = getter(ed, 'bEnableComboPeriod', 520, -180)
link(split, 'then', combo, 'execute')
link(enabled, 'bEnableComboPeriod', combo, 'Condition')
link(combo, 'else', fail, 'execute')
valid = call(ed, '/Script/Engine.KismetSystemLibrary:IsValid', 780, -340)
notify = getter(ed, 'JumpSectionNotify', 520, -340)
link(notify, 'JumpSectionNotify', valid, 'Object')
has_notify = branch(ed, 1020, 0)
link(combo, 'then', has_notify, 'execute')
link(valid, 'ReturnValue', has_notify, 'Condition')
link(has_notify, 'else', fail, 'execute')
queue = call(ed, 'JumpSectionForCombo', 1280, -200)
accepted = ed.add_return_node()
accepted.set_node_pos(unreal.IntPoint(1580, -200))
pin(accepted, 'ReturnValue').set_pin_value('true')
link(has_notify, 'then', queue, 'execute')
link(queue, 'then', accepted, 'execute')

# Native code resolves the last desired slot against this current Blueprint state.
g, ed, entry, result = graph('ReadCombatWeaponState')
idx = getter(ed, 'CurWeaponIndex')
weapons = getter(ed, 'EquippedWeapons', 100, 300)
link(idx, 'CurWeaponIndex', result, 'CurrentIndex')
link(weapons, 'EquippedWeapons', result, 'Weapons')
link(entry, 'then', result, 'execute')

g, ed, entry, result = graph('ApplyBufferedWeapon')
set_idx = ed.add_set_member_variable_node('CurWeaponIndex')
set_idx.set_node_pos(unreal.IntPoint(280, 0))
attach = call(ed, 'WeaponAttachMethod', 640, 0)
link(entry, 'then', set_idx, 'execute')
link(entry, 'Index', set_idx, 'CurWeaponIndex')
link(set_idx, 'then', attach, 'execute')
link(entry, 'Index', attach, 'Slot')
link(attach, 'then', result, 'execute')
pin(result, 'ReturnValue').set_pin_value('true')

# All old script/touch callers share the same one-shot request path.
g, ed, entry, result = graph('DoMeleeAttack')
request = call(ed, 'RequestCombatMelee')
link(entry, 'then', request, 'execute')
link(request, 'then', result, 'execute')
link(request, 'ReturnValue', result, 'ReturnValue')

g = BT.get_graph(bp, 'EventGraph')
ed = unreal.BlueprintGraphEditor.get_graph_editor(g)
nodes = {n.get_name(): n for n in BT.find_nodes(g, '')}
attack = nodes['K2Node_EnhancedInputAction_0']
switch = nodes['K2Node_EnhancedInputAction_5']
# Reuse our previous adapter nodes on re-run by finding function calls by name.
for n in list(BT.find_nodes(g, '')):
    if n.get_node_title().replace(' ', '') in ('SetCombatMeleeHeld', 'RequestCombatWeaponSwitch'):
        BT.delete_node(n)
down = call(ed, 'SetCombatMeleeHeld', 920, 2900)
up = call(ed, 'SetCombatMeleeHeld', 920, 3200)
pin(down, 'bHeld').set_pin_value('true')
pin(up, 'bHeld').set_pin_value('false')
disconnect(attack, 'Triggered')
replace(attack, 'Started', down)
replace(attack, 'Completed', up)
replace(attack, 'Canceled', up)
request_switch = call(ed, 'RequestCombatWeaponSwitch', 900, 2300)
custom = next(n for n in BT.find_nodes(g, '') if isinstance(n, unreal.K2Node_CustomEvent)
              and str(n.get_editor_property('custom_function_name')) == 'SwitchWeapon')
replace(custom, 'then', request_switch)
disconnect(switch, 'Triggered')
replace(switch, 'Started', nodes['K2Node_CallFunction_2402'])

BT.compile_blueprint(bp)
assert unreal.EditorAssetLibrary.save_loaded_asset(bp, False)
report = {'asset': PATH, 'graphs': ['TryExecuteBufferedMelee', 'ReadCombatWeaponState', 'ApplyBufferedWeapon', 'DoMeleeAttack'],
          'attack': 'Started -> held+press; Completed/Canceled -> release',
          'switch': 'Started -> SwitchWeapon -> RequestCombatWeaponSwitch',
          'new_art_assets': [], 'backup': str(dst)}
(OUT / 'EditorSetup.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
unreal.log('COMBAT_INPUT_SETUP_DONE')
