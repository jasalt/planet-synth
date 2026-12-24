import http.server, os, struct, subprocess, tempfile, threading, zlib


def chunk(name, data):
    return struct.pack('>I', len(data)) + name + data + struct.pack('>I', zlib.crc32(name + data))


def tile(height):
    row = b'\0' + (struct.pack('>H', 32768 + height) + b'\0') * 256
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 256, 256, 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(row * 256)) + chunk(b'IEND', b''))


class Server(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        paths.append(self.path)
        self.send_response(200)
        self.end_headers()
        self.wfile.write(payload)


with tempfile.TemporaryDirectory() as cache, http.server.HTTPServer(('127.0.0.1', 0), Server) as server:
    os.environ['XDG_CACHE_HOME'] = cache
    base = 'http://127.0.0.1:%d/' % server.server_port
    threading.Thread(target=server.serve_forever, daemon=True).start()
    paths = []
    for mode, payload in [('bad', b'not a png'), ('zero', tile(0)), ('ok', tile(-123))]:
        os.environ['PLANET_TILES_URL'] = base + mode
        subprocess.run(['target/earth-test', mode], check=True)
    assert len(paths) == 27 and any('/10/0/' in p for p in paths)
    server.shutdown()
    server.server_close()
    subprocess.run(['target/earth-test', 'cache'], check=True)
    os.environ['PLANET_TILES_URL'] = base + 'dead'
    subprocess.run(['target/earth-test', 'dead'], check=True)
