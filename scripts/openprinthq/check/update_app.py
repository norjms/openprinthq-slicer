#!/usr/bin/env python3
"""Practices updates in the running app, against practice_github.py: update_app.py STEP...

Runs beside the app: in the container that update_linux.sh starts, and on a Mac or Windows computer where the app has no
settings of its own to lose. PRACTICE is the folder with releases/ (what is out) and shelf/ (what waits to come out), APP
the command that starts the app, APP_CONF its settings folder. Steps, each with the version it puts on the practice GitHub:
    to=0.1.7        comes out, is found, downloaded and installed, with an unsaved project open that has to come back
    two=0.1.7       the same with a second window of the app open; both come back
    alone=0.1.8     comes out, and nobody touches the app: it has to go in by itself after 15 minutes
    broken=0.1.9    a signed file that ends at its start: the version from before is put back and runs
    forged=0.1.9    a file whose signature is wrong: it is not installed
                    (for a Beta also: one with a good .sig, and a .p7s that is missing or of another certificate)
"""
import json, os, shutil, signal, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import reload as r
from reload import call, ok, connect, conf, diff, new, cube, sset

ROOT = os.environ.get("PRACTICE", "/r")
OUT, SHELF = ROOT + "/releases", ROOT + "/shelf"
LOG = r.CONF + "/log"


def log(text, since=0, of="Updates:"):
    out = []
    for n in sorted(os.listdir(LOG), key=lambda n: os.path.getmtime(f"{LOG}/{n}")):
        if os.path.getmtime(f"{LOG}/{n}") >= since:
            out += [l[l.find(of):].rstrip() for l in open(f"{LOG}/{n}", encoding="utf-8", errors="replace") if of in l and (not text or text in l)]
    return out


def windows():
    """The process ids of the app's windows, as each has registered itself."""
    d = r.CONF + "/open-windows"
    return [int(n[:-5]) for n in (os.listdir(d) if os.path.isdir(d) else []) if n.endswith(".json") and r.up(int(n[:-5]))]


def one():
    return json.load(open(r.SRV, encoding="utf-8"))["pid"]


def publish(version):
    shutil.rmtree(f"{OUT}/{version}", ignore_errors=True)
    shutil.copytree(f"{SHELF}/{version}", f"{OUT}/{version}")


def state():
    return ok(call("app_updates"), "app_updates")


def found(version, wait=120):
    ok(call("app_updates", look=True), "look")
    end = time.time() + wait
    while time.time() < end:
        s = state()
        if s["found"] == version and s["downloaded"]:
            return s
        time.sleep(1)
    raise RuntimeError(f"{version} was not downloaded: {state()}")


def project():
    new(); cube(); sset(wall_loops="5"); r.idle()


def install():
    old, t = json.load(open(r.SRV, encoding="utf-8")), time.time()
    ok(r.closes("app_updates", install=True), "install")
    connect(old, 180)
    while [p for p in r.left() if not p.endswith(".kept")] and time.time() - t < 150:
        time.sleep(.3)
    time.sleep(2); r.idle()
    return time.time() - t


def settled(name, version, before):
    now, nulls = conf()
    s = state()
    # Where a window stood may change, and on Windows the updater's note of the file it installed. A new version may also
    # have settings that the one before it had not.
    d = [x for x in diff(before, now, "settings") if "/app/window_" not in x and "/app/installed_artifact" not in x]
    new = [x for x in d if ": None -> " in x]
    d = [x for x in d if x not in new]
    if new:
        print("      new settings:", new[:6])
    good = s["version"] == version and not d and not nulls
    print(("ok  " if good else "NOT ") + f"{name}: this is {s['version']}", d[:6], nulls)
    if not good:
        r.bad.append(name)


def step(kind, version):
    if kind in ("to", "two"):
        project(); publish(version); found(version)
        if kind == "two":
            first = one()
            r.launch()
            r.until(lambda: len(windows()) == 2, 90)
            time.sleep(8)
            print("      two windows:", windows(), "the first is", first)
        before = conf()[0]
        if kind == "to":
            r.check(f"{version} went in, and the project is back", restart=install, other_version=True)
        else:
            began = time.time()
            print(f"      it took {install():.0f} s")
            time.sleep(15)
            r.until(lambda: len(windows()) == 2, 60); time.sleep(8)
            back = log("back as it was", began, "Open work:")
            good = len(back) == 2 and not r.left()
            print(("ok  " if good else "NOT ") + "both windows are back, each with what it had:", windows(), back)
            if not good:
                r.bad.append("two windows")
            for w in windows():    # the one that this test does not drive
                if w != one():
                    os.kill(w, signal.SIGTERM)
        settled(kind, version, before)
    elif kind == "alone":
        project(); publish(version); s = found(version); before, old, t = conf()[0], json.load(open(r.SRV, encoding="utf-8")), time.time()
        print("      waits:", s["says"])
        connect(old, 25 * 60)
        took = time.time() - t
        time.sleep(10); r.idle(); n = call("object_list").get("total")
        good = 14.5 * 60 < took < 18 * 60 and n == 2
        print(("ok  " if good else "NOT ") + f"{version} went in by itself after {took / 60:.1f} minutes, {n} objects are back")
        if not good:
            r.bad.append("alone")
        settled(kind, version, before)
    elif kind == "broken":
        project(); was = state()["version"]; publish(version); found(version); before = conf()[0]
        r.check(f"{version} ends at its start, and the project is back", restart=install)
        settled(kind, was, before)
        print("      ", *log("did not go in", time.time() - 300)[-2:], sep="\n       ")
    elif kind == "forged":
        project(); was = state()["version"]; publish(version); before = conf()[0]
        try:
            found(version, 40); good = False
        except RuntimeError:
            good = True
        why = log("was not downloaded", time.time() - 300)[-1:]
        good = good and bool(why) and any(x in why[0] for x in ("not signed", "no signature", "signature by the certificate did not come"))
        print(("ok  " if good else "NOT ") + "a wrong signature:", why)
        if not good:
            r.bad.append("forged")
        settled(kind, was, before)
    else:
        sys.exit(f"no step {kind}")


if __name__ == "__main__":
    connect(); r.wait_for("ready"); time.sleep(3)
    print("starts as", state())
    for name in sys.argv[1:]:
        kind, version = name.split("=")
        try:
            step(kind, version)
        except Exception as e:
            r.bad.append(name); print("NOT ", name, "broke:", e)
    print("bad:", r.bad)
    sys.exit(1 if r.bad else 0)
