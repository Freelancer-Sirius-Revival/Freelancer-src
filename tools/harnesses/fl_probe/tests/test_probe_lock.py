"""Unit tests for the run locks (probe_lock.py) and the copy of the game binaries folder at
staging (runner.stage_bin_files): a lock held by another process makes a run wait and then fail, a
lock of a killed process is taken over and the game processes it left are ended, and a binaries
folder that is being written stops the copy."""

from __future__ import annotations

import io
import msvcrt
import os
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

from tools.harnesses.fl_probe import probe_lock, runner

PACKAGE_DIR = Path(probe_lock.__file__).resolve().parent

# A process that takes the lock at argv[1], records a child process when argv[2] is "child",
# prints "held" and sleeps until it is killed.
HOLDER = r"""
import subprocess, sys, time
sys.path.insert(0, sys.argv[3])
import probe_lock
lock = probe_lock.ProbeLock(__import__("pathlib").Path(sys.argv[1]), "test lock", "tree-x")
lock.acquire("run holder.ini", 5)
if sys.argv[2] == "child":
    child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(120)"])
    lock.add_child(child.pid)
    print(child.pid, flush=True)
print("held", flush=True)
time.sleep(120)
"""


class LockTestBase(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = Path(tmp.name)
        self.path = self.dir / "probe.lock"
        self.out = io.StringIO()

    def start_holder(self, child: bool = False) -> tuple[subprocess.Popen, int | None]:
        proc = subprocess.Popen([sys.executable, "-c", HOLDER, str(self.path),
                                 "child" if child else "-", str(PACKAGE_DIR)],
                                stdout=subprocess.PIPE, text=True)
        self.addCleanup(self._end, proc)
        child_pid = int(proc.stdout.readline()) if child else None
        self.assertEqual(proc.stdout.readline().strip(), "held")
        return proc, child_pid

    @staticmethod
    def _end(proc: subprocess.Popen) -> None:
        if proc.poll() is None:
            proc.kill()
            proc.wait(10)
        if proc.stdout is not None:
            proc.stdout.close()

    def lock(self, **kwargs) -> probe_lock.ProbeLock:
        return probe_lock.ProbeLock(self.path, "test lock", "tree-y", out=self.out, **kwargs)


class ProbeLockTest(LockTestBase):
    def test_acquire_writes_and_release_removes_the_holder_record(self):
        lock = self.lock()
        lock.acquire("run a.ini", 1)
        owner = probe_lock.read_owner(lock.owner_path)
        self.assertEqual(owner["pid"], os.getpid())
        self.assertEqual(owner["what"], "run a.ini")
        self.assertEqual(owner["tree"], "tree-y")
        lock.release()
        self.assertFalse(lock.owner_path.exists())
        self.assertFalse(lock.held)
        self.assertEqual(self.out.getvalue(), "")

    def test_nested_acquire_counts(self):
        lock = self.lock()
        lock.acquire("outer", 1)
        lock.acquire("inner", 1)
        lock.release()
        self.assertTrue(lock.held)
        self.assertTrue(lock.owner_path.exists())
        lock.release()
        self.assertFalse(lock.held)

    def test_second_lock_object_in_the_same_process_waits(self):
        first = self.lock()
        first.acquire("run a.ini", 1)
        self.addCleanup(first.release)
        with self.assertRaises(probe_lock.ProbeLockTimeout):
            self.lock().acquire("run b.ini", 0.3)

    def test_lock_of_another_process_waits_then_fails_with_the_holder(self):
        holder, _ = self.start_holder()
        lock = self.lock()
        t0 = time.monotonic()
        with self.assertRaises(probe_lock.ProbeLockTimeout) as caught:
            lock.acquire("run b.ini", 0.6)
        self.assertGreaterEqual(time.monotonic() - t0, 0.6)
        message = str(caught.exception)
        self.assertIn(f"pid {holder.pid}", message)
        self.assertIn("run holder.ini", message)
        self.assertIn("--lock-wait", message)
        # One line while waiting, naming the holder; the waiter's marker is gone afterwards.
        lines = self.out.getvalue().splitlines()
        self.assertEqual(len(lines), 1)
        self.assertTrue(lines[0].startswith("waiting for the test lock (pid "), lines[0])
        self.assertFalse(lock.wait_path.exists())
        self.assertFalse(lock.held)

    def test_waiter_gets_the_lock_when_the_holder_releases(self):
        holder, _ = self.start_holder()
        lock = self.lock()
        # The holder ends cleanly (its record removed) while the waiter waits.
        def end_cleanly():
            time.sleep(0.5)
            probe_lock.ProbeLock(self.path, "x").owner_path.unlink()
            holder.kill()
        import threading
        threading.Thread(target=end_cleanly).start()
        waited = lock.acquire("run b.ini", 10)
        self.addCleanup(lock.release)
        self.assertGreaterEqual(waited, 0.4)
        self.assertNotIn("taken over", self.out.getvalue())

    def test_lock_of_a_killed_process_is_taken_over(self):
        holder, _ = self.start_holder()
        holder.kill()
        holder.wait(10)
        seen: list[dict] = []
        lock = self.lock(on_takeover=seen.append)
        lock.acquire("run b.ini", 5)
        self.addCleanup(lock.release)
        self.assertEqual(len(seen), 1)
        self.assertEqual(seen[0]["pid"], holder.pid)
        self.assertIn("ended without releasing", self.out.getvalue())
        self.assertIn("taken over", self.out.getvalue())
        self.assertEqual(probe_lock.read_owner(lock.owner_path)["pid"], os.getpid())

    def test_takeover_ends_the_processes_the_dead_holder_left(self):
        holder, child_pid = self.start_holder(child=True)
        self.assertTrue(probe_lock.process_alive(child_pid))
        holder.kill()
        holder.wait(10)
        self.assertTrue(probe_lock.process_alive(child_pid))
        lock = self.lock(on_takeover=lambda owner: probe_lock.end_left_children(owner, self.out))
        lock.acquire("run b.ini", 5)
        self.addCleanup(lock.release)
        self.assertFalse(probe_lock.process_alive(child_pid))
        self.assertIn(f"ended python.exe {child_pid}", self.out.getvalue().lower())

    def test_left_child_with_another_image_is_not_ended(self):
        # A recorded pid now used by another program (pid reuse) stays.
        owner = {"children": [{"pid": os.getpid(), "image": r"C:\nowhere\freelancer.exe"}]}
        self.assertEqual(probe_lock.end_left_children(owner, self.out), [])

    def test_waiting_markers_of_live_and_dead_processes(self):
        lock = self.lock()
        self.assertFalse(lock._others_waiting())
        holder, _ = self.start_holder()
        live = self.path.with_name(f"{self.path.name}.wait.{holder.pid}")
        live.write_text("x", encoding="utf-8")
        self.assertTrue(lock._others_waiting())
        holder.kill()
        holder.wait(10)
        self.assertFalse(lock._others_waiting())
        self.assertFalse(live.exists())

    def test_holder_steps_back_after_a_release_when_another_process_waits(self):
        lock = self.lock()
        lock.acquire("run a.ini", 1)
        lock.release()
        with mock.patch.object(lock, "_others_waiting", return_value=True):
            t0 = time.monotonic()
            lock.acquire("run b.ini", 1)
            self.assertGreaterEqual(time.monotonic() - t0, probe_lock.YIELD_SECONDS * 0.9)
        lock.release()


class RunnerLocksTest(LockTestBase):
    def test_probe_locks_take_tree_then_machine_and_release_both(self):
        tree = probe_lock.ProbeLock(self.dir / "tree.lock", "tree", out=self.out)
        machine = probe_lock.ProbeLock(self.dir / "machine.lock", "machine", out=self.out)
        with mock.patch.object(runner, "TREE_LOCK", tree), mock.patch.object(runner, "MACHINE_LOCK", machine):
            with runner.probe_locks("run x.ini", machine=True):
                self.assertTrue(tree.held and machine.held)
                runner.note_child(os.getpid())
                self.assertEqual(probe_lock.read_owner(machine.owner_path)["children"][0]["pid"], os.getpid())
            self.assertFalse(tree.held or machine.held)
            with runner.probe_locks("build", machine=False):
                self.assertTrue(tree.held)
                self.assertFalse(machine.held)
            # A run takes the machine lock when it needs it; the end of the body releases it.
            with mock.patch.object(runner, "unlocked_run_processes", return_value=[]):
                with runner.probe_locks("run y.ini"):
                    self.assertFalse(machine.held)
                    runner.take_machine_lock("run y.ini")
                    runner.take_machine_lock("run y.ini")
                    self.assertTrue(machine.held)
            self.assertFalse(tree.held or machine.held)

    def test_pass_stops_at_a_lock_timeout(self):
        scenarios = [Path("a.ini"), Path("b.ini")]
        timeout = probe_lock.ProbeLockTimeout("taken")
        with tempfile.TemporaryDirectory() as out, \
                mock.patch.object(runner, "select_pass_scenarios", return_value=scenarios), \
                mock.patch.object(runner, "parse_scenario", return_value={"expect_sets": {}, "probe": {}}), \
                mock.patch.object(runner, "run_scenario", side_effect=timeout) as run, \
                mock.patch.object(runner, "DEFAULT_OUT_ROOT", Path(out)), \
                mock.patch("sys.stdout", io.StringIO()) as printed:
            self.assertEqual(runner.run_pass(["quick"], None, "after", []), 1)
        self.assertEqual(run.call_count, 1)
        self.assertIn("1 not run of 2", printed.getvalue())

    def test_run_waits_for_another_game_instance_and_runs_again(self):
        tree = probe_lock.ProbeLock(self.dir / "tree.lock", "tree", out=self.out)
        machine = probe_lock.ProbeLock(self.dir / "machine.lock", "machine", out=self.out)
        runs = [runner.OtherGameInstance([4242]), {"passed": True}]

        def run_once(*args, **kwargs):
            result = runs.pop(0)
            if isinstance(result, Exception):
                raise result
            return result

        clients = [[4242], [4242], []]
        with mock.patch.object(runner, "TREE_LOCK", tree), mock.patch.object(runner, "MACHINE_LOCK", machine), \
                mock.patch.object(runner, "unlocked_run_processes", return_value=[]), \
                mock.patch.object(runner, "_run_scenario", side_effect=run_once) as run, \
                mock.patch.object(runner, "other_game_clients", side_effect=lambda *a: clients.pop(0)), \
                mock.patch.object(runner.time, "sleep"), \
                mock.patch("sys.stderr", io.StringIO()) as err:
            summary = runner.run_scenario(Path("x.ini"))
        self.assertEqual(run.call_count, 2)
        self.assertTrue(summary["passed"])
        self.assertIn("another game instance is running (freelancer.exe 4242)", err.getvalue())
        self.assertFalse(tree.held or machine.held)

    def test_another_game_instance_that_stays_ends_the_wait(self):
        with mock.patch.object(runner, "other_game_clients", return_value=[4242]), \
                mock.patch("sys.stderr", io.StringIO()):
            with self.assertRaises(probe_lock.ProbeLockTimeout):
                runner.wait_for_other_game([4242], 0.0)

    def test_unlocked_runs_are_game_processes_of_a_staging_folder(self):
        images = {1: r"F:\wt\tools\harnesses\.staging\bin\FLServer.exe",
                  2: r"F:\games\Freelancer\EXE\FLServer.exe",
                  3: r"F:\wt\tools\harnesses\fl_probe\build\idle_connect.exe",
                  4: r"F:\wt\tools\harnesses\.staging\original\EXE\FLServer.exe"}
        listed = [("FLServer.exe", 1), ("FLServer.exe", 2), ("idle_connect.exe", 3), ("FLServer.exe", 4)]
        with mock.patch.object(runner, "running_processes", return_value=listed), \
                mock.patch.object(runner.probe_lock, "process_image", side_effect=images.get):
            self.assertEqual([pid for _, pid, _ in runner.unlocked_run_processes()], [1, 3, 4])


class StageBinTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        self.src = root / "bin"
        self.dst = root / "staged"
        self.src.mkdir()
        self.dst.mkdir()
        old = time.time() - 60
        for name in ("freelancer.exe", "common.dll", "common.pdb", "readme.txt"):
            path = self.src / name
            path.write_bytes(name.encode() * 10)
            os.utime(path, (old, old))
        self.err = io.StringIO()
        patcher = mock.patch("sys.stderr", self.err)
        patcher.start()
        self.addCleanup(patcher.stop)

    def stage(self, retry: float = 0.3) -> None:
        runner.stage_bin_files(self.src, self.dst, False, retry_seconds=retry, pause=0.05)

    def test_quiet_folder_is_copied(self):
        self.stage()
        self.assertEqual(sorted(p.name for p in self.dst.iterdir()),
                         ["common.dll", "common.pdb", "freelancer.exe"])
        self.assertEqual(self.err.getvalue(), "")

    def test_file_written_just_now_fails_after_the_retries(self):
        (self.src / "common.dll").write_bytes(b"new")
        with self.assertRaises(RuntimeError) as caught:
            self.stage()
        self.assertIn("is being written", str(caught.exception))
        self.assertIn("common.dll was written", str(caught.exception))
        self.assertEqual(len(self.err.getvalue().splitlines()), 1)

    def test_file_that_becomes_quiet_is_copied_on_a_retry(self):
        (self.src / "common.dll").write_bytes(b"new")
        with mock.patch.object(runner, "BIN_QUIET_SECONDS", 0.2):
            self.stage(retry=5)
        self.assertEqual((self.dst / "common.dll").read_bytes(), b"new")
        self.assertIn("tries again", self.err.getvalue())

    def test_file_changed_during_the_copy_fails(self):
        real_copy = runner.shutil.copy2

        def copy_and_touch(src, dst, *args, **kwargs):
            result = real_copy(src, dst, *args, **kwargs)
            if Path(src).name == "common.dll":
                Path(src).write_bytes(b"changed by a build")
            return result

        with mock.patch.object(runner.shutil, "copy2", side_effect=copy_and_touch):
            with self.assertRaises(RuntimeError) as caught:
                self.stage()
        self.assertIn("common.dll", str(caught.exception))

    def test_locked_source_file_fails(self):
        with open(self.src / "common.pdb", "r+b") as handle:
            msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
            try:
                with self.assertRaises(RuntimeError) as caught:
                    self.stage()
            finally:
                handle.seek(0)
                msvcrt.locking(handle.fileno(), msvcrt.LK_UNLCK, 1)
        self.assertIn("common.pdb cannot be read", str(caught.exception))

    def test_staged_file_in_use_names_the_staging_folder(self):
        def in_use(src, dst, *args, **kwargs):
            raise PermissionError(13, "The process cannot access the file", str(dst))

        with mock.patch.object(runner.shutil, "copy2", side_effect=in_use):
            with self.assertRaises(RuntimeError) as caught:
                self.stage()
        self.assertIn("staged file", str(caught.exception))
        self.assertEqual(self.err.getvalue(), "")

class RunProfileTest(unittest.TestCase):
    def test_single_player_run_has_its_own_folder_and_log(self):
        profile = runner.run_profile(runner.probe_settings(False), False)
        self.assertEqual(profile["user_dir"], runner.STAGING_DIR / "My Games" / "Freelancer")
        self.assertTrue(profile["fresh"] and profile["isolated"])
        self.assertEqual(profile["spew_file"], runner.SPEW_FILE)
        self.assertTrue(runner.SPEW_FILE.startswith("fl_probe_spew_"))

    def test_scenario_profile_folder_is_kept(self):
        lines = runner.probe_settings(False) + ["[Paths] folders_beside_game = true",
                                                "[Paths] documents_folder = repair_profile"]
        profile = runner.run_profile(lines, False)
        self.assertEqual(profile["user_dir"], runner.STAGING_DIR / "repair_profile" / "Freelancer")
        self.assertFalse(profile["fresh"])
        self.assertTrue(profile["isolated"])

    def test_multiplayer_keeps_the_probe_user_folders(self):
        lines = runner.probe_settings(True)
        self.assertNotIn("[Paths] folders_beside_game = true", lines)
        profile = runner.run_profile(lines, True)
        self.assertIsNone(profile["user_dir"])
        self.assertTrue(profile["isolated"])

    def test_scenario_settings_file_shares_only_the_log(self):
        profile = runner.run_profile([], False)
        self.assertEqual(profile["redirect"], runner.SP_USER_DIR)
        self.assertEqual(profile["user_dir"], runner.SP_USER_DIR / "Documents" / "My Games" / "Freelancer")
        self.assertTrue(profile["fresh"])
        self.assertEqual(profile["spew_file"], "FLSpew.txt")
        self.assertFalse(profile["isolated"])

    def test_no_run_uses_the_owner_folders(self):
        lines = runner.probe_settings(False) + ["[Paths] folders_beside_game = false"]
        profile = runner.run_profile(lines, False)
        self.assertEqual(profile["redirect"], runner.SP_USER_DIR)
        self.assertTrue(profile["user_dir"].is_relative_to(runner.STAGING_DIR))

    def test_staged_freelancer_ini_allows_a_second_instance(self):
        text = runner.patch_freelancer_ini("[Developer]\r\nrun_when_inactive = false\r\n", None)
        self.assertIn("allow_multiple_instances = true", text)


if __name__ == "__main__":
    unittest.main()
