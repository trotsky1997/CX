#!/usr/bin/env python3
"""Conservative GC for development-hub owned scratch, stdlib only.

Stable API: plan(state_dir, runs, now, retention_seconds) -> JSON dictionary;
apply(state_dir, plan, current_runs) -> JSON dictionary. Planning never writes.
The hub must serialize apply with its run/review/artifact state transaction and
pass that transaction's current_runs; this module does not read the hub database.

Only state/runs/<id>/scratch is eligible. The hub must have created the regular
file state/runs/<id>/.dev-hub-owner.json, with exactly bound fields:
  {"format":"cx.dev-hub.run-owner/1", "run_id":ID, "nonce":32_LOWER_HEX}
Extra marker metadata is allowed and covered by its exact raw-byte digest.
Do not create a marker retroactively to authorize unregistered directories.

Only accepted/rejected, unprotected runs past retention qualify. All artifacts
are protected, whether required or optional; relative artifact paths are relative
to run.work_dir. Register every receipt/log as an artifact, outside scratch.
Additionally, receipt/log/stdout/stderr and recognizable source/SDK/cache names
inside scratch preserve the entire tree. Any link, reparse point, special file, missing/changed marker,
ambiguous run, oversized tree, or inaccessible input preserves that tree.

Plan schema cx.dev-hub.gc-plan/1: plan_id (SHA256 of remaining canonical JSON),
platform, state_dir, state_identity, created_at, retention_seconds, candidates,
retained, totals. Each candidate has id, run snapshot, marker, manifest and
file/byte counts. Apply schema cx.dev-hub.gc-apply/1 reports staged/deleted/skipped,
residual and exact deleted-file/byte totals. It never claims residual cleanup.

Linux uses openat/O_NOFOLLOW, pinned directory FDs, renameat2(NOREPLACE), and
unlinkat/rmdir. Windows uses native pinned handles without FILE_SHARE_DELETE,
OPEN_REPARSE_POINT, handle rename/disposition; no shell or recursive path delete.
Children are released before staging, then reopened and fully revalidated in
trash before deleting. No file outside the pinned staged tree is removed.
The hub's terminal-run ownership rule must exclude writers; on POSIX unrelated
writers do not honor advisory ownership. Changed contents/names are rejected at
each check, but this is not a general-purpose hostile-writer filesystem service.
"""
from __future__ import annotations

import ctypes
import hashlib
import json
import math
import os
from pathlib import Path
import re
import secrets
import stat
import time

OWNER_NAME = '.dev-hub-owner.json'
OWNER_FORMAT = 'cx.dev-hub.run-owner/1'
PLAN_FORMAT = 'cx.dev-hub.gc-plan/1'
APPLY_FORMAT = 'cx.dev-hub.gc-apply/1'
MAX_ENTRIES = 4096
MAX_FILE_BYTES = 256 * 1024 * 1024
MAX_TREE_BYTES = 512 * 1024 * 1024
_ID = re.compile(r'[A-Za-z0-9][A-Za-z0-9_.-]{0,95}\Z')
_NONCE = re.compile(r'[0-9a-f]{32}\Z')


class _Guard(ValueError):
    pass


def _digest(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(',', ':'),
                                     ensure_ascii=True, allow_nan=False).encode()).hexdigest()


def _path(value):
    if not isinstance(value, (str, os.PathLike)) or not str(value) or '\0' in str(value):
        raise _Guard('invalid path')
    return Path(os.path.abspath(value))


def _state(value):
    path = _path(value)
    if os.name == 'nt' and (not re.match(r'^[A-Za-z]:\\', str(path))):
        raise _Guard('GC supports local absolute Windows state directories only')
    return path


def _id(value):
    if not isinstance(value, str) or not _ID.fullmatch(value):
        raise _Guard('invalid run id')
    return value


def _number(value):
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value):
        raise _Guard('expected finite numeric timestamp/duration')
    return float(value)


