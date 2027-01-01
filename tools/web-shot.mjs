// Tests the browser version without a window: starts Chrome with a profile of its own, opens the page of tools/serve.mjs,
// waits for the first picture and takes a screenshot.
//   node tools/web-shot.mjs OUT.png [--url http://localhost:8418/] [--browser EXE] [--size 1600x900] [--seconds 50] [--wait 2]
//   [--eval JS] [--memory MB] [-- game options]
// --wait: seconds between the first picture and the screenshot. --eval: runs in the page before the screenshot, its result is
// printed (may be a promise).
// The browser is ended when it needs more than --memory (6000). Only one run at a time, please.
// Prints what the game and the browser say. The exit code is not 0 if anything failed or WebGPU complained.
import {writeFileSync} from 'node:fs';
import {openGame} from './web-browser.mjs';

const all = process.argv.slice(2), cut = all.includes('--') ? all.indexOf('--') : all.length;
const own = all.slice(0, cut), passed = all.slice(cut + 1);
const option = (name, other) => own.includes(name) ? own[own.indexOf(name) + 1] : other;

const game = await openGame({
    url: option('--url', undefined), browser: option('--browser', undefined), size: option('--size', '1600x900'),
    seconds: Number(option('--seconds', 50)), memory: Number(option('--memory', 6000)), options: passed, log: console.log,
});
try {
    await game.start();
    await game.sleep(1000 * Number(option('--wait', 2)));
    if (own.includes('--eval')) console.log('eval:', JSON.stringify(await game.evaluate(option('--eval'))));
    writeFileSync(own[0], await game.picture());
    console.log(await game.evaluate(`'wasm memory ' + Math.round(neuland.HEAPU8.length / 1048576) + ' MB'`));
} catch (e) {
    console.error(e.message);
    process.exitCode = 1;
}
if (!await game.close()) process.exitCode = 1;
