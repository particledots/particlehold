// The equivalence test: does the C++ engine do exactly what the Scripter script does?
//
// Runs the REAL script (tools/script/euclidean_rhythm_generator.js, unchanged) in Node.js with a stand-in for
// Logic's Scripter (GetParameter, GetTimingInfo, NoteOn, NoteOff, sendAtBeat), and the C++ engine (through
// euclid_scriptdump) through the same scenarios, with the same random numbers in place of Math.random. Every note
// must come out at the same beat (exact, to the last bit of the double), with the same pitch, velocity and note-off
// beat, in the same order, and every voice must end on the same step with the same pattern.
//
// Also checked: every Euclidean shape the controls can ask for (steps 0-32 x hits 0-32 x rotation 0-31), and that
// the plugin's control list is the script's PluginParameters (names, order, ranges, defaults, menu).
//
// Usage: node equivalence_test.js <script.js> <euclid_scriptdump binary>

'use strict';
const fs = require('fs');
const vm = require('vm');
const { execFileSync } = require('child_process');

const scriptPath = process.argv[2];
const dumpPath = process.argv[3];
const src = fs.readFileSync(scriptPath, 'utf8');

let checks = 0, failures = 0;
function check(cond, msg) {
    checks++;
    if (!cond) {
        failures++;
        if (failures <= 20) console.log('FAIL: ' + msg);
    }
}

// The same random numbers as Mulberry32 in Engine.h.
function mulberry32(seed) {
    let a = seed >>> 0;
    return function () {
        a = (a + 0x6D2B79F5) >>> 0;
        let t = a;
        t = Math.imul(t ^ (t >>> 15), t | 1) >>> 0;
        t = (t ^ ((t + Math.imul(t ^ (t >>> 7), t | 61)) >>> 0)) >>> 0;
        t = (t ^ (t >>> 14)) >>> 0;
        return t / 4294967296;
    };
}

// A fresh copy of the script, as after "Run Script" in Logic.
function loadScript(seed) {
    const rng = mulberry32(seed);
    const M = {};
    for (const k of Object.getOwnPropertyNames(Math)) M[k] = Math[k];
    M.random = rng;
    const out = [];
    const sandbox = { Math: M, out, values: {}, timing: null };
    sandbox.GetParameter = function (name) {
        if (!(name in sandbox.values)) throw new Error('unknown parameter ' + name);
        return sandbox.values[name];
    };
    sandbox.GetTimingInfo = function () { return sandbox.timing; };
    class Event { send() { out.push({ kind: 'send' }); } }
    class NoteOn extends Event {
        constructor(e) { super(); this.pitch = e ? e.pitch : 60; this.velocity = e ? e.velocity : 100; }
        sendAtBeat(b) { out.push({ kind: 'on', beat: b, pitch: this.pitch, velocity: this.velocity }); }
    }
    class NoteOff extends Event {
        constructor(e) { super(); this.pitch = e ? e.pitch : 60; this.velocity = 64; }
        sendAtBeat(b) { out.push({ kind: 'off', beat: b, pitch: this.pitch, velocity: this.velocity }); }
    }
    sandbox.NoteOn = NoteOn;
    sandbox.NoteOff = NoteOff;
    vm.createContext(sandbox);
    vm.runInContext(src, sandbox, { filename: 'euclidean_rhythm_generator.js' });
    // Logic sets every control to its default after Run.
    for (const p of sandbox.PluginParameters) sandbox.values[p.name] = p.defaultValue;
    return sandbox;
}

const PNAMES = ['Enabled', 'Note', 'Steps', 'Hits', 'Rotation', 'Rate', 'Mutation %', 'Velocity', 'Gate %'];

// ---- 1. The control list ----
{
    const js = loadScript(1).PluginParameters;
    const cpp = execFileSync(dumpPath, ['--controls']).toString().trim().split('\n').map(l => l.split('|'));
    check(js.length === cpp.length, `control count: script ${js.length}, plugin ${cpp.length}`);
    for (let i = 0; i < Math.min(js.length, cpp.length); i++) {
        const p = js[i], [id, name, type, min, max, def, menu] = cpp[i];
        check(p.name === name, `control ${i}: script "${p.name}", plugin "${name}"`);
        check(p.type === type, `${p.name}: type script ${p.type}, plugin ${type}`);
        check(p.defaultValue === Number(def), `${p.name}: default script ${p.defaultValue}, plugin ${def}`);
        if (p.type === 'lin') {
            check(p.minValue === Number(min) && p.maxValue === Number(max), `${p.name}: range script ${p.minValue}-${p.maxValue}, plugin ${min}-${max}`);
            check(p.numberOfSteps === p.maxValue - p.minValue, `${p.name}: script steps are not whole numbers`);
        }
        if (p.type === 'menu') check(p.valueStrings.join(',') === menu, `${p.name}: menu script ${p.valueStrings}, plugin ${menu}`);
        if (p.type === 'checkbox' || p.type === 'momentary') check(min === '0' && max === '1', `${p.name}: switch range`);
        check(/^[a-z0-9_]+$/.test(id), `${p.name}: id ${id}`);
    }
}

