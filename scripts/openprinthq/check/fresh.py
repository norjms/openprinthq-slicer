#!/usr/bin/env python3
"""A new installation, started again and again: its settings have to stay. fresh.py [keep]

APP is the command that starts the app, APP_CONF its settings folder, which must not exist yet. Checks after each start that
no "configuration file may be corrupted" came up, that nothing was read back from a backup, and that the settings chosen on
the first start are still there: after a restart, with a second copy of the app open, and after both were closed.
"""
import json, os, shlex, signal, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import reload as r
from reload import call, ok, connect, conf, diff

if os.path.exists(r.CONF):
    sys.exit(f"{r.CONF} is there already: this is not a new installation")


def start(*more):
    subprocess.Popen(shlex.split(os.environ["APP"]) + list(more), cwd="/", start_new_session=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def pids():
    d = r.CONF + "/open-windows"
    return [int(n[:-5]) for n in (os.listdir(d) if os.path.isdir(d) else []) if n.endswith(".json") and r.up(int(n[:-5]))]


def ready():
    s = call("app_wait", **{"for": "ready", "timeout_s": 180}); time.sleep(4)
    return s


def chosen():
    s = conf()[0]
    return {"app": {k: v for k, v in s["app"].items() if k in WANT}, "presets": s.get("presets"), "printers": s.get("orca_presets")}


def look(name, want=None):
    text = json.dumps(call("app_state")) + "".join(open(os.path.join(r.CONF, "log", n), encoding="utf-8", errors="replace").read() for n in os.listdir(r.CONF + "/log"))
    said = [w for w in ("may be corrupted", "was corrupted", "is corrupted", "are corrupted", "can't be read") if w in text]
    d = list(diff(want, chosen())) if want else []
    left = [n for n in os.listdir(r.CONF) if n.endswith(".bad")]
    good = not said and not d and not left
    print(("ok  " if good else "NOT ") + name, said, d[:8], left)
    if not good:
        r.bad.append(name)


WANT = {"auto_arrange": False, "backup_interval": 20, "mcp_enabled": True}
start("--mcp"); connect(wait=240); print("first start:", str(ready())[:200])
look("the first start")
ok(call("preferences_set", values=WANT), "preferences")
p = call("preset_list", type="printer"); print("printer:", str(call("preset_get", type="printer"))[:160])
r.new(os.environ.get("PRINTER", "Bambu Lab H2C 0.4 nozzle")); time.sleep(3)
r.restart(); ready(); mine = chosen(); print("kept:", json.dumps(mine)[:400])
look("the second start", {**mine, "app": {k: str(v).lower() for k, v in WANT.items()}})
r.restart(); ready(); look("the third start", mine)
start(); r.until(lambda: len(pids()) == 2, 120); time.sleep(10); look("a second copy beside it", mine)
r.restart(); ready(); look("the first restarted while the second is open", mine)
for p in pids():
    os.kill(p, signal.SIGTERM)
r.until(lambda: not pids(), 60); old = None; start(); time.sleep(3); connect(); ready(); look("both closed, and one started", mine)
print("bad:", r.bad)
sys.exit(1 if r.bad else 0)
