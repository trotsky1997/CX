# SPDX-License-Identifier: Apache-2.0
"""Exercise address breakpoints in an owned Linux CXDBG terminal session."""
import argparse
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import threading
import time


CHILD = r'''#include <cstdio>

extern "C" __attribute__((noinline)) int cxdbg_terminal_site(int value) {
    std::printf("value=%d\n", value);
    std::fflush(stdout);
    return value + 1;
}

int main() {
    const int first = cxdbg_terminal_site(2);
    const int second = cxdbg_terminal_site(7);
    return first == 3 && second == 8 ? 0 : 1;
}
'''

TIMEOUT = 20


class Terminal:
    def __init__(self, executable, child, directory):
        self.process = subprocess.Popen(
            [str(executable), '--cwd', str(directory), str(child)],
            cwd=directory, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, start_new_session=True, bufsize=0)
        self.condition = threading.Condition()
        self.output = {'stdout': bytearray(), 'stderr': bytearray()}
        self.read_errors = []
        self.threads = []
        for name in self.output:
            thread = threading.Thread(target=self._read, args=(name,), daemon=True)
            thread.start()
            self.threads.append(thread)

    def _read(self, name):
        stream = getattr(self.process, name)
        try:
            while True:
                chunk = os.read(stream.fileno(), 4096)
                if not chunk:
                    break
                with self.condition:
                    self.output[name].extend(chunk)
                    self.condition.notify_all()
        except (OSError, ValueError) as error:
            with self.condition:
                self.read_errors.append(str(error))
        finally:
            with self.condition:
                self.condition.notify_all()

    def transcript(self):
        with self.condition:
            return {name: data.decode('utf-8', 'replace')
                    for name, data in self.output.items()}

    def mark(self):
        with self.condition:
            return {name: len(data) for name, data in self.output.items()}

    def wait_for(self, pattern, start=None):
        # Debugger diagnostics may share a stream with program output.
        regex = re.compile(pattern, re.IGNORECASE)
        deadline = time.monotonic() + TIMEOUT
        with self.condition:
            while True:
                for name, data in self.output.items():
                    offset = start[name] if start else 0
                    match = regex.search(bytes(data[offset:]).decode('utf-8', 'replace'))
                    if match:
                        return
                remaining = deadline - time.monotonic()
                if remaining <= 0 or self.process.poll() is not None:
                    raise AssertionError(f'Missing {pattern!r}; status={self.process.poll()}; '
                                         f'output={self.transcript()}')
                self.condition.wait(min(remaining, 0.2))

    def command(self, command):
        try:
            self.process.stdin.write((command + '\n').encode('ascii'))
            self.process.stdin.flush()
        except (BrokenPipeError, OSError) as error:
            raise AssertionError(f'Cannot send {command!r}: {self.transcript()}') from error

    def close(self):
        # The session contains only the debugger and its launched fixture.
        try:
            os.killpg(self.process.pid, signal.SIGTERM)
        except ProcessLookupError:
            pass
        try:
            self.process.wait(timeout=3)
        except subprocess.TimeoutExpired:
            pass
        try:
            os.killpg(self.process.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        self.process.wait(timeout=3)
        for thread in self.threads:
            thread.join(timeout=1)
        for stream in (self.process.stdin, self.process.stdout, self.process.stderr):
            stream.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cxdbg', required=True, type=Path)
    parser.add_argument('--cxx', required=True, type=Path)
    parser.add_argument('--nm', required=True, type=Path)
    parser.add_argument('--directory', required=True, type=Path)
    opt = parser.parse_args()
    if not sys.platform.startswith('linux'):
        parser.error('This test requires Linux ELF debugging')
    root = opt.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / 'cxdbg-terminal-breakpoint-fixture.cpp'
    child = root / 'cxdbg-terminal-breakpoint-fixture'
    source.write_text(CHILD, encoding='utf-8')
    # A fixed-address ELF makes the nm address usable directly at runtime.
    subprocess.run([str(opt.cxx.resolve()), '-g', '-O0', '-fno-pie', '-no-pie',
                    str(source), '-o', str(child)], cwd=root, check=True, timeout=60)
    symbols = subprocess.run([str(opt.nm.resolve()), '-n', str(child)], cwd=root,
                             check=True, capture_output=True, text=True, timeout=10).stdout
    matches = re.findall(r'^\s*([0-9a-fA-F]+)\s+[Tt]\s+cxdbg_terminal_site\s*$',
                         symbols, re.MULTILINE)
    if len(matches) != 1:
        raise AssertionError(f'Expected one fixture text symbol, found {matches!r}')
    address = hex(int(matches[0], 16))
    address_pattern = r'0x0*' + format(int(matches[0], 16), 'x') + r'\b'
    session = Terminal(opt.cxdbg.resolve(), child, root)
    try:
        session.wait_for(r'cxdbg>\s*')
        mark = session.mark()
        session.command('break ' + address)
        session.wait_for(r'Breakpoint set at\s+' + address_pattern, mark)
        mark = session.mark()
        session.command('breakpoints')
        session.wait_for(address_pattern, mark)
        mark = session.mark()
        session.command('continue')
        session.wait_for(r'\[stopped: breakpoint', mark)
        mark = session.mark()
        session.command('continue')
        session.wait_for(r'\[stopped: breakpoint', mark)
        mark = session.mark()
        session.command('delete ' + address)
        session.wait_for(r'Breakpoint removed at\s+' + address_pattern, mark)
        mark = session.mark()
        session.command('continue')
        session.wait_for(r'\[exited 0\]', mark)
        status = session.process.wait(timeout=TIMEOUT)
        for thread in session.threads:
            thread.join(timeout=2)
            if thread.is_alive():
                raise AssertionError('Output stream did not close')
        output = session.transcript()
        assert status == 0, (status, output)
        assert not session.read_errors, session.read_errors
        assert output['stdout'].count('value=2\n') == 1, output
        assert output['stdout'].count('value=7\n') == 1, output
    finally:
        session.close()


if __name__ == '__main__':
    main()
