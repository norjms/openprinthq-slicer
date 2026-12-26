#!/usr/bin/env python3
"""Puts this app on OrcaSlicer's current nightly. Every build starts here (docs/openprinthq/BUILD.md).

    nightly.py compare [--installed REF]    what the nightly changes, against the code under the version that is installed
    nightly.py merge                        merges the nightly into the branch that is checked out
    nightly.py verify [--before REF]        after the merge: whether each of our own changes is still there, as it was

compare and verify write their report to the standard output and change nothing. merge stops at a conflict; resolve it
so that both sides still do what they did, commit, and run verify. The nightly a tree is on is in nightly.json.
"""
import argparse, collections, json, pathlib, re, subprocess, sys

UPSTREAM = "https://github.com/OrcaSlicer/OrcaSlicer.git"
TAG = "nightly-builds"    # OrcaSlicer moves this tag to the commit its nightly was built from
OURS = ("src/slic3r/GUI/OpenPrintHQ/", "src/libslic3r/OpenPrintHQ/", "src/libslic3r/BuildPlates")
RECORD = pathlib.Path(__file__).with_name("nightly.json")


def git(*args, check=True):
    done = subprocess.run(["git", *args], capture_output=True, text=True, errors="replace")
    if check and done.returncode:
        sys.exit(f"git {' '.join(args)}: {done.stderr.strip()}")
    return done.stdout


def fetch():
    git("fetch", "-q", "--force", "--no-tags", UPSTREAM, f"refs/tags/{TAG}:refs/tags/{TAG}")
    return git("rev-parse", f"{TAG}^{{commit}}").strip()


def names(a, b, *paths):
    return set(git("diff", "--name-only", a, b, "--", *paths).split("\n")) - {""}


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
    print("Merged, not committed yet." if done.returncode == 0 else "Conflicts: resolve them, then commit.", "After that: nightly.py verify")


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
    print("\n".join(sorted((alone & ours) - {str(RECORD)})) or "none")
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


parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
commands = parser.add_subparsers(dest="command", required=True)
commands.add_parser("compare").add_argument("--installed", default="origin/main")
commands.add_parser("merge")
commands.add_parser("verify").add_argument("--before")
args = parser.parse_args()
if args.command == "compare":
    compare(args.installed)
elif args.command == "merge":
    merge()
else:
    verify(args.before)
