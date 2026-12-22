"""level.py report: what happened in a session the play recorder wrote down.

Prints a summary and writes one HTML page with the way 47 took on a plan of every storey, what happened where, and a
list of everything. The page needs nothing from the net, and nothing is sent anywhere.
"""
import html
import json
from pathlib import Path
import re
import webbrowser

LEVELS = ("interesting", "strange", "suspicious", "threatening", "dangerous")
WORDS = {
    "start": "The mission starts", "end": "The mission ends", "left": "He leaves the mission", "noticed": "Noticed",
    "alert": "Alert", "trespass": "Trespassing", "disguise": "Disguise", "item": "Picks up", "action": "Action",
    "death": "Death", "knocked_out": "Knocked out", "body_found": "Body found", "frisk": "Frisk", "on_tape": "Caught on camera",
    "objective": "Objective", "hurt": "Hurt", "killed": "47 dies", "explosion": "Explosion", "saved": "Saves",
    "loaded": "Loads", "pushing": "Walks on the spot",
}
# What people pass on to each other rather than notice themselves.
ECHOES = {"call_for_help", "warned", "radio_body"}
# What the report does not count as progress when it looks for long quiet stretches.
QUIET = {"start", "end", "left", "alert", "pushing", "saved", "loaded"}


def short(name):
    """The last part of a scene object's name, without the numbers that only tell copies apart."""
    return re.sub(r"_0\d[a-z]?$", "", str(name).rpartition("!")[2]).replace("_", " ")