def _run(value):
    if not isinstance(value, dict):
        raise _Guard('run must be an object')
    identifier = _id(value.get('id'))
    status = value.get('status')
    if not isinstance(status, str):
        raise _Guard('invalid run status')
    protected = value.get('protected', False)
    if not isinstance(protected, bool):
        raise _Guard('protected must be boolean')
    work = str(_path(value.get('work_dir')))
    artifacts = value.get('artifacts', [])
    if not isinstance(artifacts, list):
        raise _Guard('artifacts must be a list')
    paths = []
    for item in artifacts:
        name = item.get('path') if isinstance(item, dict) else item
        if not isinstance(name, str) or not name or '\0' in name:
            raise _Guard('artifact path is missing/invalid; preserve scratch')
        path = Path(name)
        paths.append(str(_path(path if path.is_absolute() else Path(work) / path)))
    return {'id': identifier, 'status': status, 'updated_at': _number(value.get('updated_at')),
            'protected': protected, 'work_dir': work, 'artifacts': sorted(set(paths))}


def _registered(runs):
    if not isinstance(runs, list):
        raise _Guard('runs must be a list')
    valid, invalid, counts = {}, [], {}
    for item in runs:
        try:
            run = _run(item)
            counts[run['id']] = counts.get(run['id'], 0) + 1
            valid[run['id']] = run
        except (ValueError, TypeError, OSError) as exc:
            invalid.append({'id': item.get('id') if isinstance(item, dict) else None,
                            'reason': str(exc)})
    for identifier, count in counts.items():
        if count > 1:
            valid.pop(identifier)
            invalid.append({'id': identifier, 'reason': 'duplicate run registration'})
    return valid, invalid


def _eligible(run, now, retention):
    if run['protected']:
        return 'protected run'
    if run['status'] not in ('accepted', 'rejected'):
        return 'run is not reviewed accepted/rejected'
    if now - run['updated_at'] <= retention or run['updated_at'] > now:
        return 'retention period has not elapsed'
    return None


def _artifact_reference(scratch, runs):
    for run in runs.values():
        for value in run['artifacts']:
            artifact = Path(value)
            if artifact == scratch or artifact.is_relative_to(scratch) or scratch.is_relative_to(artifact):
                return 'artifact references scratch or an ancestor'
            # Do not follow a registered artifact link to guess ownership. An
            # existing link/reparse anywhere in it makes GC conservative.
            cursor = Path(artifact.anchor)
            for part in artifact.parts[1:]:
                cursor /= part
                try:
                    info = cursor.lstat()
                except FileNotFoundError:
                    break
                if stat.S_ISLNK(info.st_mode) or getattr(info, 'st_file_attributes', 0) & 0x400:
                    return 'artifact has a link/reparse component; preserve scratch'
    return None


def _reserved(name):
    folded = name.casefold()
    if folded in (OWNER_NAME, '.git', 'toolchain.json', 'sdk.json', 'cxc', 'cxc.exe', 'cc1plus', 'cc1plus.exe'):
        return True
    source_suffixes = {'.c', '.cc', '.cpp', '.cxx', '.h', '.hh', '.hpp', '.hxx', '.ipp',
                       '.cppm', '.ixx', '.py', '.lean', '.js', '.ts', '.toml', '.cmake'}
    return Path(folded).suffix in source_suffixes or bool(set(re.split(r'[._-]+', folded)) &
                {'receipt', 'receipts', 'log', 'logs', 'stdout', 'stderr', 'sdk', 'sdks',
                 'source', 'sources', 'src', 'worktree', 'worktrees', 'cache', 'caches',
                 'evidence', 'artifact', 'artifacts'})


class _Posix:
    def open(self, path, parent=None, name=None, delete=False):
        flags = os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC | os.O_NONBLOCK
        return os.open(str(path) if parent is None else name, flags, dir_fd=parent)

    def info(self, handle):
        st = os.fstat(handle)
        kind = 'directory' if stat.S_ISDIR(st.st_mode) else 'file' if stat.S_ISREG(st.st_mode) else 'special'
        return {'kind': kind, 'device': st.st_dev, 'inode': st.st_ino, 'size': st.st_size,
                'mode': st.st_mode, 'mtime': st.st_mtime_ns, 'ctime': st.st_ctime_ns, 'links': st.st_nlink}

    def names(self, handle, path):
        return sorted(os.listdir(handle))

    def read(self, handle, count):
        return os.read(handle, count)

    def rewind(self, handle):
        os.lseek(handle, 0, os.SEEK_SET)

    def close(self, handle):
        os.close(handle)

    def rename(self, handle, old_parent, name, new_parent, leaf, target):
        libc = ctypes.CDLL(None, use_errno=True)
        rename = getattr(libc, 'renameat2', None)
        if rename is None:
            raise _Guard('atomic no-replace rename unavailable; retained')
        rename.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_uint]
        rename.restype = ctypes.c_int
        if rename(old_parent, os.fsencode(name), new_parent, os.fsencode(leaf), 1):
            errno = ctypes.get_errno()
            raise OSError(errno, os.strerror(errno))

    def remove(self, handle, parent, name, directory):
        current = os.stat(name, dir_fd=parent, follow_symlinks=False)
        owned = os.fstat(handle)
        if (current.st_dev, current.st_ino, current.st_mode) != (owned.st_dev, owned.st_ino, owned.st_mode):
            raise _Guard('entry changed before removal')
        if directory:
            os.rmdir(name, dir_fd=parent)
        else:
            os.unlink(name, dir_fd=parent)


