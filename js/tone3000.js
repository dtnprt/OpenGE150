// TONE3000 API in the browser: OAuth 2.0 with PKCE, select-tone flow. Documentation: https://www.tone3000.com/api
const BASE = 'https://www.tone3000.com/api/v1';
const b64url = (buf) => btoa(String.fromCharCode(...new Uint8Array(buf))).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
const rand = (n) => b64url(crypto.getRandomValues(new Uint8Array(n)));

export const getClientId = () => localStorage.getItem('t3k_client_id') || '';
export const setClientId = (v) => localStorage.setItem('t3k_client_id', v.trim());
const redirectUri = () => location.origin + location.pathname;

export async function startSelect(clientId) {
  if (!clientId) throw new Error('Bitte zuerst den TONE3000-Client-ID (Publishable Key) eintragen');
  const verifier = rand(48), state = rand(16);
  const challenge = b64url(await crypto.subtle.digest('SHA-256', new TextEncoder().encode(verifier)));
  sessionStorage.setItem('t3k_verifier', verifier); sessionStorage.setItem('t3k_state', state);
  const q = new URLSearchParams({ client_id: clientId, redirect_uri: redirectUri(), response_type: 'code', code_challenge: challenge, code_challenge_method: 'S256', state, prompt: 'select_tone', format: 'nam', architecture: '2', gears: 'amp_amp-cab_pedal' });
  location.href = `${BASE}/oauth/authorize?${q}`;
}

/** Handle the return from TONE3000. Returns null if the page was not opened from there, else {toneId, token}. */
export async function handleCallback() {
  const p = new URLSearchParams(location.search);
  if (!p.has('state') || !sessionStorage.getItem('t3k_state')) return null;
  history.replaceState(null, '', location.pathname);
  if (p.get('state') !== sessionStorage.getItem('t3k_state')) throw new Error('TONE3000: state mismatch (possible CSRF attempt)');
  if (p.get('canceled') === 'true' || !p.get('code') || !p.get('tone_id')) return { canceled: true };
  const r = await fetch(`${BASE}/oauth/token`, {
    method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body: new URLSearchParams({ grant_type: 'authorization_code', code: p.get('code'), code_verifier: sessionStorage.getItem('t3k_verifier'), redirect_uri: redirectUri(), client_id: getClientId() }),
  });
  if (!r.ok) throw new Error(`TONE3000-Anmeldung fehlgeschlagen (${r.status})`);
  const j = await r.json();
  sessionStorage.removeItem('t3k_state'); sessionStorage.removeItem('t3k_verifier');
  return { toneId: p.get('tone_id'), token: j.access_token };
}

const auth = (t) => ({ headers: { Authorization: `Bearer ${t}` } });
export async function listModels(toneId, token) {
  const r = await fetch(`${BASE}/models?tone_id=${encodeURIComponent(toneId)}&architecture=2`, auth(token));
  if (!r.ok) throw new Error(`TONE3000: model list not available (${r.status})`);
  return (await r.json()).data || [];
}
export async function getTone(toneId, token) {
  const r = await fetch(`${BASE}/tones/${encodeURIComponent(toneId)}`, auth(token));
  return r.ok ? r.json() : null;
}
/** Load the .nam file (text). Fails if the file server does not allow CORS; then pick the file manually. */
export async function downloadModel(url, token) {
  let r = await fetch(url, auth(token)).catch(() => null);
  if (!r || !r.ok) r = await fetch(url).catch(() => null);
  if (!r || !r.ok) throw new Error('The download from the TONE3000 file server was blocked by the browser. Please download the .nam file from the website and add it here with "Add model".');
  return r.text();
}
