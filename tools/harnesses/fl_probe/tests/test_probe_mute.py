import os
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import probe_mute  # noqa: E402


class GameMuterTest(unittest.TestCase):
    def test_a_process_without_sound_has_no_session_and_the_thread_ends(self):
        muter = probe_mute.GameMuter(os.getpid())
        muter.start()
        self.assertEqual(muter.stop(), 0)
        if muter._thread is not None:
            self.assertFalse(muter._thread.is_alive())

    def test_stop_without_start(self):
        self.assertEqual(probe_mute.GameMuter(1).stop(), 0)


if __name__ == "__main__":
    unittest.main()
