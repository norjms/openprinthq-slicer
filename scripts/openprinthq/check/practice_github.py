#!/usr/bin/env python3
"""A stand-in for GitHub, to practice updates: practice_github.py FOLDER PORT [CERT KEY]

FOLDER holds a folder for each release, named after its version, with the files of that release (what release.py leaves)
and, where wanted, NOTES.md. Folders are read again at each request, so a release can come out while the app runs. The
address that starts with /repos/ answers GitHub's list of releases, the others the files. The folder "settings" is the release of
that name, with what settings.py leaves. Without CERT the list names this
server's own address for the files; with it, GitHub's, for an app that is told that github.com is here.
"""
import hashlib, json, ssl, sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

REPO = "/norjms/openprinthq-slicer/releases"
sums = {}


def digest(p):
    key = (str(p), p.stat().st_mtime, p.stat().st_size)
    if key not in sums:
        h = hashlib.sha256()
        with p.open("rb") as f:
            while part := f.read(1 << 20):
                h.update(part)
        sums[key] = h.hexdigest()
    return "sha256:" + sums[key]


def releases(root):
    out = []
    for d in sorted((d for d in root.iterdir() if d.is_dir() and d.name != "settings"), key=lambda d: [int(n) for n in d.name.split(".")], reverse=True):
        files = [{"name": p.name, "size": p.stat().st_size, "digest": digest(p), "browser_download_url": f"{BASE}{REPO}/download/v{d.name}/{p.name}"}
                 for p in sorted(d.iterdir()) if p.name != "NOTES.md"]
        notes = d / "NOTES.md"
        out.append({"tag_name": f"v{d.name}", "name": d.name, "html_url": f"https://github.com{REPO}/tag/v{d.name}", "draft": False, "prerelease": True,
                    "published_at": "2026-12-31T00:00:00Z", "body": notes.read_text() if notes.is_file() else "- A practice release.", "assets": files})
    if (root / "settings").is_dir():  # on GitHub's list like any other
        out.insert(0, {"tag_name": "settings", "name": "Filament and printer settings", "html_url": f"https://github.com{REPO}/tag/settings", "draft": False,
                       "prerelease": True, "published_at": "2026-12-31T00:00:00Z", "body": "", "assets": []})
    return json.dumps(out).encode()


class Answer(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        path = self.path.split("?")[0]
        parts = path.removeprefix(REPO + "/download/v").split("/")
        body, kind, code = b"not found", "text/plain", 404
        if path == "/repos" + REPO:
            body, kind, code = releases(ROOT), "application/json", 200
        elif path.startswith(REPO + "/download/settings/") and (ROOT / "settings" / Path(path).name).is_file():
            body, kind, code = (ROOT / "settings" / Path(path).name).read_bytes(), "application/octet-stream", 200
        elif path.startswith(REPO + "/download/v") and len(parts) == 2 and ".." not in parts and (ROOT / parts[0] / parts[1]).is_file():
            body, kind, code = (ROOT / parts[0] / parts[1]).read_bytes(), "application/octet-stream", 200
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *a):
        print(self.headers.get("Host"), self.path, self.headers.get("User-Agent"), flush=True)


ROOT = Path(sys.argv[1])
BASE = "https://github.com" if len(sys.argv) > 4 else f"http://127.0.0.1:{sys.argv[2]}"
server = ThreadingHTTPServer(("0.0.0.0", int(sys.argv[2])), Answer)
if len(sys.argv) > 4:
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.load_cert_chain(sys.argv[3], sys.argv[4])
    server.socket = tls.wrap_socket(server.socket, server_side=True)
server.serve_forever()
