#!/usr/bin/env python3
"""Sign the files of an OpenPrintHQ release and write what the app's updater reads.

    release.py KEY.pem NOTES.md FOLDER --mac-build 202612251200

FOLDER holds the release's downloads (.dmg, .exe, .AppImage) and nothing else. Next to each this writes NAME.sig, the Ed25519
signature over the file's exact bytes, and for the folder:

    appcast.xml   what the Mac app (Sparkle) reads, from https://github.com/REPO/releases/latest/download/appcast.xml
    SHA256SUMS

Attach everything to the GitHub release vVERSION; NOTES.md is its text. The Windows and Linux apps read GitHub's own list
of releases. Windows takes the installer and its .sig from there; Linux opens the download, as an AppImage is one file. The key's public half is ORCA_SPARKLE_PUBLIC_KEY in version.inc,
and a key that does not match it is refused. --mac-build is the CFBundleVersion of the Mac app: a later build needs a
higher one, or Sparkle does not offer it.
"""
import argparse, base64, hashlib, html, re, subprocess, sys, tempfile
from email.utils import formatdate
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VERSION_INC = (ROOT / "version.inc").read_text()


def setting(name):
    return re.search(rf'^set\({name} "([^"]*)"', VERSION_INC, re.M)[1]


def openssl(*args, stdin=None):
    return subprocess.run(["openssl", *args], input=stdin, check=True, capture_output=True).stdout


def sign(key, path):
    with tempfile.NamedTemporaryFile() as out:
        openssl("pkeyutl", "-sign", "-rawin", "-inkey", str(key), "-in", str(path), "-out", out.name)
        return base64.b64encode(Path(out.name).read_bytes()).decode()


def notes_html(text):
    """The few forms the release notes use: headings, lists, **bold**, `code`, [links](https://...) and paragraphs."""
    out, items = [], []

    def line_html(t):
        t = re.sub(r"\*\*(.+?)\*\*", r"<b>\1</b>", html.escape(t))
        t = re.sub(r"`(.+?)`", r"<code>\1</code>", t)
        return re.sub(r"\[([^\]]+)\]\((https://[^)\s]+)\)", r'<a href="\2">\1</a>', t)

    for line in text.strip().splitlines() + [""]:
        if line.startswith("- "):
            items.append(f"<li>{line_html(line[2:])}</li>")
            continue
        if items:
            out.append("<ul>" + "".join(items) + "</ul>")
            items = []
        if line.startswith("#"):
            out.append(f"<h3>{line_html(line.lstrip('# '))}</h3>")
        elif line.strip():
            out.append(f"<p>{line_html(line)}</p>")
    return "\n".join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("key", type=Path)
    ap.add_argument("notes", type=Path)
    ap.add_argument("folder", type=Path)
    ap.add_argument("--mac-build", required=True)
    a = ap.parse_args()
    version, repo = setting("OPHQ_VERSION"), setting("OPHQ_REPOSITORY")
    public = base64.b64encode(openssl("pkey", "-in", str(a.key), "-pubout", "-outform", "DER")[-32:]).decode()
    if public != setting("ORCA_SPARKLE_PUBLIC_KEY"):
        sys.exit("this key is not the one in version.inc")
    files = sorted(p for p in a.folder.iterdir() if p.suffix in (".dmg", ".exe", ".AppImage"))
    wrong = [p.name for p in files if f"_V{version}" not in p.name]
    if not files or wrong:
        sys.exit(f"every download needs _V{version} in its name: {wrong or 'none here'}")
    if not re.fullmatch(r"\d{12}", a.mac_build):
        sys.exit("--mac-build is the CFBundleVersion, year to minute")
    items = ""
    for p in files:
        signature = sign(a.key, p)
        (a.folder / f"{p.name}.sig").write_text(signature + "\n")
        if p.suffix == ".dmg":
            items += f"""    <item>
      <title>{version}</title>
      <pubDate>{formatdate(usegmt=True)}</pubDate>
      <link>https://github.com/{repo}/releases/tag/v{version}</link>
      <sparkle:version>{a.mac_build}</sparkle:version>
      <sparkle:shortVersionString>{version}</sparkle:shortVersionString>
      <sparkle:minimumSystemVersion>12.0</sparkle:minimumSystemVersion>
      <description><![CDATA[{notes_html(a.notes.read_text())}]]></description>
      <enclosure url="https://github.com/{repo}/releases/download/v{version}/{p.name}" length="{p.stat().st_size}"
                 type="application/octet-stream" sparkle:edSignature="{signature}"/>
    </item>
"""
    (a.folder / "appcast.xml").write_text(f"""<?xml version="1.0" encoding="utf-8"?>
<rss version="2.0" xmlns:sparkle="http://www.andymatuschak.org/xml-namespaces/sparkle">
  <channel>
    <title>{setting("OPHQ_APP_NAME")}</title>
{items}  </channel>
</rss>
""")
    sums = "".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in files)
    (a.folder / "SHA256SUMS").write_text(sums)
    print(sums, end="")


if __name__ == "__main__":
    main()
