# SPDX-License-Identifier: Apache-2.0
"""Exercise ELF source logpoints through a local DAP session."""
import argparse
from pathlib import Path
import platform
import subprocess
import sys

from cxdap_elf_source_breakpoint_cli import Session
from cxdap_owned_dwarf_scalar_locals_cli import CHILD


LOG_MESSAGE = 'item={signed_value} {{literal}} {missing}'


def response_for(session, seq):
    return session.wait_for(lambda message: message.get('type') == 'response'
                            and message.get('request_seq') == seq)


def set_breakpoints(session, source, breakpoints):
    return session.request('setBreakpoints', {
        'source': {'path': str(source)}, 'breakpoints': breakpoints,
        'sourceModified': False})


def start_session(opt, root, source, executable, breakpoints, stop_on_entry=False):
    session = Session(opt.cxdap.resolve(), root, opt.transport)
    try:
        initialized = session.request('initialize', {
            'adapterID': 'cxdap', 'clientID': 'cxdap-logpoint-elf-cli',
            'linesStartAt1': True, 'columnsStartAt1': True, 'pathFormat': 'path'})
        assert initialized.get('supportsLogPoints') is True, initialized
        launch = session.send('launch', {
            'program': str(executable), 'cwd': str(root), 'stopOnEntry': stop_on_entry})
        session.wait_for(lambda message: message.get('event') == 'initialized')
        installed = set_breakpoints(session, source, breakpoints)
        assert len(installed.get('breakpoints', [])) == len(breakpoints), installed
        configuration = session.send('configurationDone')
        session.response(launch)
        session.response(configuration)
        return session, installed
    except BaseException:
        session.close()
        raise


def finish(session, expected, stops=0):
    terminal = session.wait_for(
        lambda message: message.get('type') == 'event'
        and message.get('event') in ('stopped', 'exited'), timeout=10)
    assert terminal.get('event') == 'exited', session.observed
    assert terminal.get('body', {}).get('exitCode') == 0, terminal
    session.wait_for(lambda message: message.get('event') == 'terminated')
    status = session.process.wait(timeout=10)
    assert status == 0, (status, bytes(session.stderr).decode('utf8', 'replace'))
    console = [message['body']['output'] for message in session.observed
               if message.get('event') == 'output'
               and message.get('body', {}).get('category') == 'console']
    assert console == expected, (console, session.observed)
    stopped = [message for message in session.observed if message.get('event') == 'stopped']
    assert len(stopped) == stops, stopped


def main():
    if sys.platform != 'linux' or platform.machine().lower() not in ('x86_64', 'amd64'):
        raise SystemExit('This test requires Linux x86-64')
    parser = argparse.ArgumentParser()
    parser.add_argument('--cxdap', required=True, type=Path)
    parser.add_argument('--cxx', required=True, type=Path)
    parser.add_argument('--directory', required=True, type=Path)
    parser.add_argument('--transport', choices=('stdio', 'ipc'), default='stdio')
    opt = parser.parse_args()
    root = opt.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / 'cxdap-logpoint-elf.cpp'
    executable = root / 'cxdap-logpoint-elf'
    source.write_text(CHILD, encoding='utf8')
    line = next(i for i, text in enumerate(CHILD.splitlines(), 1)
                if '// Scalar breakpoint' in text)
    subprocess.run([str(opt.cxx.resolve()), '-gdwarf-4',
                    '-O0', '-fno-omit-frame-pointer', '-mno-red-zone', '-fPIE', '-pie',
                    str(source), '-o', str(executable)],
                   cwd=root.parent, check=True, timeout=60)

    session, _ = start_session(opt, root, source, executable,
                               [{'line': line, 'logMessage': LOG_MESSAGE}])
    try:
        finish(session, ['item=-37 {literal} <unavailable>\n',
                         'item=-48 {literal} <unavailable>\n'])
    finally:
        session.close()

    session, _ = start_session(opt, root, source, executable, [], stop_on_entry=True)
    try:
        entry = session.event('stopped')
        assert entry['reason'] == 'entry', entry
        for message in ('item={signed_value', 'item={signed_value = 20}'):
            seq = session.send('setBreakpoints', {
                'source': {'path': str(source)},
                'breakpoints': [{'line': line, 'logMessage': message}],
                'sourceModified': False})
            rejected = response_for(session, seq)
            assert rejected.get('success') is False, rejected
        installed = set_breakpoints(session, source, [{
            'line': line, 'logMessage': LOG_MESSAGE, 'hitCondition': '2'}])
        points = installed['breakpoints']
        assert len(points) == 1 and points[0].get('verified') is True, installed
        session.request('continue', {'threadId': entry['threadId']})
        finish(session, ['item=-48 {literal} <unavailable>\n'], stops=1)
    finally:
        session.close()

    session, installed = start_session(opt, root, source, executable, [
        {'line': line, 'logMessage': 'same instruction'},
        {'line': line, 'hitCondition': '2'},
    ])
    try:
        stop = session.stopped()
        assert stop['hitBreakpointIds'] == [installed['breakpoints'][1]['id']], stop
        session.request('continue', {'threadId': stop['threadId']})
        finish(session, ['same instruction\n', 'same instruction\n'], stops=1)
    finally:
        session.close()


if __name__ == '__main__':
    main()
