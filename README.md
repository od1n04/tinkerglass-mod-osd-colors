# OSD Colors

A [tinkerglass](https://github.com/tinkerglass-org/tinkerglass) mod for the DJI Goggles 3 that colours the
goggles' **own** white OSD text (battery, bitrate, timer and more): rainbow, neon or fire strips, or one colour.

> **Status: experimental.** Tested on a computer against a stand-in UI library.
> **Not yet tested on goggles.** Update this line after the first test on a device.

| Setting | Values |
|---|---|
| Colour | Off, Rainbow, Neon, Fire, Pink, Cyan, Green, Orange |
| Strip width | 12 to 96 px |

Both apply live, the next time the UI redraws a text. The flight controller's overlay is not touched; the OSD Fonts mod does that.

## How it works

DJI draws the readouts as Embedded Wizard text views in the `DuFontOSDFontSize22/26/32/38` faces. Their glyphs
hold coverage only, so a font cannot bring colour; the colour belongs to the text view.

- `EwLoadResource` is interposed to remember the font objects of those four faces.
- `ViewsText_Draw` is interposed. A white text in one of those faces is drawn in vertical strips by narrowing the
  clip. The view's colour is set for each strip and put back before the function returns.

## Safety

- Only white text is changed. DJI's yellow and red warnings keep their colour.
- No offsets are hard-coded. They are measured once on a text view of the mod's own, through DJI's setters
  (`ViewsText_OnSetColor`, `ViewsText_OnSetFont`) and with `process_vm_readv`, which fails instead of crashing.
  If a symbol is missing or a result is not clear, the mod stays off and logs why.
- It writes no files, starts no program and touches no hardware, radio or partition.

## Test

`test/run.sh <tinkerglass checkout>` (Linux, C compiler). It covers the strips, partial redraws, the live switch,
other fonts, warning colours, and a UI without the needed functions.

## Origin

Written with the help of an AI assistant (Claude). License: AGPL-3.0-or-later, see [LICENSE](LICENSE).
