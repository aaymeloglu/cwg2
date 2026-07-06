import os
import subprocess
import sys
import tempfile
import unittest

from CheckCoverage import coverage

HEADER_F = "address\tname\tsubsystem\tconfidence\tevidence\n"

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                      "CheckCoverage.py")


class TestCoverage(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.root = self.dir.name
        os.makedirs(os.path.join(self.root, "ann", "functions.d"))
        with open(os.path.join(self.root, "functions.txt"), "w") as f:
            f.write("00401000 FUN_00401000 597\n"
                    "00401260 FUN_00401260 108\n"
                    "004e1270 entry 351\n")

    def tearDown(self):
        self.dir.cleanup()

    def ann(self, content):
        with open(os.path.join(self.root, "ann", "functions.d", "a.tsv"), "w") as f:
            f.write(content)

    def run_cli(self, *extra):
        return subprocess.run(
            [sys.executable, SCRIPT,
             os.path.join(self.root, "functions.txt"),
             os.path.join(self.root, "ann")] + list(extra),
            capture_output=True, text=True)

    def test_reports_missing_addresses(self):
        self.ann(HEADER_F + "00401000\t\tutil\ttentative\t\n")
        covered, missing = coverage(
            os.path.join(self.root, "functions.txt"),
            os.path.join(self.root, "ann"))
        self.assertEqual(covered, {"00401000"})
        self.assertEqual(missing, ["00401260", "004e1270"])

    def test_full_coverage_reports_nothing_missing(self):
        self.ann(HEADER_F +
                 "00401000\t\tutil\ttentative\t\n"
                 "00401260\t\tutil\ttentative\t\n"
                 "004e1270\t\tcrt\tconfirmed\t\n")
        _, missing = coverage(
            os.path.join(self.root, "functions.txt"),
            os.path.join(self.root, "ann"))
        self.assertEqual(missing, [])

    def test_stray_annotation_address_does_not_inflate_summary(self):
        # An annotation row whose address is not in the inventory (lint/
        # apply's concern) must not push the summary past the inventory:
        # full coverage plus one stray row still reads 3/3, not 4/4.
        self.ann(HEADER_F +
                 "00401000\t\tutil\ttentative\t\n"
                 "00401260\t\tutil\ttentative\t\n"
                 "004e1270\t\tcrt\tconfirmed\t\n"
                 "deadbeef\t\tutil\ttentative\t\n")
        result = self.run_cli()
        self.assertEqual(
            result.stdout.splitlines()[0],
            "CheckCoverage: 3/3 functions annotated, 0 missing")

    def test_duplicate_inventory_address_counted_once(self):
        with open(os.path.join(self.root, "functions.txt"), "a") as f:
            f.write("00401000 FUN_00401000_dup 597\n")
        _, missing = coverage(
            os.path.join(self.root, "functions.txt"),
            os.path.join(self.root, "ann"))
        self.assertEqual(missing, ["00401000", "00401260", "004e1270"])
        result = self.run_cli()
        self.assertEqual(
            result.stdout.splitlines()[0],
            "CheckCoverage: 0/3 functions annotated, 3 missing")

    def test_strict_exits_1_when_anything_missing(self):
        self.ann(HEADER_F + "00401000\t\tutil\ttentative\t\n")
        self.assertEqual(self.run_cli("--strict").returncode, 1)

    def test_strict_exits_0_when_fully_covered(self):
        self.ann(HEADER_F +
                 "00401000\t\tutil\ttentative\t\n"
                 "00401260\t\tutil\ttentative\t\n"
                 "004e1270\t\tcrt\tconfirmed\t\n")
        self.assertEqual(self.run_cli("--strict").returncode, 0)

    def test_non_strict_exits_0_despite_missing(self):
        self.ann(HEADER_F + "00401000\t\tutil\ttentative\t\n")
        self.assertEqual(self.run_cli().returncode, 0)


if __name__ == "__main__":
    unittest.main()
