#!/usr/bin/env python3
"""server.py - a local web server for testing Aurora68 Browser's engine (nsbhost, or the Mac app in QEMU)
without the internet: HTTP and, with --cert/--key, HTTPS. Every case the fetcher handles has a page:

    /                 index: links to everything, a style sheet, a GIF, a BMP, a PNG and a JPEG
    /style.css        the style sheet          /img.gif .bmp .png .jpg  pictures (from --images DIR)
    /redirect         302 to /landed           /redirect-loop     302 to itself
    /gzip             a gzip-compressed page   /chunked           a chunked page
    /cookie/set       sets a cookie            /cookie/show       shows the cookie it got
    /auth             401 until Basic test:test is sent
    /form             a form (GET and POST)    /post              shows what was posted
    /long             a long page (scrolling)  /notfound          404
    /slow             answers after 3 s        /utf8              non-ASCII text

GPL-2.0-only.

    server.py [--port 8080] [--tls-port 8443 --cert C --key K] [--images DIR]
"""
import argparse
import base64
import gzip
import html
import os
import ssl
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ap = argparse.ArgumentParser()
ap.add_argument('--host', default='127.0.0.1')
ap.add_argument('--port', type=int, default=8080)
ap.add_argument('--tls-port', type=int, default=0)
ap.add_argument('--cert')
ap.add_argument('--key')
ap.add_argument('--images')
a = ap.parse_args()

STYLE = b"""body { font-family: sans-serif; margin: 1em 2em; background: #fbfbf7; color: #222 }
h1 { color: #1d3c6e; border-bottom: 2px solid #1d3c6e } .box { border: 1px solid #888; padding: 0.5em;
background: #e8eef8; margin: 1em 0 } table { border-collapse: collapse } td, th { border: 1px solid #666;
padding: 2px 8px } th { background: #ddd } .flex { display: flex; gap: 8px } .flex div { flex: 1;
background: #cde; padding: 4px; text-align: center }
"""


def page(title, body):
    return ('<!DOCTYPE html><html><head><meta charset="utf-8"><title>%s</title>'
            '<link rel="stylesheet" href="/style.css"></head><body><h1>%s</h1>%s</body></html>'
            % (html.escape(title), html.escape(title), body)).encode('utf-8')


INDEX = page('Aurora68 Browser test', """
<p>A local test site. <b>Bold</b>, <i>italic</i>, <code>code</code>, <a href="/landed">a link</a>.</p>
<div class="box">A box with a border and a background.</div>
<p><img src="/img.gif" width="64" height="32" alt="gif"> <img src="/img.bmp" alt="bmp">
<img src="/img.png" alt="png"> <img src="/img.jpg" alt="jpeg"></p>
<table><tr><th>Case</th><th>Link</th></tr>
<tr><td>Redirect</td><td><a href="/redirect">/redirect</a></td></tr>
<tr><td>Gzip</td><td><a href="/gzip">/gzip</a></td></tr>
<tr><td>Chunked</td><td><a href="/chunked">/chunked</a></td></tr>
<tr><td>Cookie</td><td><a href="/cookie/set">/cookie/set</a> <a href="/cookie/show">/cookie/show</a></td></tr>
<tr><td>Auth</td><td><a href="/auth">/auth</a></td></tr>
<tr><td>Form</td><td><a href="/form">/form</a></td></tr>
<tr><td>Long</td><td><a href="/long">/long</a></td></tr>
<tr><td>Missing</td><td><a href="/notfound">/notfound</a></td></tr>
</table>
<div class="flex"><div>one</div><div>two</div><div>three</div></div>
<form action="/post" method="post"><input name="q" value="typed"> <input type="submit" value="Send"></form>
""")


IMAGES = {'/img.gif': 'image/gif', '/img.bmp': 'image/bmp', '/img.png': 'image/png', '/img.jpg': 'image/jpeg'}


