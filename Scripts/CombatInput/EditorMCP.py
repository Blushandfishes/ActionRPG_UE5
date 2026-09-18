"""Small local MCP transport used by the editor setup/verification workflow.

Reads one MCP tools/call params object from stdin. This speaks only to the
project's configured local UE MCP endpoint; Unreal work runs inside the editor.
"""
import json
import sys
import requests

sys.stdout.reconfigure(encoding='utf-8')
URL = 'http://127.0.0.1:8765/mcp'


def run(params):
    session = requests.Session()
    session.trust_env = False
    headers = {'Accept': 'application/json, text/event-stream',
               'MCP-Protocol-Version': '2025-11-25'}
    init = session.post(URL, json={'jsonrpc': '2.0', 'id': 1, 'method': 'initialize',
        'params': {'protocolVersion': '2025-11-25', 'capabilities': {},
                   'clientInfo': {'name': 'ActionRPG-input-workflow', 'version': '1'}}},
        headers=headers, timeout=15)
    init.raise_for_status()
    headers['Mcp-Session-Id'] = init.headers['Mcp-Session-Id']
    session.post(URL, json={'jsonrpc': '2.0', 'method': 'notifications/initialized'},
                 headers=headers, timeout=15).raise_for_status()
    with session.post(URL, json={'jsonrpc': '2.0', 'id': 2, 'method': 'tools/call',
                                'params': params}, headers=headers, stream=True, timeout=55) as response:
        response.raise_for_status()
        if 'text/event-stream' in response.headers.get('Content-Type', ''):
            for line in response.iter_lines(chunk_size=1):
                if line.startswith(b'data: '):
                    value = json.loads(line[6:])
                    if value.get('id') == 2:
                        return value
            raise RuntimeError('UE MCP returned no result')
        return response.json()


if __name__ == '__main__':
    result = run(json.load(sys.stdin))
    print(json.dumps(result, ensure_ascii=False))
