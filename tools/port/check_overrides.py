#!/usr/bin/env python3
"""Check the port's replacements against the game source (docs/development/port/overrides.md).

    python -I tools/port/check_overrides.py            check
    python -I tools/port/check_overrides.py --update   record the current hashes

port/overrides.json lists the game functions and variables the port replaces. Each
one's definition in src/ must carry OBM_FN (OBM_VAR for a variable,
src/openblood/replaceable.h), and every marked definition in src/ must be listed.
A port version records the hash of the game's text it was made from (source_hash,
without the marker): when someone changes the function in src/, the hash no longer
matches and the port's version has to be looked at again, so this check fails and
names it. Check the reviewed port body too, including port subclasses with
a different port_name, and both files of each native replacement pair.
"""
import hashlib
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MANIFEST = ROOT / "port/overrides.json"


def function_text(source, name, signature=None):
    """The text of the game function NAME ("ZScriptC::SchedUpdate") in SOURCE: from its
    signature line to its closing brace, with line
    endings normalised. SIGNATURE, for an overloaded name, is text only the wanted
    overload's declaration contains."""
    text = source.replace("\r\n", "\n")
    pattern = re.compile(r"^[^/\n;{}]*\b" + re.escape(name) + r"\s*\([^;{]*\)\s*(const\s*)?\{", re.M)
    pieces = []
    for match in pattern.finditer(text):
        depth = 0
        for i in range(match.end() - 1, len(text)):
            if text[i] == "{":
                depth += 1
            elif text[i] == "}":
                depth -= 1
                if depth == 0:
                    pieces.append(text[match.start():i + 1])
                    break
    if signature:
        pieces = [piece for piece in pieces if signature in piece.split("{", 1)[0]]
    if not pieces:
        raise KeyError(name)
    return next((piece for piece in pieces if MARKERS[0] in piece.split("{", 1)[0]), pieces[0])


def variable_text(source, name):
    """The definition of the game variable NAME in SOURCE, up to its semicolon."""
    text = source.replace("\r\n", "\n")
    match = re.compile(r"^[^\n;{}()]*\b" + re.escape(name) + r"\s*=", re.M).search(text)
    if not match:
        raise KeyError(name)
    end = text.index(";\n", match.end())
    return text[match.start():end + 1]


MARKERS = ("OBM_FN ", "OBM_VAR ")


def unmarked(piece):
    for marker in MARKERS:
        piece = piece.replace(marker, "")
    return piece


def digest(text):
    return hashlib.sha1(text.replace("\r\n", "\n").encode()).hexdigest()[:16]


def native_pairs(root):
    """Only native files that shadow a matching source have two sides to review."""
    native = root / "port/native"
    pairs = {}
    for port in sorted(native.rglob("*")):
        if port.suffix not in (".h", ".cpp"):
            continue
        path = port.relative_to(native)
        original = root / "src" / path
        if original.is_file():
            pairs[path.as_posix()] = {
                "source_hash": digest(original.read_text(encoding="utf-8")),
                "port_hash": digest(port.read_text(encoding="utf-8")),
            }
    return pairs


def replacement_text(source, name, entry):
    symbol = entry.get("port_name", name.split("#", 1)[0])
    if entry.get("variable"):
        return variable_text(source, symbol)
    return function_text(source, symbol, entry.get("signature"))


def main(argv):
    update = argv == ["--update"]
    manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    problems = 0
    checked = 0
    for unit, entries in manifest["units"].items():
        text = (ROOT / unit).read_text(encoding="utf-8").replace("\r\n", "\n")
        for name, entry in entries.items():
            checked += 1
            if not (ROOT / entry["port"]).is_file():
                print(f"{unit}: {name}: no port source {entry['port']}")
                problems += 1
                continue
            port = (ROOT / entry["port"]).read_text(encoding="utf-8")
            try:
                current_port = digest(replacement_text(port, name, entry))
            except (KeyError, ValueError):
                print(f"{entry['port']}: no replacement definition for {name}")
                problems += 1
                continue
            if update:
                entry["port_hash"] = current_port
            elif current_port != entry.get("port_hash"):
                print(f"{entry['port']}: {name} changed, review against {unit} before --update")
                problems += 1
            try:
                # An overloaded function's entries are "Name#2" and so on, each with
                # the "signature" text that tells its overload apart.
                base = name.split("#", 1)[0]
                piece = variable_text(text, base) if entry.get("variable") else function_text(text, base, entry.get("signature"))
            except KeyError:
                print(f"{unit}: {name} not found (replaced in {entry['port']})")
                problems += 1
                continue
            marker = MARKERS[1] if entry.get("variable") else MARKERS[0]
            if marker not in piece.split("{", 1)[0].split("=", 1)[0]:
                print(f"{unit}: {name} is replaced in {entry['port']} but its definition has no {marker.strip()}")
                problems += 1
            current = digest(unmarked(piece))
            if current != entry.get("source_hash"):
                if update:
                    entry["source_hash"] = current
                else:
                    print(f"{unit}: {name} changed since its port version in {entry['port']} was made from it; "
                          "bring the port's up to date, then run tools/port/check_overrides.py --update")
                    problems += 1
    for path in sorted((ROOT / "src").rglob("*.c*")):
        if path.suffix not in (".c", ".cpp"):
            continue
        unit = path.relative_to(ROOT).as_posix()
        text = path.read_text(errors="replace")
        marked = len(re.findall(r"^(?:OBM_FN|OBM_VAR) ", text, re.M))
        listed = len(manifest["units"].get(unit, {}))
        if marked != listed:
            print(f"{unit}: {marked} definitions marked OBM_FN or OBM_VAR, {listed} listed in port/overrides.json")
            problems += 1
    native = native_pairs(ROOT)
    recorded = manifest.get("native", {})
    if not update:
        for path in sorted(native.keys() | recorded.keys()):
            if native.get(path) != recorded.get(path):
                print(f"port/native/{path}: replacement pair changed, review against src/{path} before --update")
                problems += 1
    if update and not problems:
        manifest["native"] = native
        MANIFEST.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        print("recorded the hashes of the port's versions")
        return 0
    print(f"{checked} replacements and {len(native)} native pairs checked, {problems} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
