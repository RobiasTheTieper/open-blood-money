"""level.py test and level.py campaign: many games at once, each with its own scripts.

A test is one game that runs some Lua files one after another. It passes when no file fails, the game does not
crash, the log has no problem of the level and shows everything the test expects. The files of tools/port/playtest are
there for every level; docs/modding/levels/testing.md describes them and the tests a level brings along.
"""
import concurrent.futures
import copy
import json
from pathlib import Path
import re
import time

KIT = Path(__file__).resolve().parent / "playtest"
# M00, the tutorial, only starts from the menu.
CAMPAIGN = ("M01", "M02", "M03", "M04", "M05", "M06", "M08", "M09", "M10", "M11", "M12", "M13")
KEYS = {"files", "before", "expect", "briefing", "prompts", "set", "mod_set", "with", "timeout", "size", "manual"}
# The last mission allows no save.
NO_SAVES = ("M13",)
LOAD_SECONDS = 90


def built_in(random_games, seed=1):
    """What any level has to pass: every room on foot, people who get where they want to go, and players without a
    plan who save and load between."""
    tests = {"tour": dict(files=[KIT / "tour.lua"], timeout=900), "people": dict(files=[KIT / "people.lua"], timeout=600)}
    again = [KIT / name for name in ("random.lua", "save.lua", "loaded.lua")]
    for i in range(random_games):
        tests[f"random_{i + 1}"] = dict(files=again + again + [KIT / "random.lua"], timeout=600,
                                        before=f"SEED, SECONDS = {seed + i}, 160")
    return tests


def own(folder):
    """A level's tests: every Lua file is one, and tests.json changes them or adds more. _*.lua are shared by all."""
    folder = Path(folder)
    if not folder.is_dir():
        raise ValueError(f"no such folder: {folder}")
    described = {}
    path = folder / "tests.json"
    if path.is_file():
        described = json.loads(path.read_text(encoding="utf-8"))
    shared = sorted(folder.glob("_*.lua"))
    tests, used = {}, set()
    for name, test in described.items():
        unknown = set(test) - KEYS
        if unknown:
            raise ValueError(f"{path}: {name} has an unknown {', '.join(sorted(unknown))}")
        files = [folder / file for file in test.get("files", [f"{name}.lua"])]
        for file in files:
            if not file.is_file():
                raise ValueError(f"{path}: {name} names a missing file, {file.name}")
        used.update(files)
        tests[name] = dict(test, files=files)
    for file in sorted(folder.glob("*.lua")):
        if file not in used and file not in shared:
            tests[file.stem] = dict(files=[file])
    for test in tests.values():
        test["shared"] = shared
    return tests


def play(level, target, test, out, args):
    """Run one test and return what went wrong and what its files returned."""
    exe, mod, stage = target
    options = copy.copy(args)
    options.mod_set = [*args.mod_set, *test.get("mod_set", [])]
    settings = [["display.vsync", "false"], ["display.frame_rate", "240"]]
    settings += [s.split("=", 1) for s in (*args.set, *test.get("set", []))]
    extra = list(args.args)
    for name in (*args.with_mod, *test.get("with", [])):
        extra += ["--enable-mod", name if "." in name else "openblood." + name]
    for old in (*out.glob("*.png"), *out.glob("report.json")):
        old.unlink()
    wrong, results = [], []
    game = level.Game(exe, mod, stage, out, size=tuple(test.get("size", (1280, 720))), settings=settings,
                      config=level.game_config(options), args=extra, briefing=test.get("briefing", False),
                      prompts=test.get("prompts", "keyboard"), check_scripts=True)
    try:
        with game:
            game.wait_for_level(LOAD_SECONDS, briefing=test.get("briefing", False))
            for file in (KIT / "player.lua", *test.get("shared", [])):
                game.lua(Path(file).read_text(encoding="utf-8"))
            if test.get("before"):
                game.lua(test["before"])
            for file in test["files"]:
                game.wait_for_play()
                try:
                    returned = game.lua(Path(file).read_text(encoding="utf-8"), test.get("timeout", 300))
                    results += [r for r in returned or [] if isinstance(r, (int, float, str))]
                except (RuntimeError, OSError) as exc:
                    # After the last mission of the campaign Quick Play leaves the level by itself.
                    if not mod and any("goes back to the launcher" in line for line in game.lines()):
                        results.append("the mission is over")
                        break
                    wrong.append(f"{Path(file).stem}: {exc}")
                    if game.proc.poll() is not None:
                        break
            wrong += game.problems()
    except (RuntimeError, OSError) as exc:
        wrong.append(str(exc))
        wrong += [line for line in game.problems() if line not in wrong]
    log = "\n".join(game.lines())
    wrong += [f"the log does not show: {text}" for text in test.get("expect", []) if not re.search(text, log)]
    if (out / "crash.txt").exists():
        first = (out / "crash.txt").read_text(errors="replace").splitlines()
        wrong.append("crash: " + " ".join(first[:2]))
    return list(dict.fromkeys(wrong)), results


