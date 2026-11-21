import os
import subprocess
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
SCRIPT = os.path.join(HERE, "dyntrace_oracle_fixture.py")
HEADER = os.path.join(ROOT, "engine", "tests", "melee_oracle_fixture.h")


class TestOracleFixture(unittest.TestCase):
    def test_committed_header_matches_the_dumps(self):
        # The generator also asserts every derived chain and men loss against the dumps while it runs.
        run = subprocess.run([sys.executable, SCRIPT, "--check", HEADER], capture_output=True, text=True)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == "__main__":
    unittest.main()
