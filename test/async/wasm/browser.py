"""Run the sample with a fresh headless Firefox profile, observing real rAF callbacks."""
import http.server
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import threading

here = Path(__file__).resolve().parent
root = here.parents[2]
result = []


class Handler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=workspace, **kwargs)

    def do_GET(self):
        if self.path.startswith("/result/"):
            result.append(self.path[8:])
            self.send_response(204)
            self.end_headers()
        else:
            super().do_GET()


with tempfile.TemporaryDirectory(dir=root / "out") as workspace:
    shutil.copy(here / "browser.html", workspace)
    for name, source in (("attack", "ok/attack_pair"), ("event", "runtime/event")):
        subprocess.run([root / "out/dumletc", "--backend=wasm", "-o", Path(workspace) / (name + ".wasm"),
                        here.parent / (source + ".dum")], cwd=root, check=True)
    with http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        url = f"http://127.0.0.1:{server.server_port}/browser.html?test"
        with tempfile.TemporaryDirectory(dir=root / "out") as profile:
            browser = subprocess.Popen([os.environ.get("FIREFOX", "firefox"), "--headless", "--no-remote",
                                        "--profile", profile, url])
            try:
                for _ in range(250):
                    if result or browser.poll() is not None:
                        break
                    threading.Event().wait(0.1)
                assert result == ["220-123"], result
                print("browser passed", result)
            finally:
                if browser.poll() is None:
                    try:
                        browser.terminate()
                    except PermissionError:
                        # Snap Firefox accepts signals from its own profile.
                        args = Path(f"/proc/{browser.pid}/cmdline").read_bytes().split(b"\0")
                        assert args[0].startswith(b"/snap/firefox/") and profile.encode() in args and url.encode() in args
                        subprocess.run(["snap", "run", "--shell", "firefox", "-c",
                                        f"kill -TERM {browser.pid}"], check=True, timeout=10)
                    browser.wait(timeout=10)
                server.shutdown()