class _Windows:
    def __init__(self):
        from ctypes import wintypes as w
        self.w = w
        self.k = ctypes.WinDLL('kernel32', use_last_error=True)
        self.k.CreateFileW.argtypes = [w.LPCWSTR, w.DWORD, w.DWORD, ctypes.c_void_p, w.DWORD, w.DWORD, w.HANDLE]
        self.k.CreateFileW.restype = w.HANDLE
        self.k.CloseHandle.argtypes = [w.HANDLE]
        self.k.CloseHandle.restype = w.BOOL
        class Info(ctypes.Structure):
            _fields_ = [('attributes', w.DWORD), ('created', w.FILETIME), ('accessed', w.FILETIME),
                        ('written', w.FILETIME), ('volume', w.DWORD), ('size_high', w.DWORD),
                        ('size_low', w.DWORD), ('links', w.DWORD), ('index_high', w.DWORD), ('index_low', w.DWORD)]
        self.Info = Info
        self.k.GetFileInformationByHandle.argtypes = [w.HANDLE, ctypes.POINTER(Info)]
        self.k.GetFileInformationByHandle.restype = w.BOOL
        self.k.ReadFile.argtypes = [w.HANDLE, ctypes.c_void_p, w.DWORD, ctypes.POINTER(w.DWORD), ctypes.c_void_p]
        self.k.ReadFile.restype = w.BOOL
        self.k.SetFilePointerEx.argtypes = [w.HANDLE, ctypes.c_longlong, ctypes.c_void_p, w.DWORD]
        self.k.SetFilePointerEx.restype = w.BOOL
        self.k.SetFileInformationByHandle.argtypes = [w.HANDLE, ctypes.c_int, ctypes.c_void_p, w.DWORD]
        self.k.SetFileInformationByHandle.restype = w.BOOL

    @staticmethod
    def api(path):
        text = str(path)
        return text if text.startswith('\\\\?\\') else '\\\\?\\' + text

    def open(self, path, parent=None, name=None, delete=False):
        # No FILE_SHARE_DELETE pins each ancestor/name; no FILE_SHARE_WRITE
        # freezes regular file content. Directories allow child writes, which
        # are caught by the complete before/after name+content manifest.
        attrs = os.lstat(self.api(path))
        directory = stat.S_ISDIR(attrs.st_mode)
        access = (0x80 if directory else 0x80000000) | (0x10000 if delete else 0)
        share = 3 if directory else 1
        handle = self.k.CreateFileW(self.api(path), access, share, None, 3, 0x02200000, None)
        if handle == ctypes.c_void_p(-1).value:
            raise ctypes.WinError(ctypes.get_last_error())
        return handle

    def info(self, handle):
        info = self.Info()
        if not self.k.GetFileInformationByHandle(handle, ctypes.byref(info)):
            raise ctypes.WinError(ctypes.get_last_error())
        if info.attributes & 0x400:
            raise _Guard('reparse point is not eligible')
        return {'kind': 'directory' if info.attributes & 0x10 else 'file',
                'device': info.volume, 'inode': info.index_low | info.index_high << 32,
                'size': info.size_low | info.size_high << 32, 'mode': info.attributes,
                'mtime': info.written.dwLowDateTime | info.written.dwHighDateTime << 32,
                'ctime': info.created.dwLowDateTime | info.created.dwHighDateTime << 32, 'links': info.links}

    def names(self, handle, path):
        return sorted(os.listdir(self.api(path)))

    def read(self, handle, count):
        buffer = ctypes.create_string_buffer(count)
        got = self.w.DWORD()
        if not self.k.ReadFile(handle, buffer, count, ctypes.byref(got), None):
            raise ctypes.WinError(ctypes.get_last_error())
        return buffer.raw[:got.value]

    def rewind(self, handle):
        if not self.k.SetFilePointerEx(handle, 0, None, 0):
            raise ctypes.WinError(ctypes.get_last_error())

    def close(self, handle):
        if not self.k.CloseHandle(handle):
            raise ctypes.WinError(ctypes.get_last_error())

    def rename(self, handle, old_parent, name, new_parent, leaf, target):
        w = self.w
        class Rename(ctypes.Structure):
            _fields_ = [('replace', w.DWORD), ('root', w.HANDLE), ('length', w.DWORD), ('name', w.WCHAR * 1)]
        encoded = self.api(target).encode('utf-16-le')
        size = max(ctypes.sizeof(Rename), Rename.name.offset + len(encoded) + 2)
        buffer = ctypes.create_string_buffer(size)
        header = Rename.from_buffer(buffer)
        header.replace = 0
        header.root = None
        header.length = len(encoded)
        ctypes.memmove(ctypes.addressof(buffer) + Rename.name.offset, encoded, len(encoded))
        if not self.k.SetFileInformationByHandle(handle, 3, buffer, size):
            raise ctypes.WinError(ctypes.get_last_error())

    def remove(self, handle, parent, name, directory):
        delete = self.w.BOOL(True)
        if not self.k.SetFileInformationByHandle(handle, 4, ctypes.byref(delete), ctypes.sizeof(delete)):
            raise ctypes.WinError(ctypes.get_last_error())


