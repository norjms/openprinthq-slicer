#!/usr/bin/env python3
"""Sign the files of an OpenPrintHQ release and write what the app's updater reads.

    release.py KEY.pem NOTES.md FOLDER --mac-build 202612251200 --certificate-key openprinthq-code-signing.key

FOLDER holds the release's downloads (.dmg, .exe, .AppImage) and nothing else. Next to each this writes NAME.sig, the Ed25519
signature over the file's exact bytes, and for the folder:

    appcast.xml   what the Mac app hands to Sparkle, and appcast.xml.sig
    SHA256SUMS

A Beta and a Release are signed with the project's certificate too (CODE_SIGNING.md): NAME.p7s beside each of these files, and the
certificate itself. --certificate-key is its private key, encrypted, with the passphrase in the file beside it that ends in
.pass. A Nightly has neither, and the app asks it for neither. The Windows installer has to carry the certificate's signature
inside already: sign_windows.sh.

Attach everything to the GitHub release vVERSION; NOTES.md is its text. The apps read GitHub's own list of releases and
take the file for their computer and its .sig from there. The number says which branch a version is in: x.0.0 Release,
x.y.0 Beta, x.y.z Nightly. KEY is the private half of ORCA_SPARKLE_PUBLIC_KEY in version.inc or, for a Nightly after 0.1.6, of
OPHQ_NIGHTLY_PUBLIC_KEY; any other key is refused, as the apps would refuse the files. Mark a Nightly as a
pre-release on GitHub, and a Beta once there is a Release: up to 0.1.5 the app takes whatever isn't one. --mac-build is the CFBundleVersion of the Mac app: a later build needs a
higher one, or Sparkle does not offer it.
"""
import argparse, base64, hashlib, html, re, subprocess, sys, tempfile
from email.utils import formatdate
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VERSION_INC = (ROOT / "version.inc").read_text()
CERTIFICATE = ROOT / "certificate" / "openprinthq.crt"


def setting(name):
    return re.search(rf'^set\({name} "([^"]*)"', VERSION_INC, re.M)[1]


def openssl(*args, stdin=None):
    return subprocess.run(["openssl", *args], input=stdin, check=True, capture_output=True).stdout


def sign(key, path):
    with tempfile.NamedTemporaryFile() as out:
        openssl("pkeyutl", "-sign", "-rawin", "-inkey", str(key), "-in", str(path), "-out", out.name)
        return base64.b64encode(Path(out.name).read_bytes()).decode()


def certificate_sign(key, path):
    """NAME.p7s: the certificate's signature over the file, apart from it (CMS, DER)."""
    out = path.with_name(path.name + ".p7s")
    openssl("cms", "-sign", "-binary", "-outform", "DER", "-md", "sha256", "-signer", str(CERTIFICATE), "-inkey", str(key),
            "-passin", f"file:{key.with_suffix('.pass')}", "-in", str(path), "-out", str(out))
    openssl("cms", "-verify", "-binary", "-inform", "DER", "-in", str(out), "-content", str(path), "-certfile", str(CERTIFICATE),
            "-nointern", "-noverify", "-out", "/dev/null")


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
    ap.add_argument("--from", dest="base", help="for a practice: where the release's files are instead of on GitHub")
    ap.add_argument("--certificate-key", type=Path, help="the certificate's private key; a Beta and a Release need it")
    a = ap.parse_args()
    version, repo = setting("OPHQ_VERSION"), setting("OPHQ_REPOSITORY")
    public = base64.b64encode(openssl("pkey", "-in", str(a.key), "-pubout", "-outform", "DER")[-32:]).decode()
    # version.inc puts the same choice in the Mac app: Sparkle wants the key inside it to be the one that signed it.
    nightly = not version.endswith(".0") and tuple(map(int, version.split("."))) > (0, 1, 6)
    if public != setting("OPHQ_NIGHTLY_PUBLIC_KEY" if nightly else "ORCA_SPARKLE_PUBLIC_KEY"):
        sys.exit(f"{version} can't be signed with this key: version.inc names another")
    if nightly or version == "0.1.6":
        a.certificate_key = None
    elif not a.certificate_key:
        sys.exit(f"{version} is signed with the certificate too: --certificate-key")
    files = sorted(p for p in a.folder.iterdir() if p.suffix in (".dmg", ".exe", ".AppImage"))
    wrong = [p.name for p in files if f"_V{version}" not in p.name]
    if not files or wrong:
        sys.exit(f"every download needs _V{version} in its name: {wrong or 'none here'}")
    if not re.fullmatch(r"\d{12}", a.mac_build):
        sys.exit("--mac-build is the CFBundleVersion, year to minute")
    base = a.base or f"https://github.com/{repo}/releases/download/v{version}"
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
      <enclosure url="{base}/{p.name}" length="{p.stat().st_size}"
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
    (a.folder / "appcast.xml.sig").write_text(sign(a.key, a.folder / "appcast.xml") + "\n")
    sums = "".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in files)
    (a.folder / "SHA256SUMS").write_text(sums)
    if a.certificate_key:
        for p in [*files, a.folder / "appcast.xml", a.folder / "SHA256SUMS"]:
            certificate_sign(a.certificate_key, p)
        (a.folder / "OpenPrintHQ-certificate.crt").write_bytes(CERTIFICATE.read_bytes())
    print(sums, end="")


if __name__ == "__main__":
    main()
