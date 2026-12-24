# SPDX-License-Identifier: Apache-2.0
"""Exercise owned ELF and Windows PE/PDB function breakpoint hit counts."""
import argparse
from pathlib import Path
import platform
import subprocess
import sys

from cxdap_elf_source_breakpoint_cli import CHILD, Session


FUNCTION = 'cxdap_elf_source_site'
WINDOWS_FUNCTION = 'cxdap_pdb_hit_site'
WINDOWS_CHILD = r'''extern "C" __declspec(noinline) int cxdap_pdb_hit_site(int input) {
    volatile int result = input * 2 + 1;
    return result;
}

extern "C" int mainCRTStartup() {
    const int first = cxdap_pdb_hit_site(2);
    const int second = cxdap_pdb_hit_site(7);
    const int third = cxdap_pdb_hit_site(9);
    return first == 5 && second == 15 && third == 19 ? 0 : 1;
}
'''


def main():
    windows = sys.platform == 'win32'
    if not windows and (sys.platform != 'linux' or platform.machine().lower() not in ('x86_64', 'amd64')):
        raise SystemExit('This test requires Windows or Linux x86-64')
    parser = argparse.ArgumentParser()
    parser.add_argument('--cxdap', required=True, type=Path)
    parser.add_argument('--cxx', required=True, type=Path)
    parser.add_argument('--directory', required=True, type=Path)
    parser.add_argument('--pie', choices=('fixed', 'pie'))
    parser.add_argument('--transport', choices=('stdio', 'ipc'), default='stdio')
    opt = parser.parse_args()
    if windows and (opt.pie is not None or opt.transport != 'stdio'):
        parser.error('Windows PE/PDB requires stdio and no --pie')
    if not windows and opt.pie is None:
        parser.error('Linux requires --pie')
    root = opt.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    if windows:
        function = WINDOWS_FUNCTION
        source = root / 'cxdap-pdb-function-hit-count.cpp'
        program = root / 'cxdap-pdb-function-hit-count.exe'
        pdb = root / 'cxdap-pdb-function-hit-count.pdb'
        obj = source.with_suffix('.obj')
        source.write_text(WINDOWS_CHILD, encoding='utf8')
        compiler = opt.cxx.resolve()
        linker = compiler.with_name('lld-link.exe')
        subprocess.run([str(compiler), '/nologo', '/c', '/Z7', '/Od', '/GS-',
                        '/clang:--target=x86_64-pc-windows-msvc', '/Fo' + str(obj), str(source)],
                       cwd=root, check=True, timeout=60)
        subprocess.run([str(linker), '/nologo', '/machine:x64', '/nodefaultlib',
                        '/subsystem:console', '/entry:mainCRTStartup', '/debug:full',
                        '/out:' + str(program), '/pdb:' + str(pdb), str(obj)],
                       cwd=root, check=True, timeout=60)
        expected_output = ''
    else:
        function = FUNCTION
        source = root / 'cxdap-elf-function-hit-count.cpp'
        source.write_text(CHILD, encoding='utf8')
        program = root / ('cxdap-elf-function-hit-count-' + opt.pie)
        flags = ['-fPIE', '-pie'] if opt.pie == 'pie' else ['-fno-pie', '-no-pie']
        command = [str(opt.cxx.resolve()), '-std=c++17', '-g', '-gdwarf-5',
                   '-O0', *flags, str(source), '-o', str(program)]
        expected_output = 'value=5\nvalue=15\n'
        subprocess.run(command, cwd=root, check=True, timeout=60)

    session = Session(opt.cxdap.resolve(), root, opt.transport)
    try:
        capabilities = session.request('initialize', {
            'adapterID': 'cxdap', 'linesStartAt1': True, 'pathFormat': 'path'})
        assert capabilities.get('supportsFunctionBreakpoints') is True, capabilities
        assert capabilities.get('supportsHitConditionalBreakpoints') is True, capabilities

        for value in ('', '0', '-1', '+2', 'two', '2.5', ' 2', '2 ', '18446744073709551616', 2, None):
            seq = session.send('setFunctionBreakpoints', {
                'breakpoints': [{'name': function, 'hitCondition': value}]})
            response = session.wait_for(
                lambda m: m.get('type') == 'response' and m.get('request_seq') == seq)
            assert response.get('success') is False, (value, response)

        launch_arguments = {'program': str(program), 'cwd': str(root), 'stopOnEntry': False}
        if windows:
            launch_arguments['symbolFile'] = str(pdb)
        launch = session.send('launch', launch_arguments)
        deferred = session.request('setFunctionBreakpoints', {
            'breakpoints': [{'name': function, 'hitCondition': '2'}]})['breakpoints']
        assert len(deferred) == 1 and not deferred[0]['verified'], deferred
        breakpoint_id = deferred[0]['id']
        assert isinstance(breakpoint_id, int) and breakpoint_id > 0, deferred
        configuration = session.send('configurationDone')
        session.response(launch)
        session.response(configuration)

        stop = session.stopped()
        assert stop.get('hitBreakpointIds') == [breakpoint_id], stop
        changes = [m['body']['breakpoint'] for m in session.observed
                   if m.get('event') == 'breakpoint' and m.get('body', {}).get('reason') == 'changed']
        assert any(p.get('id') == breakpoint_id and p.get('verified') is True for p in changes), changes
        frames = session.request('stackTrace', {'threadId': stop['threadId']})['stackFrames']
        assert frames and frames[0].get('cxdbg', {}).get('functionName') == function, frames
        cleared = session.request('setFunctionBreakpoints', {'breakpoints': []})
        assert cleared['breakpoints'] == [], cleared
        session.request('continue', {'threadId': stop['threadId']})
        terminal = session.wait_for(lambda m: m.get('type') == 'event'
                                    and m.get('event') in ('stopped', 'exited'))
        assert terminal['event'] == 'exited', terminal
        assert terminal['body']['exitCode'] == 0, terminal
        session.wait_for(lambda m: m.get('event') == 'terminated')
        stops = [m for m in session.observed if m.get('event') == 'stopped']
        assert len(stops) == 1, stops
        stdout = ''.join(m['body'].get('output', '') for m in session.observed
                         if m.get('event') == 'output' and m.get('body', {}).get('category') == 'stdout')
        assert stdout.replace('\r\n', '\n') == expected_output, stdout
        assert session.process.wait(timeout=15) == 0, bytes(session.stderr).decode('utf8', 'replace')
    finally:
        session.close()


if __name__ == '__main__':
    main()