def _fs():
    return _Windows() if os.name == 'nt' else _Posix()


def _identity(info):
    return {key: info[key] for key in ('device', 'inode')}


def _read_exact(fs, handle, limit, *, collect=True):
    before = fs.info(handle)
    if before['kind'] != 'file' or before['size'] > limit:
        raise _Guard('not a bounded regular file')
    fs.rewind(handle)
    remaining = before['size']
    chunks = []
    digest = hashlib.sha256()
    while remaining:
        chunk = fs.read(handle, min(1024 * 1024, remaining))
        if not chunk:
            raise _Guard('file shortened during snapshot')
        if collect:
            chunks.append(chunk)
        digest.update(chunk)
        remaining -= len(chunk)
    if fs.read(handle, 1) or fs.info(handle) != before:
        raise _Guard('file changed during snapshot')
    return (b''.join(chunks) if collect else digest.hexdigest()), before


class _Tree:
    def __init__(self, state, identifier, delete=False):
        self.fs, self.anchors, self.nodes = _fs(), [], []
        self.state, self.identifier, self.delete = state, identifier, delete
        try:
            cursor = Path(state.anchor)
            handle = self.fs.open(cursor)
            self.anchors.append(handle)
            for part in state.parts[1:]:
                cursor /= part
                handle = self.child(handle, cursor, part, directory=True)
                self.anchors.append(handle)
            self.state_handle = handle
            self.state_identity = _identity(self.fs.info(handle))
            cursor /= 'runs'
            handle = self.child(handle, cursor, 'runs', directory=True)
            self.anchors.append(handle)
            cursor /= identifier
            handle = self.child(handle, cursor, identifier, directory=True)
            self.anchors.append(handle)
            self.run_handle, self.run_path = handle, cursor
            self.marker = self.owner()
            self.path = cursor / 'scratch'
            self.root = self.child(handle, self.path, 'scratch', directory=True, delete=delete)
            self.anchors.append(self.root)
            self.root_identity = _identity(self.fs.info(self.root))
        except BaseException:
            self.close()
            raise

    def child(self, parent, path, name, directory=None, delete=False):
        if name in ('.', '..') or '/' in name or '\0' in name:
            raise _Guard('invalid child name')
        handle = self.fs.open(path, parent, name, delete)
        try:
            info = self.fs.info(handle)
            if info['kind'] not in ('file', 'directory') or (directory is not None and (info['kind'] == 'directory') != directory):
                raise _Guard('unexpected entry type (links/special files are retained)')
            return handle
        except BaseException:
            self.fs.close(handle)
            raise

    def owner(self):
        handle = self.child(self.run_handle, self.run_path / OWNER_NAME, OWNER_NAME, directory=False)
        try:
            raw, info = _read_exact(self.fs, handle, 16384)
            owner = json.loads(raw)
            if not isinstance(owner, dict) or owner.get('format') != OWNER_FORMAT or owner.get('run_id') != self.identifier or not isinstance(owner.get('nonce'), str) or not _NONCE.fullmatch(owner['nonce']):
                raise _Guard('owner marker format/run_id/nonce mismatch')
            return {'nonce': owner['nonce'], 'sha256': hashlib.sha256(raw).hexdigest(), 'identity': info}
        finally:
            self.fs.close(handle)

    def snapshot(self):
        self.close_children()
        entries, total = [], 0
        def visit(handle, path, relative, depth):
            nonlocal total
            if depth > 64:
                raise _Guard('scratch depth limit exceeded')
            names = self.fs.names(handle, path)
            for name in names:
                if _reserved(name):
                    raise _Guard('receipt/log/source/SDK/cache content in scratch is protected')
                if len(entries) >= MAX_ENTRIES:
                    raise _Guard('scratch entry limit exceeded')
                rel = relative + (name,)
                child = self.child(handle, path / name, name, delete=self.delete)
                node = {'handle': child, 'parent': handle, 'name': name, 'relative': rel}
                self.nodes.append(node)
                info = self.fs.info(child)
                row = {'path': '/'.join(rel), 'kind': info['kind'], 'identity': info}
                if info['kind'] == 'directory':
                    entries.append(row)
                    visit(child, path / name, rel, depth + 1)
                    if self.fs.info(child) != info:
                        raise _Guard('directory changed during snapshot')
                else:
                    if info['links'] != 1:
                        raise _Guard('multiply linked scratch file retained')
                    if total + info['size'] > MAX_TREE_BYTES:
                        raise _Guard('scratch byte limit exceeded')
                    digest, info = _read_exact(self.fs, child, MAX_FILE_BYTES, collect=False)
                    total += info['size']
                    row.update(bytes=info['size'], sha256=digest)
                    entries.append(row)
                node['row'] = row
            if self.fs.names(handle, path) != names:
                raise _Guard('directory entries changed during snapshot')
        visit(self.root, self.path, (), 0)
        return {'root_identity': self.root_identity, 'entries': sorted(entries, key=lambda row: row['path']),
                'files': sum(row['kind'] == 'file' for row in entries), 'bytes': total}

    def close_children(self):
        for node in reversed(self.nodes):
            if node['handle'] is not None:
                self.fs.close(node['handle'])
        self.nodes = []

    def stage(self, leaf):
        self.close_children()
        trash_path = self.state / 'trash'
        try:
            if os.name == 'nt':
                os.mkdir(self.fs.api(trash_path), 0o700)
            else:
                os.mkdir('trash', 0o700, dir_fd=self.state_handle)
        except FileExistsError:
            pass
        trash = self.child(self.state_handle, trash_path, 'trash', directory=True)
        self.anchors.append(trash)
        target = trash_path / leaf
        self.fs.rename(self.root, self.run_handle, 'scratch', trash, leaf, target)
        self.path, self.root_parent, self.root_name = target, trash, leaf
        return target

    def delete_staged(self, result):
        for node in sorted(self.nodes, key=lambda item: len(item['relative']), reverse=True):
            info = self.fs.info(node['handle'])
            expected = node['row']['identity']
            directory = info['kind'] == 'directory'
            if (not directory and info != expected) or (directory and
                    any(info[key] != expected[key] for key in ('kind', 'device', 'inode', 'mode'))):
                raise _Guard('entry changed before deletion')
            self.fs.remove(node['handle'], node['parent'], node['name'], directory)
            self.fs.close(node['handle'])
            node['handle'] = None
            result['deleted'].append({'path': str(self.path.joinpath(*node['relative'])),
                                      'kind': info['kind'], 'bytes': 0 if directory else info['size']})
        self.fs.remove(self.root, self.root_parent, self.root_name, True)
        self.fs.close(self.root)
        self.anchors.remove(self.root)
        result['deleted'].append({'path': str(self.path), 'kind': 'directory', 'bytes': 0})

    def close(self):
        self.close_children()
        for handle in reversed(self.anchors):
            self.fs.close(handle)
        self.anchors = []