def clock(tenths):
    seconds = int(tenths // 10)
    return f"{seconds // 60}:{seconds % 60:02}"


def author(e):
    """A place as Blender shows it, in metres."""
    return f"{e['x'] / 100:.1f}, {e['z'] / 100:.1f}, {e['y'] / 100:.1f}"


def sessions(folders):
    """Every recorded mission below the folders, the newest last: its parts in order."""
    found = {}
    for folder in folders:
        if not folder.is_dir():
            continue
        for path in folder.glob("**/*.json"):
            match = re.fullmatch(r"(?:\d{8}-\d{6}-)?(.+)-(\d+)", path.stem)
            if match and (path.parent.name == "recordings" or path.parent.name == "openblood.play_recorder"):
                found.setdefault((path.parent, match[1], path.stem[:15] if path.stem != match[0] or path.parent.name == "recordings" else ""),
                                 []).append((int(match[2]), path))
    groups = {}
    for (folder, name, stamp), parts in found.items():
        # The parts of one mission are copied within a second or two.
        key = (folder, name) if not stamp else (folder, name, stamp[:13])
        groups.setdefault(key, []).extend(parts)
    ordered = [[path for _, path in sorted(parts)] for parts in groups.values()]
    return sorted(ordered, key=lambda paths: paths[-1].stat().st_mtime)


def join(paths):
    """One session from the files it was written to."""
    session = None
    for path in paths:
        part = json.loads(Path(path).read_text(encoding="utf-8"))
        if part.get("version") != 1 or "way" not in part:
            raise ValueError(f"{path} is not a recording")
        if session is None:
            session = part
        else:
            session["way"] = as_list(session["way"]) + as_list(part["way"])
            session["events"] = as_list(session["events"]) + as_list(part["events"])
            for key in ("seconds", "rating", "outcome"):
                if part.get(key) is not None:
                    session[key] = part[key]
    session["way"] = [[tuple(way[i:i + 5]) for i in range(0, len(way) - 4, 5)] for way in as_list(session["way"])]
    session["way"] = [way for way in session["way"] if way]
    session["events"] = [dict(e) for e in as_list(session["events"])]
    session["rooms"] = as_list(session.get("rooms", []))
    return session


def as_list(value):
    return list(value.values()) if isinstance(value, dict) else list(value or [])


def storeys(session):
    """The heights of the floors: those of the rooms he was in or near, those within 1.5 m as one."""
    heights = sorted({r[2] - r[5] for r in session["rooms"]})
    floors = []
    for y in heights:
        if not floors or y - floors[-1][-1] > 150:
            floors.append([y])
        else:
            floors[-1].append(y)
    return [f[0] for f in floors] or [min((p[2] for way in session["way"] for p in way), default=0)]


def storey_of(floors, y):
    below = [i for i, f in enumerate(floors) if f <= y + 60]
    return below[-1] if below else 0


def describe(e):
    """An event in words."""
    kind, text = e["kind"], e.get("text")
    if kind == "noticed":
        reason = e.get("reason", "").replace("_", " ")
        return f"{short(text)} notices: {reason} ({e.get('level')}, {e.get('distance', 0) / 100:.0f} m, {e.get('sense', 'sight')})"
    if kind == "death":
        how = "accident" if e.get("accident") else str(e.get("cause") or "unknown").replace("_", " ")
        return f"{short(text)} dies ({how}{'' if e.get('by_47') else ', not by 47'})"
    if kind == "pushing":
        return f"Walks on the spot for {e.get('seconds', 0)} s"
    if kind == "hurt":
        return f"Hurt, {e.get('amount', 0)} points, {e.get('health', 0)} left"
    if kind == "frisk":
        return f"{short(text)} frisks him" + (" and finds a weapon" if e.get("found") else "")
    if kind == "objective":
        return f"Objective {e.get('number')}: {text}"
    if kind in ("knocked_out", "body_found"):
        return f"{WORDS[kind]}: {short(text)}"
    if kind == "alert":
        return f"Alert: {e.get('before')} to {text}"
    if kind == "end":
        return f"The mission ends: {text}" + (f" ({e['why']})" if e.get("why") else "")
    return WORDS.get(kind, kind) + (f": {short(text)}" if text else "")


def times_in_rooms(session):
    """Seconds in every room, the longest first."""
    boxes = [(r[0], [r[1] - r[4], r[2] - r[5], r[3] - r[6]], [r[1] + r[4], r[2] + r[5], r[3] + r[6]]) for r in session["rooms"]]
    boxes.sort(key=lambda b: (b[2][0] - b[1][0]) * (b[2][1] - b[1][1]) * (b[2][2] - b[1][2]))
    spent = {}
    for way in session["way"]:
        for a, b in zip(way, way[1:]):
            point = (a[1], a[2] + 90, a[3])
            room = next((name for name, lo, hi in boxes if all(lo[i] <= point[i] <= hi[i] for i in range(3))), "outside")
            spent[room] = spent.get(room, 0) + (b[0] - a[0]) / 10
    return sorted(spent.items(), key=lambda s: -s[1])


def quiet_stretches(session, least=120):
    """Times when nothing happened for two minutes or more: (from, to), the longest first."""
    marks = sorted(e["t"] for e in session["events"] if e["kind"] not in QUIET)
    marks = [0, *marks, session.get("seconds", 0) * 10]
    found = [(a, b) for a, b in zip(marks, marks[1:]) if b - a >= least * 10]
    return sorted(found, key=lambda f: f[0] - f[1])


def is_notice(e):
    return e["kind"] == "noticed" and e.get("level") in LEVELS[1:] and e.get("reason") not in ECHOES


def summary(session):
    events, rating = session["events"], session.get("rating") or {}
    lines = [f"{session['title']}: {clock(session.get('seconds', 0) * 10)}, {session.get('outcome') or 'not finished'}"
             + (f", {rating['rating']}" if rating.get("rating") else "")]
    of = lambda kind: [e for e in events if e["kind"] == kind]  # noqa: E731
    heard = [e for e in of("noticed") if is_notice(e) is False and e.get("reason") in ECHOES]
    noticed = [e for e in of("noticed") if is_notice(e)]
    if noticed:
        lines.append(f"Noticed {len(noticed)} times:")
        reasons = {}
        for e in noticed:
            reasons.setdefault(e["reason"], []).append(e)
        for reason, some in sorted(reasons.items(), key=lambda r: -len(r[1])):
            worst = max(some, key=lambda e: LEVELS.index(e["level"]))
            lines.append(f"  {len(some):3} x {reason.replace('_', ' ')}, worst {worst['level']}: {short(worst['text'])} at "
                         f"{clock(worst['t'])} in {short(worst.get('room') or 'the open')}")
    if heard:
        lines.append(f"People passed it on {len(heard)} times")
    pushing = sorted(of("pushing"), key=lambda e: -e.get("seconds", 0))
    if pushing:
        lines.append("Walked on the spot, perhaps against something in his way:")
        lines += [f"  {e['seconds']:3} s at {clock(e['t'])} in {short(e.get('room') or 'the open')}, {author(e)}" for e in pushing[:10]]
    quiet = quiet_stretches(session)
    if quiet:
        lines.append("Nothing happened for a long time:")
        for a, b in quiet[:6]:
            here = [r for r, _ in times_in_rooms(dict(session, way=[[p for p in way if a <= p[0] <= b] for way in session["way"]]))[:3]]
            lines.append(f"  {clock(b - a)} from {clock(a)}, mostly in {', '.join(short(r) for r in here) or 'one place'}")
    rooms = times_in_rooms(session)
    if rooms:
        lines.append("Longest in: " + ", ".join(f"{short(r)} {clock(s * 10)}" for r, s in rooms[:6]))
    for title, kind in (("Deaths", "death"), ("Disguises", "disguise"), ("Bodies found", "body_found"), ("47 died", "killed")):
        some = of(kind)
        if some:
            lines.append(f"{title}: " + ", ".join(f"{short(e.get('text') or e.get('room') or '')} {clock(e['t'])}" for e in some[:12]))
    return lines


STYLE = """
:root { color-scheme: light; --page: #f6f6f5; --surface: #ffffff; --ink: #191919; --soft: #666666; --line: #dcdcda; --room: #efefee;
  --wall: #b9b9b6; --noticed: #dc3c3d; --stuck: #f47230; --event: #666666; --bar: #257de0; }
@media (prefers-color-scheme: dark) { :root { color-scheme: dark; --page: #111111; --surface: #191919; --ink: #efefef; --soft: #9c9c9c;
  --line: #333333; --room: #262626; --wall: #4a4a4a; --noticed: #dc3c3d; --stuck: #e76624; --event: #9c9c9c; --bar: #338ced; } }
* { box-sizing: border-box; }
body { margin: 0; padding: 24px 16px 48px; background: var(--page); color: var(--ink); font: 14px/1.5 system-ui, sans-serif; }
main { max-width: 1100px; margin: 0 auto; }
h1 { font-size: 24px; margin: 0 0 4px; } h2 { font-size: 16px; margin: 32px 0 8px; } p { margin: 0 0 12px; color: var(--soft); }
.tiles { display: flex; flex-wrap: wrap; gap: 8px; margin: 16px 0; }
.tile { background: var(--surface); border: 1px solid var(--line); border-radius: 6px; padding: 8px 14px; min-width: 110px; }
.tile b { display: block; font-size: 22px; font-weight: 600; } .tile span { color: var(--soft); }
.bar { position: sticky; top: 0; z-index: 2; background: var(--page); padding: 8px 0; display: flex; flex-wrap: wrap; gap: 8px 16px; align-items: center; }
.bar input[type=range] { flex: 1 1 260px; accent-color: var(--bar); } .bar output { font-variant-numeric: tabular-nums; min-width: 8em; }
.key { display: inline-flex; align-items: center; gap: 6px; color: var(--soft); } .key svg { width: 14px; height: 14px; }
.ramp { width: 90px; height: 8px; border-radius: 4px; }
figure { margin: 0 0 16px; background: var(--surface); border: 1px solid var(--line); border-radius: 6px; padding: 12px; }
figcaption { color: var(--soft); margin-bottom: 6px; } figure svg { width: 100%; height: auto; max-height: 760px; display: block; }
.room { fill: var(--room); stroke: var(--wall); } .name { fill: var(--soft); text-anchor: middle; dominant-baseline: middle; }
.way { fill: none; stroke-linecap: round; stroke-linejoin: round; } .mark { cursor: pointer; } .mark:hover, .mark:focus { opacity: .7; outline: none; }
.noticed { fill: var(--noticed); } .stuck { fill: var(--stuck); } .event { fill: var(--event); } .mark * { stroke: var(--surface); }
.him { fill: var(--ink); stroke: var(--surface); }
table { border-collapse: collapse; width: 100%; background: var(--surface); border: 1px solid var(--line); }
td, th { text-align: left; padding: 4px 10px; border-top: 1px solid var(--line); vertical-align: top; } th { color: var(--soft); font-weight: 500; }
td:first-child, td:last-child { font-variant-numeric: tabular-nums; white-space: nowrap; } tr[data-t] { cursor: pointer; } tr.now td { background: var(--room); }
.fill { height: 14px; background: var(--bar); border-radius: 0 4px 4px 0; min-width: 2px; }
.table { overflow-x: auto; }
#tip { position: fixed; display: none; pointer-events: none; background: var(--surface); color: var(--ink); border: 1px solid var(--line);
  border-radius: 6px; padding: 6px 10px; max-width: 320px; box-shadow: 0 2px 10px #0003; z-index: 3; }
"""

SCRIPT = """
const D = JSON.parse(document.getElementById('data').textContent), tip = document.getElementById('tip');
const at = document.getElementById('at'), out = document.getElementById('clock');
const time = t => Math.floor(t / 600) + ':' + String(Math.floor(t / 10) % 60).padStart(2, '0');
function show(t) {
  at.value = t;
  let p = null;
  for (const q of D.way) { if (q[0] > t) break; p = q; }
  out.textContent = time(t) + ' of ' + time(D.end);
  document.querySelectorAll('.him').forEach(e => e.style.display = 'none');
  if (p) { const e = document.getElementById('him' + p[3]); if (e) { e.style.display = ''; e.setAttribute('cx', p[1]); e.setAttribute('cy', p[2]); } }
  let row = null;
  document.querySelectorAll('tr[data-t]').forEach(e => { e.classList.remove('now'); if (+e.dataset.t <= t) row = e; });
  if (row) row.classList.add('now');
}
at.oninput = () => show(+at.value);
document.querySelectorAll('[data-t]').forEach(e => { e.onclick = () => show(+e.dataset.t);
  e.onkeydown = k => { if (k.key == 'Enter') show(+e.dataset.t); }; });
document.querySelectorAll('.mark').forEach(e => {
  const open = (x, y) => { tip.textContent = e.dataset.text; tip.style.display = 'block';
    tip.style.left = Math.min(x + 14, innerWidth - tip.offsetWidth - 8) + 'px'; tip.style.top = Math.max(8, y - tip.offsetHeight - 10) + 'px'; };
  e.onmousemove = m => open(m.clientX, m.clientY);
  e.onfocus = () => { const b = e.getBoundingClientRect(); open(b.right, b.top); };
  e.onmouseleave = e.onblur = () => tip.style.display = 'none';
});
document.getElementById('all').onchange = e => document.querySelectorAll('.event').forEach(m => m.style.display = e.target.checked ? '' : 'none');
show(0);
"""

# One hue from light to dark tells early from late; the steps are readable on both surfaces.
RAMP = ("#84b9f3", "#6aabf1", "#519ced", "#338ced", "#257de0", "#2370cd", "#1b64be", "#1757ac")


def mark(kind, x, y, size, e):
    shape = {"noticed": f'<path d="M{x} {y - size * 1.25}L{x + size * 1.25} {y}L{x} {y + size * 1.25}L{x - size * 1.25} {y}Z"/>',
             "stuck": f'<rect x="{x - size}" y="{y - size}" width="{2 * size}" height="{2 * size}"/>',
             "event": f'<circle cx="{x}" cy="{y}" r="{size * .8:.0f}"/>'}[kind]
    text = html.escape(f"{clock(e['t'])}  {describe(e)}", quote=True)
    return f'<g class="mark {kind}" tabindex="0" role="img" aria-label="{text}" data-text="{text}" data-t="{e["t"]}" stroke-width="{size * .3:.0f}">{shape}</g>'


def page(session):
    floors = storeys(session)
    ways = session["way"]
    end = max([session.get("seconds", 0) * 10, *(way[-1][0] for way in ways)], default=1) or 1
    points = [[p[0], p[1], -p[3], storey_of(floors, p[2])] for way in ways for p in way]
    out = []
    for i, y in reversed(list(enumerate(floors))):
        rooms = [r for r in session["rooms"] if min(range(len(floors)), key=lambda f: abs(floors[f] - r[2] + r[5])) == i]
        here = [p for p in points if p[3] == i]
        if not here:
            continue
        # The part of the storey he was in, with some of the rooms round it.
        xs = [p[1] for p in here]
        zs = [p[2] for p in here]
        near = [r for r in rooms if r[1] + r[4] > min(xs) - 300 and r[1] - r[4] < max(xs) + 300
                and -r[3] + r[6] > min(zs) - 300 and -r[3] - r[6] < max(zs) + 300]
        inside = [r for r in near if r[4] < 6000 and r[6] < 6000]
        left = min([min(xs), *(r[1] - r[4] for r in inside)]) - 100
        right = max([max(xs), *(r[1] + r[4] for r in inside)]) + 100
        top = min([min(zs), *(-r[3] - r[6] for r in inside)]) - 100
        bottom = max([max(zs), *(-r[3] + r[6] for r in inside)]) + 100
        unit = max(right - left, bottom - top) / 1000
        svg = [f'<svg viewBox="{left:.0f} {top:.0f} {right - left:.0f} {bottom - top:.0f}" role="img" aria-label="Plan of the storey at {y / 100:.1f} m">']
        for r in sorted(inside, key=lambda r: -r[4] * r[6]):
            svg.append(f'<rect class="room" x="{r[1] - r[4]}" y="{-r[3] - r[6]}" width="{2 * r[4]}" height="{2 * r[6]}" stroke-width="{unit * 1.5:.1f}"/>')
        for r in inside:
            name, size = short(r[0]), 13 * unit
            if len(name) * size * .55 < 2 * r[4] and 2 * r[6] > 2 * size:
                svg.append(f'<text class="name" x="{r[1]}" y="{-r[3]}" font-size="{size:.0f}">{html.escape(name)}</text>')
        for way in ways:
            flat = [(p[0], p[1], -p[3], storey_of(floors, p[2])) for p in way]
            run = []
            for p, q in zip(flat, flat[1:] + [None]):
                step = min(int(p[0] / end * len(RAMP)), len(RAMP) - 1)
                run.append(p)
                over = q is None or q[3] != p[3] or min(int(q[0] / end * len(RAMP)), len(RAMP) - 1) != step
                if over:
                    if p[3] == i:
                        tail = [q] if q is not None and q[3] == p[3] else []
                        d = " ".join(f"{a[1]},{a[2]}" for a in run + tail)
                        svg.append(f'<polyline class="way" points="{d}" stroke="{RAMP[step]}" stroke-width="{unit * 2.5:.1f}"/>')
                    run = []
        marks = {"event": [], "stuck": [], "noticed": []}
        for e in session["events"]:
            if "x" not in e or storey_of(floors, e["y"]) != i or e["kind"] in ("start", "alert"):
                continue
            kind = "noticed" if is_notice(e) else "stuck" if e["kind"] == "pushing" else "event"
            marks[kind].append(mark(kind, e["x"], -e["z"], round(6 * unit), e))
        svg += marks["event"] + marks["stuck"] + marks["noticed"]
        svg.append(f'<circle class="him" id="him{i}" r="{7 * unit:.0f}" stroke-width="{2 * unit:.0f}" style="display:none"/></svg>')
        out.append(f"<figure><figcaption>Floor at {y / 100:.1f} m</figcaption>{''.join(svg)}</figure>")
    rating = session.get("rating") or {}
    noticed = sum(is_notice(e) for e in session["events"])
    tiles = [("Time", clock(session.get("seconds", 0) * 10)), ("Result", (session.get("outcome") or "left").capitalize()),
             ("Rating", rating.get("rating") or "none"), ("Times noticed", noticed),
             ("Deaths", sum(e["kind"] == "death" for e in session["events"])),
             ("Walked on the spot", sum(e["kind"] == "pushing" for e in session["events"]))]
    rows = "".join(f'<tr data-t="{e["t"]}" tabindex="0"><td>{clock(e["t"])}</td><td>{html.escape(describe(e))}</td>'
                   f'<td>{html.escape(short(e.get("room") or ""))}</td><td>{author(e) if "x" in e else ""}</td></tr>' for e in session["events"])
    rooms = times_in_rooms(session)[:12]
    most = rooms[0][1] if rooms else 1
    bars = "".join(f'<tr><td>{html.escape(short(r))}</td><td style="width:70%"><div class="fill" style="width:{s / most * 100:.1f}%"></div></td>'
                   f'<td>{clock(s * 10)}</td></tr>' for r, s in rooms)
    data = json.dumps(dict(end=end, way=points)).replace("</", "<\\/")
    title = html.escape(session["title"])
    return f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>{title}: a play session</title>
<style>{STYLE}</style></head><body><main>
<h1>{title}</h1><p>What the play recorder wrote down. Places are given as Blender shows them, in metres.</p>
<div class="tiles">{''.join(f'<div class="tile"><b>{html.escape(str(v))}</b><span>{k}</span></div>' for k, v in tiles)}</div>
<h2>The way he took</h2>
<div class="bar"><input type="range" id="at" min="0" max="{end}" value="0" aria-label="Time"><output id="clock"></output>
<span class="key"><span class="ramp" style="background:linear-gradient(90deg,{','.join(RAMP)})"></span>early to late</span>
<span class="key"><svg viewBox="0 0 14 14"><path class="noticed" d="M7 0L14 7L7 14L0 7Z"/></svg>noticed</span>
<span class="key"><svg viewBox="0 0 14 14"><rect class="stuck" x="1" y="1" width="12" height="12"/></svg>walked on the spot</span>
<label class="key"><svg viewBox="0 0 14 14"><circle style="fill:var(--event)" cx="7" cy="7" r="5"/></svg><input type="checkbox" id="all" checked>everything else</label></div>
{''.join(out)}
<h2>Time in each room</h2><div class="table"><table>{bars}</table></div>
<h2>What happened</h2><div class="table"><table><tr><th>Time</th><th>What</th><th>Room</th><th>Where</th></tr>{rows}</table></div>
</main><div id="tip" role="status"></div><script type="application/json" id="data">{data}</script><script>{SCRIPT}</script></body></html>
"""


def report(level, args):
    if args.recording:
        given = Path(args.recording).resolve()
        if given.is_file():
            chosen = [[given]]
        else:
            chosen = sessions([given])
    else:
        user = level.user_folder()
        chosen = sessions([level.ROOT / "build/level-runs", *([user / "mod_saves"] if user else [])])
    if not chosen:
        raise ValueError("no recordings. level.py play writes one; the play recorder's `record` setting keeps them for any other game")
    if args.list:
        for i, paths in enumerate(reversed(chosen), 1):
            s = join(paths)
            print(f"{i:3}  {s['title']}, {clock(s.get('seconds', 0) * 10)}, {s.get('outcome') or 'not finished'}  {paths[0]}")
        return 0
    if not 1 <= args.number <= len(chosen):
        raise ValueError(f"there are {len(chosen)} recordings")
    paths = chosen[-args.number]
    session = join(paths)
    for line in summary(session):
        print(line)
    out = Path(args.out).resolve() if args.out else paths[0].with_suffix(".html")
    out.write_text(page(session), encoding="utf-8")
    print(f"map and list in {out}")
    if args.open:
        webbrowser.open(out.as_uri())
    return 0
