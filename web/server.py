#!/usr/bin/env python3
"""
Lightweight local server for the TaintLang Interactive Playground.
Serves web/viewer.html and runs taintc on code submitted from the browser.

Usage:
    python web/server.py [port]
"""

import http.server
import json
import os
import subprocess
import sys
import tempfile

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WEB_DIR = os.path.join(ROOT_DIR, "web")
TAINTC = os.path.join(ROOT_DIR, "taintc.exe" if os.name == "nt" else "taintc")


class TaintLangHandler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=WEB_DIR, **kwargs)

    def do_GET(self):
        if self.path == "/" or self.path == "":
            self.path = "/viewer.html"
        elif self.path == "/api/health":
            self._send_json(200, {"ok": True, "compiler": os.path.exists(TAINTC)})
            return
        super().do_GET()

    def do_POST(self):
        if self.path != "/api/analyze":
            self._send_json(404, {"error": "Not found"})
            return

        if not os.path.exists(TAINTC):
            self._send_json(500, {
                "error": f"Compiler not found at {TAINTC}. Run 'mingw32-make' first."
            })
            return

        length = int(self.headers.get("Content-Length", 0))
        raw = self.rfile.read(length)
        try:
            payload = json.loads(raw.decode("utf-8"))
            code = payload.get("code", "")
            filename = payload.get("filename", "playground.tl")
        except Exception as exc:
            self._send_json(400, {"error": f"Invalid request: {exc}"})
            return

        tmp_path = None
        try:
            with tempfile.NamedTemporaryFile(
                mode="w", suffix=".tl", delete=False, encoding="utf-8"
            ) as tmp:
                tmp.write(code)
                tmp_path = tmp.name

            proc = subprocess.run(
                [TAINTC, "--dump-json", tmp_path],
                capture_output=True,
                text=True,
                timeout=10,
                cwd=ROOT_DIR,
            )

            stdout = proc.stdout.strip()
            stderr = proc.stderr.strip()

            if stdout.startswith("{"):
                data = json.loads(stdout)
                data["file"] = filename
                self._send_json(200, {
                    "ok": True,
                    "data": data,
                    "stderr": stderr,
                    "exit_code": proc.returncode,
                })
            else:
                self._send_json(200, {
                    "ok": False,
                    "error": stderr or "Compilation failed before CFG generation.",
                    "exit_code": proc.returncode,
                })
        except subprocess.TimeoutExpired:
            self._send_json(504, {"ok": False, "error": "Compiler timed out."})
        except Exception as exc:
            self._send_json(500, {"ok": False, "error": str(exc)})
        finally:
            if tmp_path and os.path.exists(tmp_path):
                try:
                    os.remove(tmp_path)
                except OSError:
                    pass

    def _send_json(self, status, obj):
        body = json.dumps(obj).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
    server = http.server.ThreadingHTTPServer(("127.0.0.1", port), TaintLangHandler)
    print(f"TaintLang Playground running at http://127.0.0.1:{port}/")
    print("Press Ctrl+C to stop.")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nShutting down.")
        server.server_close()


if __name__ == "__main__":
    main()
