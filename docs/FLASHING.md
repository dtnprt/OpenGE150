# Flashing OpenGE150 (no debug probe needed)

## First installation on an original GE150
**Follow the step-by-step guide: https://dtnprt.github.io/OpenGE150/guide.html** (source: `editor/guide.html`).

In short: start update mode, connect, "Install OpenGE150". The page brings both images and writes both chips in one session; they are
checked (SHA-256, boot header, vector tables) before anything is erased. Only the way back needs Mooer's download.

The USB-MIDI updates below do **not** work on the original firmware, they need OpenGE150 to be running already. The installer in the
browser has so far only been tested against a simulated device; the same write sequence from a Python script has been used on a real one.

## What gets flashed where
| Chip | Part | How | Safe because |
|---|---|---|---|
| GD32 (UI) | application at 0x08004000 | update mode (HID), editor section "Install OpenGE150 / update mode" or `re/tools/update_protocol.py --flash-gd32` | the bootloader (0x08000000-0x3FFF) is never written; update mode is always reachable |
| GD32 (UI) | application at 0x08004000, **already running OpenGE150 v0.16 or newer** | USB-MIDI, editor section "UI firmware (GD32) over USB" or `tools/ogtool.py gd32update` | the image is stored in a staging area (0x08040000) and checked (CRC32, vector table) first; a RAM routine copies it; the bootloader is never written, update mode stays as rescue |
| GD32 + RT1052 | both firmwares | update mode (HID), editor "Install OpenGE150" | images and boot header are checked first; the bootloader is never written, so it can be repeated |
| i.MX RT1052 (DSP) | firmware at 0x60000000, **OpenGE150 already running on both chips** | USB-MIDI, editor section "RT firmware" or `tools/ogtool.py fwupdate` | the image is written to a staging area first; the device checks length, CRC32, boot header and vector table before it installs it |
| RT1052 | model/IR pack | USB-MIDI, editor section "Library" | separate flash area, checked by CRC |

Update mode (GD32): switch off, hold **both foot switches**, switch on. USB-B shows up as `0483:5703`.

## Going back to the original Mooer firmware
You need the original download from Mooer (it is not distributed here).
Editor -> "Install OpenGE150 / update mode" -> connect -> "Choose Mooer download and restore original". The editor finds the package inside the
ZIP, EXE, DMG or MR you pick (`editor/js/extract.js`); it only reads it locally. By default both chips are restored (this removes the
OpenGE150 DSP firmware and the model pack); untick the DSP option to restore only the UI firmware.

## Good to know
- **DSP v0.2 has a new boot header.** DSP v0.1 and older refuse it over USB (error -7, boot header differs). Install once through update mode; after that USB updates work again.
- **Update mode also erases the model pack.** The RT part of the Mooer update channel clears the user area; the device then uses the built-in demo pack (DSP v0.3 or newer) until you upload yours again. Flashing only the GD32 part (`--flash-gd32`) leaves it alone, as do the USB-MIDI updates.
- **One update session per power-up.** After a finished (or aborted) session the bootloader does not accept a new one until the
  device is switched off and on again in update mode. A flash attempt that "hangs" at the erase step usually just needs this.
- **Update mode writes the DSP flash independently of the DSP firmware.** If the DSP firmware is broken (for example after an
  interrupted SWD flash), restoring the original `.mr` or flashing a good image through update mode brings the device back.
- A broken DSP firmware can also make SWD unreachable ("No core discovered"); it works again once the flash holds a valid image.

## Tested
- GD32 flashing through update mode: many times on a real device.
- RT update through USB-MIDI (stage, verify, install): real device, image CRC and an independent SWD readback identical.
- Broken RT images (wrong CRC, changed boot header, bad vector table, too short) are rejected before anything is erased.
- Full round trip on a real device: original `MOOER_GE150.mr` V1.3.8 restored through update mode (UI + DSP, byte-identical DSP
  flash by SWD readback), then OpenGE150 flashed back (UI + DSP in one session, DSP readback identical).
- Browser flasher protocol: simulated device (`node editor/test/update_test.mjs`), frames compared with the Python tool.
