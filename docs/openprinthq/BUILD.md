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

Polymaker's filaments are written by a script, on top of each printer's own presets. After a merge that changes those, or
for a new filament of theirs, run it again with a checkout of
[Polymaker-Preset](https://github.com/Polymaker3D/Polymaker-Preset), rebuild the lists and check them. A preset that OrcaSlicer
has by then for the same filament and nozzle stays, and ours is left out.

    python3 scripts/openprinthq/polymaker.py resources/profiles ../Polymaker-Preset
    python3 scripts/orca_profile_tool.py update-index --vendor BBL --profile-type filament
    python3 scripts/orca_profile_tool.py check --vendor BBL

and the last two for `Prusa` and `Snapmaker`.

The merge stays a merge: put the branch on `main` with a merge commit, never squashed. The next merge needs OrcaSlicer's
commits in the history to know what it already has. Work on the app itself is squashed as before.

## 3. Open pull requests for our printers

Support for a printer in use counts as part of the nightly from the day someone opens a pull request for it.

    python3 scripts/openprinthq/nightly.py prs
    python3 scripts/openprinthq/nightly.py diff N
    python3 scripts/openprinthq/nightly.py take N

`prs` lists OrcaSlicer's open pull requests for the printers in use and what `prs.json` says about each: in or out, at
which commit, and why. Decide on every new one, and look again at every one that changed, except those that were left out
and still conflict. One that OrcaSlicer merged comes with the nightly and leaves the list.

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
- a plate that needs clearing, cleared in Send to hub: `scripts/openprinthq/check/clear_plate.mjs` in WebKit and Chromium, and once in
  the app against the stand-in hub;
- any loaded spool for any filament in Send to hub, with a warning and no tick: `scripts/openprinthq/check/any_spool.mjs` in WebKit and
  Chromium, and once against the stand-in hub;
- the nozzles and the loaded filament read from the hub, on a printer with a nozzle rack too;
- Sync filament on a project with parts, for each printer in use: matched and overwritten, with more and fewer colors than are
  loaded, an empty toolhead, a mixed filament and a painted part; then sliced, and Send to hub picks the same slots;
- one job the whole way for a printer that nobody has printed on from here yet: the app, the hub and the print engine at the
  versions in use, and a stand-in printer that takes the engine's MQTT and FTPS. The order it gets names the right slots and hotends;
- plate defaults, the makers' plates and their bed temperatures, and a number of your own for one, kept with the filament;
- a project that names its filaments, process and printer and holds none of their settings, for each printer in use: it opens and
  slices with the presets' own temperatures, flow and weight, keeps what it does set, and a preset that isn't there is named in
  a window (`tests/libslic3r/test_project_settings.cpp` has the same cases);
- what is open comes back after a restart, for a project of every kind: `scripts/openprinthq/check/reload.py`. An update
  that goes in by itself depends on it, so nothing is published while one of its cases fails;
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
own. The number is also the branch: x.0.0 is a Release, x.y.0 a Beta and anything else a Nightly. Then, from the same commit:

| | made with | file |
|---|---|---|
| Mac | `build_release_macos.sh`, then the disk image | `OpenPrintHQ_Mac_arm64_V<version>.dmg` |
| Windows | `build_win.bat` on the Windows build machine, then `sign_windows.sh` (below) | `OpenPrintHQ_Windows_Installer_V<version>_x64.exe` |
| Linux | `./build_linux.sh -g -sirlL` | `OpenPrintHQ_Linux_V<version>_x64.AppImage` |

Windows is built on the project's own Windows build machine, a virtual machine that is started for a build and has Visual Studio
Community 2026 with its Clang (`build_win.bat -l`), CMake, Ninja, Strawberry Perl and NSIS. Visual Studio 2022's compiler builds it too, but wrongly:
it skips loops over what a temporary object holds, and two unit tests notice. On it, with the whole id of the commit that all three are built
from, which has to be on GitHub:

    powershell -ExecutionPolicy Bypass -File windows_vm.ps1 -Commit COMMIT -Programs

`scripts/openprinthq/windows_vm.ps1` does what the workflow below does: it builds the libraries (only when `deps/`, `build_win.bat` or
the compiler changed), the app and its tests, runs the tests, packs the installer, installs, starts and removes it, and lists every program file in it.
The installer in `C:\ophq\nightly\out` is for trying it. The one of a Beta or a Release is not the one that is published, because it has no
signature of the certificate. What it installs is beside it in `windows-programs.zip`; bring that to the computer that has the
certificate's key. No key goes to the build machine. The nightly runs the same script by itself and turns the machine on and off.

With a checkout at the same commit there:

    scripts/openprinthq/sign_windows.sh windows-programs.zip KEY FOLDER

signs our three programs, packs them with the uninstaller, signs the installer and looks at all of it once more. Test that
installer, not the one from the build machine. When a
library in `deps/` or `deps_src/` is new or gone, `docs/openprinthq/PARTS.md` changes with it.

When that machine can't be used, GitHub builds the same: `gh workflow run openprinthq-windows.yml`, two to three hours. Its run leaves
`windows-programs`, and GitHub's statement of the commit it came from is checked before it is signed:

    gh run download RUN --name windows-programs
    gh attestation verify windows-programs.zip --repo norjms/openprinthq-slicer --source-digest COMMIT

A version's tag starts nothing there.

Linux is an AppImage: one file for every distribution instead of a package for each, and the kind the app's own update
check knows. It uses the system's GTK and WebKitGTK 4.1 and needs glibc 2.38 (Ubuntu 24.04, Fedora 39, Debian 13 or later).
It puts itself in the menu, and takes `openprinthq://` links, at its first start. The app replaces its own file when it updates.

Install and start each one, and try on each: connecting to a hub, the printers in use on the list, slicing, Send to hub
against a stand-in, and an update.

Practice the update on each system against `scripts/openprinthq/check/practice_github.py`, which stands in for GitHub: from
the version before to this one, with a changed project open, and from this one to a next one that is made for the practice.
What was open has to be there again each time. Then offer one that ends at its start: Windows and Linux put the version from
before back, and Sparkle keeps the old app until the new one is in. A file with a wrong signature is not installed.

### How the app updates itself

| | |
|---|---|
| Looks | at each start, and with "Update by itself" about every hour (`HubUpdates.cpp`) |
| Takes | the newest version of its branch from GitHub's list of releases: Release, Beta (and Release), or Nightly (all three) |
| Checks | the checksum, and the signature with the key in `version.inc`. The key for nightlies counts for a nightly's number alone. A Beta and a Release need the certificate's signature too (`NAME.p7s`, `ReleaseSignature.hpp`) |
| Installs by itself | when nobody has used the app for 15 minutes, nothing runs in it and no window waits for an answer; at a time that was set, after two minutes |
| Keeps what is open | `OpenWork.cpp`: a copy in the settings folder, opened again after the restart and then removed. One that doesn't open is kept, and the app says where |
| Puts it in | Mac: Sparkle, told by `MacSparkle.mm`. Windows: OrcaSlicer's helper with the installer. Linux: the AppImage is replaced in one step |
| Goes back | Windows and Linux, when the new version ends before it has started |

The Mac disk image goes to Apple before anyone gets it: `pipeline/mac/approve.sh slicer` in the deploy repository signs it with the
Developer ID and has Apple check it.

The nightly's commit, what the comparison turned up and what was not tested go into the notes of the build.

## 7. Publish

The normal last step of every build, for all three together, unless its owner says otherwise for a build. A platform
that failed its tests stays out, and the notes say so.

Before it goes out, look through the files, the notes and the update feed for anything private: mail addresses, keys,
the addresses of anyone's hub or printers. A Mac disk image signed with a personal certificate shows its owner's mail
address, so it is never the one that is published.

Put the three downloads in one folder, the Windows one from `sign_windows.sh`, sign them and make the release from what is in the folder
then:

    python3 scripts/openprinthq/release.py --help

A Beta or a Release needs two keys there: the one for updates, and the certificate's (`CODE_SIGNING.md`). Afterwards follow the steps
under "Check a download" on that page, with the files as GitHub serves them.

When the certificate is replaced, put the new one in `certificate/openprinthq.crt` with a version that is still signed with the old one: the
apps in use know only the old one. Its fingerprint is in `CODE_SIGNING.md` and in a unit test.

A Nightly is marked as a pre-release on GitHub. So is a Beta once there is a Release. Until then the newest Beta is "Latest", because the
hub's Devices page and openprinthq.com lead to that, and because 0.1.5 and older take only what isn't a pre-release. The app itself goes
by the number, not by the mark. About a
week of nightlies stays up; the app reads the newest releases on the list, and a Beta must not fall off it.

Then start the version before it and see that it offers the new one, and that the new one says it is current.

## 8. Filament and printer settings without a new version

What only changes `resources/profiles` needs no build. The apps that are out fetch it from the release `settings` on GitHub, from
the first version after 0.2.1 on. From main, with the version of each changed vendor's `.json` raised:

    python3 scripts/openprinthq/settings.py pack 0.2.2 NEWS.txt FOLDER --key KEY --certificate-key KEY

0.2.2 stands for the oldest version that gets them: the newest Beta, when people on Beta are meant to have them too. `NEWS.txt` is what
the app shows. It stops at a version that wasn't raised, a setting that the old version doesn't know, a program that would run
after a slice, and anything `orca_profile_tool.py` finds that wasn't there before. Then the gates that a build goes through, on the
build machine:

    ophq settings FOLDER

It slices the comparison projects with the version they are for and with the newest one, each with and without the new settings, and
practices in the running app: they come, they go in, a preset of one's own and the ticks in the filament list stay, and a damaged file
or a wrong signature is not taken. Other G-code is read by a person, as in step 5. Look at a new filament on each printer and nozzle it
is for, and slice with it. Then:

    python3 scripts/openprinthq/settings.py publish FOLDER

| | |
|---|---|
| Looks | with each look for a new version (`HubUpdates.cpp`, `HubSettings.cpp`) |
| Takes | the newest entry of the list that is for its version or an older one, and of that the vendors in use here that are newer than what it has |
| Checks | the signatures of the list, by the same rule as a version's; each file by the list's checksum; and that the presets can be read, together with the rest |
| Puts them in | OrcaSlicer's `PresetUpdater`, from `ota/profiles`. With "Update by itself": after 15 minutes without use or at the next start. Otherwise when somebody says yes to its notice |
| Cut off halfway | the vendor counts as missing, and the next start puts the app's own back |

The next build has the same settings in it, or newer ones, so nothing has to be taken down. Settings that turn out wrong are replaced the same way, with a
higher version. Pictures, the lists of colors and support settings in `BBL/filament`, and `resources/printers` are read from the app's own
folder and come only with a new version.
