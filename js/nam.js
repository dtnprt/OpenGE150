// .nam (JSON) -> weights for the GE150 (NAM A2-Lite). Port of nam/tools/nam2namb.py.
const A2_K = [...Array(14).fill(6), 15, 15, ...Array(7).fill(6)];
const A2_D = [1, 3, 7, 17, 41, 101, 239, 1, 3, 7, 17, 41, 101, 239, 1, 13, 1, 3, 7, 17, 41, 101, 239];
export const NWEIGHTS_LITE = 1871;

export class NamError extends Error {}

const same = (a, b) => Array.isArray(a) && a.length === b.length && a.every((v, i) => v === b[i]);

function findLite(nam) {
  const top = nam.metadata || {};
  if (nam.architecture === 'SlimmableContainer') {
    const subs = [...nam.config.submodels].sort((a, b) => a.max_value - b.max_value);
    for (const s of subs) {
      const m = s.model;
      if (m.architecture === 'WaveNet' && m.config.layers[0].channels === 3) return [m, top];
    }
    throw new NamError('Kein 3-Kanal-Teilmodell (A2-Lite) in diesem Container');
  }
  if (nam.architecture === 'WaveNet') return [nam, top];
  throw new NamError(`Unsupported architecture "${nam.architecture}" (A2 / SlimmableContainer required)`);
}

function checkLite(m) {
  const c = m.config, errs = [];
  if (c.layers.length !== 1) throw new NamError('Expected exactly one layer array');
  const l = c.layers[0];
  if (l.channels !== 3 || (l.bottleneck ?? 3) !== 3) errs.push('Kanaele/Bottleneck != 3');
  if (l.input_size !== 1 || l.condition_size !== 1) errs.push('Input-/Condition-Groesse != 1');
  if (!same(l.kernel_sizes, A2_K)) errs.push('Kernelgroessen weichen ab');
  if (!same(l.dilations, A2_D)) errs.push('Dilations weichen ab');
  for (const a of l.activation || []) {
    if (a.type !== 'LeakyReLU' || Math.abs((a.negative_slope ?? 0) - 0.01) > 1e-7) { errs.push('Activation is not LeakyReLU(0.01)'); break; }
  }
  const h = l.head || {};
  if (h.out_channels !== 1 || h.kernel_size !== 16 || !h.bias) errs.push('Head != 3->1 K16 mit Bias');
  if (l.head1x1 && l.head1x1.active) errs.push('head1x1 aktiv');
  if (l.layer1x1 && l.layer1x1.active === false) errs.push('layer1x1 inaktiv');
  for (const [k, v] of Object.entries(l)) if (k.endsWith('_film') && v && v.active) errs.push(`${k} aktiv`);
  if ((l.gating_mode || []).some((g) => g !== 'none')) errs.push('Gating verwendet');
  if ((l.groups_input ?? 1) !== 1 || (l.groups_input_mixin ?? 1) !== 1) errs.push('Gruppierte Faltungen');
  if (m.weights.length !== NWEIGHTS_LITE) errs.push(`${m.weights.length} Gewichte, erwartet ${NWEIGHTS_LITE}`);
  if (Math.round(m.sample_rate ?? 48000) !== 48000) errs.push(`Samplerate ${m.sample_rate} != 48000`);
  if (errs.length) throw new NamError('Not an A2-Lite model: ' + errs.join('; '));
}

/** text: contents of the .nam file. Returns {name, weights: Float32Array, loudness, trimDb}. */
export function parseNam(text, fallbackName = 'Model') {
  let nam;
  try { nam = JSON.parse(text); } catch { throw new NamError('Not a valid .nam file (JSON)'); }
  const [m, top] = findLite(nam);
  checkLite(m);
  const meta = { ...top, ...(m.metadata || {}) };
  const loud = typeof meta.loudness === 'number' ? meta.loudness : null;
  const TARGET = -20, MAXTRIM = 24;
  const trimDb = loud === null ? 0 : Math.max(-MAXTRIM, Math.min(MAXTRIM, TARGET - loud));
  const name = String(meta.name || fallbackName).replace(/\.nam$/i, '');
  return { name, weights: Float32Array.from(m.weights), loudness: loud, trimDb };
}
