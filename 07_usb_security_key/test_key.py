"""Serve only the disposable WebAuthn test page on loopback. No packages required."""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Timer
import webbrowser

PAGE = (Path(__file__).parent / "demo" / "index.html").read_bytes()
PORT = 8765
HOST = f"localhost:{PORT}"


class TestPage(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.headers.get("Host", "") != HOST or self.path != "/":
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("X-Frame-Options", "DENY")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(PAGE)))
        self.end_headers()
        self.wfile.write(PAGE)

    def log_message(self, *args):
        pass


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--no-browser", action="store_true")
    parser.add_argument("--minutes", type=int, default=0, help="Stop automatically after this many minutes")
    args = parser.parse_args()
    with ThreadingHTTPServer(("127.0.0.1", PORT), TestPage) as server:
        url = f"http://{HOST}/"
        print(f"Open {url} in Edge or Chrome. Press Ctrl+C here to stop the test.", flush=True)
        if not args.no_browser:
            webbrowser.open(url)
        if args.minutes > 0:
            shutdown = Timer(60 * args.minutes, server.shutdown)
            shutdown.daemon = True
            shutdown.start()
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
