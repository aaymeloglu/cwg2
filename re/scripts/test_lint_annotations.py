import os
import tempfile
import unittest

from LintAnnotations import lint

HEADER_F = "address\tname\tsubsystem\tconfidence\tevidence\n"
HEADER_G = "address\tname\ttype\tconfidence\tevidence\n"
HEADER_C = "address\tkind\tcomment\n"


class LintFixture(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.ann = self.dir.name
        for d in ("functions.d", "globals.d", "comments.d"):
            os.makedirs(os.path.join(self.ann, d))
        self.write("subsystems.txt", "# comment\nloader\ncombat\ncrt\n")

    def tearDown(self):
        self.dir.cleanup()

    def write(self, rel, content):
        with open(os.path.join(self.ann, rel), "w") as f:
            f.write(content)


class TestLint(LintFixture):
    def test_clean_db_passes(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\tloader_ReadUdt\tloader\tconfirmed\txrefs .UDT string\n" +
                   "00401260\t\tcombat\ttentative\t\n")
        self.write("globals.d/a.tsv", HEADER_G +
                   "004f0000\tg_GameState\tint\tprobable\twritten by main loop\n")
        self.write("comments.d/a.tsv", HEADER_C +
                   "00401000\tplate\tReads a .UDT file.\n")
        self.assertEqual(lint(self.ann), [])

    def test_bad_address_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "0x401000\tloader_X\tloader\tconfirmed\tevidence\n")
        self.assertTrue(any("address" in p for p in lint(self.ann)))

    def test_unknown_subsystem_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\t\trender\ttentative\t\n")
        self.assertTrue(any("subsystem" in p for p in lint(self.ann)))

    def test_named_function_requires_evidence(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\tloader_X\tloader\tconfirmed\t \n")
        self.assertTrue(any("evidence" in p for p in lint(self.ann)))

    def test_bad_confidence_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\t\tloader\tmaybe\t\n")
        self.assertTrue(any("confidence" in p for p in lint(self.ann)))

    def test_duplicate_address_across_fragments_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F + "00401000\t\tloader\ttentative\t\n")
        self.write("functions.d/b.tsv", HEADER_F + "00401000\t\tcombat\ttentative\t\n")
        self.assertTrue(any("duplicate address" in p for p in lint(self.ann)))

    def test_duplicate_name_across_functions_and_globals_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\tloader_X\tloader\tconfirmed\tev\n")
        self.write("globals.d/a.tsv", HEADER_G +
                   "004f0000\tloader_X\t\tconfirmed\tev\n")
        self.assertTrue(any("duplicate name" in p for p in lint(self.ann)))

    def test_bad_name_shape_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\tloader X\tloader\tconfirmed\tev\n")
        self.assertTrue(any("name" in p for p in lint(self.ann)))

    def test_bad_comment_kind_rejected(self):
        self.write("comments.d/a.tsv", HEADER_C + "00401000\tbanner\thi\n")
        self.assertTrue(any("kind" in p for p in lint(self.ann)))

    def test_wrong_header_rejected(self):
        self.write("functions.d/a.tsv", "addr\tname\n00401000\tx\n")
        self.assertTrue(any("header" in p for p in lint(self.ann)))

    def test_unterminated_quote_in_evidence_does_not_swallow_next_row(self):
        # Fields are raw tab-separated text, not CSV-quoted. An unbalanced
        # '"' in an evidence string (e.g. quoting a string constant) must
        # not make a CSV-quoting reader treat the rest of the file as one
        # giant quoted field -- that would silently merge the next row's
        # columns into this row's evidence text, hiding real problems (like
        # the bad address below) instead of flagging them.
        self.write("functions.d/a.tsv", HEADER_F +
                   '00401000\tloader_ReadUdt\tloader\tconfirmed\t"unterminated quote in evidence\n' +
                   '0x401260\t\tcombat\ttentative\t\n')
        problems = lint(self.ann)
        self.assertTrue(any("address" in p for p in problems), problems)


if __name__ == "__main__":
    unittest.main()
