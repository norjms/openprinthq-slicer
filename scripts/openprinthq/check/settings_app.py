#!/usr/bin/env python3
"""Practices new filament and printer settings in the running app, against practice_github.py: settings_app.py [packed]

Runs beside the app, as update_app.py does, and needs a nightly with the H2C among its printers and "Update by itself" on. PRACTICE
is the folder with releases/ and shelf/, which holds what `settings.py shelf` wrote and, for "packed", what `settings.py pack` did.
Bad settings must not go in, good ones go in while the app is open and at its start. What a person has stays: an open project
with changes, a preset of their own, and the ticks in the filament list.
"""
import glob, json, os, shutil, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import reload as r
from reload import call, ok, conf, cube, new, sset
from update_app import LOG, OUT, SHELF, log  # noqa: F401

KNOWN, ADDED, OWN = "Generic PLA @BBL H2C 0.4 nozzle", "Practice PLA @BBL H2C 0.4 nozzle", "My own PLA"


def said(good, text, *more):
    print(("ok  " if good else "NOT ") + text, *more)
    if not good:
        r.bad.append(text)


def put_out(name):
    shutil.rmtree(f"{OUT}/settings", ignore_errors=True)
    shutil.copytree(f"{SHELF}/{name}", f"{OUT}/settings")


def versions():
    return {os.path.basename(p)[:-5]: json.load(open(p, encoding="utf-8"))["version"] for p in glob.glob(r.CONF + "/system/*.json")}


def offered(folder):
    files = json.load(open(f"{folder}/settings.json"))["settings"][-1]["files"]
    return {f["vendor"]: f["version"] for f in files}


def temperature(preset):
    items = ok(call("settings_get", type="filament", preset=preset, keys=["nozzle_temperature"], include_meta=False), preset)["items"]
    return str(items[0]["value"]).split(",")[0]


def every(**a):
    out = []
    while True:
        some = ok(call("preset_list", type="filament", limit=500, offset=len(out), **a), "list").get("items", [])
        out += [x["name"] for x in some]
        if len(some) < 500:
            return set(out)


def look(wait):
    """Looks, and waits until settings wait or the log says why not."""
    began = time.time()
    time.sleep(1.1)
    ok(call("app_updates", look=True), "look")
    while time.time() - began < wait:
        lines = log("", began, "Settings:")
        if call("app_updates")["settings_wait"]:
            return True, lines
        if any(x in l for l in lines for x in ("not taken", "nothing newer", "no list", "not signed", "nothing on the list", "the look failed")):
            return False, lines
        time.sleep(.5)
    return False, ["nothing in the log"]


def goes_in():
    t = time.time()
    ok(call("app_updates", settings=True), "put in")
    r.idle()
    return time.time() - t


def is_in(name, want, ticks, list_before):
    have = versions()
    said(all(have.get(v) == n for v, n in want.items()), f"{name}: the versions are the new ones", {v: have.get(v) for v in want})
    now = conf()[0]["filaments"]
    said(not [k for k in ticks if now.get(k) != ticks[k]], f"{name}: no tick is gone,", len(now) - len(ticks), "new")
    gone = list_before - every()
    said(not gone, f"{name}: every filament is still on the list,", len(every()) - len(list_before), "more", sorted(gone)[:5])
    said(OWN in every(), f"{name}: the preset of one's own is there")


def slices(most=60):
    """A cube with each new or changed filament, on every printer choice in use that it is for; with many, as many as `most`."""
    changed = set(json.load(open(f"{SHELF}/packed/changed.json")))
    pairs = []
    for printer in [x["name"] for x in ok(call("preset_list", type="printer", limit=500), "printers")["items"] if x.get("system")]:
        new(printer)
        pairs += [(printer, f) for f in sorted(every() & changed)]
    some = pairs[::max(1, -(-len(pairs) // most))]
    failed, now = [], None
    for printer, filament in some:
        if printer != now:
            new(printer); cube(); now = printer
        try:
            ok(call("preset_select", type="filament", name=filament, filament_slot=1, preset_changes="discard"), "pick"); r.idle()
            ok(call("plate_slice", timeout_s=200, preview=False), "slice")
        except RuntimeError as e:
            failed.append(f"{filament} on {printer}: {str(e)[:200]}")
    said(not failed, f"{len(some)} of {len(pairs)} new or changed filaments on a printer slice", *failed[:10])


def main():
    r.connect(); r.wait_for("ready"); time.sleep(3)
    print("starts as", call("app_updates"))
    os.makedirs(f"{OUT}", exist_ok=True)
    new()
    ok(call("preset_select", type="filament", name=KNOWN, filament_slot=1, preset_changes="discard"), "pick")
    sset("filament", nozzle_temperature="231")
    ok(call("preset_save", type="filament", name=OWN, overwrite=True), "save"); r.idle()
    before = versions()
    for name in ("damaged", "cut", "missing", "forged", "unsigned", "unreadable", "newer-app"):
        put_out(name)
        waits, why = look(60)
        said(not waits and versions() == before, f"{name} settings are not taken:", why[-1][:160])
    for name in (["packed"] if "packed" in sys.argv[1:] else []) + ["good", "start"]:
        put_out(name)
        want = {v: n for v, n in offered(f"{SHELF}/{name}").items() if v in before}
        new(); cube(); sset(wall_loops="5")
        ok(call("preset_select", type="filament", name=OWN, filament_slot=1, preset_changes="discard"), "own"); r.idle()
        ticks, listed = conf()[0]["filaments"], every()
        waits, why = look(120)
        said(waits, f"{name} settings wait:", why[-1][:160])
        if name == "start":  # left alone, they go in when the app starts again
            r.check("the project after a restart that put them in", other_version=True)
        else:
            refused = call("app_updates", settings=True)
            said("ERROR" in refused, f"{name}: not while a preset has changes that aren't saved")
            sset(wall_loops=None); r.idle()
            r.check(f"{name}: the project after they went in", restart=goes_in, other_version=True)
        is_in(name, want, ticks, listed)
        if name == "packed":
            slices()
        else:
            said(temperature(KNOWN) == {"good": "223", "start": "224"}[name], f"{name}: the PLA has the new temperature", temperature(KNOWN))
            said(ADDED in every(include_uninstalled=True), f"{name}: the new filament is there to pick")
        said(temperature(OWN) == "231", f"{name}: one's own preset keeps its temperature", temperature(OWN))
        waits, why = look(60)
        said(not waits and "nothing newer" in why[-1], f"{name}: nothing more to take:", why[-1][:100])
    new(); cube(); r.idle()
    ok(call("plate_slice", timeout_s=200), "slice")
    print("bad:", r.bad)
    sys.exit(1 if r.bad else 0)


main()
