// Puts the browser version on a server (packaging/web): node tools/deploy-web.mjs [--dir BUILD] [--stage FOLDER]
//   NEULAND_WEB_TARGET=user@host:/path/to/html    where it goes, over ssh/scp
// --stage only prepares the files in FOLDER (must not exist yet) and sends nothing; try it with tools/serve.mjs --dir FOLDER.
//
// The build goes into a folder named after its content, index.html comes last. So nobody gets old and new files mixed, and
// browsers may keep the large files. The build before stays, for those who are loading right now; older ones are removed.
import {execFileSync} from 'node:child_process';
import {createHash} from 'node:crypto';
import {cpSync, existsSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {dirname, join} from 'node:path';
import {fileURLToPath} from 'node:url';

const args = process.argv.slice(2);
const option = (name, other) => args.includes(name) ? args[args.indexOf(name) + 1] : other;
const fail = text => { console.error(text); process.exit(1); };
const dir = option('--dir', join(dirname(fileURLToPath(import.meta.url)), '..', 'build', 'web-release', 'web'));
const stageOnly = option('--stage', null), target = process.env.NEULAND_WEB_TARGET;
if (!existsSync(join(dir, 'index.html'))) fail(`${dir} is empty - build it first: tools\\build-web.cmd`);
if (stageOnly && existsSync(stageOnly)) fail(`${stageOnly} exists already`);
const [, host, path] = /^([^:\s]+):(\/[\w./-]+)$/.exec(target ?? '') ?? [];
if (!stageOnly && !host) fail('NEULAND_WEB_TARGET is not set: user@host:/path/to/html');

const files = ['neuland.js', 'neuland.wasm', 'neuland.data', ...readdirSync(join(dir, 'music')).sort().map(f => `music/${f}`)];
const hash = createHash('sha256');
for (const f of files) hash.update(f).update(readFileSync(join(dir, f)));
const build = hash.digest('hex').slice(0, 12);

const stage = stageOnly ?? join(mkdtempSync(join(tmpdir(), 'neuland-deploy-')), 'html');
for (const f of files) cpSync(join(dir, f), join(stage, build, f), {recursive: true});
const page = readFileSync(join(dir, 'index.html'), 'utf8'), marker = "const kBuild = '';";
if (!page.includes(marker)) fail('index.html has no kBuild');
writeFileSync(join(stage, 'index.html'), page.replace(marker, `const kBuild = '${build}/';`));
console.log(`build ${build} in ${stage}`);

if (!stageOnly) {
    const run = (program, ...a) => execFileSync(program, a, {stdio: 'inherit'});
    run('scp', '-r', '-q', join(stage, build), `${host}:${path}/`);
    run('scp', '-q', join(stage, 'index.html'), `${host}:${path}/.index.html.new`);
    // Only folders with the name of a build, the two newest stay. touch: a build that is sent again counts as new.
    run('ssh', host, `set -e; cd '${path}'; chmod -R a+rX '${build}' .index.html.new; touch '${build}'; mv .index.html.new index.html; `
        + `ls -1dt */ | grep -xE '[0-9a-f]{12}/' | tail -n +3 | xargs -r rm -r --`);
    rmSync(dirname(stage), {recursive: true});
    console.log(`online: ${build}`);
}
