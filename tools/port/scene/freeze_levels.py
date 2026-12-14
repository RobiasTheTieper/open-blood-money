"""Build the desktop level helper with PyInstaller, including generated schema metadata."""
import argparse
from dataclasses import asdict
import json
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT))
from tools.port.scene import prp_schema


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="obm-freeze-") as tmp:
        schema = asdict(prp_schema.load())
        schema["scripts"] = {k: asdict(v) for k, v in prp_schema.scripts().items()}
        meta = Path(tmp) / "schema.json"
        meta.write_text(json.dumps(schema, separators=(",", ":")), encoding="utf-8")
        subprocess.run([sys.executable, "-m", "PyInstaller", "--onefile", "--name", "openblood-levels",
                        "--paths", str(ROOT), "--paths", str(HERE.parent),
                        "--add-data", f"{HERE / 'bases'}:tools/port/scene/bases",
                        "--add-data", f"{meta}:.", "--distpath", str(args.out.resolve()),
                        "--specpath", tmp, "--workpath", tmp, str(HERE / "level_package.py")],
                       cwd=tmp, check=True)


if __name__ == "__main__":
    main()
