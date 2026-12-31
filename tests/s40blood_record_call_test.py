#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check the diagnostic grammar independently of the recorded scenario."""
import unittest

from s40blood_record_call_cli import publication_error

DIAG = b'{"code":"write","message":"create_directories: Not a directory"}\n'
RUNNER = (b'time="2026-12-31T21:36:16+08:00" level=error msg="forward signal child exited" '
          b'error="ttrpc: closed"\n')


class Publication(unittest.TestCase):
    def test_preserve_supervisor_notice(self):
        self.assertEqual(publication_error(DIAG, False), "")
        self.assertEqual(publication_error(DIAG, True), "")
        self.assertEqual(publication_error(DIAG + RUNNER, True), RUNNER.decode().strip())

    def test_reject_malformed_or_ambiguous(self):
        for data in [b'', b'null', b'{}', b'[]', b'{"code":"write"}', b'{"message":"","code":"write"}',
                     b'{"message":"x","code":"no","code":"write"}', DIAG.replace(b'write', b'read'),
                     RUNNER, RUNNER + DIAG, DIAG + b'{}\n', DIAG + DIAG, DIAG + RUNNER + RUNNER,
                     DIAG + RUNNER.replace(b'closed', b'crashed'), DIAG + RUNNER + b'failure\n']:
            with self.subTest(raw=data), self.assertRaises(ValueError):
                publication_error(data, True)
        with self.assertRaises(ValueError):
            publication_error(DIAG + RUNNER, False)


if __name__ == "__main__":
    unittest.main()
