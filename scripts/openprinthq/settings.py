#!/usr/bin/env python3
"""New filament and printer settings for apps that are already out: packs them, signs them and puts them on GitHub.

    settings.py pack 0.2.2 NEWS.txt FOLDER --key KEY.pem --certificate-key openprinthq-code-signing.key
    settings.py publish FOLDER

pack compares resources/profiles here with version 0.2.2, the oldest one that gets these settings, and writes to FOLDER one
VENDOR_VERSION.zip for each vendor that differs, and settings.json, the list the app reads, with its signatures. NEWS.txt says
what is new, in a line or a few. Versions after 0.2.2 get them too, unless they bring newer ones themselves. What the list says
for older versions stays.

Settings are made from main, with everything in it that the newest published version has. pack stops when

- a vendor changed and its version didn't go up: an app that has that version would never take the change;
- a profile uses a setting that version 0.2.2 doesn't know, or names a program to run after a slice;
- orca_profile_tool.py finds something wrong that it didn't find in version 0.2.2.

It names what such an update can't bring: pictures, and the files that the app reads from its own folder.

publish uploads FOLDER to the release "settings" and looks at what GitHub serves. The release is a pre-release, and its name is no
version, so no app takes it for one. Before that: slice and practice with these files, docs/openprinthq/BUILD.md.
"""
import argparse, base64, hashlib, json, re, subprocess, sys, tempfile, time, urllib.error, urllib.request, zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import release as r

PROFILES = "resources/profiles"
TAG = "settings"
BASE = f"https://github.com/{r.setting('OPHQ_REPOSITORY')}/releases/download/{TAG}/"


def run(*args, ok=(0,), text=True):
    p = subprocess.run([str(a) for a in args], cwd=r.ROOT, capture_output=True, text=text)
    if p.returncode not in ok:
        sys.exit(f"{' '.join(map(str, args))[:200]}: exit {p.returncode}\n{(p.stderr or p.stdout)[-2000:]}")
    return p.stdout


def git(*args):
    return run("git", *args)


def number(version):
    return tuple(int(n) for n in version.split("."))


def profile_version(vendor, ref=None):
    path = f"{PROFILES}/{vendor}.json"
    if ref is None:
        return json.loads((r.ROOT / path).read_text())["version"]
    there = subprocess.run(["git", "show", f"{ref}:{path}"], cwd=r.ROOT, capture_output=True, text=True)
    return json.loads(there.stdout)["version"] if there.returncode == 0 else "0.0.0.0"


def listed(vendor):
    """The files of a vendor that the app installs."""
    index = json.loads((r.ROOT / PROFILES / f"{vendor}.json").read_text())
    return {e["sub_path"] for k, v in index.items() if k.endswith("_list") for e in v}


def ours(ref):
    """Whether a tag is a version of ours; a clone can have OrcaSlicer's tags too."""
    there = subprocess.run(["git", "show", f"{ref}:version.inc"], cwd=r.ROOT, capture_output=True, text=True)
    return f'OPHQ_VERSION "{ref[1:]}"' in there.stdout


def changed(ref):
    """{vendor: its files that differ from `ref`, as paths in its folder}; "" is VENDOR.json itself."""
    out = {}
    for path in git("diff", "--name-only", "--no-renames", ref, "--", PROFILES).splitlines():
        top, _, rest = path.removeprefix(PROFILES + "/").partition("/")
        vendor = top if rest else top.removesuffix(".json")
        out.setdefault(vendor, set()).add(rest)
    return out


def keys_known(ref):
    """Every setting the code at `ref` names, and every key its own profiles use."""
    code = git("grep", "-hoE", r'"[a-z][a-z0-9_]+"', ref, "--", "src/libslic3r")
    used = git("grep", "-hoE", r'^ *"[A-Za-z0-9_]+" *:', ref, "--", PROFILES)
    return set(re.findall(r'"([A-Za-z0-9_]+)"', code)) | set(re.findall(r'"([A-Za-z0-9_]+)"', used))


def faults(profiles):
    """What orca_profile_tool.py finds wrong, without the colors."""
    p = subprocess.run([sys.executable, "scripts/orca_profile_tool.py", "check", "--profiles", str(profiles)], cwd=r.ROOT, capture_output=True, text=True)
    plain = re.sub(r"\x1b\[[0-9;]*m", "", p.stdout + p.stderr).replace(str(profiles), PROFILES)
    return {line for line in plain.splitlines() if "[ERROR]" in line and "Files with errors" not in line}


