# OSD Colors

A [tinkerglass](https://github.com/tinkerglass-org/tinkerglass) mod for the DJI Goggles 3 that colours the
goggles' **own** white OSD text (battery, bitrate, timer and more): rainbow, neon or fire strips, or one colour.



| Setting | Values |
|---|---|
| Colour | Off, Rainbow, Neon, Fire, Pink, Cyan, Green, Orange |
| Strip width | 12 to 96 px |
| Dynamic alerts *(0.2.0)* | On, Off |
| Bitrate warning, critical *(0.2.0)* | orange at 25 Mbps or less, red at 15 Mbps or less |
| Latency warning, critical *(0.2.0)* | orange at 35 ms or more, red at 50 ms or more |
| Battery alerts *(0.2.0)* | Off, On; orange at 30 % or less, red at 15 % or less |

All apply live. The flight controller's overlay is not touched; the OSD Fonts mod does that.

## Dynamic alerts

> **Coming in the next version, 0.2.0.** Not part of the current release 0.1.2. It is still to be tested on goggles and
> will be released in the new year.

Bitrate and latency turn orange or red when they cross a limit, also with the colour off. With Rainbow, Fire and
Orange, which contain those colours themselves, an alert is drawn in strips of the alert colour and white.

- **An aid only.** Keep watching DJI's own warnings.
- Not confirmed on goggles yet: the mod reads value and unit from one text ("25 Mbps"). If DJI draws them as two texts,
  no alert appears. The log lists each kind of text with a number once per start, digits replaced by 0.
- Battery alerts are off by default: a text does not say what its percentage is of, so any other one can turn red too.
- A bitrate of 0 is taken as no link, not as an alert.

## How it works

DJI draws the readouts as Embedded Wizard text views in the `DuFontOSDFontSize22/26/32/38` faces. Their glyphs
hold coverage only, so a font cannot bring colour; the colour belongs to the text view.

- `EwLoadResource` is interposed to remember the font objects of those four faces.
- `ViewsText_Draw` is interposed. A white text in one of those faces is drawn in vertical strips by narrowing the
  clip. The view's colour is set for each strip and put back before the function returns.
- `CoreRoot__DoesNeedUpdate` is interposed only to learn the UI's root group. When a setting changes, the mod asks for
  one redraw of the screen, on the UI's thread (`ui_post` of core.display).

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

Dynamic alerts by [Mick51](https://github.com/Mick51). Written with the help of an AI assistant (Claude). License: AGPL-3.0-or-later, see [LICENSE](LICENSE).
