#!/usr/bin/env python3
"""Test MCP SSH commands, independent PTY lifecycle, transfers and failure boundaries.

All SSH/SCP invocations use harmless local fake binaries and isolated profiles.
"""
import json
import os
from pathlib import Path
import select
import shutil
import subprocess
import sys
import tempfile
import time

mcp_binary = sys.argv[1]


def get_answer(stream, timeout=8):
    ready, _, _ = select.select([stream], [], [], timeout)
    assert ready, 'MCP server failed to reply'
    line = stream.readline()
    assert line, 'MCP server unexpectedly exited'
    return json.loads(line)


def call(proc, number, name, arguments):
    message = {"jsonrpc": "2.0", "id": number, "method": "tools/call",
               "params": {"name": name, "arguments": arguments}}
    proc.stdin.write(json.dumps(message) + "\n")
    proc.stdin.flush()
    reply = get_answer(proc.stdout, 10)
    assert reply["id"] == number, reply
    body = reply["result"]
    content = body["content"][0]["text"]
    try:
        content = json.loads(content)
    except (json.JSONDecodeError, ValueError):
        pass
    return body["isError"], content


with tempfile.TemporaryDirectory(prefix="remmina-mcp-ops-") as folder:
    root = Path(folder)
    (root / 'config').mkdir()
    (root / 'data' / 'remmina').mkdir(parents=True)
    profile = root / 'data/remmina/key.remmina'
    profile.write_text('[remmina]\nname=Remote Ops Test\nserver=example.invalid:2222\n'
                       'protocol=SSH\nusername=agent\nssh_auth=1\n', encoding='utf8')
    password = root / 'data/remmina/password.remmina'
    password.write_text('[remmina]\nname=Missing Wallet Password\nserver=example.invalid\n'
                        'protocol=SSH\nusername=agent\nssh_auth=0\npassword=.\n')
    fake = root / 'fake-ssh'
    fake.write_text('#!/usr/bin/env python3\n'
                    'import json, sys, time\n'
                    'if "-tt" in sys.argv:\n'
                    '    print("PTY_READY", flush=True)\n'
                    '    for line in sys.stdin:\n'
                    '        print("ECHO:" + line.strip(), flush=True)\n'
                    'else:\n'
                    '    command = sys.argv[-1]\n'
                    '    if command == "sleep_fake":\n'
                    '        time.sleep(5)\n'
                    '    elif command == "overflow_fake":\n'
                    '        print("X" * 350000, flush=True)\n'
                    '    else:\n'
                    '        print(json.dumps({"argv": sys.argv[1:]}, ensure_ascii=False), flush=True)\n')
    fake.chmod(0o700)
    scp = root / 'fake-scp'
    scp.write_text('#!/usr/bin/env python3\n'
                   'import json, sys\n'
                   'print(json.dumps({"argv": sys.argv[1:]}, ensure_ascii=False))\n')
    scp.chmod(0o700)
    env = dict(os.environ, HOME=str(root), XDG_CONFIG_HOME=str(root / 'config'),
               XDG_DATA_HOME=str(root / 'data'), REMMINA_QT_SSH=str(fake),
               REMMINA_QT_SCP=str(scp))
    env.pop('DISPLAY', None)
    env.pop('WAYLAND_DISPLAY', None)
    env['DBUS_SESSION_BUS_ADDRESS'] = 'unix:path=/nonexistent-remmina-test-bus'
    env['REMMINA_QT_HEADLESS_PTY'] = '1'
    if sys.platform.startswith("linux"):
        # A staged helper and private bus distinguish install failures, a missing
        # desktop session and an inaccessible entry without using a real wallet.
        staged = root / 'remmina-qt-mcp'
        shutil.copy2(mcp_binary, staged)
        helper = root / 'remmina-qt-askpass'
        files = root / 'data/remmina/files.remmina'
        files.write_text('[remmina]\nname=Private fixture\nserver=example.invalid\n'
                         'protocol=SFTP\nssh_auth=5\npassword=.\n')

        def check_failure(reason, prefix=()):
            wire = json.dumps({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                               "params": {"name": "sftp_ls", "arguments": {"profile": str(files)}}})
            run = subprocess.run([*prefix, staged], env=env, input=wire + '\n',
                                 capture_output=True, text=True, timeout=8, check=True)
            body = json.loads(run.stdout)['result']
            error = body['structuredContent']
            assert body['isError'] and not error['ok'] and error['reason_code'] == reason, body
            assert error['error'] == body['content'][0]['text']
            assert all(term in error['error'] for term in
                       ('saved password unavailable', 'session_open', 'session_open_status', 'tab_list'))
            assert str(files) not in run.stdout and 'example.invalid' not in run.stdout

        check_failure('credential_helper_unavailable')
        helper.write_text('#!/bin/sh\nexit 1\n')
        helper.chmod(0o600)
        check_failure('credential_helper_unavailable')
        helper.chmod(0o700)
        check_failure('desktop_bus_unavailable')
        if shutil.which('dbus-run-session'):
            bus = Path(__file__).with_name('isolated-wallet-bus.conf').resolve()
            check_failure('credential_unavailable', ['dbus-run-session', f'--config-file={bus}', '--'])

    proc = subprocess.Popen([mcp_binary], env=env, stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, bufsize=1)
    try:
        # Use one live server for all requests so that PTY state persists.
        proc.stdin.write(json.dumps({"jsonrpc": "2.0", "id": 1, "method": "initialize",
                                     "params": {"protocolVersion": "2025-06-18"}}) + '\n')
        proc.stdin.write(json.dumps({"jsonrpc": "2.0", "id": 2, "method": "tools/list"}) + '\n')
        proc.stdin.flush()
        initialized = get_answer(proc.stdout)
        assert "FlpyLink" in initialized['result']['instructions']
        listed = get_answer(proc.stdout)['result']['tools']
        names = {t['name'] for t in listed}
        expected = {'ssh_exec', 'ssh_pty_start', 'ssh_pty_read', 'ssh_pty_write', 'ssh_pty_close',
                    'sftp_ls', 'sftp_stat', 'sftp_cat', 'sftp_mkdir', 'sftp_rm', 'sftp_cp', 'sftp_mv',
                    'sftp_get', 'sftp_put'}
        assert expected <= names, names
        assert all(t['description'] and t['inputSchema'] for t in listed)
        n = 3
        def request(name, args):
            global n
            failed, data = call(proc, n, name, args)
            n += 1
            return failed, data

        failed, listing = request('sftp_ls', {'profile': str(profile)})
        assert not failed, listing
        assert json.loads(listing['output'])['argv'][-1] == "ls -la -- '.'"
        failed, payload = request('ssh_exec', {'profile': str(profile), 'command': 'uname -a'})
        assert not failed and payload['exit_code'] == 0, payload
        assert json.loads(payload['output'])['argv'][-1] == 'uname -a', payload
        failed, payload = request('ssh_exec', {'profile': str(password), 'command': 'id'})
        assert failed and 'saved password unavailable' in payload, payload
        failed, payload = request('ssh_exec', {'profile': str(profile),
                                              'command': 'sleep_fake', 'timeout_ms': 1000})
        assert failed and payload['timed_out'] is True, payload
        failed, payload = request('ssh_exec', {'profile': str(profile), 'command': 'overflow_fake'})
        assert failed and payload['truncated'] is True, payload
        assert len(payload['output']) <= 256 * 1024

        for name, args, expected_end in [
            ('sftp_ls', {'path': 'two words'}, "ls -la -- 'two words'"),
            ('sftp_stat', {'path': '/a b'}, "stat -- '/a b'"),
            ('sftp_cat', {'path': "a' ; echo injection"}, "cat -- 'a'\\'' ; echo injection'"),
            ('sftp_mkdir', {'path': '/tmp/new'}, "mkdir -p -- '/tmp/new'"),
            ('sftp_rm', {'path': '/tmp/file'}, "rm -- '/tmp/file'"),
            ('sftp_cp', {'source': '/from', 'destination': '/to'}, "cp -a -- '/from' '/to'"),
            ('sftp_mv', {'source': '/from', 'destination': '/to'}, "mv -- '/from' '/to'"),
        ]:
            failed, payload = request(name, {'profile': str(profile), **args})
            assert not failed, (name, payload)
            assert json.loads(payload['output'])['argv'][-1] == expected_end, (name, payload)

        for name, args, expected_ends in [
            ('sftp_get', {'source': '/remote/a', 'destination': '/local/d'},
             ['example.invalid:/remote/a', '/local/d']),
            ('sftp_put', {'source': '/local/u', 'destination': '/remote/b'},
             ['/local/u', 'example.invalid:/remote/b']),
        ]:
            failed, payload = request(name, {'profile': str(profile), **args})
            assert not failed, (name, payload)
            assert json.loads(payload['output'])['argv'][-2:] == expected_ends, payload

        failed, payload = request('ssh_pty_start', {'profile': str(profile)})
        assert not failed, payload
        pid = payload['session_id']
        deadline = time.monotonic() + 3
        output = ''
        while time.monotonic() < deadline and 'PTY_READY' not in output:
            failed, data = request('ssh_pty_read', {'session_id': pid})
            assert not failed, data
            output += data['output']
            time.sleep(0.04)
        assert 'PTY_READY' in output, output
        failed, data = request('ssh_pty_write', {'session_id': pid, 'text': 'hello agent\n'})
        assert not failed, data
        deadline = time.monotonic() + 3
        output = ''
        while time.monotonic() < deadline and 'ECHO:hello agent' not in output:
            failed, data = request('ssh_pty_read', {'session_id': pid})
            assert not failed, data
            output += data['output']
            time.sleep(0.04)
        assert 'ECHO:hello agent' in output, output
        failed, data = request('ssh_pty_close', {'session_id': pid})
        assert not failed, data
        failed, data = request('ssh_pty_read', {'session_id': pid})
        assert failed, data
    finally:
        proc.stdin.close()
        try:
            proc.wait(timeout=4)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
        if proc.returncode:
            raise AssertionError(f'MCP exited {proc.returncode}: {proc.stderr.read()}')

print('MCP remote SSH/SFTP operations and PTY regression passed')
