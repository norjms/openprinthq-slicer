#!/usr/bin/env python3
"""Puts this app on OrcaSlicer's current nightly. Every build starts here (docs/openprinthq/BUILD.md).

    nightly.py compare [--installed REF]    what the nightly changes, against the code under the version that is installed
    nightly.py merge                        merges the nightly into the branch that is checked out
    nightly.py verify [--before REF]        after the merge: whether each of our own changes is still there, as it was
    nightly.py prs                          OrcaSlicer's open pull requests for our printers: which are in, and what is new
    nightly.py diff N                       what one of them changes, and where it meets our own changes
    nightly.py take N                       merges that one, by itself

compare, verify, prs and diff write their report to the standard output and change nothing in the tree. merge and take
stop at a conflict; resolve it so that both sides still do what they did, commit, and run verify. The nightly a tree is
on is in nightly.json, and what was decided about each pull request in prs.json.
"""
import argparse, collections, json, os, pathlib, re, subprocess, sys, time, urllib.error, urllib.parse, urllib.request

UPSTREAM = "https://github.com/OrcaSlicer/OrcaSlicer.git"
TAG = "nightly-builds"    # OrcaSlicer moves this tag to the commit its nightly was built from
OURS = ("src/slic3r/GUI/OpenPrintHQ/", "src/libslic3r/OpenPrintHQ/", "src/libslic3r/BuildPlates")
WORKFLOWS = ".github/workflows/"
RECORD = pathlib.Path(__file__).with_name("nightly.json")
PRS = pathlib.Path(__file__).with_name("prs.json")
PRINTERS = ("P3C", "H3C", "H2C", "H2D", "Snapmaker U1", "MK4S")    # the printers in use, as pull request titles name them
PARTS = ("rack", "Filament Track Switch", "multi-nozzle")    # what those printers have, for the titles that name no printer
SHARED = r"PresetBundle|PrintConfig|/Preset\.|bbs_3mf|GCode|ToolOrdering|FilamentGroup|MachineTopology|WipeTower|SelectMachine"


def git(*args, check=True):
    done = subprocess.run(["git", *args], capture_output=True, text=True, errors="replace")
    if check and done.returncode:
        sys.exit(f"git {' '.join(args)}: {done.stderr.strip()}")
    return done.stdout


def fetch():
    git("fetch", "-q", "--force", "--no-tags", UPSTREAM, f"refs/tags/{TAG}:refs/tags/{TAG}")
    return git("rev-parse", f"{TAG}^{{commit}}").strip()


def names(a, b, *paths):
    return {f for f in git("diff", "--name-only", a, b, "--", *paths).split("\n") if f and not f.startswith(WORKFLOWS)}


def drop_workflows():
    """OrcaSlicer's own GitHub workflows (its bots, its releases, its checks) never run here, so none of them is kept."""
    theirs = [f for f in set(git("ls-files", WORKFLOWS).split("\n")) - {""} if not f.startswith(WORKFLOWS + "openprinthq-")]
    if theirs:
        git("rm", "-q", "-f", "--", *theirs)


def merged(done, then):
    drop_workflows()
    left = git("diff", "--name-only", "--diff-filter=U").split()
    print("Conflicts: resolve them, then commit.\n" + "\n".join(left) if left else
          "Merged, not committed yet." if done.returncode in (0, 1) else "The merge did not start: see above.", then, sep="\n")


def show(ref, path):
    return git("show", f"{ref}:{path}", check=False)


def options(ref):
    """The settings PrintConfig.cpp defines, each with the text of its definition."""
    text = show(ref, "src/libslic3r/PrintConfig.cpp")
    found = re.split(r'(?:def|this)\s*(?:=|->)\s*(?:this->)?add(?:_nullable)?\(\s*"', text)
    return {part.split('"', 1)[0]: re.sub(r"\s+", " ", part) for part in found[1:]}


def head(title):
    print(f"\n== {title}")


