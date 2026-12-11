#!/usr/bin/env python3
"""Scan added Git-history file lines for likely personal contact information.

Commit metadata is intentionally excluded. Findings are reported by location only;
the matched contact value is never printed to CI logs.
"""

from __future__ import annotations

import re
import subprocess
import sys
from dataclasses import dataclass


EMAIL_RE = re.compile(
    r"(?<![A-Za-z0-9.!#$%&'*+/=?^_`{|}~-])"
    r"[A-Za-z0-9.!#$%&'*+/=?^_`{|}~-]+@"
    r"(?:[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?\.)+"
    r"[A-Za-z]{2,63}"
    r"(?![A-Za-z0-9-])"
)
INTERNATIONAL_PHONE_RE = re.compile(
    r"(?<![A-Za-z0-9])(?:\+|00)\d{1,3}"
    r"(?:[ .()\-]*\d){7,14}(?!\d)"
)
PLACEHOLDER_DOMAINS = {"example.com", "example.org", "example.net", "example.test", "example.invalid"}


def is_placeholder_domain(domain: str) -> bool:
    normalized = domain.lower().rstrip(".")
    return normalized in PLACEHOLDER_DOMAINS or any(
        normalized.endswith("." + reserved) for reserved in PLACEHOLDER_DOMAINS
    ) or normalized.split(".", 1)[0] == "example"


def is_reserved_test_phone(value: str) -> bool:
    digits = "".join(character for character in value if character.isdigit())
    # NANP 555-0100 through 555-0199 are reserved fictional numbers.
    return len(digits) == 11 and digits.startswith("1") and digits[4:7] == "555" and 100 <= int(digits[7:]) <= 199


@dataclass(frozen=True)
class Finding:
    commit: str
    path: str
    category: str
    line_number: int


def scan_added_patch(patch: str) -> list[Finding]:
    findings: list[Finding] = []
    commit = "unknown"
    path = "unknown"
    new_line = 0

    for line in patch.splitlines():
        if line.startswith("commit:"):
            commit = line.removeprefix("commit:").strip()[:12] or "unknown"
            continue
        if line.startswith("+++ b/"):
            path = line[6:]
            continue
        if line.startswith("@@"):
            match = re.search(r"\+(\d+)(?:,(\d+))?\s+@@", line)
            if match:
                new_line = int(match.group(1))
            continue
        if line.startswith("+") and not line.startswith("+++"):
            content = line[1:]
            for match in EMAIL_RE.finditer(content):
                address = match.group(0)
                domain = address.rsplit("@", 1)[1].lower()
                if not is_placeholder_domain(domain):
                    findings.append(Finding(commit, path, "email address", new_line))
                    break
            phone_match = INTERNATIONAL_PHONE_RE.search(content)
            if phone_match and not is_reserved_test_phone(phone_match.group(0)):
                findings.append(Finding(commit, path, "international phone number", new_line))
            new_line += 1
        elif line.startswith(" ") or line == "":
            if line:
                new_line += 1

    return findings


def read_history_patch() -> str:
    command = [
        "git", "log", "--all", "--format=commit:%H",
        "--no-ext-diff", "--no-renames", "--unified=0", "--",
    ]
    result = subprocess.run(command, check=True, capture_output=True, text=True, errors="replace")
    return result.stdout


def main() -> int:
    try:
        findings = scan_added_patch(read_history_patch())
    except (OSError, subprocess.CalledProcessError) as error:
        print(f"Sensitive-history scan could not inspect Git history: {error}", file=sys.stderr)
        return 2

    if findings:
        print(f"Sensitive-history scan found {len(findings)} possible contact-data exposure(s):")
        for item in findings:
            print(f"- {item.category}: {item.path}:{item.line_number} (commit {item.commit})")
        print("Matched values are intentionally redacted. Review the referenced historical additions.")
        return 1

    print("Sensitive-history scan passed: no non-placeholder email addresses or international phone numbers found in added file content.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
