#!/usr/bin/env python3
"""Serves the installation page on localhost, with the images a targetgen
workspace built.

Web Serial needs a secure context, and http://localhost is one, so the page
runs from here in desktop Chrome or Edge with nothing installed. Given
--workspace, the page also gets the workspace's manifest.json and images/:
targetgen writes both (`targetgen build`, or `targetgen manifest` alone). The
page fetches an image from images/ and refuses it if its hash differs from
the manifest's. Everything is static; this server only puts the two
directories under one origin.

    python web-flasher/serve.py --workspace C:/cbgen
"""

import argparse
import functools
import http.server
import json
import os

HERE = os.path.dirname(os.path.abspath(__file__))


class Handler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *args, workspace=None, **kw):
        self.workspace = workspace
        super().__init__(*args, directory=HERE, **kw)

    def translate_path(self, path):
        # The stdlib resolves the path under HERE (decoded, with no way out);
        # manifest.json and images/ are then re-rooted in the workspace.
        local = super().translate_path(path)
        rel = os.path.relpath(local, HERE)
        if self.workspace and (rel == 'manifest.json' or rel.startswith('images' + os.sep)):
            return os.path.join(self.workspace, rel)
        return local

    def end_headers(self):
        # Neither the page's modules nor a rebuilt image may be cached on the bench.
        self.send_header('Cache-Control', 'no-store')
        super().end_headers()


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--workspace', help='a targetgen workspace that has run build')
    p.add_argument('--port', type=int, default=8414)
    a = p.parse_args()
    workspace = os.path.abspath(a.workspace) if a.workspace else None
    if workspace:
        path = os.path.join(workspace, 'manifest.json')
        if os.path.exists(path):
            with open(path, encoding='utf-8') as fh:
                m = json.load(fh)
            print('%d built image(s) from ExpressLRS %s:' % (len(m['images']), m['release']))
            for im in m['images']:
                print('  %-36s %s' % (im['name'], im['sha256'][:16]))
        else:
            print('no manifest.json in %s: run `python targetgen/targetgen.py --workspace %s manifest`'
                  % (workspace, workspace))
    handler = functools.partial(Handler, workspace=workspace)
    server = http.server.ThreadingHTTPServer(('127.0.0.1', a.port), handler)
    print('open http://localhost:%d/ in Chrome or Edge' % a.port)
    server.serve_forever()


if __name__ == '__main__':
    main()