def compare(installed):
    new = fetch()
    base = git("merge-base", installed, new).strip()
    line = lambda ref: git("log", "-1", "--format=%h of %cd, %s", "--date=format:%Y-%m-%d %H:%M", ref).strip()
    print(f"Installed: {line(installed)}\n  on OrcaSlicer {line(base)}\nNightly:   {line(new)}")
    if base == new:
        print("Already on this nightly.")
        return
    head("What the nightly adds")
    print(git("log", "--no-merges", "--format=%h %cd %s", "--date=short", f"{base}..{new}").rstrip())
    theirs, ours = names(base, new), names(base, installed)
    head("Files that both changed: read these, also where they merge without a conflict")
    print("\n".join(sorted(theirs & ours)) or "none")
    head("Headers the nightly changed that our own files include")
    changed = {pathlib.PurePath(f).name: f for f in theirs if f.endswith((".hpp", ".h"))}
    for file in sorted(f for f in git("ls-tree", "-r", "--name-only", installed).split("\n") if f.startswith(OURS)):
        used = {pathlib.PurePath(i).name for i in re.findall(r'#include\s+[<"]([^>"]+)', show(installed, file))}
        if hit := sorted(changed[i] for i in used & changed.keys()):
            print(f"{file}: {', '.join(hit)}")
    head("Settings")
    old_options, new_options = options(base), options(new)
    for key in sorted(new_options.keys() - old_options.keys()):
        print(f"new      {key}")
    for key in sorted(old_options.keys() - new_options.keys()):
        print(f"gone     {key}")
    for key in sorted(k for k in old_options.keys() & new_options.keys() if old_options[k] != new_options[k]):
        print(f"changed  {key}")
    head("Printer and filament profiles")
    print(git("diff", "--stat=140", base, new, "--", "resources").rstrip() or "unchanged")
    for file in sorted(f for f in theirs | ours if re.fullmatch(r"resources/(profiles/[^/]+\.json|printers/version\.txt)", f)):
        version = lambda ref: (re.search(r'"version"\s*:\s*"([^"]+)"', show(ref, file)) or [None, show(ref, file).strip()[:20]])[1]
        print(f"{file}: installed {version(installed)}, nightly {version(new)}")
    print("A profile file that changes needs a version above both.")
    head("What gets built or shipped differently")
    print(git("diff", "--stat=140", base, new, "--", "deps", "deps_src", "CMakeLists.txt", "cmake", "*.sh", "*.bat").rstrip() or "unchanged")


def merge():
    if git("status", "--porcelain", "--untracked-files=no").strip():
        sys.exit("Commit or put away your changes first.")
    before, new = git("rev-parse", "HEAD").strip(), fetch()
    if git("merge-base", "HEAD", new).strip() == new:
        print("Already on this nightly.")
        return
    RECORD.write_text(json.dumps({"nightly": new, "of": git("log", "-1", "--format=%cI", new).strip(), "before": before}, indent=2) + "\n")
    done = subprocess.run(["git", "merge", "--no-ff", "--no-commit", new])
    git("add", str(RECORD))
    merged(done, "After that: nightly.py verify")


def changes(a, b, path):
    """Added and removed lines, counted, without their place in the file."""
    lines = git("diff", "-U0", "--no-color", a, b, "--", path).split("\n")
    return collections.Counter(l.rstrip() for l in lines if l[:1] in "+-" and l[:3] not in ("+++", "---") and l[1:].strip())


def verify(before):
    record = json.loads(RECORD.read_text())
    before, new = before or record["before"], record["nightly"]
    base = git("merge-base", before, new).strip()
    ours, now = names(base, before), names(new, "HEAD")
    alone = names(before, "HEAD") - names(base, new)
    head("Files only we changed that are not as they were")
    print("\n".join(sorted((alone & ours) - {"scripts/openprinthq/nightly.json"})) or "none")
    head("Files of ours that are gone from the difference with the nightly")
    print("\n".join(sorted(ours - now)) or "none")
    head("Our changes in files the nightly changed too: lines that differ from before the merge")
    same = True
    for file in sorted(ours & names(base, new)):
        was, is_now = changes(base, before, file), changes(new, "HEAD", file)
        if was != is_now:
            same = False
            print(f"\n{file}")
            for mark, some in (("lost ", was - is_now), ("added", is_now - was)):
                for text in some:
                    print(f"  {mark} {text[:170]}")
    if same:
        print("none")


def api(path):
    ask = urllib.request.Request(f"https://api.github.com/{path}", headers={"Accept": "application/vnd.github+json", "User-Agent": "nightly.py"})
    if os.environ.get("GITHUB_TOKEN"):    # GitHub answers 60 questions an hour without one
        ask.add_header("Authorization", "Bearer " + os.environ["GITHUB_TOKEN"])
    for last in (False, False, True):
        try:
            with urllib.request.urlopen(ask, timeout=30) as answer:
                return json.load(answer)
        except urllib.error.HTTPError as error:
            if error.code not in (403, 429) or last:
                raise
            time.sleep(65)    # too many questions in a minute


