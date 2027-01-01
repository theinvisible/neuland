// SPIR-V (Vulkan) -> WGSL (WebGPU), for the browser version (devlog 110).
//   node tools/make-wgsl.mjs IN.spv OUT.wgsl    one shader, called by cmake/Shaders.cmake
//   node tools/make-wgsl.mjs                    everything in shaders/compiled
// Needs tint from a release of Dawn: https://github.com/google/dawn/releases (bin/tint), its folder in NEULAND_TINT_DIR.
//
// For Vulkan SDL_GPU wants texture and sampler n at the same binding n and the storage buffers behind them. For WebGPU
// the texture goes to 2n, its sampler to 2n + 1 and the buffers follow. Everything else stays.
// The first line names the SPIR-V it was made from; cmake/Web.cmake refuses a file that is older than its shader.
import {execFile} from 'node:child_process';
import {createHash} from 'node:crypto';
import {existsSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {basename, dirname, join} from 'node:path';
import {fileURLToPath} from 'node:url';
import {promisify} from 'node:util';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const tint = [process.env.NEULAND_TINT_DIR, join(root, 'tools', 'dawn'), 'H:\\DEV\\tools\\dawn'].filter(Boolean)
    .flatMap(d => [join(d, 'tint.exe'), join(d, 'tint'), join(d, 'bin', 'tint')]).find(existsSync);
if (!tint) {
    console.error('tint not found - set NEULAND_TINT_DIR');
    process.exit(1);
}

const kOpTypeImage = 25, kOpTypeSampler = 26, kOpTypePointer = 32, kOpVariable = 59, kOpDecorate = 71;
const kBinding = 33, kDescriptorSet = 34;

function moveBindings(bytes) {
    const words = new Uint32Array(new Uint8Array(bytes).buffer);
    const kinds = new Map(), pointers = new Map(), variables = new Map(), sets = new Map(), bindings = new Map();
    for (let at = 5; at < words.length; at += words[at] >>> 16) {
        const op = words[at] & 0xffff;
        if (op === kOpTypeImage) kinds.set(words[at + 1], 'texture');
        if (op === kOpTypeSampler) kinds.set(words[at + 1], 'sampler');
        if (op === kOpTypePointer) pointers.set(words[at + 1], words[at + 3]);
        if (op === kOpVariable) variables.set(words[at + 2], words[at + 1]);
        if (op === kOpDecorate && words[at + 2] === kBinding) bindings.set(words[at + 1], at + 3);
        if (op === kOpDecorate && words[at + 2] === kDescriptorSet) sets.set(words[at + 1], words[at + 3]);
    }
    const found = [...bindings].map(([id, at]) => ({at, n: words[at], set: sets.get(id) ?? 0, kind: kinds.get(pointers.get(variables.get(id)))}))
        .filter(b => b.set % 2 === 0); // sets 1 and 3 hold the uniforms
    for (const b of found) {
        // Not the number of samplers: dxc leaves out those that nobody uses.
        const pairs = Math.max(-1, ...found.filter(o => o.set === b.set && o.kind).map(o => o.n)) + 1;
        words[b.at] = b.kind === 'texture' ? 2 * b.n : b.kind === 'sampler' ? 2 * b.n + 1 : pairs + b.n;
    }
    return new Uint8Array(words.buffer);
}

const temp = mkdtempSync(join(tmpdir(), 'wgsl-'));
async function convert(from, to) {
    const name = basename(from, '.spv'), spv = join(temp, `${name}.spv`), out = join(temp, `${name}.wgsl`);
    const source = readFileSync(from);
    writeFileSync(spv, moveBindings(source));
    await promisify(execFile)(tint, ['--format', 'wgsl', '--allow-non-uniform-derivatives', '-o', out, spv]);
    const hash = createHash('sha256').update(source).digest('hex');
    writeFileSync(to, `// spv ${hash}\n${readFileSync(out, 'utf8').replaceAll('\r', '')}`);
}

const compiled = join(root, 'shaders', 'compiled');
const jobs = process.argv.length > 3 ? [[process.argv[2], process.argv[3]]]
    : readdirSync(compiled).filter(f => f.endsWith('.spv')).map(f => [join(compiled, f), join(compiled, f.replace(/spv$/, 'wgsl'))]);
const results = await Promise.allSettled(jobs.map(j => convert(...j)));
rmSync(temp, {recursive: true});
for (const [i, r] of results.entries())
    if (r.status === 'rejected') console.error(`${jobs[i][0]}: ${r.reason.stderr || r.reason.message}`);
process.exitCode = results.some(r => r.status === 'rejected') ? 1 : 0;
