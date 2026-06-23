#!/usr/bin/env python3
# Dev server that forbids caching of code (HTML/JS/WASM) so a reload always picks
# up the latest build, while still allowing the 152 MB gamedata.data to be cached
# (it never changes, and re-downloading it every load would be painful).
import http.server
import socketserver
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # the web/ dir


class Handler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=ROOT, **kwargs)

    def end_headers(self):
        path = self.path.split('?', 1)[0]
        if path.endswith('.data'):
            # Big immutable asset — let the browser cache it.
            self.send_header('Cache-Control', 'public, max-age=604800')
        else:
            # Code + HTML — always revalidate so reloads get the newest build.
            self.send_header('Cache-Control', 'no-store, no-cache, must-revalidate, max-age=0')
            self.send_header('Pragma', 'no-cache')
            self.send_header('Expires', '0')
        super().end_headers()

    def log_message(self, fmt, *args):
        pass  # quiet


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True


if __name__ == '__main__':
    with Server(('127.0.0.1', 8741), Handler) as httpd:
        print('no-cache dev server on http://127.0.0.1:8741/  (root: %s)' % ROOT)
        httpd.serve_forever()
