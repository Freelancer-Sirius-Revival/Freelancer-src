"""A multiplayer scenario does not start beside an FLServer that the runner did not start."""
from __future__ import annotations

import unittest
from unittest import mock

from tools.harnesses.fl_probe import runner


class OtherServers(unittest.TestCase):
    def test_running_server_is_refused(self) -> None:
        with self.assertRaisesRegex(RuntimeError, "process 42"):
            runner.refuse_other_servers([{"name": "FLServer.exe", "pid": 42}], wait_s=0.0)

    def test_server_that_exits_is_waited_for(self) -> None:
        lists = [[("FLServer.exe", 42)], []]
        with mock.patch.object(runner, "running_processes", side_effect=lists) as running, \
                mock.patch.object(runner.time, "sleep"):
            runner.refuse_other_servers([{"name": "FLServer.exe", "pid": 42}])
        self.assertEqual(running.call_count, 2)

    def test_client_alone_is_accepted(self) -> None:
        runner.refuse_other_servers([{"name": "freelancer.exe", "pid": 7}])
        runner.refuse_other_servers([])


if __name__ == "__main__":
    unittest.main()
