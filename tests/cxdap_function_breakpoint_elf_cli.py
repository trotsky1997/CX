# SPDX-License-Identifier: Apache-2.0
"""Exercise owned ELF function breakpoints through a local DAP session."""
import argparse
from pathlib import Path
import platform
import subprocess
import sys

from cxdap_elf_source_breakpoint_cli import CHILD, Session


FUNCTION = 'cxdap_elf_source_site'
UNKNOWN = 'cxdap_nonexistent_function'


def set_functions(session, names):
    return session.request('setFunctionBreakpoints', {
        'breakpoints': [{'name': name} for name in names]
    })['breakpoints']


def check_stop(session, breakpoint_id, source):
    stop = session.stopped()
    assert breakpoint_id in stop.get('hitBreakpointIds', []), stop
    frames = session.request('stackTrace', {'threadId': stop['threadId']})['stackFrames']
    assert frames, stop
    frame = frames[0]
    assert frame.get('cxdbg', {}).get('functionName') == FUNCTION, frame
    descriptor = frame.get('source', {})
    recorded = descriptor.get('path') or descriptor.get('adapterData', {}).get('recordedPath')
    assert recorded and Path(recorded).resolve() == source, frame
    return stop['threadId']


def main():
    if sys.platform != 'linux' or platform.machine().lower() not in ('x86_64', 'amd64'):
        raise SystemExit('This test requires Linux x86-64')
    parser = argparse.ArgumentParser()
    parser.add_argument('--cxdap', required=True, type=Path)
    parser.add_argument('--cxx', required=True, type=Path)
    parser.add_argument('--directory', required=True, type=Path)
    parser.add_argument('--pie', choices=('fixed', 'pie'), required=True)
    parser.add_argument('--transport', choices=('stdio', 'ipc'), default='stdio')
    opt = parser.parse_args()
    root = opt.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / 'cxdap-elf-function.cpp'
    source.write_text(CHILD, encoding='utf8')
    program = root / ('cxdap-elf-function-' + opt.pie)
    flags = ['-fPIE', '-pie'] if opt.pie == 'pie' else ['-fno-pie', '-no-pie']
    subprocess.run([str(opt.cxx.resolve()), '-std=c++17', '-g', '-gdwarf-5',
                    '-O0', *flags, str(source), '-o', str(program)],
                   cwd=root, check=True, timeout=60)

    session = Session(opt.cxdap.resolve(), root, opt.transport)
    try:
        capabilities = session.request('initialize', {
            'adapterID': 'cxdap', 'linesStartAt1': True, 'pathFormat': 'path'})
        assert capabilities.get('supportsFunctionBreakpoints') is True, capabilities
        launch = session.send('launch', {
            'program': str(program), 'cwd': str(root), 'stopOnEntry': False})
        names = [FUNCTION, UNKNOWN]
        deferred = set_functions(session, names)
        assert len(deferred) == 2, deferred
        assert all(not point.get('verified') for point in deferred), deferred
        ids = [point['id'] for point in deferred]
        assert len(set(ids)) == len(ids), deferred
        configuration = session.send('configurationDone')
        session.response(launch)
        session.response(configuration)

        first_thread = check_stop(session, ids[0], source)
        changes = [message['body']['breakpoint'] for message in session.observed
                   if message.get('event') == 'breakpoint'
                   and message.get('body', {}).get('reason') == 'changed']
        assert any(point.get('id') == ids[0] and point.get('verified') is True
                   for point in changes), changes
        assert not any(point.get('id') == ids[1] and point.get('verified') is True
                       for point in changes), changes

        # Replacing the list while stopped preserves the existing function ID.
        replacement = set_functions(session, names)
        assert len(replacement) == 2, replacement
        assert [point['id'] for point in replacement] == ids, replacement
        assert replacement[0]['verified'] is True, replacement
        assert replacement[1]['verified'] is False, replacement
        session.request('continue', {'threadId': first_thread})
        second_thread = check_stop(session, ids[0], source)
        assert set_functions(session, []) == []
        session.request('continue', {'threadId': second_thread})
        terminal = session.wait_for(lambda message: message.get('type') == 'event'
                                    and message.get('event') in ('stopped', 'exited'))
        assert terminal['event'] == 'exited', terminal
        assert terminal['body']['exitCode'] == 0, terminal
        session.wait_for(lambda message: message.get('event') == 'terminated')
        stops = [message for message in session.observed if message.get('event') == 'stopped']
        assert len(stops) == 2, stops
        output = ''.join(message['body'].get('output', '') for message in session.observed
                         if message.get('event') == 'output'
                         and message.get('body', {}).get('category') == 'stdout')
        assert output.replace('\r\n', '\n') == 'value=5\nvalue=15\n', output
        assert session.process.wait(timeout=15) == 0, bytes(session.stderr).decode('utf8', 'replace')
    finally:
        session.close()


if __name__ == '__main__':
    main()
