# Building the OpenPrintHQ desktop app

The app is OrcaSlicer with OpenPrintHQ's changes on top. Every build starts from OrcaSlicer's current nightly.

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

## 3. Verify

    python3 scripts/openprinthq/nightly.py verify

It compares our changes from before the merge with those after it. Every line it lists needs a reason: a conflict that
was resolved, or a change the nightly made needless. Then build and run the tests:

    ./build_linux.sh -srlL -t
    ctest --test-dir build/tests

## 4. Try it

In the running Linux app, with stand-in printers and a stand-in hub, before a Mac or Windows build is made:

- connecting to a hub, the Hub tab, and that it opens on the printer picked in Prepare;
- Send to hub: the loaded spool for each filament, and the check of the nozzles;
- the nozzles and the loaded filament read from the hub, on a printer with a nozzle rack too;
- plate defaults, the makers' plates and their bed temperatures;
- the filament list: brands in order, Generic first, ticking and unticking, Prusament on every printer;
- the support interface question and what its Yes sets;
- a filament profile of ours at every nozzle size of its printer: it is on the list, and it slices;
- whatever step 1 turned up.

Slice the same projects with the installed version and with the new build, one for each printer in use and one each for
several colors and support, and compare the G-code. A difference needs a reason from step 1.

Only then the installers. The nightly's commit goes into the notes of the build.
