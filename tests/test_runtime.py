from paths import ROOT
from pathlib import Path
import os
import subprocess
import sys
import unittest

EXE = ROOT / 'out/runtime-test'
if not EXE.exists() and (ROOT / 'out/gpu/runtime-test.exe').exists():
    EXE = ROOT / 'out/gpu/runtime-test.exe'  # Windows (ninja -C out/gpu runtime-test)


@unittest.skipUnless(EXE.exists(), 'run bash build.sh --test first')
class RuntimeTests(unittest.TestCase):
    def run_case(self, *args, env=None):
        return subprocess.run([str(EXE.resolve()), *args], capture_output=True, text=True, timeout=30,
                              env={**os.environ, **env} if env else None)

    def test_runtime_contracts(self):
        r=self.run_case()
        self.assertEqual(r.returncode,0,r.stdout+r.stderr)
        self.assertIn('PASS: callback lifecycle',r.stdout)

    @unittest.skipUnless(sys.platform == 'win32', 'the guest memory section is a Windows object')
    def test_guest_memory_commit_on_demand(self):
        r=self.run_case('--lazy-commit')
        self.assertEqual(r.returncode,0,r.stdout+r.stderr)
        self.assertIn('PASS: lazy commit',r.stdout)
        self.assertIn('committed as the game allocates',r.stdout)

    @unittest.skipUnless(sys.platform == 'win32', 'the guest memory section is a Windows object')
    def test_guest_memory_commit_all_at_once_by_default_with_room(self):
        r=self.run_case('--eager-commit')
        self.assertEqual(r.returncode,0,r.stdout+r.stderr)
        self.assertIn('PASS: eager commit',r.stdout)
        self.assertNotIn('committed as the game allocates',r.stdout)

    @unittest.skipUnless(sys.platform == 'win32', 'GOW3_TEST_POOL_FAIL is a Windows switch')
    def test_refused_section_falls_back_to_commit_on_demand(self):
        # Windows refuses the section twice (error 1450): the game continues with commit on demand.
        r=self.run_case('--direct-memory',env={'GOW3_TEST_POOL_FAIL':'2','GOW3_LAZY_COMMIT':'0'})
        self.assertEqual(r.returncode,0,r.stdout+r.stderr)
        self.assertIn('trying again in 2 s',r.stdout)
        self.assertIn('Windows refused all of it at once',r.stdout)

    @unittest.skipUnless(sys.platform == 'win32', 'GOW3_TEST_POOL_FAIL is a Windows switch')
    def test_pool_failure_without_fallback_exits_cleanly(self):
        r=self.run_case('--direct-memory',env={'GOW3_TEST_POOL_FAIL':'3','GOW3_LAZY_COMMIT':'0'})
        self.assertEqual(r.returncode,21,r.stdout+r.stderr)
        self.assertIn('cannot create',r.stderr)

    def test_recursive_guard_fails_explicitly(self):
        r=self.run_case('--guard-recursion')
        self.assertEqual(r.returncode,21)
        self.assertIn('recursive/concurrent static initialization',r.stderr)

    def test_stack_corruption_is_not_ignored(self):
        r=self.run_case('--stack-failure')
        self.assertEqual(r.returncode,22)
        self.assertIn('stack protector detected corruption',r.stderr)

    def test_tls_bounds_are_checked(self):
        r=self.run_case('--bad-tls')
        self.assertEqual(r.returncode,21)
        self.assertIn('unsupported TLS module/offset',r.stderr)

    def test_rwlock_lifecycle_and_ownership(self):
        r=self.run_case('--rwlock-lifecycle')
        self.assertEqual(r.returncode,0,r.stdout+r.stderr)

    def test_rwlock_read_hold_released_by_other_thread(self):
        r=self.run_case('--rwlock-cross-thread')
        self.assertEqual(r.returncode,0,r.stdout+r.stderr)

    def test_rwlock_multiple_readers_exclude_writer(self):
        r=self.run_case('--rwlock-concurrency')
        self.assertEqual(r.returncode,0,r.stdout+r.stderr)

    def test_rwlock_timeouts_use_orbis_errors(self):
        r=self.run_case('--rwlock-timeouts')
        self.assertEqual(r.returncode,0,r.stdout+r.stderr)