// ---- 2. Every Euclidean shape ----
let patterns = 0;
{
    const s = loadScript(1);
    const cpp = execFileSync(dumpPath, ['--patterns'], { maxBuffer: 1 << 26 }).toString().trim().split('\n');
    let i = 0;
    for (let st = 0; st <= 32; st++)
        for (let h = 0; h <= 32; h++)
            for (let r = 0; r <= 31; r++) {
                const p = s.rotateArray(s.euclideanRhythm(st, h), r);
                const bits = p.length ? p.map(b => (b ? 'x' : '.')).join('') : '-';
                check(cpp[i] === `${st} ${h} ${r} ${bits}`, `shape steps ${st} hits ${h} rotation ${r}: script ${bits}, C++ ${cpp[i]}`);
                i++;
                patterns++;
            }
    // A few known shapes (the classic Euclidean rhythms).
    const known = { '8 3': 'x..x..x.', '8 5': 'x.xx.xx.', '16 4': 'x...x...x...x...', '12 5': 'x..x.x..x.x.', '13 5': 'x..x.x..x.x..' };
    for (const k in known) {
        const [st, h] = k.split(' ').map(Number);
        const got = s.euclideanRhythm(st, h).map(b => (b ? 'x' : '.')).join('');
        // Bjorklund shapes are unique up to rotation: check the hit count and that it is a rotation of the known one.
        check(got.split('x').length - 1 === h && (known[k] + known[k]).includes(got), `E(${h},${st}) = ${got}, expected a rotation of ${known[k]}`);
    }
}

// ---- 3. Scenarios: the script and the C++ side by side ----
function makeScenario(seed, kind) {
    const r = mulberry32(seed * 7919 + 13);
    const ri = (a, b) => a + Math.floor(r() * (b - a + 1));
    const lines = [`seed ${seed}`];
    let sr = [44100, 48000, 96000][ri(0, 2)];
    let bpm = kind === 0 ? 120 : 40 + r() * 200;
    let beat = kind === 0 ? 1 : (r() < 0.5 ? 1 : 1 + r() * 8);
    let playing = true;
    let loopStart = null, loopEnd = null;
    const blocks = kind === 0 ? 4000 : ri(500, 3000);
    const randomVoice = (v) => {
        const rate = ri(0, 5), steps = ri(1, 32);
        const hits = r() < 0.1 ? ri(0, 32) : ri(0, steps);
        return `p ${v} ${r() < 0.85 ? 1 : 0} ${ri(0, 127)} ${steps} ${hits} ${ri(0, 31)} ${rate} ${r() < 0.2 ? 100 : ri(0, 100)} ${ri(1, 127)} ${ri(5, 100)}`;
    };
    if (kind !== 0) for (let v = 0; v < 4; v++) if (r() < 0.7) lines.push(randomVoice(v));
    if (kind === 2) { loopStart = 1 + ri(0, 4); loopEnd = loopStart + ri(1, 8) + (r() < 0.3 ? 0.5 : 0); beat = loopStart; }
    for (let b = 0; b < blocks; b++) {
        const n = kind === 0 ? 512 : [1, 7, 64, 128, 256, 333, 512, 1024, 4096][ri(0, 8)];
        if (kind !== 0) {
            const e = r();
            if (e < 0.01) lines.push(randomVoice(ri(0, 3)));
            else if (e < 0.013) { lines.push('r'); }
            else if (e < 0.016) { lines.push('n'); }
            else if (e < 0.019) { playing = !playing; }
            else if (e < 0.021 && kind === 1) { beat += 1.5 + r() * 16; }       // relocate forward
            else if (e < 0.023 && kind === 1) { beat = Math.max(1, beat - r() * 8); }   // relocate back
            else if (e < 0.025 && kind === 1) { beat += r() * 0.9; }           // a small skip forward (not a relocate)
            else if (e < 0.03) { bpm = 40 + r() * 200; }
            else if (e < 0.031 && kind === 1) { beat = -2 + r() * 2; }         // count-in (beats before 1)
            else if (e < 0.036 && kind === 1) { beat -= r() * 0.02; }          // a tiny step back (around the 0.001 threshold)
        }
        const len = n * bpm / 60 / sr;
        let start = beat, end = beat + len;
        if (loopEnd !== null && start >= loopEnd) { start = loopStart + (start - loopEnd); end = start + len; }
        lines.push(`b ${playing ? 1 : 0} ${start} ${end}`);
        beat = playing ? end : beat;
    }
    return lines;
}

