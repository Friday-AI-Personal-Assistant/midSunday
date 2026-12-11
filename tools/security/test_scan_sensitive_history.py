import importlib.util
import unittest
from pathlib import Path

SCRIPT = Path(__file__).with_name("scan_sensitive_history.py")
SPEC = importlib.util.spec_from_file_location("scan_sensitive_history", SCRIPT)
MODULE = importlib.util.module_from_spec(SPEC)
assert SPEC and SPEC.loader
SPEC.loader.exec_module(MODULE)


class SensitiveHistoryScannerTests(unittest.TestCase):
    def test_detects_email_in_added_content_without_printing_value(self):
        findings = MODULE.scan_added_patch(
            "commit:0123456789abcdef\n"
            "+++ b/src/config.ts\n"
            "@@ -0,0 +1 @@\n"
            "+const contact = 'private.person@company.example.org';\n"
        )
        self.assertEqual(len(findings), 1)
        self.assertEqual(findings[0].category, "email address")
        self.assertEqual(findings[0].path, "src/config.ts")

    def test_ignores_reserved_placeholder_email_domains(self):
        findings = MODULE.scan_added_patch(
            "commit:0123456789abcdef\n+++ b/README.md\n@@ -0,0 +1 @@\n"
            "+Contact user@example.com for the example.\n"
        )
        self.assertEqual(findings, [])

    def test_detects_international_phone_number(self):
        findings = MODULE.scan_added_patch(
            "commit:0123456789abcdef\n+++ b/settings.json\n@@ -0,0 +1 @@\n"
            "+{ \"support\": \"+1 (202) 555-0123\" }\n"
        )
        self.assertEqual(len(findings), 1)
        self.assertEqual(findings[0].category, "international phone number")

    def test_does_not_scan_commit_metadata_or_removed_lines(self):
        findings = MODULE.scan_added_patch(
            "commit:0123456789abcdef\n"
            "Author: Private Person <private.person@company.example.org>\n"
            "--- a/config.txt\n+++ b/config.txt\n"
            "@@ -1 +0,0 @@\n"
            "-private.person@company.example.org\n"
        )
        self.assertEqual(findings, [])

    def test_ignores_plain_dates_and_unprefixed_number_sequences(self):
        findings = MODULE.scan_added_patch(
            "commit:0123456789abcdef\n+++ b/notes.md\n@@ -0,0 +1,2 @@\n"
            "+Date: 2026-12-11\n+Build: 1234567890123\n"
        )
        self.assertEqual(findings, [])


if __name__ == "__main__":
    unittest.main()