def plan(state_dir, runs: list[dict], now: float, retention_seconds: float) -> dict:
    """Read-only plan; returned candidates are exact snapshots, never a glob."""
    state = _state(state_dir)
    now, retention = _number(now), _number(retention_seconds)
    if retention < 0:
        raise _Guard('negative retention')
    registered, invalid = _registered(runs)
    result = {'format': PLAN_FORMAT, 'platform': os.name, 'state_dir': str(state),
              'created_at': now, 'retention_seconds': retention, 'state_identity': None,
              'candidates': [], 'retained': list(invalid), 'totals': {'files': 0, 'bytes': 0, 'runs': 0}}
    for identifier, run in sorted(registered.items()):
        tree = None
        reason = _eligible(run, now, retention)
        try:
            reason = reason or ('invalid registration elsewhere; artifact protection uncertain' if invalid else None)
            reason = reason or _artifact_reference(state / 'runs' / identifier / 'scratch', registered)
            if reason:
                raise _Guard(reason)
            tree = _Tree(state, identifier)
            manifest = tree.snapshot()
            if tree.owner() != tree.marker:
                raise _Guard('owner changed during snapshot')
            if result['state_identity'] is not None and result['state_identity'] != tree.state_identity:
                raise _Guard('state directory identity changed')
            result['state_identity'] = tree.state_identity
            result['candidates'].append({'id': identifier, 'run': run, 'marker': tree.marker,
                                         'manifest': manifest})
            result['totals']['files'] += manifest['files']
            result['totals']['bytes'] += manifest['bytes']
            result['totals']['runs'] += 1
        except (OSError, ValueError, TypeError) as exc:
            result['retained'].append({'id': identifier, 'status': run['status'], 'reason': str(exc)})
        finally:
            if tree:
                tree.close()
    result['plan_id'] = _digest(result)
    return result


