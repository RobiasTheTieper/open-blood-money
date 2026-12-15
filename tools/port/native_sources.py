"""Prepare native copies of matching files with small, local port changes."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
NATIVE = ROOT / "port/native"


def native_source(source, output, root=ROOT):
    """Select a complete port implementation, a patched copy, or the shared file."""
    path = Path(source)
    if not path.is_relative_to("src"):
        return root / path
    relative = path.relative_to("src")
    for directory in (root / "port/native", output):
        if (directory / relative).is_file():
            return directory / relative
    return root / path


def source_path(name):
    path = Path(name)
    if path.anchor or ".." in path.parts or path.suffix not in (".cpp", ".h"):
        raise ValueError(f"invalid game source path: {name}")
    return path


def prepare(output, root=ROOT):
    """Apply the game patches in isolation and return the inputs CMake must watch."""
    root = root.resolve()
    output = output.resolve()
    if output == root or any(output.is_relative_to(root / d) for d in ("src", "port/native", "port/patches")):
        raise ValueError("use a separate build directory for the patched sources")
    patches = sorted((root / "port/patches/game").glob("*.patch"))
    files = set()
    for patch in patches:
        for line in patch.read_text(encoding="utf-8").splitlines():
            if line.startswith("--- a/"):
                path = source_path(line[6:])
                if (root / "port/native" / path).exists():
                    raise ValueError(f"{patch}: {path} already has a native replacement")
                files.add(path)

    # Work outside the checkout. Never apply a patch to the matching sources.
    # Normalize CRLF checkouts and publish only after every hunk has applied.
    with tempfile.TemporaryDirectory(prefix="obm-native-") as work:
        stage = Path(work)
        for path in files:
            dest = stage / path
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes((root / "src" / path).read_bytes().replace(b"\r\n", b"\n"))
        if patches:
            env = dict(os.environ, GIT_CEILING_DIRECTORIES=str(stage.parent))
            for key in ("GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE"):
                env.pop(key, None)
            result = subprocess.run(["git", "-c", "core.autocrlf=false", "apply", "--no-index",
                                     "--whitespace=nowarn", *patches],
                                    cwd=stage, env=env, stderr=subprocess.PIPE, text=True)
            if result.returncode:
                raise ValueError(f"could not apply native game patches:\n{result.stderr.strip()}")
        # Preserve timestamps for unchanged files on incremental builds.
        for path in files:
            dest = output / path
            data = (stage / path).read_bytes()
            if not dest.exists() or dest.read_bytes() != data:
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(data)
        # A removed patch must not leave a stale header ahead of src/.
        manifest = output / "patched-files.txt"
        if manifest.is_file():
            for old in manifest.read_text(encoding="utf-8").splitlines():
                path = source_path(old)
                if path not in files:
                    (output / path).unlink(missing_ok=True)
        output.mkdir(parents=True, exist_ok=True)
        manifest.write_text("".join(p.as_posix() + "\n" for p in sorted(files)), encoding="utf-8")
    return sorted(files)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    for source in prepare(args.output):
        print(source.as_posix())
