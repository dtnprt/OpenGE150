# OpenGE150

Open firmware for the **Mooer GE150** guitar multi-effects pedal, which has two chips: an i.MX RT1052 (DSP) and a GD32F103 (display and controls).

- **DSP (RT1052):** Neural Amp Modeler **A2-Lite** (bit-exact port of NeuralAmpModelerCore), noise gate, 4-band amp EQ, stereo cabinet IR (FIR), level meters and CPU-load report.
- **UI (GD32):** graphical display, 32 presets, USB-MIDI (program change / CC, send and receive, see the [manual](https://dtnprt.github.io/OpenGE150/manual.html) and the [MIDI list](https://dtnprt.github.io/OpenGE150/midi.html)), volume pedal, large preset view.
- **Web editor** (`editor/`, Chrome or Edge, WebMIDI/WebHID): edit presets, load NAM models and cabinet IRs (also from TONE3000), update both chips over USB.
- No debug probe needed: the web editor installs both chips through the device's update mode. **[Installation guide](https://dtnprt.github.io/OpenGE150/guide.html)**. See `docs/FLASHING.md` for how the chips are updated and how to go back to the original firmware.

> **Status: experimental.** It runs on the author's device. Flashing can make a device unusable. Read `docs/FLASHING.md` first and **back up your device's QSPI flash** before changing anything.

## What is not included
- No Mooer firmware, models or IRs. You need your own copy of the original firmware package (for going back) and your own flash backup.
- No third-party amp captures or IRs. The DSP firmware contains only a small demo pack (`demo/`: `A2.nam` from NeuralAmpModelerCore, MIT, license text next to it, and our own synthetic cabinet IR). It is used until you load your own models with the editor.

## Building the DSP firmware
```
./setup.sh                                  # ARM toolchain, Python packages
cd firmware && make                         # build/ge150_nam_test.bin
cd ../firmware_gd32 && make                 # build/ge150_gd32_padded.bin
cd .. && tools/make_webfw.py                # copy both into the web editor (editor/firmware/)
```
The boot header (`firmware/src/boot_header.c`) is our own, written from the NXP reference manual and the flash data sheet. It has no DCD, so the SDRAM on the board stays unused.

## Layout
`firmware/` DSP firmware (no vendor SDK) | `firmware_gd32/` UI firmware | `editor/` web editor | `tools/` command line tools (`ogtool.py`, pack builder) |
`nam/` NAM core development and reference tests | `docs/` hardware, protocols, flashing | `demo/` demo pack | `re/tools/update_protocol.py` update-mode client

## License
MIT, see `LICENSE`. Third-party parts: `THIRD_PARTY_NOTICES.md`. "Mooer" and "GE150" are trademarks of their owners; this project is not affiliated with Mooer.
