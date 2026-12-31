# Building the OpenPrintHQ desktop app

The app is OrcaSlicer with OpenPrintHQ's changes on top. Every build starts from OrcaSlicer's current nightly, is made for
Mac, Windows and Linux from one commit, and is published for all three when it passed its tests.

## 1. Compare

    python3 scripts/openprinthq/nightly.py compare --installed REF

`REF` is the commit the installed app was built from. The report names OrcaSlicer's code under that app and under the
nightly, and lists what came in between. Read:

- each change, for something that prints or behaves differently on the printers in use;
- the files that both sides changed, also those that merge without a conflict: a function that ours calls can do
  something else now;
- the new, changed and removed settings, and the headers that our own files include;
- the open and new issues of OrcaSlicer about the same parts, when something looks off.

A nightly that is broken is not used quietly, and neither is an older one: say what is broken first.

## 2. Merge

    git switch -c nightly-YYYYMMDD origin/main
    python3 scripts/openprinthq/nightly.py merge

It merges the commit OrcaSlicer's tag `nightly-builds` stands on and writes it to `scripts/openprinthq/nightly.json`.
In a conflict both sides keep doing what they did. A profile file (`BBL.json`, `Prusa.json`, `Snapmaker.json`,
`resources/printers/version.txt`) whose version conflicts gets one build number above both and above the installed app.

The merge stays a merge: put the branch on `main` with a merge commit, never squashed. The next merge needs OrcaSlicer's
commits in the history to know what it already has. Work on the app itself is squashed as before.

## 3. Open pull requests for our printers

Support for a printer in use counts as part of the nightly from the day someone opens a pull request for it.

    python3 scripts/openprinthq/nightly.py prs
    python3 scripts/openprinthq/nightly.py diff N
    python3 scripts/openprinthq/nightly.py take N

`prs` lists OrcaSlicer's open pull requests for the printers in use and what `prs.json` says about each: in or out, at
which commit, and why. Decide on every new one, and look again at every one that changed. One that OrcaSlicer merged
comes with the nightly and leaves the list.

Read a pull request whole before it goes in, for what it breaks:

- preset names and ids, and the versions of the profile files;
- settings: new keys, changed defaults, and values that old projects hold;
- the project file, and whether the installed version still opens what this one saves;
- the G-code templates, and what the slicer writes for the other printers;
- which nozzle and which rack place prints a filament;
- Send to hub, the loaded filament and the nozzles from the hub.

Then take them one at a time, each as its own merge that keeps its author's commits. After each: build, slice the
comparison projects of every printer in use, and explain any line that differs from the build before it. Where one
breaks something, repair it in a commit of ours when that is small and safe. Otherwise it stays out, and `prs.json` says
why. Tell the owner in one line for each: in, in with a repair, or out, and why.

## 4. Verify

    python3 scripts/openprinthq/nightly.py verify

It compares our changes from before the merge with those after it. Every line it lists needs a reason: a conflict that
was resolved, or a change the nightly made needless. Then build and run the tests:

    ./build_linux.sh -srlL -t
    ctest --test-dir build/tests

## 5. Try it

In the running Linux app, with stand-in printers and a stand-in hub, before the installers are made:

- connecting to a hub, the Hub tab, and that it opens on the printer picked in Prepare;
- Send to hub, with a stand-in for each printer in use: the spool, toolhead and hotend for each filament, compared with OrcaSlicer's
  own window; the print's settings, which stay for each printer model; the check of the nozzles; what reaches the hub;
- the nozzles and the loaded filament read from the hub, on a printer with a nozzle rack too;
- Sync filament on a project with parts, for each printer in use: matched and overwritten, with more and fewer colors than are
  loaded, an empty toolhead, a mixed filament and a painted part; then sliced, and Send to hub picks the same slots;
- one job the whole way for a printer that nobody has printed on from here yet: the app, the hub and the print engine at the
  versions in use, and a stand-in printer that takes the engine's MQTT and FTPS. The order it gets names the right slots and hotends;
- plate defaults, the makers' plates and their bed temperatures;
- the filament list: brands in order, Generic first, ticking and unticking, Prusament on every printer;
- the support interface question and what its Yes sets;
- a filament profile of ours at every nozzle size of its printer: it is on the list, and it slices;
- whatever step 1 turned up.

Slice the same projects with the installed version and with the new build, one for each printer in use and one each for
several colors and support, and compare the G-code. A difference needs a reason from step 1 or 3.

Open projects and printer presets that the installed version saved: they come up unchanged. Then start the installed
version on the same settings folder, for the day someone has to go back.

## 6. Build all three

Raise `OPHQ_VERSION` in `version.inc` first: the app offers an update only when the published version is higher than its
own. Then, from the same commit:

| | made with | file |
|---|---|---|
| Mac | `build_release_macos.sh`, then the disk image | `OpenPrintHQ_Mac_arm64_V<version>.dmg` |
| Windows | the workflow "Windows installer" on GitHub (below) | `OpenPrintHQ_Windows_Installer_V<version>_x64.exe` |
| Linux | `./build_linux.sh -g -sirlL` | `OpenPrintHQ_Linux_V<version>_x64.AppImage` |

Windows is built only on GitHub's own machines, by `.github/workflows/openprinthq-windows.yml`, because the project that signs it
accepts nothing else. The workflow builds the libraries (kept for the next run until `deps/` changes), the app and its tests, runs
the tests, packs the installer, installs, starts and removes it, and lists every program file in it. By hand:

    gh workflow run openprinthq-windows.yml

leaves the installer with the run, to try before the release. The tag `v<version>`, pushed on the commit that all three are built
from, runs it again and puts the installer on that version's draft release. A tag that isn't `OPHQ_VERSION` stops there. When a
library in `deps/` or `deps_src/` is new or gone, `docs/openprinthq/PARTS.md` changes with it.

Linux is an AppImage: one file for every distribution instead of a package for each, and the kind the app's own update
check knows. It uses the system's GTK and WebKitGTK 4.1 and needs glibc 2.38 (Ubuntu 24.04, Fedora 39, Debian 13 or later).
It puts itself in the menu, and takes `openprinthq://` links, at its first start.

Install and start each one, and try on each: connecting to a hub, the printers in use on the list, slicing, Send to hub
against a stand-in, and the update notice. The app looks for updates each time it starts. Test that with a practice
release: a higher version is offered, its own version is not.

The Mac disk image goes to Apple before anyone gets it: `pipeline/mac/approve.sh slicer` in the deploy repository signs it with the
Developer ID and has Apple check it.

The nightly's commit, what the comparison turned up and what was not tested go into the notes of the build.

## 7. Publish

The normal last step of every build, for all three together, unless its owner says otherwise for a build. A platform
that failed its tests stays out, and the notes say so.

Before it goes out, look through the files, the notes and the update feed for anything private: mail addresses, keys,
the addresses of anyone's hub or printers. A Mac disk image signed with a personal certificate shows its owner's mail
address, so it is never the one that is published.

The Windows installer is on the draft release already (step 6). Take it from there, and sign and add the rest:

    python3 scripts/openprinthq/release.py --help

Then start the version before it and see that it offers the new one, and that the new one says it is current.
