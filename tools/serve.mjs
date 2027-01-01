// Local server for the browser version: node tools/serve.mjs [--port N] [--dir BUILD]
// Threads in the browser need two headers that a file:// page cannot have. Reachable from this computer only.
import {createReadStream, existsSync, statSync} from 'node:fs';
import {createServer} from 'node:http';
import {dirname, extname, join} from 'node:path';
import {fileURLToPath} from 'node:url';

const args = process.argv.slice(2);
const option = (name, other) => args.includes(name) ? args[args.indexOf(name) + 1] : other;
const dir = option('--dir', join(dirname(fileURLToPath(import.meta.url)), '..', 'build', 'web-release', 'web'));
const port = Number(option('--port', 8418)); // 8417 is the lotro-viewer
if (!existsSync(join(dir, 'index.html'))) {
    console.error(`${dir} is empty - build it first: tools\\build-web.cmd`);
    process.exit(1);
}
const kTypes = {'.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.wasm': 'application/wasm', '.map': 'application/json', '.ogg': 'audio/ogg'};

createServer((request, response) => {
    const answer = status => response.writeHead(status).end();
    response.setHeader('Cross-Origin-Opener-Policy', 'same-origin');
    response.setHeader('Cross-Origin-Embedder-Policy', 'require-corp');
    response.setHeader('Cross-Origin-Resource-Policy', 'same-origin');
    response.setHeader('Cache-Control', 'no-store');
    if (request.method !== 'GET') return answer(405);
    const path = new URL(request.url, 'http://localhost').pathname;
    const name = path === '/' ? 'index.html' : path.slice(1);
    if (!/^([\w-][\w.-]*\/)*[\w-][\w.-]*$/.test(name)) return answer(404); // no way out of the folder
    try {
        const file = join(dir, name), info = statSync(file);
        if (!info.isFile()) return answer(404);
        response.writeHead(200, {'Content-Type': kTypes[extname(file)] ?? 'application/octet-stream', 'Content-Length': info.size});
        createReadStream(file).on('error', () => response.destroy()).pipe(response);
    } catch {
        answer(404);
    }
}).listen(port, '127.0.0.1', () => console.log(`http://localhost:${port}/`));