def pull(number):
    git("fetch", "-q", "--force", "--no-tags", UPSTREAM, f"refs/pull/{number}/head:refs/prs/{number}")
    return git("rev-parse", f"refs/prs/{number}").strip()


def conflicts(ref):
    done = subprocess.run(["git", "merge-tree", "--write-tree", "--name-only", "--no-messages", "HEAD", ref], capture_output=True, text=True, errors="replace")
    return done.stdout.strip().split("\n")[1:] if done.returncode else []


def prs():
    known, found = json.loads(PRS.read_text()), {}
    for name in PRINTERS + PARTS:
        words = urllib.parse.quote(f'repo:OrcaSlicer/OrcaSlicer is:pr is:open in:title "{name}"')
        found.update({str(hit["number"]): hit["title"] for hit in api(f"search/issues?per_page=100&q={words}")["items"]})
    for number in sorted(found.keys() | known.keys(), key=int):
        was, title = known.get(number), found.get(number)
        if title is None:
            now = api(f"repos/OrcaSlicer/OrcaSlicer/pulls/{number}")
            title = now["title"]
            if now["state"] != "open":
                print(f"#{number} {'merged' if now['merged_at'] else 'closed'}, take it off prs.json: {title}")
                continue
        ref = pull(number)
        clash = conflicts(ref)
        state = "NEW: read it and decide" if was is None else was["state"]
        if was and was["at"] != ref[:10]:
            # One that was left out and still doesn't fit is worked on every day; it needs no new decision for that.
            state += f", changed since {was['at']}, and still doesn't fit" if clash and was["state"] == "out" else f", CHANGED since {was['at']}: read it again"
        print(f"#{number} {state} | {title} | {len(clash) or 'no'} conflicts" + (f"\n        {was['why']}" if was else ""))


def diff(number):
    ref, nightly = pull(number), json.loads(RECORD.read_text())["nightly"]
    base = git("merge-base", ref, nightly).strip()
    theirs, ours = names(base, ref), names(nightly, "HEAD")
    print(git("diff", "--stat=140", base, ref).rstrip())
    for title, some in (("Files we changed too", theirs & ours), ("Conflicts", conflicts(ref)),
                        ("Shared by every printer: slicing, presets, project files", {f for f in theirs if f.startswith("src/") and re.search(SHARED, f)})):
        head(title)
        print("\n".join(sorted(some)) or "none")
    head("Settings")
    old_options, new_options = options(base), options(ref)
    print("\n".join(sorted([f"new      {k}" for k in new_options.keys() - old_options.keys()] + [f"gone     {k}" for k in old_options.keys() - new_options.keys()] +
                           [f"changed  {k}" for k in old_options.keys() & new_options.keys() if old_options[k] != new_options[k]])) or "unchanged")
    head("Profiles that exist already and change, or go away")
    print(git("diff", "--name-status", "--diff-filter=MDR", base, ref, "--", "resources/profiles").rstrip() or "none")
    print(f"\nRead all of it: git diff {base[:10]} refs/prs/{number}")


def take(number):
    if git("status", "--porcelain", "--untracked-files=no").strip():
        sys.exit("Commit or put away your changes first.")
    ref = pull(number)
    known = json.loads(PRS.read_text())
    known[str(number)] = {"state": "in", "at": ref[:10], "why": known.get(str(number), {}).get("why", "")}
    done = subprocess.run(["git", "merge", "--no-ff", "--no-commit", ref])
    PRS.write_text(json.dumps(dict(sorted(known.items(), key=lambda item: int(item[0]))), indent=2, ensure_ascii=False) + "\n")
    git("add", str(PRS))
    merged(done, "Then build, and slice the comparison projects before the next one.")


parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
commands = parser.add_subparsers(dest="command", required=True)
commands.add_parser("compare").add_argument("--installed", default="origin/main")
commands.add_parser("merge")
commands.add_parser("verify").add_argument("--before")
commands.add_parser("prs")
commands.add_parser("diff").add_argument("number", type=int)
commands.add_parser("take").add_argument("number", type=int)
args = parser.parse_args()
if args.command == "compare":
    compare(args.installed)
elif args.command == "merge":
    merge()
elif args.command == "verify":
    verify(args.before)
elif args.command == "prs":
    prs()
else:
    (diff if args.command == "diff" else take)(args.number)
