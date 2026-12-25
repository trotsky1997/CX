#!/usr/bin/env python3
"""Inspect actual process mappings after a core-profile ELF interpreter lookup."""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile

from core_namespace_loader import ALIAS, LOADER, make


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--loader', type=Path, required=True)
    p.add_argument('--libc', type=Path, required=True)
    p.add_argument('--cat', type=Path, required=True)
    args = p.parse_args()
    with tempfile.TemporaryDirectory(prefix='core-loader-trace-') as tmp:
        tree = Path(tmp).resolve()
        target = tree / LOADER
        target.parent.mkdir(parents=True)
        shutil.copy2(args.loader, target)
        shutil.copy2(args.libc, target.parent / 'libc.so.6')
        bin_dir = tree / 'sdk/usr/bin'
        bin_dir.mkdir()
        shutil.copy2(args.cat, bin_dir / 'cat')
        command = ['bwrap', '--die-with-parent', '--ro-bind', str(tree / 'sdk/usr'), '/usr',
                   '--symlink', 'usr/lib64', '/lib64', '--symlink', 'usr/lib', '/lib',
                   '--dev', '/dev', '--proc', '/proc', '--', '/usr/bin/cat', '/proc/self/maps']
        before = subprocess.run(command, capture_output=True, text=True)
        assert before.returncode and 'execvp' in before.stderr and 'No such file' in before.stderr, before
        assert ALIAS in make({LOADER: {'executable': True}}, tree)
        child = subprocess.run(command, capture_output=True, text=True, check=True)
        mapped = {line.split()[-1] for line in child.stdout.splitlines()}
        for path in ('/usr/bin/cat', '/usr/lib/ld-linux-x86-64.so.2', '/usr/lib/libc.so.6'):
            assert path in mapped, (path, mapped)
        print('PASS: controlled missing interpreter rejected; real process mapped bundled loader, libc and executable')


if __name__ == '__main__':
    main()
