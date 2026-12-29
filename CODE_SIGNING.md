# Code signing policy

Free code signing provided by [SignPath.io](https://about.signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).

OpenPrintHQ for the desktop is a changed OrcaSlicer: its slicing, profiles and most of its code are
[OrcaSlicer](https://github.com/OrcaSlicer/OrcaSlicer)'s, and the OpenPrintHQ project adds the connection to a hub
(`README.md` lists the differences). It is not made or approved by OrcaSlicer's makers.

No Windows installer is signed yet. The project is preparing its application to
[SignPath Foundation](https://signpath.org/), which gives open source projects free code signing for Windows through
[SignPath.io](https://about.signpath.io/). This page says how signing works once that is in place. Until then every Windows
installer that GitHub built has a signed statement of the commit and the run it came from:

    gh attestation verify OpenPrintHQ_Windows_Installer_V<version>_x64.exe --repo norjms/openprinthq-slicer

## What will be signed

- The Windows installer (`OpenPrintHQ_Windows_Installer_V<version>_x64.exe`) and the project's own programs inside it. Parts
  by others keep the signature their makers gave them, or none.
- Only files built from this repository, by the [Windows installer workflow](.github/workflows/openprinthq-windows.yml) on
  GitHub's own machines, from a version tag.
- Every release is approved by hand before it is signed.

The parts in the installer and their licenses are in [docs/openprinthq/PARTS.md](docs/openprinthq/PARTS.md). The Mac and Linux
downloads are not covered. The app's own update check accepts only files signed with the project's own update key, on every
system.

## Team

| Role | Members |
| --- | --- |
| Committers and reviewers | [James Norman](https://github.com/norjms) |
| Approvers | [James Norman](https://github.com/norjms) |

Changes from anyone else, OrcaSlicer's included, are reviewed before they are merged. Approvers approve each signing request.

## Privacy

See [PRIVACY.md](PRIVACY.md).

## Reporting a problem with a signed file

Report it privately as described in [SECURITY.md](SECURITY.md).
