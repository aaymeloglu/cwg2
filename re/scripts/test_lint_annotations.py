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
        self.assertTrue(any("bad address" in p for p in lint(self.ann)))

    def test_unknown_subsystem_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\t\trender\ttentative\t\n")
        self.assertTrue(any("unknown subsystem" in p for p in lint(self.ann)))

    def test_named_function_requires_evidence(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\tloader_X\tloader\tconfirmed\t \n")
        self.assertTrue(any("lacks evidence" in p for p in lint(self.ann)))

    def test_bad_confidence_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\t\tloader\tmaybe\t\n")
        self.assertTrue(any("bad confidence" in p for p in lint(self.ann)))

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
        self.assertTrue(any("bad name" in p for p in lint(self.ann)))

    def test_bad_comment_kind_rejected(self):
        self.write("comments.d/a.tsv", HEADER_C + "00401000\tbanner\thi\n")
        self.assertTrue(any("bad kind" in p for p in lint(self.ann)))

    def test_wrong_header_rejected(self):
        self.write("functions.d/a.tsv", "addr\tname\n00401000\tx\n")
        self.assertTrue(any("header" in p for p in lint(self.ann)))

    def test_duplicate_comment_kind_at_address_rejected(self):
        self.write("comments.d/a.tsv", HEADER_C + "00401000\tplate\tfirst\n")
        self.write("comments.d/b.tsv", HEADER_C + "00401000\tplate\tsecond\n")
        self.assertTrue(any("duplicate comment" in p for p in lint(self.ann)))

    def test_different_comment_kinds_at_same_address_allowed(self):
        self.write("comments.d/a.tsv", HEADER_C +
                   "00401000\tplate\tone\n" +
                   "00401000\teol\ttwo\n")
        self.assertEqual(lint(self.ann), [])

    def test_function_name_without_subsystem_prefix_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\tReadUdt\tloader\tconfirmed\tev\n")
        self.assertTrue(any("prefix" in p for p in lint(self.ann)))

    def test_function_name_prefix_mismatching_tag_rejected(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\tcombat_ReadUdt\tloader\tconfirmed\tev\n")
        self.assertTrue(any("prefix" in p for p in lint(self.ann)))

    def test_seed_style_crt_row_passes(self):
        # Mirrors the real seed fragment: a named crt function whose name
        # carries the crt_ prefix.
        self.write("functions.d/a.tsv", HEADER_F +
                   "004e1270\tcrt_WinMainCRTStartup\tcrt\tconfirmed\t"
                   "PE entry point per Ghidra auto-analysis\n")
        self.assertEqual(lint(self.ann), [])

    def test_extra_tab_reports_column_count(self):
        self.write("functions.d/a.tsv", HEADER_F +
                   "00401000\tloader_X\tloader\tconfirmed\tev\textra\n")
        self.assertTrue(any("columns" in p for p in lint(self.ann)))

    def test_non_utf8_fragment_reported_not_crash(self):
        with open(os.path.join(self.ann, "functions.d", "a.tsv"), "wb") as f:
            f.write(HEADER_F.encode("utf-8") +
                    b"00401000\t\tloader\ttentative\t\xff\n")
        problems = lint(self.ann)
        self.assertTrue(any("a.tsv" in p and "decode" in p for p in problems),
                        problems)

    def test_missing_fragment_directory_reported(self):
        os.rmdir(os.path.join(self.ann, "globals.d"))
        self.assertTrue(any("missing" in p and "globals.d" in p
                            for p in lint(self.ann)))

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
        self.assertTrue(any("bad address" in p for p in problems), problems)


class TestQuoteVerbatim(LintFixture):
    def write_strings(self, content):
        path = os.path.join(self.ann, "strings.txt")
        with open(path, "w") as f:
            f.write(content)
        return path

    def test_quote_verbatim_check_flags_unmatched_quote(self):
        # evidence quotes "Foo Bar" but strings.txt only has "Foo Baz"
        self.write("functions.d/x.tsv", HEADER_F +
                   '00401000\tloader_Thing\tloader\tconfirmed\tstring "Foo Bar" at 00401000\n')
        strings = self.write_strings('00500000 1 "Foo Baz" 00401000\n')
        problems = lint(self.ann, strings_txt=strings)
        self.assertTrue(any("Foo Bar" in p and "strings.txt" in p for p in problems),
                        problems)

    def test_quote_verbatim_check_passes_matching_quote(self):
        self.write("functions.d/x.tsv", HEADER_F +
                   '00401000\tloader_Thing\tloader\tconfirmed\tstring "Foo Baz" at 00401000\n')
        strings = self.write_strings('00500000 1 "Foo Baz" 00401000\n')
        problems = lint(self.ann, strings_txt=strings)
        self.assertEqual([p for p in problems if "Foo Baz" in p], [])

    def test_quote_verbatim_check_covers_globals_evidence(self):
        self.write("globals.d/x.tsv", HEADER_G +
                   '004f0000\tg_Thing\tint\tconfirmed\tstring "Bar Qux" nearby\n')
        strings = self.write_strings('00500000 1 "only this" 004f0000\n')
        problems = lint(self.ann, strings_txt=strings)
        self.assertTrue(any("Bar Qux" in p and "strings.txt" in p for p in problems),
                        problems)

    def test_quote_check_skipped_without_strings_file(self):
        # CI has no re/export; lint must not require it
        self.write("functions.d/x.tsv", HEADER_F +
                   '00401000\tloader_Thing\tloader\tconfirmed\tstring "anything" here\n')
        problems = lint(self.ann, strings_txt=None)
        self.assertEqual([p for p in problems if "strings.txt" in p], [])


class TestStaleName(LintFixture):
    def test_stale_name_check_flags_named_addr_referenced_as_fun(self):
        # comments refer to FUN_00401000 but functions.d names that address
        self.write("functions.d/x.tsv", HEADER_F +
                   '00401000\tloader_Thing\tloader\tconfirmed\tevidence here\n')
        self.write("comments.d/x.tsv", HEADER_C +
                   "00402000\tplate\tcalls FUN_00401000 for things\n")
        problems = lint(self.ann)
        self.assertTrue(any("FUN_00401000" in p and "loader_Thing" in p
                            for p in problems), problems)

    def test_stale_name_check_allows_unnamed_fun_refs(self):
        self.write("functions.d/x.tsv", HEADER_F +
                   "00401000\t\tloader\ttentative\t\n")
        self.write("comments.d/x.tsv", HEADER_C +
                   "00402000\tplate\tcalls FUN_00401000 for things\n")
        problems = lint(self.ann)
        self.assertEqual([p for p in problems if "FUN_00401000" in p], [])

    def test_stale_name_check_flags_named_global_referenced_as_dat(self):
        self.write("globals.d/x.tsv", HEADER_G +
                   "00500000\tg_Thing\tint\tconfirmed\tevidence here\n")
        self.write("comments.d/x.tsv", HEADER_C +
                   "00402000\tplate\treads DAT_00500000 each tick\n")
        problems = lint(self.ann)
        self.assertTrue(any("DAT_00500000" in p and "g_Thing" in p
                            for p in problems), problems)

    def test_stale_name_check_allows_unnamed_dat_refs(self):
        self.write("globals.d/x.tsv", HEADER_G +
                   "00500000\t\tint\ttentative\t\n")
        self.write("comments.d/x.tsv", HEADER_C +
                   "00402000\tplate\treads DAT_00500000 each tick\n")
        problems = lint(self.ann)
        self.assertEqual([p for p in problems if "DAT_00500000" in p], [])

    def test_stale_name_check_scans_evidence_fields_too(self):
        # a stale ref living in an evidence field, not just a comment
        self.write("functions.d/x.tsv", HEADER_F +
                   "00401000\tloader_Thing\tloader\tconfirmed\tev\n" +
                   "00403000\tloader_Other\tloader\tconfirmed\tcalls FUN_00401000\n")
        problems = lint(self.ann)
        self.assertTrue(any("FUN_00401000" in p and "loader_Thing" in p
                            for p in problems), problems)

    def test_stale_name_check_leaves_unnamed_lab_refs_legal(self):
        # LAB_ addresses that the DB never names must stay legal
        self.write("comments.d/x.tsv", HEADER_C +
                   "00402000\tplate\tfalls through to LAB_004afa90\n")
        problems = lint(self.ann)
        self.assertEqual([p for p in problems if "LAB_004afa90" in p], [])


if __name__ == "__main__":
    unittest.main()
