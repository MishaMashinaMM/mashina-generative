// SPDX-License-Identifier: GPL-3.0-only
// Smoke-test the actual live-only browser build, without the inherited
// SAMPLE-bank assumptions (there is no playable SAMPLE engine in Drums).
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const wasm = readFileSync(process.argv[2] || 'build/emu/felucca.wasm');
const { instance } = await WebAssembly.instantiate(wasm, {});
const ex = instance.exports;
ex._initialize();
ex.web_nor_erase();
ex.web_boot();
assert.equal(ex.web_live_only(), 1, 'the published emulator must disable the sequencer');

function render(ms) {
  let peak = 0;
  const frames = Math.round(ms * 44.1);
  for (let done = 0; done < frames; done += 128) {
    const count = Math.min(128, frames - done);
    ex.web_render(count);
    const left = new Float32Array(ex.memory.buffer, ex.web_out_l(), count);
    const right = new Float32Array(ex.memory.buffer, ex.web_out_r(), count);
    for (let i = 0; i < count; i++)
      peak = Math.max(peak, Math.abs(left[i]), Math.abs(right[i]));
  }
  return peak;
}

render(2500); // Finish the startup splash and enter GLO > MIX > MIXER.
assert.equal(ex.web_playing(), 0);
const HOME = 6, GLO = 5;
assert.equal((ex.web_lit_buttons() >> GLO) & 1, 1,
             'GLO LED must be active immediately after startup');
assert.equal((ex.web_lit_buttons() >> HOME) & 1, 0,
             'HOME must not be the active startup page');
ex.web_buttons(1 << HOME); render(80); ex.web_buttons(0); render(80);
assert.equal((ex.web_lit_buttons() >> HOME) & 1, 1,
             'HOME button must still open the HOME page');
ex.web_buttons(1 << GLO); render(80); ex.web_buttons(0); render(80);
assert.equal((ex.web_lit_buttons() >> GLO) & 1, 1,
             'GLO button must return to the live mixer');
// Actual panel masks: steady brightness, including modal editors and held keys.
const panelMask=(1<<14)-1;
function steadyPanel(active) {
  assert.equal(ex.web_lit_buttons() & panelMask,active);
  assert.equal(ex.web_dim_buttons() & panelMask,panelMask & ~active);
  assert.equal(ex.web_breath_buttons() & panelMask,0);
}
function tapPanel(b){ex.web_buttons(1<<b);render(80);ex.web_buttons(0);render(80);}
steadyPanel(1<<GLO);
ex.web_buttons(1<<13);render(80);
steadyPanel((1<<GLO)|(1<<13));
ex.web_buttons(0);render(80);
// OCT+ changes octave on release (whether it acts on press or release,
// the resulting LED is steady). Return to octave zero before audio checks.
assert.equal(ex.web_breath_buttons() & panelMask,0);
tapPanel(12);
tapPanel(9);steadyPanel(1<<9);
tapPanel(10);steadyPanel(1<<10);
tapPanel(GLO);steadyPanel(1<<GLO);
tapPanel(11);steadyPanel(1<<11);
tapPanel(11);steadyPanel(1<<GLO);
console.log('PASS: steady active/idle panel LEDs and modal page indicators');
// The physical key bypasses configurable external MIDI RX routing. Host
// midi_rx_test and drum_midi_map_test separately verify per-track MIDI input.
ex.web_keys(1 << 7); // C4 on the FM1 keybed, as in the upstream emulator test.
const peak = render(300);
ex.web_keys(0);
render(300);
assert.ok(peak > 0.001, `physical key must produce audio (peak ${peak})`);

// PLAY, SEQ and REC have live edit pages, not transport functions.
for (const button of [10, 9, 11]) {
  ex.web_buttons(1 << button);
  render(80);
  ex.web_buttons(0);
  render(80);
  assert.equal(ex.web_playing(), 0, 'PLAY/SEQ must not start the sequencer');
}
// REC: add a macro through the external CC/channel capture and turn an actual
// track parameter knob to finish. Host UI tests check the table contents.
ex.web_buttons(1 << 11); render(80); ex.web_buttons(0); render(80);
ex.web_buttons(1 << 13); render(80); ex.web_buttons(0); render(80);
assert.equal(ex.web_midi(0xB0, 40, 64), 1, 'CC capture must enqueue');
render(80);
ex.web_enc(3, 1); render(80); // K1 on the selected sound page
assert.equal(ex.web_playing(), 0, 'REC macro capture must not start transport');
console.log('PASS: live-only emulator boots, keybed sounds, REC CC capture, SEQ/PLAY transport disabled');