def apply(state_dir, plan: dict, current_runs: list[dict]) -> dict:
    """Apply this explicit snapshot; repeat calls never clean a new scratch."""
    state = _state(state_dir)
    if not isinstance(plan, dict) or plan.get('format') != PLAN_FORMAT:
        raise _Guard('invalid GC plan format')
    payload = {key: value for key, value in plan.items() if key != 'plan_id'}
    if plan.get('plan_id') != _digest(payload) or plan.get('platform') != os.name or plan.get('state_dir') != str(state):
        raise _Guard('GC plan digest/platform/state mismatch')
    retention = _number(plan.get('retention_seconds'))
    if retention < 0 or not isinstance(plan.get('candidates'), list):
        raise _Guard('invalid GC plan fields')
    registered, invalid = _registered(current_runs)
    result = {'format': APPLY_FORMAT, 'plan_id': plan['plan_id'], 'ok': False,
              'staged': [], 'deleted': [], 'skipped': [], 'residual': [], 'totals': {}}
    for candidate in plan['candidates']:
        tree, staged = None, None
        identifier = candidate.get('id')
        try:
            identifier = _id(identifier)
            current = registered.get(identifier)
            if invalid or current is None or current != candidate.get('run'):
                raise _Guard('stale run registration/status/artifacts')
            reason = _eligible(current, time.time(), retention)
            reason = reason or _artifact_reference(state / 'runs' / identifier / 'scratch', registered)
            if reason:
                raise _Guard(reason)
            tree = _Tree(state, identifier, delete=True)
            if tree.state_identity != plan.get('state_identity') or tree.marker != candidate.get('marker'):
                raise _Guard('stale state/owner identity or nonce')
            if tree.snapshot() != candidate.get('manifest') or tree.owner() != tree.marker:
                raise _Guard('stale scratch content manifest/owner')
            leaf = identifier + '-' + plan['plan_id'][:16] + '-' + secrets.token_hex(16)
            staged = str(tree.stage(leaf))
            result['staged'].append({'id': identifier, 'path': staged})
            if tree.owner() != candidate['marker'] or tree.snapshot() != candidate['manifest']:
                raise _Guard('staged content/owner changed; retained in trash')
            tree.delete_staged(result)
        except (OSError, ValueError, TypeError) as exc:
            row = {'id': identifier, 'reason': str(exc)}
            if staged:
                row.update(path=staged, contents='residual not assumed deleted')
                result['residual'].append(row)
            else:
                result['skipped'].append(row)
        finally:
            if tree:
                tree.close()
    result['totals'] = {'planned_runs': len(plan['candidates']),
                        'deleted_files': sum(row['kind'] == 'file' for row in result['deleted']),
                        'deleted_directories': sum(row['kind'] == 'directory' for row in result['deleted']),
                        'deleted_bytes': sum(row['bytes'] for row in result['deleted']),
                        'residual_runs': len(result['residual']), 'skipped_runs': len(result['skipped'])}
    result['ok'] = not result['skipped'] and not result['residual']
    return result
