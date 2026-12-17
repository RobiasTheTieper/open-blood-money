"""Exercise the authoring workflow and both standalone and native Lua test hosts."""
import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import re
import subprocess
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import obm_mod as cli


def test(runtime):
    cli.main(["test", str(cli.PORT / "mods/examples/return_route")])
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        bundle = root / "library.lua"
        order = re.search(r"foreach\(module (standard .+?)\)", (cli.PORT / "CMakeLists.txt").read_text())[1].split()
        bundle.write_text("\n".join((cli.MODULES / (name + ".lua")).read_text(encoding="utf-8") for name in order),
                          encoding="utf-8")
        subprocess.run([cli.lua(), Path(__file__).with_name("mod_ownership.lua"), bundle], check=True)
        for template in sorted(path.stem for path in (cli.SDK / "templates").glob("*.lua")):
            package = root / ("example." + template)
            cli.main(["new", str(package), "--template", template])
            cli.main(["validate", str(package)])
            assert len(json.loads((package / ".vscode/tasks.json").read_text())["tasks"]) == 3
            assert json.loads((package / ".vscode/launch.json").read_text())["configurations"]
            cli.main(["lint", str(package)])
            if template == "basic":
                (package / "tests/framework.lua").write_bytes(Path(__file__).with_name("mod_framework.lua").read_bytes())
            cli.main(["run", str(package)])
            cli.main(["test", str(package)])
            cli.main(["test", str(package), "--runtime", runtime])
            one, two = root / (template + "1.zip"), root / (template + "2.zip")
            for dest in [one, two]:
                cli.main(["package", str(package), "-o", str(dest)])
            assert one.read_bytes() == two.read_bytes()
            with zipfile.ZipFile(one) as archive:
                assert archive.namelist() == ["mod.json", "scripts/main.lua"]
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                cli.main(["inspect", str(one)])
            assert json.loads(output.getvalue())["manifest"]["id"] == package.name
        studio = root / "example.workbench"
        cli.main(["new", str(studio)])
        for name in ("studio.lua", "builder.lua"):
            path = cli.PORT / "builtin_mods/workbench/scripts" / name
            (studio / "scripts" / name).write_bytes(path.read_bytes())
        (studio / "tests/studio.lua").write_bytes(Path(__file__).with_name("mod_studio.lua").read_bytes())
        cli.main(["test", str(studio)])
        checks = root / "checks"
        for name, spec in [("a", {"load_before": ["b"], "conflicts": ["b"]}),
                           ("b", {"optional_dependencies": ["c"]}),
                           ("c", {"load_after": ["b"], "dependencies": ["absent"]})]:
            folder = checks / name
            folder.mkdir(parents=True)
            (folder / "mod.json").write_text(json.dumps({"id": name, "name": name, **spec}))
            (folder / ("asset.DDS" if name == "b" else "asset.dds")).write_bytes(b"test")
        output = io.StringIO()
        try:
            with contextlib.redirect_stdout(output):
                cli.main(["doctor", str(checks), "--mods", str(one), "--mods", str(two)])
        except ValueError as exc:
            for expected in ["ordering cycle b -> c -> b", "missing dependency absent",
                             "declared conflict a / b", "duplicate id"]:
                assert expected in str(exc), exc
            assert "shared asset asset.dds in a, b, c" in output.getvalue()
        else:
            raise AssertionError("invalid mod set accepted")
        cli.main(["doctor", str(one)])
        manifest = package / "mod.json"
        declarations = package / "settings.lua"
        declarations.write_text('return {{key="enabled", default=true}, {key="color", type="choice", '
                                'choices={"red","green"}, default="green"}}')
        cli.main(["settings", str(package)])
        data = json.loads(manifest.read_text())
        assert data["settings"][1]["choices"][1] == "green"
        declarations.write_text('return {{key="broken", type="float", default=5, min=7}}')
        try:
            cli.main(["settings", str(package)])
        except ValueError:
            assert json.loads(manifest.read_text()) == data
        else:
            raise AssertionError("invalid setting accepted")
        for patch in ({"id": "../test"}, {"dependencies": ["absent"]}, {"entry": "missing.lua"},
                      {"icon": "missing.png"}, {"load_after": [data["id"]]}):
            manifest.write_text(json.dumps({**data, **patch}))
            try:
                cli.main(["validate", str(package)])
            except ValueError:
                continue
            raise AssertionError(patch)


if __name__ == "__main__":
    test(sys.argv[1])
