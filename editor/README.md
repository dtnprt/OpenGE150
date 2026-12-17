# OpenGE150 Editor

**Online: https://dtnprt.github.io/OpenGE150/** (Chrome or Edge; deployed from this folder with `tools/deploy_pages.sh`).

Statische Webseite (keine Installation, kein Build). Spricht per **WebMIDI-SysEx** mit dem Gerät (`OpenGE150 MIDI`).

```
cd <Projektordner>     # dort liegt auch demo/
python3 -m http.server 8000
# Chrome oder Edge: http://localhost:8000/editor/
```
WebMIDI mit SysEx braucht Chrome/Edge und `localhost` oder HTTPS; der Browser fragt nach der Berechtigung.

- **Spielen:** Modell, Verstärker, Gate, Cab ein/aus, Volume-Pedal, Pegelanzeigen In/Out.
- **Bibliothek:** `.nam` (nur NAM A2-Lite, andere werden mit Begründung abgelehnt) und `.wav`-IRs hinzufügen, ordnen, benennen, "Auf Gerät laden".
  Die Liste bleibt im Browser (localStorage). Die Firmware liefert keine Modelle mit; "Demo laden" nimmt `demo/`.
- **TONE3000:** OAuth 2.0 mit PKCE (Select-Tone-Flow). Eigenen Publishable Key unter "TONE3000-Zugang" eintragen und die Seitenadresse als Redirect-URL bei TONE3000 hinterlegen.
  Ob der Datei-Download (`model_url`) im Browser freigegeben ist, ist ungeprüft; sonst die `.nam` manuell laden.

Tests (Node): `node editor/test/pack_test.mjs` (Paket byteidentisch zu `tools/make_pack.py`), `node editor/test/sim_test.mjs` (Protokoll gegen simuliertes Gerät).
Protokoll: `docs/EDITOR_PROTOCOL.md`.

- **Geraet-Einstellungen (SysEx 16/17):** EQ, CAB R, Pedal-Ziel, MIDI (Kanal, PC senden/empfangen, CC), Grossanzeige, Cab-Simulation global, Tuner mit Anzeige im Browser; "Store settings" schreibt sie in den Flash. Benoetigt GD32 v0.20.
- **Firmware:** RT und GD32 per USB-MIDI (Abschnitte "RT firmware" und "UI firmware (GD32) over USB"); Update-Modus (WebHID) nur als Rettungsweg.
