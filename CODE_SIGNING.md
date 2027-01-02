# Code signing policy

OpenPrintHQ for the desktop is signed with the project's own certificate, [certificate/openprinthq.crt](certificate/openprinthq.crt),
from version 0.2.0 on. The project made it itself: no authority stands behind it, so this page and the app are where it is known from.

| | |
| --- | --- |
| Name | OpenPrintHQ |
| SHA-256 fingerprint | `53:AF:2A:62:BE:A5:A3:EF:B2:EE:30:DA:31:7E:91:DE:4D:12:21:40:E1:D9:C3:D3:F6:59:7E:91:68:F7:71:67` |
| SHA-1 fingerprint (Windows calls it the thumbprint) | `3B9E19D1588F8B8E0E53D88FFB79C72AAA248515` |
| Good for | signing programs, and nothing else; it can't issue other certificates |
| Valid | January 2, 2027 to January 1, 2037 |

**Windows still warns.** It shows no warning only for a publisher whose certificate comes from an authority that Microsoft
accepts, and ours doesn't. When Windows says that it protected your PC, press **More info**, then **Run anyway**. The signature is
there to check that a file is ours and unchanged. You don't have to trust the certificate on your computer for that, and there is no
need to add it to Windows' list.

OpenPrintHQ for the desktop is a changed OrcaSlicer: its slicing, profiles and most of its code are
[OrcaSlicer](https://github.com/OrcaSlicer/OrcaSlicer)'s, and the OpenPrintHQ project adds the connection to a hub
(`README.md` lists the differences). It is not made or approved by OrcaSlicer's makers.

## Check a download

Beside each download on the [releases page](https://github.com/norjms/openprinthq-slicer/releases) of a Beta (0.2.0) or a
Release (1.0.0) is a file with the same name and `.p7s` at its end: the certificate's signature over the download.

**Mac and Linux.** Put the download, its `.p7s` file and `OpenPrintHQ-certificate.crt` in one folder. First see that the
certificate is this one, by its SHA-256 fingerprint:

    openssl x509 -in OpenPrintHQ-certificate.crt -noout -fingerprint -sha256

Then check the download, here the Linux one:

    f=OpenPrintHQ_Linux_V0.2.0_x64.AppImage
    openssl cms -verify -binary -inform DER -in $f.p7s -content $f -certfile OpenPrintHQ-certificate.crt -nointern -noverify -out /dev/null

It has to say `Verification successful`. `-noverify` means only that no authority is asked about the certificate.

**Windows.** The installer and the program carry the signature inside. In PowerShell:

    $s = Get-AuthenticodeSignature .\OpenPrintHQ_Windows_Installer_V0.2.0_x64.exe
    $s.SignerCertificate.Thumbprint
    $s.StatusMessage

The thumbprint has to be the one above. The message has to say that the root certificate is not trusted, which is true of ours. A
message that the hash doesn't match means that the file was changed: delete it.

**The app checks too.** It installs a new version only when the file has the signature of the project's update key, and for a Beta or
a Release the certificate's as well. It has the certificate built in, and **Help** > **About** shows its fingerprint.

## What is signed

- Every download of a Beta and a Release, for Mac, Windows and Linux, with its list of checksums.
- On Windows also the installer, its uninstaller and the project's own programs: `openprinthq.exe`, `OrcaSlicer.dll` and
  `updater\OrcaSlicerUpdater.exe`. They carry the time of signing. Parts by others keep the signature their makers gave them, or none.
- The Mac app is also signed with an Apple Developer ID and checked by Apple, so a Mac opens it without a warning.
- A Nightly (0.1.7) is made by machine and doesn't get this signature, only that of the update key for nightlies. That key counts
  for a nightly's number alone.

The Windows programs of 0.2.0 were built and tested on GitHub's own machines. Later versions are built and tested on the project's own
Windows build machine, or by the [Windows installer workflow](.github/workflows/openprinthq-windows.yml) on GitHub when that machine can't be
used; then GitHub's signed statement that they came from the version's commit is checked first. Either way they are signed and packed
on another computer of the project ([scripts/openprinthq/sign_windows.sh](scripts/openprinthq/sign_windows.sh)). The certificate's
private key is kept there, encrypted, and is neither on the build machine nor at GitHub.
The parts in the installer and their licenses are in [docs/openprinthq/PARTS.md](docs/openprinthq/PARTS.md).

## Team

| Role | Members |
| --- | --- |
| Committers and reviewers | [James Norman](https://github.com/norjms) |
| Approvers | [James Norman](https://github.com/norjms) |

Changes from anyone else are reviewed before they are merged. OrcaSlicer's own nightly is the exception: it is merged by
machine when it touches nothing of ours and every check passes, and goes out as a Nightly. A Beta or a Release is made from it
after a review.

## Privacy

See [PRIVACY.md](PRIVACY.md).

## Reporting a problem with a signed file

Report it privately as described in [SECURITY.md](SECURITY.md). If the certificate's key is ever lost or stolen, this page says so,
with the version from which another one counts.