class H(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, fmt, *args):
        print('%s %s' % (self.command, self.path), flush=True)

    def send(self, code, body, ctype='text/html; charset=utf-8', extra=(), chunked=False):
        self.send_response(code)
        self.send_header('Content-Type', ctype)
        for k, v in extra:
            self.send_header(k, v)
        if chunked:
            self.send_header('Transfer-Encoding', 'chunked')
            self.end_headers()
            for i in range(0, len(body), 37):
                part = body[i:i + 37]
                self.wfile.write(b'%x\r\n%s\r\n' % (len(part), part))
            self.wfile.write(b'0\r\n\r\n')
        else:
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            if self.command != 'HEAD':
                self.wfile.write(body)

    def do_HEAD(self):
        self.do_GET()

    def do_GET(self):
        u = urllib.parse.urlsplit(self.path)
        p = u.path
        if p == '/':
            return self.send(200, INDEX)
        if p == '/style.css':
            return self.send(200, STYLE, 'text/css')
        if p in IMAGES and a.images:
            fn = os.path.join(a.images, p[1:])
            if os.path.exists(fn):
                return self.send(200, open(fn, 'rb').read(), IMAGES[p])
        if p == '/redirect':
            return self.send(302, b'', extra=[('Location', '/landed')])
        if p == '/redirect-loop':
            return self.send(302, b'', extra=[('Location', '/redirect-loop')])
        if p == '/landed':
            return self.send(200, page('Landed', '<p>The redirect worked. <a href="/">Back</a></p>'))
        if p == '/gzip':
            body = gzip.compress(page('Gzip', '<p>This page came compressed with gzip.</p>' * 20))
            return self.send(200, body, extra=[('Content-Encoding', 'gzip')])
        if p == '/chunked':
            return self.send(200, page('Chunked', '<p>This page came in chunks.</p>' * 20), chunked=True)
        if p == '/cookie/set':
            return self.send(200, page('Cookie set', '<p>Cookie set. <a href="/cookie/show">Show</a></p>'),
                             extra=[('Set-Cookie', 'flavour=oatmeal; Path=/')])
        if p == '/cookie/show':
            c = self.headers.get('Cookie', '(none)')
            return self.send(200, page('Cookie', '<p id="c">Cookie: %s</p>' % html.escape(c)))
        if p == '/auth':
            if self.headers.get('Authorization') == 'Basic ' + base64.b64encode(b'test:test').decode():
                return self.send(200, page('Authorised', '<p>Logged in.</p>'))
            return self.send(401, page('Login needed', '<p>401</p>'),
                             extra=[('WWW-Authenticate', 'Basic realm="Test"')])
        if p == '/form':
            q = urllib.parse.parse_qs(u.query).get('q', [''])[0]
            return self.send(200, page('Form', '<p>Got: %s</p><form action="/form"><input name="q"> '
                                       '<input type="submit" value="Go"></form>' % html.escape(q)))
        if p == '/long':
            return self.send(200, page('Long', ''.join('<p>Line %d of a long page.</p>' % i for i in range(300))))
        if p == '/slow':
            time.sleep(3)
            return self.send(200, page('Slow', '<p>That took 3 s.</p>'))
        if p == '/utf8':
            return self.send(200, page('Ünïcödé', '<p>Ça va? Grüße, 日本語, — “quotes” …</p>'))
        return self.send(404, page('Not found', '<p>Nothing here.</p>'))

    def do_POST(self):
        n = int(self.headers.get('Content-Length', '0'))
        data = self.rfile.read(n).decode('utf-8', 'replace')
        return self.send(200, page('Posted', '<p id="p">Posted: %s</p>' % html.escape(data)))


def serve(port, ctx=None):
    s = ThreadingHTTPServer((a.host, port), H)
    if ctx:
        s.socket = ctx.wrap_socket(s.socket, server_side=True)
    s.serve_forever()


if a.tls_port:
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(a.cert, a.key)
    threading.Thread(target=serve, args=(a.tls_port, ctx), daemon=True).start()
print('serving on %s:%d%s' % (a.host, a.port, ' and TLS %d' % a.tls_port if a.tls_port else ''), flush=True)
serve(a.port)
