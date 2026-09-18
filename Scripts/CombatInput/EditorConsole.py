"""Submit a console command through the project's UE MCP Slate tools."""
import json
import re
import sys
from EditorMCP import run


def invoke(name, arguments):
    response = run({'name': 'call_tool', 'arguments': {
        'toolset_name': 'SlateInspectorToolset.SlateInspectorToolset',
        'tool_name': name, 'arguments': arguments}})
    result = response['result']
    if result.get('isError'):
        raise RuntimeError(result)
    return json.loads(result['content'][0]['text'])['returnValue']


if __name__ == '__main__':
    invoke('Windows', {'action': 'select', 'index': 0})
    invoke('Observe', {'ref': '', 'maxDepth': 50})
    snapshot = invoke('Snapshot', {'ref': '', 'maxDepth': 50})
    if '搜索日志' not in snapshot:
        buttons = re.findall(r'button.*输出日志[^\n]*\[ref=([^\]]+)\]', snapshot)
        assert buttons, 'Output Log button not found in the observed editor'
        invoke('Click', {'ref': buttons[0]})
        snapshot = invoke('Snapshot', {'ref': '', 'maxDepth': 50})
    boxes = re.findall(r'textbox[^\n]*\[ref=([^\]]+)\]', snapshot)
    assert boxes, 'No console textbox found'
    print(invoke('Type', {'ref': boxes[-1], 'text': sys.argv[1], 'submit': True}))
