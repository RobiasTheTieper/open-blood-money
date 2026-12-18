"""Validate release metadata in the checked-out tag before building."""
import json
from pathlib import Path
import re
import sys


def check(root, tag):
    if not re.fullmatch(r"v[0-9]+(?:[.][0-9]+){2}(?:[-+][A-Za-z0-9_.-]+)?", tag):
        raise ValueError(f"Unexpected release tag {tag}")
    version = json.loads((root / "port/port.json").read_text())["version"]
    if version != tag[1:]:
        raise ValueError(f"Launcher version {version} does not match {tag}")
    notes = root / ".github/releases" / f"{tag}.md"
    if not notes.is_file() or not notes.read_text().strip():
        raise ValueError(f"Missing release notes for {tag}")


if __name__ == "__main__":
    check(Path(__file__).resolve().parents[2], sys.argv[1])
