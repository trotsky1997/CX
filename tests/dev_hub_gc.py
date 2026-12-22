#!/usr/bin/env python3
"""Focused stdlib-only tests; all filesystem fixtures belong to one temp arena."""
import ctypes
import importlib.util
import json
import os
from pathlib import Path
import stat
import struct
import tempfile
import time
import unittest
from unittest import mock

SPEC = importlib.util.spec_from_file_location('cx_dev_hub_gc', Path(__file__).resolve().parents[1] / 'tools/dev_hub_gc.py')
gc = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(gc)


class GarbageCollection(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='cx-hub-gc-')
        self.root = Path(self.temp.name)
        self.state = self.root / 'state'
        (self.state / 'runs').mkdir(parents=True)
        self.work = self.root / 'checkout'
        self.work.mkdir()
        self.now = time.time()
        self.links = []

    def tearDown(self):
        # Remove only the exact link entries created by this fixture before
        # TemporaryDirectory cleans the entirely task-owned arena.
        for path in reversed(self.links):
            self.assertTrue(path.is_relative_to(self.root))
            if os.path.lexists(path):
                attrs = path.lstat()
                if stat.S_ISLNK(attrs.st_mode):
                    path.unlink()
                elif getattr(attrs, 'st_file_attributes', 0) & 0x400:
                    os.rmdir(path)
        self.temp.cleanup()

    def run_record(self, identifier='one', status='accepted', age=3600, protected=False):
        folder = self.state / 'runs' / identifier
        scratch = folder / 'scratch'
        (scratch / 'nested').mkdir(parents=True)
        (scratch / 'object.tmp').write_bytes(b'abc')
        (scratch / 'nested' / 'fragment.tmp').write_bytes(b'defgh')
        marker = {'format': gc.OWNER_FORMAT, 'run_id': identifier, 'nonce': 'a' * 32}
        (folder / gc.OWNER_NAME).write_text(json.dumps(marker), encoding='utf-8')
        # These must remain intact, regardless of optional artifact registration.
        (folder / 'receipt.json').write_bytes(b'proof')
        (folder / 'run.log').write_bytes(b'log')
        return {'id': identifier, 'status': status, 'updated_at': self.now - age,
                'work_dir': str(self.work), 'artifacts': [], 'protected': protected}

    def scratch(self, run):
        return self.state / 'runs' / run['id'] / 'scratch'

    def plan(self, runs, retention=60):
        return gc.plan(self.state, runs, self.now, retention)

    def test_plan_is_readonly_and_json_serializable(self):
        run = self.run_record()
        before = sorted(str(path.relative_to(self.state)) for path in self.state.rglob('*'))
        result = self.plan([run])
        self.assertEqual(result['format'], gc.PLAN_FORMAT)
        self.assertEqual(result['totals'], {'runs': 1, 'files': 2, 'bytes': 8})
        self.assertEqual(before, sorted(str(path.relative_to(self.state)) for path in self.state.rglob('*')))
        self.assertFalse((self.state / 'trash').exists())
        self.assertEqual(json.loads(json.dumps(result)), result)

    def test_apply_only_exact_scratch_and_preserves_other_material(self):
        run = self.run_record()
        for name in ('SDK', 'cache', 'source'):
            (self.work / name).mkdir()
            (self.work / name / 'keep').write_bytes(b'keep')
        result = gc.apply(self.state, self.plan([run]), [run])
        self.assertTrue(result['ok'], result)
        self.assertFalse(self.scratch(run).exists())
        self.assertEqual(result['totals']['deleted_files'], 2)
        self.assertEqual(result['totals']['deleted_bytes'], 8)
        self.assertEqual(len(result['staged']), 1)
        self.assertFalse(Path(result['staged'][0]['path']).exists())
        folder = self.scratch(run).parent
        self.assertTrue((folder / gc.OWNER_NAME).is_file())
        self.assertEqual((folder / 'receipt.json').read_bytes(), b'proof')
        self.assertEqual((folder / 'run.log').read_bytes(), b'log')
        for name in ('SDK', 'cache', 'source'):
            self.assertEqual((self.work / name / 'keep').read_bytes(), b'keep')
        self.assertEqual(json.loads(json.dumps(result)), result)

    def test_running_candidate_failed_and_unreviewed_are_protected(self):
        statuses = ['queued', 'blocked', 'starting', 'running', 'candidate', 'failed', 'cancel_pending', 'cancelled', 'unknown']
        runs = [self.run_record('run' + str(i), status) for i, status in enumerate(statuses)]
        result = self.plan(runs)
        self.assertEqual(result['candidates'], [])
        self.assertEqual(len(result['retained']), len(statuses))
        self.assertTrue(all(self.scratch(run).exists() for run in runs))

    def test_retention_boundary_protected_and_rejected(self):
        runs = [self.run_record('equal', age=60), self.run_record('recent', age=10),
                self.run_record('future', age=-10), self.run_record('protected', protected=True),
                self.run_record('rejected', status='rejected', age=61)]
        result = self.plan(runs)
        self.assertEqual([row['id'] for row in result['candidates']], ['rejected'])

    def test_all_registered_artifact_references_protect_scratch(self):
        run = self.run_record()
        other = {'id': 'other', 'status': 'running', 'updated_at': self.now,
                 'work_dir': str(self.work), 'protected': False,
                 'artifacts': [{'path': str(self.scratch(run) / 'nested' / 'future-output'), 'required': True}]}
        self.assertEqual(self.plan([run, other])['candidates'], [])
        run['work_dir'] = str(self.scratch(run).parent)
        run['artifacts'] = ['scratch/object.tmp']
        self.assertEqual(self.plan([run])['candidates'], [])
        run['artifacts'] = [str(self.state)]
        self.assertEqual(self.plan([run])['candidates'], [])

    def test_receipt_log_stdout_in_scratch_conservatively_preserves_tree(self):
        for number, name in enumerate(['receipt.json', 'build.log', 'stdout.txt', 'logs']):
            run = self.run_record('p' + str(number))
            (self.scratch(run) / name).write_bytes(b'immutable evidence')
            self.assertEqual(self.plan([run])['candidates'], [])

    def test_recognizable_source_sdk_worktree_cache_material_is_preserved(self):
        for number, name in enumerate(['prototype.cpp', 'sdk', '.git', 'worktree', 'cache', 'evidence', 'cc1plus']):
            run = self.run_record('material' + str(number))
            (self.scratch(run) / name).write_bytes(b'preserve')
            self.assertEqual(self.plan([run])['candidates'], [])

    def test_unregistered_bad_id_and_missing_nonce_cannot_authorize(self):
        run = self.run_record()
        marker = self.scratch(run).parent / gc.OWNER_NAME
        marker.unlink()
        self.assertEqual(self.plan([run])['candidates'], [])
        self.assertFalse(marker.exists(), 'plan never creates a marker')
        bad = dict(run, id='../outside')
        self.assertEqual(self.plan([bad])['candidates'], [])
        marker.write_text(json.dumps({'format': gc.OWNER_FORMAT, 'run_id': 'another', 'nonce': 'a' * 32}))
        self.assertEqual(self.plan([run])['candidates'], [])
        marker.write_text(json.dumps({'format': gc.OWNER_FORMAT, 'run_id': 'one', 'nonce': 'bad'}))
        self.assertEqual(self.plan([run])['candidates'], [])
        self.assertTrue(self.scratch(run).exists())

    def test_duplicates_or_unknown_artifacts_conservatively_preserve(self):
        run = self.run_record()
        self.assertEqual(self.plan([run, dict(run)])['candidates'], [])
        self.assertEqual(self.plan([run, {'id': 'malformed'}])['candidates'], [])
        run['artifacts'] = [{}]
        self.assertEqual(self.plan([run])['candidates'], [])

    def test_changed_state_and_marker_are_stale(self):
        run = self.run_record()
        plan = self.plan([run])
        result = gc.apply(self.state, plan, [dict(run, status='running')])
        self.assertFalse(result['ok'])
        self.assertEqual(result['totals']['deleted_bytes'], 0)
        marker = self.scratch(run).parent / gc.OWNER_NAME
        owner = json.loads(marker.read_text())
        owner['nonce'] = 'b' * 32
        marker.write_text(json.dumps(owner))
        result = gc.apply(self.state, plan, [run])
        self.assertFalse(result['ok'])
        self.assertEqual(result['staged'], [])
        self.assertTrue(self.scratch(run).exists())

    def test_same_size_changed_content_with_restored_mtime_is_stale(self):
        run = self.run_record()
        file = self.scratch(run) / 'object.tmp'
        stamp = file.stat()
        plan = self.plan([run])
        file.write_bytes(b'xyz')
        os.utime(file, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
        result = gc.apply(self.state, plan, [run])
        self.assertFalse(result['ok'])
        self.assertEqual(result['staged'], [])
        self.assertEqual(file.read_bytes(), b'xyz')

    def test_added_deleted_and_replaced_entries_are_stale(self):
        for mode in ('added', 'deleted', 'replaced'):
            run = self.run_record(mode)
            plan = self.plan([run])
            file = self.scratch(run) / 'object.tmp'
            if mode == 'added': (self.scratch(run) / 'new.tmp').write_bytes(b'new')
            elif mode == 'deleted': file.unlink()
            else:
                file.rename(file.with_name('old.tmp'))
                file.write_bytes(b'abc')
            result = gc.apply(self.state, plan, [run])
            self.assertFalse(result['ok'])
            self.assertEqual(result['staged'], [])

    def test_new_artifact_after_plan_preserves_scratch(self):
        run = self.run_record()
        plan = self.plan([run])
        current = dict(run, artifacts=[str(self.scratch(run) / 'object.tmp')])
        result = gc.apply(self.state, plan, [current])
        self.assertFalse(result['ok'])
        self.assertEqual(result['totals']['deleted_bytes'], 0)

    def test_plan_tampering_and_wrong_state_are_rejected(self):
        run = self.run_record()
        plan = self.plan([run])
        plan['candidates'][0]['id'] = '../escape'
        with self.assertRaises(ValueError): gc.apply(self.state, plan, [run])
        with self.assertRaises(ValueError): gc.apply(self.root, self.plan([run]), [run])
        self.assertTrue(self.scratch(run).exists())

    def test_partial_delete_failure_keeps_honest_residual(self):
        run = self.run_record()
        plan = self.plan([run])
        backend = gc._Windows if os.name == 'nt' else gc._Posix
        with mock.patch.object(backend, 'remove', side_effect=OSError('fixture denied delete')):
            result = gc.apply(self.state, plan, [run])
        self.assertFalse(result['ok'])
        self.assertEqual(result['totals']['deleted_bytes'], 0)
        self.assertEqual(len(result['residual']), 1)
        self.assertTrue(Path(result['residual'][0]['path']).is_dir())
        self.assertFalse(self.scratch(run).exists())

    def test_partial_deletion_counts_only_confirmed_removed_files(self):
        run = self.run_record()
        backend = gc._Windows if os.name == 'nt' else gc._Posix
        original, calls = backend.remove, []
        def remove(instance, *args):
            calls.append(args)
            if len(calls) == 2:
                raise OSError('fixture failure after first confirmed removal')
            return original(instance, *args)
        with mock.patch.object(backend, 'remove', remove):
            result = gc.apply(self.state, self.plan([run]), [run])
        self.assertFalse(result['ok'])
        self.assertEqual(result['totals']['deleted_files'], 1)
        self.assertEqual(result['totals']['deleted_bytes'], 5)
        self.assertEqual(len(result['residual']), 1)
        self.assertEqual((Path(result['residual'][0]['path']) / 'object.tmp').read_bytes(), b'abc')

    def test_staged_change_is_preserved_in_trash(self):
        run = self.run_record()
        plan = self.plan([run])
        original = gc._Tree.stage
        def stage(tree, leaf):
            destination = original(tree, leaf)
            (destination / 'changed-after-stage.tmp').write_bytes(b'changed')
            return destination
        with mock.patch.object(gc._Tree, 'stage', stage):
            result = gc.apply(self.state, plan, [run])
        self.assertFalse(result['ok'])
        self.assertEqual(result['deleted'], [])
        self.assertEqual(len(result['residual']), 1)
        self.assertEqual((Path(result['residual'][0]['path']) / 'changed-after-stage.tmp').read_bytes(), b'changed')

    def test_owner_change_after_stage_retains_every_file(self):
        run = self.run_record()
        plan = self.plan([run])
        original = gc._Tree.stage
        def stage(tree, leaf):
            destination = original(tree, leaf)
            marker = self.scratch(run).parent / gc.OWNER_NAME
            owner = json.loads(marker.read_text())
            owner['nonce'] = 'c' * 32
            marker.write_text(json.dumps(owner))
            return destination
        with mock.patch.object(gc._Tree, 'stage', stage):
            result = gc.apply(self.state, plan, [run])
        self.assertFalse(result['ok'])
        self.assertEqual(result['deleted'], [])
        self.assertEqual((Path(result['residual'][0]['path']) / 'object.tmp').read_bytes(), b'abc')

    def test_reapplying_plan_never_deletes_new_scratch(self):
        run = self.run_record()
        plan = self.plan([run])
        self.assertTrue(gc.apply(self.state, plan, [run])['ok'])
        self.scratch(run).mkdir()
        (self.scratch(run) / 'new.tmp').write_bytes(b'new run material')
        self.assertFalse(gc.apply(self.state, plan, [run])['ok'])
        self.assertEqual((self.scratch(run) / 'new.tmp').read_bytes(), b'new run material')

    def test_symlink_escape_and_marker_link_preserve_targets(self):
        run = self.run_record()
        outside = self.root / 'outside'
        outside.mkdir()
        sentinel = outside / 'keep'
        sentinel.write_bytes(b'outside evidence')
        link = self.scratch(run) / 'linked-dir'
        try:
            os.symlink(outside, link, target_is_directory=True)
        except OSError as exc:
            self.skipTest('symlink unavailable: ' + str(exc))
        self.links.append(link)
        self.assertEqual(self.plan([run])['candidates'], [])
        self.assertEqual(sentinel.read_bytes(), b'outside evidence')
        link.unlink()
        self.links.remove(link)
        marker = self.scratch(run).parent / gc.OWNER_NAME
        saved = outside / 'marker.json'
        marker.rename(saved)
        os.symlink(saved, marker)
        self.links.append(marker)
        self.assertEqual(self.plan([run])['candidates'], [])
        self.assertEqual(sentinel.read_bytes(), b'outside evidence')

    def test_multiply_linked_files_are_preserved(self):
        run = self.run_record()
        outside = self.root / 'outside-evidence'
        outside.write_bytes(b'important')
        try:
            os.link(outside, self.scratch(run) / 'hardlinked.tmp')
        except OSError as exc:
            self.skipTest('hardlink unavailable: ' + str(exc))
        self.assertEqual(self.plan([run])['candidates'], [])
        self.assertEqual(outside.read_bytes(), b'important')

    def test_hashing_bound_preserves_oversized_scratch(self):
        run = self.run_record()
        with mock.patch.object(gc, 'MAX_FILE_BYTES', 2):
            self.assertEqual(self.plan([run])['candidates'], [])

    def test_growing_input_reads_at_most_expected_size_plus_probe(self):
        class Growing:
            consumed = 0
            def info(self, handle): return {'kind': 'file', 'size': 3}
            def rewind(self, handle): pass
            def read(self, handle, count):
                self.consumed += count
                return b'x' * count
        fs = Growing()
        with self.assertRaises(ValueError): gc._read_exact(fs, object(), 100, collect=False)
        self.assertEqual(fs.consumed, 4)

    def test_symlink_state_ancestor_is_not_followed(self):
        run = self.run_record()
        alias = self.root / 'state-alias'
        try:
            os.symlink(self.state, alias, target_is_directory=True)
        except OSError as exc:
            self.skipTest('symlink unavailable: ' + str(exc))
        self.links.append(alias)
        self.assertEqual(gc.plan(alias, [run], self.now, 60)['candidates'], [])
        self.assertEqual((self.scratch(run) / 'object.tmp').read_bytes(), b'abc')

    @unittest.skipUnless(os.name == 'nt', 'native Windows junction control')
    def test_native_junction_is_not_followed(self):
        # Only creates a junction between two directories in this owned arena.
        from ctypes import wintypes as w
        run = self.run_record()
        outside = self.root / 'outside-junction'
        outside.mkdir()
        (outside / 'keep').write_bytes(b'outside evidence')
        junction = self.scratch(run) / 'junction'
        junction.mkdir()
        kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        kernel.CreateFileW.argtypes = [w.LPCWSTR, w.DWORD, w.DWORD, ctypes.c_void_p, w.DWORD, w.DWORD, w.HANDLE]
        kernel.CreateFileW.restype = w.HANDLE
        kernel.DeviceIoControl.argtypes = [w.HANDLE, w.DWORD, ctypes.c_void_p, w.DWORD, ctypes.c_void_p, w.DWORD, ctypes.POINTER(w.DWORD), ctypes.c_void_p]
        kernel.DeviceIoControl.restype = w.BOOL
        kernel.CloseHandle.argtypes = [w.HANDLE]
        substitute = ('\\??\\' + str(outside)).encode('utf-16-le')
        printed = str(outside).encode('utf-16-le')
        data = struct.pack('<HHHH', 0, len(substitute), len(substitute) + 2, len(printed)) + substitute + b'\0\0' + printed + b'\0\0'
        packed = struct.pack('<IHH', 0xA0000003, len(data), 0) + data
        buffer = ctypes.create_string_buffer(packed)
        handle = kernel.CreateFileW(str(junction), 0x40000000, 0, None, 3, 0x02200000, None)
        if handle == ctypes.c_void_p(-1).value:
            self.skipTest('junction handle unavailable: ' + str(ctypes.WinError(ctypes.get_last_error())))
        returned = w.DWORD()
        try:
            ok = kernel.DeviceIoControl(handle, 0x900A4, buffer, len(packed), None, 0, ctypes.byref(returned), None)
            if not ok:
                self.skipTest('junction unavailable: ' + str(ctypes.WinError(ctypes.get_last_error())))
        finally:
            kernel.CloseHandle(handle)
        self.links.append(junction)
        self.assertEqual(self.plan([run])['candidates'], [])
        self.assertEqual((outside / 'keep').read_bytes(), b'outside evidence')


if __name__ == '__main__':
    unittest.main(verbosity=2)
