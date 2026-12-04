"""Independent local HTTP server for the actual C++ transport/codec/player pipeline."""
import argparse
from functools import partial
import http.server
import subprocess
import threading


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--exe', required=True)
    p.add_argument('--root', required=True)
    a = p.parse_args()
    class Handler(http.server.SimpleHTTPRequestHandler):
        def log_message(self, *args):
            pass
    server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), partial(Handler, directory=a.root))
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        subprocess.run([a.exe, '--http', f'http://127.0.0.1:{server.server_port}/'], check=True, timeout=35)
    finally:
        server.shutdown()
        thread.join(timeout=5)
        server.server_close()


if __name__ == '__main__':
    main()