function runScript(lines) {
    const seed = Number(lines[0].split(' ')[1]);
    const s = loadScript(seed);
    const res = [];
    let block = 0;
    for (const line of lines.slice(1)) {
        const f = line.split(' ');
        if (f[0] === 'p') {
            const v = Number(f[1]);
            for (let k = 0; k < 9; k++) s.values[`V${v + 1} ${PNAMES[k]}`] = Number(f[2 + k]);
        } else if (f[0] === 'r') {
            s.values['Reset Mutations'] = 1;
            s.ParameterChanged(0, 1);
            s.values['Reset Mutations'] = 0;
            s.ParameterChanged(0, 0);
        } else if (f[0] === 'n') {
            s.HandleMIDI(new s.NoteOn());
        } else if (f[0] === 'b') {
            s.timing = { playing: f[1] === '1', blockStartBeat: Number(f[2]), blockEndBeat: Number(f[3]) };
            s.out.length = 0;
            s.ProcessMIDI();
            for (let i = 0; i < s.out.length; i++) {
                const on = s.out[i], off = s.out[i + 1];
                if (on.kind !== 'on' || !off || off.kind !== 'off' || off.pitch !== on.pitch) {
                    res.push(`unexpected ${JSON.stringify(on)}`);
                    continue;
                }
                res.push({ block, beat: on.beat, pitch: on.pitch, velocity: on.velocity, off: off.beat });
                i++;
            }
            block++;
        }
    }
    const state = [];
    for (let v = 0; v < 4; v++) {
        const bits = (p) => (p.length ? p.map(b => (b ? 'x' : '.')).join('') : '-');
        state.push(`state ${v} ${s.stepIndex[v]} ${bits(s.currentPattern[v])} ${bits(s.basePattern[v])}`);
    }
    return { notes: res, state };
}

function runCpp(lines) {
    const out = execFileSync(dumpPath, [], { input: lines.join('\n') + '\n', maxBuffer: 1 << 28 }).toString().trim().split('\n');
    const notes = [], state = [];
    for (const l of out) {
        if (!l) continue;
        const f = l.split(' ');
        if (f[0] === 'note') notes.push({ block: Number(f[1]), beat: parseFloat(f[2]), pitch: Number(f[3]), velocity: Number(f[4]), off: parseFloat(f[5]) });
        else if (f[0] === 'state') state.push(l);
    }
    return { notes, state };
}

let scenarios = 0, blocksRun = 0, notesCompared = 0, mutationsSeen = 0;
const kinds = ['default settings, 120 BPM', 'random settings, stops, relocations, count-ins', 'cycle loops'];
for (let kind = 0; kind < 3; kind++) {
    const count = kind === 0 ? 1 : 40;
    for (let k = 0; k < count; k++) {
        const seed = 1000 * kind + k + 1;
        const lines = makeScenario(seed, kind);
        const js = runScript(lines), cpp = runCpp(lines);
        scenarios++;
        blocksRun += lines.filter(l => l[0] === 'b').length;
        check(js.notes.length === cpp.notes.length, `scenario ${seed} (${kinds[kind]}): script ${js.notes.length} notes, C++ ${cpp.notes.length}`);
        const n = Math.min(js.notes.length, cpp.notes.length);
        let firstBad = -1;
        for (let i = 0; i < n; i++) {
            const a = js.notes[i], b = cpp.notes[i];
            if (typeof a === 'string') { firstBad = i; break; }
            if (a.block !== b.block || a.beat !== b.beat || a.pitch !== b.pitch || a.velocity !== b.velocity || a.off !== b.off) { firstBad = i; break; }
        }
        notesCompared += n;
        check(firstBad < 0, `scenario ${seed} (${kinds[kind]}): note ${firstBad} differs: script ${JSON.stringify(js.notes[firstBad])}, C++ ${JSON.stringify(cpp.notes[firstBad])}`);
        for (let v = 0; v < 4; v++) {
            check(js.state[v] === cpp.state[v], `scenario ${seed}: end state script "${js.state[v]}", C++ "${cpp.state[v]}"`);
            const f = js.state[v].split(' ');
            if (f[3] !== f[4]) mutationsSeen++;
        }
        if (kind === 0) {
            // With the defaults at 120 BPM from bar 1 the script plays all four voices.
            const pitches = new Set(js.notes.map(x => x.pitch));
            check([36, 38, 42, 39].every(p => pitches.has(p)), `defaults: every voice plays (pitches ${[...pitches]})`);
        }
    }
}
check(mutationsSeen > 0, 'some scenarios ended with mutated patterns (the mutation path was exercised)');

console.log(`equivalence: ${scenarios} scenarios, ${blocksRun} blocks, ${notesCompared} notes compared, ${patterns} shapes, ${mutationsSeen} voices ended mutated`);
if (failures) {
    console.log(`equivalence tests: ${failures} of ${checks} checks FAILED`);
    process.exit(1);
}
console.log(`equivalence tests: ${checks} checks passed`);
