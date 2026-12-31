#!/usr/bin/env python3
"""Practices updates in the running Linux app, against practice_github.py: update_linux.py STEP...

Runs in the container that update_linux.sh starts. Steps, each with the version it puts on the practice GitHub:
    to=0.1.7        comes out, is found, downloaded and installed, with an unsaved project open that has to come back
    two=0.1.7       the same with a second window of the app open; both come back
    alone=0.1.8     comes out, and nobody touches the app: it has to go in by itself after 15 minutes
    broken=0.1.9    a signed file that ends at its start: the version from before is put back and runs
    forged=0.1.9    a file whose signature is wrong: it is not installed
"""
import json, os, shutil, signal, subprocess, sys, time
sys.path.insert(0, "/xt")
import reload as r
from reload import call, ok, connect, conf, diff, new, cube, sset

OUT, SHELF = "/r/releases", "/r/shelf"    # what is out, and what waits to come out
LOG = r.CONF + "/log"


def log(text, since=0):
    out = []
    for n in sorted(os.listdir(LOG), key=lambda n: os.path.getmtime(f"{LOG}/{n}")):
        if os.path.getmtime(f"{LOG}/{n}") >= since:
            out += [l[l.find("Updates:"):].rstrip() for l in open(f"{LOG}/{n}", errors="replace") if "Updates:" in l and (not text or text in l)]
    return out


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
    old, t = json.load(open(r.SRV)), time.time()
    ok(call("app_updates", install=True), "install")
    connect(old, 180)
    while [p for p in r.left() if not p.endswith(".kept")] and time.time() - t < 150:
        time.sleep(.3)
    time.sleep(2); r.idle()
    return time.time() - t


def settled(name, version, before):
    now, nulls = conf()
    s = state()
    d = list(diff(before, now, "settings"))
    good = s["version"] == version and not d and not nulls
    print(("ok  " if good else "NOT ") + f"{name}: this is {s['version']}", d[:6], nulls)
    if not good:
        r.bad.append(name)


def step(kind, version):
    if kind in ("to", "two"):
        project(); publish(version); found(version)
        if kind == "two":
            first = r.app()[0]
            subprocess.Popen([os.environ["APP"]], cwd="/", start_new_session=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            r.until(lambda: len([n for n in os.listdir(r.CONF + "/open-windows") if n.endswith(".json")]) == 2, 90)
            time.sleep(8)
            print("      two windows:", os.listdir(r.CONF + "/open-windows"), "the first is", first)
        before = conf()[0]
        r.check(f"{version} went in, and the project is back", restart=install)
        if kind == "two":
            time.sleep(15)
            n = [w for w in os.listdir(r.CONF + "/open-windows") if w.endswith(".json") and r.up(int(w[:-5]))]
            print(("ok  " if len(n) == 2 else "NOT ") + "both windows are back:", n)
            if len(n) != 2:
                r.bad.append("two windows")
            for w in n:    # the one that this test does not drive
                if int(w[:-5]) != r.app()[0]:
                    os.kill(int(w[:-5]), signal.SIGTERM)
        settled(kind, version, before)
    elif kind == "alone":
        project(); publish(version); s = found(version); before, old, t = conf()[0], json.load(open(r.SRV)), time.time()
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
        good = good and bool(why) and "not signed" in why[0]
        print(("ok  " if good else "NOT ") + "a wrong signature:", why)
        if not good:
            r.bad.append("forged")
        settled(kind, was, before)
    else:
        sys.exit(f"no step {kind}")


connect(); call("app_wait", **{"for": "ready", "timeout_s": 120}); time.sleep(3)
print("starts as", state())
for name in sys.argv[1:]:
    kind, version = name.split("=")
    try:
        step(kind, version)
    except Exception as e:
        r.bad.append(name); print("NOT ", name, "broke:", e)
print("bad:", r.bad)
sys.exit(1 if r.bad else 0)
