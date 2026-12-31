#!/usr/bin/env python3
"""A new installation, started again and again: its settings have to stay. fresh.py

APP is the command that starts the app, APP_CONF its settings folder, which must not exist yet. Checks after each start that
no "configuration file may be corrupted" came up, that nothing was read back from a backup, and that the settings chosen on
the first start are still there: after a restart, with a second copy of the app open, and after both were closed.
"""
import hashlib, json, os, shlex, signal, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import reload as r
from reload import call, ok, connect, conf, diff

if os.path.exists(r.CONF):
    sys.exit(f"{r.CONF} is there already: this is not a new installation")


def start(*more):
    subprocess.Popen(shlex.split(os.environ["APP"]) + list(more), cwd="/", start_new_session=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def ready():
    """Ready, with what a new installation asks answered with Close."""
    r.wait_for("ready"); quiet = 0
    for _ in range(40):    # one comes after the other, on a slow computer with a pause between them
        time.sleep(3); s = call("app_state"); d = s.get("dialogs") or []; quiet = 0 if d or "ERROR" in s else quiet + 1
        if quiet == 3:
            break
        if d:
            print("      a window:", d[-1].get("title"), d[-1].get("class"), str(call("dialog_answer", button="close"))[:120])
    return s.get("dialogs")


def chosen():
    s, nulls = conf()
    if nulls:
        r.bad.append(str(nulls))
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


def settings(**values):
    """Writes settings while the app is closed, as the app writes them: on Windows a checksum follows."""
    p = r.CONF + "/OrcaSlicer.conf"
    s = open(p, encoding="utf-8").read(); s = json.loads(s[:s.rindex("}") + 1]); s["app"].update(values)
    s = json.dumps(s, indent=4, ensure_ascii=False)
    with open(p, "w", encoding="utf-8", newline="\n") as f:
        f.write(s + "\n" + (f"# MD5 checksum {hashlib.md5(s.encode()).hexdigest().upper()}\n" if os.name == "nt" else ""))


def started(but):
    """The process id of a copy of the app that writes a log now and is not one of `but`."""
    for n in os.listdir(r.CONF + "/log"):
        pid = int(n.split(".")[0].split("_")[-1])
        if pid not in but and r.up(pid):
            return pid


def close(pid):
    os.kill(pid, signal.SIGTERM); r.until(lambda: not r.up(pid), 60); time.sleep(1)


WANT = {"auto_arrange": False, "backup_interval": 20}
start("--mcp"); connect(wait=240); print("first start:", str(ready())[:200])
look("the first start")
ok(call("preferences_set", values=WANT), "preferences")
print("printer:", str(ok(r.cmd("printer_install", models=[{"model": "Bambu Lab H2C"}, {"model": "Bambu Lab H2D"}], preset_changes="discard"), "printers"))[:200])
print("filament:", str(ok(r.cmd("filament_install", vendor="Generic", filament_type="PLA"), "filaments"))[:200])
r.new("Bambu Lab H2C 0.4 nozzle"); time.sleep(3)
first = json.load(open(r.SRV, encoding="utf-8"))["pid"]
ok(call("app_restart"), "restart"); second = r.until(lambda: started([first]), 120); time.sleep(45); mine = chosen(); print("kept:", json.dumps(mine)[:400])
close(second)
settings(mcp_enabled=True, **json.loads(os.environ.get("APP_SET", "{}")))
start(); time.sleep(3); connect(); ready(); look("the third start", mine)
r.restart(); ready(); look("the fourth start", mine)
one = json.load(open(r.SRV, encoding="utf-8"))["pid"]
start(); two = r.until(lambda: started([one]), 120); time.sleep(40); look("a second copy beside it", mine)
r.restart(); ready(); look("the first restarted while the second is open", mine)
close(two); close(json.load(open(r.SRV, encoding="utf-8"))["pid"])
start(); time.sleep(3); connect(); ready(); look("both closed, and one started", mine)
print("bad:", r.bad)
sys.exit(1 if r.bad else 0)
