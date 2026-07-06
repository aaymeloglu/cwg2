import os
import tempfile
import unittest

from CheckCoverage import coverage

HEADER_F = "address\tname\tsubsystem\tconfidence\tevidence\n"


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


if __name__ == "__main__":
    unittest.main()
