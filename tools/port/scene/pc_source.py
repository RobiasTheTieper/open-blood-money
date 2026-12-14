"""Steam scene input for the level tools, using the port's own converters."""
from dataclasses import dataclass
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile


def child(folder, name):
    """Match the installation's case even on a case-sensitive filesystem."""
    for path in folder.iterdir():
        if path.name.casefold() == name.casefold():
            return path
    raise FileNotFoundError(f"Missing game data: {folder / name}")


@dataclass(frozen=True)
class PcInstall(os.PathLike):
    root: Path
    converter: Path

    def __fspath__(self):
        return os.fspath(self.root)

    def __str__(self):
        return str(self.root)

    def stat(self):
        return self.root.stat()

    def archive(self, name):
        _, code, short = name.replace("\\", "/").split("/")
        folder = child(child(self.root, "Scenes"), code)
        matches = [p for p in folder.iterdir() if p.suffix.lower() == ".zip" and
                   p.stem[:8].upper() == Path(short).stem.upper()]
        if len(matches) != 1:
            raise ValueError(f"{name}: expected one matching PC archive in {folder}, found {len(matches)}")
        return matches[0]

    def inputs(self, base):
        archive = self.archive(base["archive"])
        yield archive
        for name in base.get("loose", []):
            yield child(archive.parent, archive.stem + Path(name).suffix)

    def read(self, base):
        archive, *loose = self.inputs(base)
        with zipfile.ZipFile(archive) as z:
            members = {i.filename.replace("\\", "/"): z.read(i) for i in z.infolist() if not i.is_dir()}
        stem, = (p[:-4] for p in members if p.upper().endswith(".GMS"))
        files = {p[-3:].upper(): p for p in members if p[:-4].lower() == stem.lower() and p[-4] == "."}
        # Only fixed names enter the scratch directory. Never extract paths from a ZIP.
        convert = {"PRM", "TEX", "ANM", "OCT", "PRP", "BUF"} & files.keys()
        with tempfile.TemporaryDirectory(prefix="obm-scene-") as tmp:
            for ext in convert | ({"MAT"} & files.keys()):
                (Path(tmp) / f"scene.{ext}").write_bytes(members[files[ext]])
            subprocess.run([str(self.converter.resolve()), "--convert-level-scene", tmp], check=True, timeout=180)
            for ext in convert:
                result = Path(tmp) / f"converted.{ext}"
                if not result.is_file():
                    raise ValueError(f"Cannot convert {archive.name} {ext}. Update the game executable.")
                members[files[ext]] = result.read_bytes()
        return members, {name: p.read_bytes() for name, p in zip(base.get("loose", []), loose)}
