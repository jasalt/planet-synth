// Serves target/web on this machine with the headers of web/_headers, like
// Cloudflare Pages does.  node web/serve.mjs [port]
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { extname } from 'node:path';
import { fileURLToPath } from 'node:url';

const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.txt': 'text/plain; charset=utf-8' };

export async function serve(port = 0) {
  const root = new URL('../target/web/', import.meta.url);
  const headers = Object.fromEntries((await readFile(new URL('_headers', root), 'utf8')).split('\n')
    .filter(l => l.startsWith('  ')).map(l => l.trim().split(/:\s*/)));
  const server = createServer(async (request, reply) => {
    const name = new URL(request.url, 'http://localhost').pathname.slice(1) || 'index.html';
    try {
      if (!/^[\w-]+\.\w+$/.test(name)) throw Error('no such file');
      const data = await readFile(new URL(name, root));
      reply.writeHead(200, { ...headers, 'Content-Type': types[extname(name)] ?? 'application/octet-stream', 'Content-Length': data.length });
      reply.end(data);
    } catch {
      reply.writeHead(404, headers).end();
    }
  });
  await new Promise((ok, bad) => server.once('error', bad).listen(port, '127.0.0.1', ok));
  return server;
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const server = await serve(+(process.argv[2] ?? 8000));
  console.log(`http://localhost:${server.address().port}`);
}