def run_all(level, jobs, out, args):
    """Play every job, `games` at a time, the longest of last time first. The number that failed."""
    out.mkdir(parents=True, exist_ok=True)
    times_path = out / "times.json"
    try:
        times = json.loads(times_path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        times = {}
    jobs = sorted(jobs, key=lambda job: -times.get(job[0], 1e9))
    width = max(len(job[0]) for job in jobs)

    def one(job):
        name, target, test = job
        began = time.monotonic()
        folder = out / name
        folder.mkdir(parents=True, exist_ok=True)
        wrong, results = play(level, target, test, folder, args)
        return name, time.monotonic() - began, wrong, results

    failed, report, began = 0, {}, time.monotonic()
    with concurrent.futures.ThreadPoolExecutor(max(1, args.games)) as pool:
        for done in concurrent.futures.as_completed([pool.submit(one, job) for job in jobs]):
            name, seconds, wrong, results = done.result()
            failed += bool(wrong)
            times[name] = round(seconds, 1)
            report[name] = dict(seconds=round(seconds, 1), wrong=wrong, results=results)
            print(f"{'FAIL' if wrong else 'ok  '}  {name:<{width}}  {seconds:4.0f} s", flush=True)
            for line in wrong[:6]:
                print("      " + line[:600], flush=True)
            if len(wrong) > 6:
                print(f"      and {len(wrong) - 6} more", flush=True)
    times_path.write_text(json.dumps(times, indent=2) + "\n", encoding="utf-8")
    (out / "report.json").write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"{len(jobs) - failed} of {len(jobs)} passed in {time.monotonic() - began:.0f} s; logs and pictures in {out}")
    return int(failed > 0)


def choose(tests, names):
    if not names:
        return {name: test for name, test in tests.items() if not test.get("manual")}
    chosen = {}
    for name in names:
        found = {n: t for n, t in tests.items() if re.fullmatch(name.replace("*", ".*"), n)}
        if not found:
            raise ValueError(f"no test {name!r}; choose from {', '.join(tests)}")
        chosen.update(found)
    return chosen


def test(level, args, exe):
    mod = Path(args.mod).resolve()
    manifest = level.read_manifest(mod)
    level.check_alone(mod, manifest)
    stage = level.pick_level(manifest, args.level)
    tests = built_in(args.random, args.seed)
    if args.tests:
        mine = own(args.tests)
        clash = set(mine) & set(tests)
        if clash:
            raise ValueError(f"{args.tests} has tests with built-in names: {', '.join(sorted(clash))}")
        tests.update(mine)
    if args.list:
        for name, test_ in tests.items():
            print(name + ("  (only when named)" if test_.get("manual") else ""))
        return 0
    out = Path(args.out).resolve() if args.out else level.ROOT / "build/level-tests" / stage["id"]
    return run_all(level, [(name, (exe, mod, stage), t) for name, t in choose(tests, args.names).items()], out, args)


def campaign(level, args, exe):
    missions = [name.upper() for name in args.missions] or CAMPAIGN
    unknown = [name for name in missions if name not in CAMPAIGN]
    if unknown:
        raise ValueError(f"no mission {', '.join(unknown)}; choose from {', '.join(CAMPAIGN)}")
    jobs = []
    for name in missions:
        files = ["campaign.lua"] + ([] if name in NO_SAVES else ["save.lua", "loaded.lua"])
        if args.random:
            files += ["random.lua"] + ([] if name in NO_SAVES else ["save.lua", "loaded.lua"])
        test_ = dict(files=[KIT / file for file in files], timeout=args.random + 300,
                     before=f"SAVES, SEED, SECONDS = 5, {args.seed}, {args.random}")
        jobs.append((name, (exe, None, dict(id=name)), test_))
    out = Path(args.out).resolve() if args.out else level.ROOT / "build/level-tests/campaign"
    return run_all(level, jobs, out, args)
