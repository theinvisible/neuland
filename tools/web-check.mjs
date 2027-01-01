// Checks what only exists in the browser version: node tools/web-check.mjs [--url URL] [--browser EXE] [--hash HASH]
// Savegames and settings survive a reload, a hidden tab pauses and saves, the function keys belong to the game, the music
// arrives, staying on the page does not end the game. Needs tools/serve.mjs. Takes about half a minute.
// --hash: worldHash of `neuland --demo --skip 600` on the desktop; both ways of running the sim have to reach it.
import {openGame} from './web-browser.mjs';

const args = process.argv.slice(2);
const option = (name, other) => args.includes(name) ? args[args.indexOf(name) + 1] : other;
const game = await openGame({url: option('--url', undefined), browser: option('--browser', undefined), log: args.includes('--verbose') ? console.log : undefined});
let failed = 0;
const check = (name, ok, more = '') => {
    console.log(`${ok ? 'ok    ' : 'FAILED'} ${name}${more && ` (${more})`}`);
    if (!ok) ++failed;
};
const since = from => game.lines.slice(from).join('\n');
const logged = async (from, pattern, seconds = 5) => {
    for (const end = Date.now() + seconds * 1000; Date.now() < end; await game.sleep(100)) {
        const m = pattern.exec(since(from));
        if (m) return m;
    }
    return null;
};
const press = async (key, code, number) => {
    for (const type of ['keyDown', 'keyUp']) await game.call('Input.dispatchKeyEvent', {type, key, code, windowsVirtualKeyCode: number});
};
const saves = () => game.evaluate(`neuland.FS.readdir('/libsdl/neuland/saves').filter(f => f.endsWith('.sav')).sort().join()`);
const hash = () => /worldHash ([0-9a-f]{16})/.exec(since(from))?.[1];

let from = 0;
try {
    const ms = await game.start(['--demo', '--skip', '600', '--sync-sim']);
    const inline = hash();
    check('starts with --sync-sim', !!inline, `first picture after ${ms} ms`);
    from = game.lines.length;
    await game.start(['--demo', '--skip', '600']);
    check('same world with threads', hash() === inline, inline);
    if (option('--hash', null)) check('same world as on the desktop', inline === option('--hash'));

    // F5 would reload the page if the game did not take it.
    from = game.lines.length;
    await press('F5', 'F5', 116);
    check('F5 saves', !!await logged(from, /save: .*quick\.sav geschrieben/) && await game.evaluate('window.neulandState.ready'));
    from = game.lines.length;
    await press('F9', 'F9', 120);
    check('F9 loads', !!await logged(from, /quick\.sav geladen/));

    // "+" of a German keyboard is where the US layout has "]"; the savegame tells how far the camera is away.
    const distance = async () => {
        const start = game.lines.length;
        await press('F5', 'F5', 116);
        await logged(start, /quick\.sav geschrieben/);
        return game.evaluate(`(() => {
            const b = neuland.FS.readFile('/libsdl/neuland/saves/quick.sav'), at = String.fromCharCode(...b).indexOf('ddist') + 5; // CBOR
            const v = new DataView(b.buffer, b.byteOffset + at);
            return v.getUint8(0) === 0xfa ? v.getFloat32(1) : v.getFloat64(1);
        })()`);
    };
    await press('-', 'Slash', 189);
    const far = await distance();
    await press('+', 'BracketRight', 187);
    const near = await distance();
    check('+ and - zoom on a German keyboard', near < far, `${far.toFixed(1)} -> ${near.toFixed(1)}`);

    // Dragging with the right button moves the view; letting go must not open the menu of the browser.
    await game.evaluate(`addEventListener('contextmenu', e => setTimeout(() => { window.menus = [...window.menus ?? [], e.defaultPrevented]; }))`);
    const mouse = (type, x, y) => game.call('Input.dispatchMouseEvent', {type, x, y, button: 'right', buttons: type === 'mouseReleased' ? 0 : 2, clickCount: 1});
    await mouse('mousePressed', 500, 400);
    for (let i = 1; i <= 5; ++i) await mouse('mouseMoved', 500 + 30 * i, 400);
    await mouse('mouseReleased', 650, 400);
    await game.sleep(300);
    const menus = await game.evaluate('window.menus ?? []');
    check('right button opens no browser menu', menus.length > 0 && menus.every(m => m), `${menus.length} tries`);

    const music = await game.until(`(() => { try { const n = neuland.FS.readdir('/assets/audio/music').length - 2; return n >= 6 && n; } catch { return 0; } })()`, 'music', 20);
    check('music arrives after the start', music >= 6, `${music} tracks`);

    // Another tab in front.
    from = game.lines.length;
    const here = (await game.call('Target.getTargetInfo')).targetInfo.targetId;
    const {targetId} = await game.call('Target.createTarget', {url: 'about:blank'});
    await game.call('Target.activateTarget', {targetId});
    const hidden = await game.until('document.hidden', 'hidden tab', 5).catch(() => false);
    if (hidden) check('hidden tab saves', !!await logged(from, /autosave\.sav geschrieben \(Tick (\d+)/));
    else console.log('skipped hidden tab: this browser does not hide it');
    await game.sleep(2000);
    await game.call('Target.activateTarget', {targetId: here});
    await game.call('Target.closeTarget', {targetId});
    if (hidden) {
        const before = Number(/autosave\.sav geschrieben \(Tick (\d+)/.exec(since(from))?.[1]);
        await game.until('!document.hidden', 'visible tab', 5);
        from = game.lines.length;
        await game.sleep(500);
        await press('F5', 'F5', 116);
        const after = Number((await logged(from, /quick\.sav geschrieben \(Tick (\d+)/))?.[1]);
        check('the game stood still meanwhile and goes on', after > before && after - before < 15, `tick ${before} -> ${after}`);
    }

    // Leaving: the first time somebody stays, the second time not.
    game.stay = true;
    await game.evaluate('void setTimeout(() => location.reload())');
    await game.sleep(1000);
    const frames = await game.evaluate(`new Promise(d => { let n = 0; const f = () => ++n < 20 ? requestAnimationFrame(f) : d(n); f(); })`);
    from = game.lines.length;
    await press('F5', 'F5', 116);
    check('staying on the page goes on', frames === 20 && !!await logged(from, /quick\.sav geschrieben/));
    game.stay = false;
    await game.sleep(500); // IndexedDB
    const before = await saves();
    from = game.lines.length;
    await game.start(['--load', '/libsdl/neuland/saves/autosave.sav']);
    check('savegames survive a reload', before.includes('quick.sav') && await saves() === before, before);
    const loaded = Number(/autosave\.sav geladen \(Tick (\d+)/.exec(since(from))?.[1]);
    await game.sleep(1000);
    await press('F5', 'F5', 116);
    const later = Number((await logged(from, /quick\.sav geschrieben \(Tick (\d+)/))?.[1]);
    check('the one of the hidden tab loads and runs', later > loaded, `tick ${loaded} -> ${later}`);
} catch (e) {
    check(e.message, false);
}
for (const c of game.complaints) console.log('complaint:', c);
if (!await game.close()) ++failed;
process.exitCode = failed ? 1 : 0;