def pack_vendor(vendor, folder):
    """VENDOR.json and the files it lists, always the same bytes for the same files."""
    version = profile_version(vendor)
    file = folder / f"{vendor}_{version}.zip"
    with zipfile.ZipFile(file, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name in [f"{vendor}.json", *sorted(f"{vendor}/{p}" for p in listed(vendor))]:
            entry = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
            entry.compress_type, entry.external_attr = zipfile.ZIP_DEFLATED, 0o644 << 16
            z.writestr(entry, (r.ROOT / PROFILES / name).read_bytes())
    content = file.read_bytes()
    return {"vendor": vendor, "version": version, "name": file.name, "sha256": hashlib.sha256(content).hexdigest(), "size": len(content)}


def published_list():
    """The list on GitHub now; an empty one before the first."""
    try:
        with urllib.request.urlopen(f"{BASE}settings.json?{int(time.time())}", timeout=60) as answer:
            return json.load(answer)
    except urllib.error.HTTPError as e:
        if e.code == 404:
            return {"format": 1, "settings": []}
        raise


def pack(a):
    ref, problems = f"v{a.oldest}", []
    if not re.fullmatch(r"\d+\.\d+\.\d+", a.oldest) or not ours(ref):
        sys.exit(f"there is no version {a.oldest} here; git fetch --tags")
    if git("status", "--porcelain", "--", PROFILES).strip():
        sys.exit(f"{PROFILES} has changes that aren't committed")
    newest = max((t[1:] for t in git("tag", "--list", "v*").split() if re.fullmatch(r"v\d+\.\d+\.\d+", t) and ours(t)), key=number)
    if subprocess.run(["git", "merge-base", "--is-ancestor", f"v{newest}", "HEAD"], cwd=r.ROOT).returncode:
        sys.exit(f"this is without what {newest} has: make the settings from main")
    news = a.news.read_text().strip()
    if not news or len(news) > 2000:
        sys.exit("NEWS.txt says what is new, in a line or a few")
    public = base64.b64encode(r.openssl("pkey", "-in", str(a.key), "-pubout", "-outform", "DER")[-32:]).decode()
    if public != r.setting("OPHQ_NIGHTLY_PUBLIC_KEY" if a.practice else "ORCA_SPARKLE_PUBLIC_KEY"):
        sys.exit("version.inc names another key")
    if not a.practice and not a.certificate_key:
        sys.exit("they are signed with the certificate too: --certificate-key")
    if a.folder.exists() and any(a.folder.iterdir()):
        sys.exit(f"{a.folder} isn't empty")
    a.folder.mkdir(parents=True, exist_ok=True)

    known, vendors, stays, presets = keys_known(ref), [], [], set()
    for vendor, files in sorted(changed(ref).items()):
        if not (r.ROOT / PROFILES / f"{vendor}.json").is_file():
            stays += [f"{vendor}/{f}" if f else vendor for f in files]
            continue
        before = json.loads(git("show", f"{ref}:{PROFILES}/{vendor}.json")) if profile_version(vendor, ref) != "0.0.0.0" else {}
        mine = listed(vendor) | {e["sub_path"] for k, v in before.items() if k.endswith("_list") for e in v} | {""}
        stays += sorted(f"{vendor}/{f}" for f in files - mine)
        if not files & mine:
            continue
        vendors.append(vendor)
        if number(profile_version(vendor)) <= number(profile_version(vendor, ref)):
            problems.append(f"{vendor} changed and still has version {profile_version(vendor)}")
        for f in sorted((files & listed(vendor)) - {""}):
            preset = json.loads((r.ROOT / PROFILES / vendor / f).read_text())
            presets.add(preset["name"])
            if new := sorted(set(preset) - known):
                problems.append(f"{vendor}/{f} uses {', '.join(new)}, which {a.oldest} doesn't know")
            if any(x for x in ([preset.get("post_process")] if isinstance(preset.get("post_process"), str) else preset.get("post_process") or [])):
                problems.append(f"{vendor}/{f} runs a program after a slice")
    if not vendors:
        sys.exit(f"nothing differs from {a.oldest} that settings can bring")
    with tempfile.TemporaryDirectory() as t:
        tar = subprocess.run(["git", "archive", ref, PROFILES], cwd=r.ROOT, capture_output=True, check=True).stdout
        subprocess.run(["tar", "-x", "-C", t], input=tar, check=True)
        problems += sorted(faults(r.ROOT / PROFILES) - faults(Path(t) / PROFILES))

    old = json.loads(a.list.read_text()) if a.list else published_list()
    entry = {"from": a.oldest, "commit": git("rev-parse", "HEAD").strip(), "news": news, "files": [pack_vendor(v, a.folder) for v in vendors]}
    for other in old["settings"]:
        for had in other["files"]:
            now = next((f for f in entry["files"] if f["vendor"] == had["vendor"]), None)
            if now and now["sha256"] != had["sha256"] and number(now["version"]) <= number(had["version"]):
                problems.append(f"{had['vendor']} {had['version']} is out already with other contents")
            if not now and other["from"] == a.oldest:
                problems.append(f"{had['vendor']} {had['version']} is out for {a.oldest} and is missing here")
    if problems:
        sys.exit("Not packed:\n" + "\n".join(f"- {p}" for p in dict.fromkeys(problems)))
    everything = [s for s in old["settings"] if s["from"] != a.oldest] + [entry]
    file = a.folder / "settings.json"
    file.write_text(json.dumps({"format": 1, "settings": sorted(everything, key=lambda s: number(s["from"]))}, indent=1) + "\n")
    Path(f"{file}.sig").write_text(r.sign(a.key, file) + "\n")
    if not a.practice:
        r.certificate_sign(a.certificate_key, file)
    (a.folder / "changed.json").write_text(json.dumps(sorted(presets), indent=1) + "\n")  # for the practice; not published
    for f in entry["files"]:
        print(f"{f['vendor']} {profile_version(f['vendor'], ref)} -> {f['version']}, {f['size'] / 1e6:.1f} MB")
    for name in stays:
        print(f"comes only with a new version of the app: {name}")


def publish(a):
    repo = r.setting("OPHQ_REPOSITORY")
    zips = sorted(a.folder.glob("*.zip"))
    lists = [a.folder / n for n in ("settings.json.sig", "settings.json.p7s", "settings.json")]  # the list last: it names the others
    if not zips or any(not f.is_file() for f in lists):
        sys.exit(f"{a.folder} isn't what pack writes")
    if subprocess.run(["gh", "release", "view", TAG, "--repo", repo], capture_output=True).returncode:
        run("gh", "release", "create", TAG, "--repo", repo, "--prerelease", "--latest=false", "--title", "Filament and printer settings", "--notes",
            "New filament and printer settings for OpenPrintHQ. The app fetches them by itself; there is nothing to download here.")
    there = {x["name"]: x.get("digest") for x in json.loads(run("gh", "release", "view", TAG, "--repo", repo, "--json", "assets"))["assets"]}
    for file in zips:
        digest = "sha256:" + hashlib.sha256(file.read_bytes()).hexdigest()
        if file.name not in there:
            run("gh", "release", "upload", TAG, file, "--repo", repo)
        elif there[file.name] != digest:
            sys.exit(f"{file.name} is there already with other contents")
    for file in lists:
        run("gh", "release", "upload", TAG, file, "--repo", repo, "--clobber")
    for file in [*zips, *lists]:
        for wait in (0, 5, 15, 40):
            time.sleep(wait)
            with urllib.request.urlopen(f"{BASE}{file.name}?{int(time.time())}", timeout=120) as answer:
                if answer.read() == file.read_bytes():
                    break
        else:
            sys.exit(f"GitHub serves another {file.name}")
    print(f"out: {BASE}settings.json")


def shelf(a):
    """Settings for a practice (check/settings_app.py), good and bad, each in a folder of its own. They change the temperature of a
    PLA on the H2C and add a filament; what was packed in `packed` is under them."""
    vendor, known = "BBL", "Generic PLA @BBL H2C 0.4 nozzle"
    files = {}
    zips = list(a.packed.glob(f"{vendor}_*.zip")) if a.packed else []
    if zips:
        with zipfile.ZipFile(zips[0]) as z:
            files = {n: z.read(n) for n in z.namelist()}
    else:
        files = {n: (r.ROOT / PROFILES / n).read_bytes() for n in [f"{vendor}.json", *(f"{vendor}/{p}" for p in listed(vendor))]}
    index = json.loads(files[f"{vendor}.json"])
    first, last = index["version"].rsplit(".", 1)
    path = next(f"{vendor}/{e['sub_path']}" for e in index["filament_list"] if e["name"] == known)
    preset = json.loads(files[path])
    index["filament_list"].append({"name": "Practice PLA @BBL H2C 0.4 nozzle", "sub_path": "filament/practice.json"})

    def make(name, step, temperature, spoil=None):
        out = a.out / name
        out.mkdir(parents=True)
        version = f"{first}.{int(last) + step:02d}"
        warmer = {**preset, "nozzle_temperature": [str(temperature)] * len(preset["nozzle_temperature"])}
        mine = {**files, path: json.dumps(warmer).encode(), f"{vendor}.json": json.dumps({**index, "version": version}).encode(),
                f"{vendor}/filament/practice.json": json.dumps({**warmer, "name": "Practice PLA @BBL H2C 0.4 nozzle", "setting_id": "OPRACTICE1", "filament_id": "OFPRACT1"}).encode()}
        if spoil == "unreadable":
            mine[path] = mine[path][:len(mine[path]) // 2]
        zipped = out / f"{vendor}_{version}.zip"
        with zipfile.ZipFile(zipped, "w", zipfile.ZIP_DEFLATED) as z:
            for n, content in mine.items():
                z.writestr(n, content)
        content = zipped.read_bytes()
        entry = {"vendor": vendor, "version": version, "name": zipped.name, "sha256": hashlib.sha256(content).hexdigest(), "size": len(content)}
        file = out / "settings.json"
        file.write_text(json.dumps({"format": 1, "settings": [{"from": a.oldest, "news": f"Practice: {name}", "files": [entry]}]}))
        Path(f"{file}.sig").write_text(r.sign(a.key, file) + "\n")
        if spoil == "damaged":
            zipped.write_bytes(content[:5000] + bytes([content[5000] ^ 1]) + content[5001:])
        elif spoil == "cut":
            zipped.write_bytes(content[:len(content) // 2])
        elif spoil == "missing":
            zipped.unlink()
        elif spoil == "forged":
            file.write_text(file.read_text().replace("Practice: forged", "Practice: forget"))
        elif spoil == "unsigned":
            Path(f"{file}.sig").unlink()
        elif spoil == "newer app":
            file.write_text(file.read_text().replace(f'"from": "{a.oldest}"', '"from": "99.0.0"'))
            Path(f"{file}.sig").write_text(r.sign(a.key, file) + "\n")

    for spoil in ("damaged", "cut", "missing", "forged", "unsigned", "unreadable", "newer app"):
        make(spoil.replace(" ", "-"), 1, 222, spoil)
    make("good", 1, 223)
    make("start", 2, 224)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(required=True)
    p = sub.add_parser("pack")
    p.add_argument("oldest", help="the oldest version of the app that gets them")
    p.add_argument("news", type=Path)
    p.add_argument("folder", type=Path)
    p.add_argument("--key", type=Path, required=True, help="the private half of ORCA_SPARKLE_PUBLIC_KEY")
    p.add_argument("--certificate-key", type=Path, help="the certificate's private key; a Beta and a Release want it")
    p.add_argument("--practice", action="store_true", help="signed with the key for nightlies alone, for a try with a nightly")
    p.add_argument("--list", type=Path, help="the list that is out, instead of asking GitHub for it")
    p.set_defaults(do=pack)
    p = sub.add_parser("publish")
    p.add_argument("folder", type=Path)
    p.set_defaults(do=publish)
    p = sub.add_parser("shelf", help="settings for a practice, good and bad")
    p.add_argument("oldest")
    p.add_argument("out", type=Path)
    p.add_argument("--key", type=Path, required=True, help="the key for nightlies: the practice is with one")
    p.add_argument("--packed", type=Path, help="what pack wrote")
    p.set_defaults(do=shelf)
    a = ap.parse_args()
    a.do(a)


if __name__ == "__main__":
    main()
