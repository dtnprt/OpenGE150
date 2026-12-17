# OpenGE150

Open firmware for the **Mooer GE150** guitar multi-effects pedal, which has two chips: an i.MX RT1052 (DSP) and a GD32F103 (display and controls).

- **DSP (RT1052):** Neural Amp Modeler **A2-Lite** (bit-exact port of NeuralAmpModelerCore), noise gate, 4-band amp EQ, stereo cabinet IR (FIR), level meters and CPU-load report.
- **UI (GD32):** graphical display, 32 presets, USB-MIDI (program change / CC, send and receive), volume pedal, large preset view.
- **Web editor** (`editor/`, Chrome or Edge, WebMIDI/WebHID): edit presets, load NAM models and cabinet IRs (also from TONE3000), update both chips over USB.
- No debug probe needed once the first flash is done. See `docs/FLASHING.md` for how the chips are updated and how to go back to the original firmware.

> **Status: experimental.** It runs on the author's device. Flashing can make a device unusable. Read `docs/FLASHING.md` first and **back up your device's QSPI flash** before changing anything.

## What is not included
- No Mooer firmware, models or IRs. You need your own copy of the original firmware package (for going back) and your own flash backup.
- No NAM models or IRs. `demo/` has a demo pack (`A2.nam` from NeuralAmpModelerCore, MIT, and a synthetic cabinet IR). Use the editor to load your own.

## Building the DSP firmware
```
./setup.sh                                  # ARM toolchain, Python packages
tools/extract_boot_header.py qspi_backup.bin  # first 8 KB of YOUR device's original flash (FlexSPI config, SDRAM setup)
cd firmware && make                         # build/ge150_nam_test.bin
cd ../firmware_gd32 && make                 # build/ge150_gd32_padded.bin
```
The boot header belongs to the hardware of your device and is therefore not part of this repository.

## Layout
`firmware/` DSP firmware (no vendor SDK) | `firmware_gd32/` UI firmware | `editor/` web editor | `tools/` command line tools (`ogtool.py`, pack builder) |
`nam/` NAM core development and reference tests | `docs/` hardware, protocols, flashing | `demo/` demo pack | `re/tools/update_protocol.py` update-mode client

## License
MIT, see `LICENSE`. Third-party parts: `THIRD_PARTY_NOTICES.md`. "Mooer" and "GE150" are trademarks of their owners; this project is not affiliated with Mooer.
