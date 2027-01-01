// Drives Chrome for tools/web-shot.mjs and tools/web-check.mjs over its debugging protocol.
import {spawn} from 'node:child_process';
import {existsSync, mkdtempSync, readFileSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {dirname, join} from 'node:path';
import {fileURLToPath} from 'node:url';

const kBrowsers = ['C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe',
    'C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe', '/usr/bin/google-chrome'];

// visible: with a window; headless browsers refuse full screen, for example.
// options: what the game gets, as on the command line: ['--demo', '--skip', '600'].
export async function openGame({url = 'http://localhost:8418/', browser = kBrowsers.find(existsSync), size = '1600x900', seconds = 50,
    memory = 6000, options = [], visible = false, log = () => {}}) {
    const [width, height] = size.split('x').map(Number);
    const profile = mkdtempSync(join(tmpdir(), 'neuland-web-'));
    const child = spawn(browser, [...visible ? [] : ['--headless=new'], '--remote-debugging-port=0', `--user-data-dir=${profile}`, '--no-first-run',
        '--enable-unsafe-webgpu', '--force-high-performance-gpu', '--mute-audio', 'about:blank'], {stdio: ['ignore', 'ignore', 'pipe']});
    const report = join(mkdtempSync(join(tmpdir(), 'neuland-guard-')), 'memory.txt');
    if (process.platform === 'win32') {
        const guard = join(dirname(fileURLToPath(import.meta.url)), 'browser-guard.ps1');
        spawn('powershell.exe', ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', guard, '-Browser', child.pid, '-Owner', process.pid,
            '-LimitMB', memory, '-Report', report].map(String), {stdio: 'ignore', windowsHide: true}).unref();
    }
    const game = {stay: false}; // stay: answers "leave the page?" with no
    const lines = [], complaints = [], open = new Map();
    let socket, last = 0;
    const sleep = ms => new Promise(r => setTimeout(r, ms));
    const call = (method, params = {}) => new Promise((done, fail) => {
        open.set(++last, {done, fail});
        socket.send(JSON.stringify({id: last, method, params}));
    });
    let lose;
    const lost = new Promise((_, fail) => { lose = () => fail(new Error('the browser is gone')); });
    lost.catch(() => {});

    const say = (kind, text) => {
        if (text.includes('crbug.com/369219127')) return; // Chrome always says that on Windows
        if (text.includes('ScriptProcessorNode is deprecated')) return; // that is how SDL plays sound
        if (kind === 'info') kind = /webgpu|error|failed| ERR /i.test(text) ? 'error' : 'log'; // what the game writes to stderr
        if (!['log', 'debug'].includes(kind)) {
            if (complaints.includes(text)) return;
            complaints.push(text);
        }
        lines.push(text);
        if (lines.length < 200) log(['log', 'debug'].includes(kind) ? text : `[${kind}] ${text}`);
    };
    const receive = event => {
        const m = JSON.parse(event.data);
        if (m.id) return m.error ? open.get(m.id).fail(new Error(m.error.message)) : open.get(m.id).done(m.result);
        if (m.method === 'Runtime.consoleAPICalled') say(m.params.type, m.params.args.map(a => a.value ?? a.description ?? a.type).join(' '));
        if (m.method === 'Runtime.exceptionThrown') say('exception', m.params.exceptionDetails.exception?.description ?? m.params.exceptionDetails.text);
        if (m.method === 'Log.entryAdded') say(m.params.entry.level === 'info' ? 'log' : m.params.entry.level, m.params.entry.text);
        if (m.method === 'Inspector.targetCrashed') { say('crash', 'the page has crashed'); lose(); }
        if (m.method === 'Page.javascriptDialogOpening') call('Page.handleJavaScriptDialog', {accept: !game.stay}).catch(() => {}); // "leave the page?"
    };
    const evaluate = async expression => {
        const r = await Promise.race([lost, call('Runtime.evaluate', {expression, returnByValue: true, awaitPromise: true, userGesture: true})]);
        if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description ?? r.exceptionDetails.text);
        return r.result.value;
    };
    const until = async (expression, what, limit = seconds) => {
        for (const end = Date.now() + limit * 1000; ;) {
            const value = await evaluate(expression);
            if (value) return value;
            if (Date.now() > end) throw new Error(`${what}: not within ${limit} s`);
            await sleep(100);
        }
    };
    // Loads the page (again) and waits for the first picture.
    const start = async (next = options) => {
        const query = new URLSearchParams();
        for (let i = 0; i < next.length; ++i) {
            const value = i + 1 < next.length && !next[i + 1].startsWith('--') ? next[++i] : '';
            query.append(next[i - (value ? 1 : 0)].slice(2), value);
        }
        const t0 = Date.now();
        await call('Page.navigate', {url: `${url}?${query}`});
        await sleep(200);
        await until(`window.neulandState?.ready || (window.neulandState?.failed && 'failed')`, 'first picture');
        const failed = await evaluate('window.neulandState.failed');
        if (failed) throw new Error(failed);
        return Date.now() - t0;
    };
    const close = async () => {
        const gone = child.exitCode ?? child.signalCode ?? new Promise(done => child.on('exit', done));
        child.kill();
        await gone;
        const used = existsSync(report) ? readFileSync(report, 'utf8').trim() : 'unknown';
        log(`browser memory at most: ${used} MB, ${complaints.length} complaints`);
        rmSync(dirname(report), {recursive: true, force: true});
        try { rmSync(profile, {recursive: true, maxRetries: 10, retryDelay: 200}); } catch { /* still in use, it is in the temp folder */ }
        return !used.includes('over') && complaints.length === 0;
    };
    try {
        const address = await new Promise((done, fail) => {
            let text = '';
            child.stderr.on('data', d => { text += d; const m = /ws:\/\/\S+/.exec(text); if (m) done(m[0]); });
            child.on('exit', () => fail(new Error('the browser does not start: ' + text)));
            setTimeout(() => fail(new Error('the browser does not answer')), 20000).unref();
        });
        const pages = await (await fetch(`http://${new URL(address).host}/json/list`)).json();
        socket = new WebSocket(pages.find(p => p.type === 'page').webSocketDebuggerUrl);
        await new Promise((done, fail) => { socket.onopen = done; socket.onerror = fail; });
        socket.onclose = lose;
        socket.onmessage = receive;
        await Promise.all([call('Runtime.enable'), call('Log.enable'), call('Page.enable'), call('Inspector.enable')]);
        if (!visible) await call('Emulation.setDeviceMetricsOverride', {width, height, deviceScaleFactor: 1, mobile: false});
    } catch (e) {
        await close();
        throw e;
    }
    return Object.assign(game, {
        start, sleep, call, evaluate, until, close, lines, complaints,
        picture: async () => Buffer.from((await call('Page.captureScreenshot', {format: 'png'})).data, 'base64'),
    });
}
