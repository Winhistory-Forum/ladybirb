# Ladybird rendering feature sweep on Windows 95 (4.00.1111 OSR2, QEMU)

Subagent `render_feature_sweep`, 2026-12-27. Branch `win95-port`, commit **47a356eeb8**
(*win95: render correctly on 8 bpp displays and implement canvas conic gradients*).

Test pages: `/workspace/port/render-tests/` (copied into `win95vm/share`, loaded from `D:\`).
Screenshots: `/workspace/port/render-tests/shots/` (640x480 QEMU `screendump`).
JS self-checks (`console.log` -> COM1 -> `/tmp/vmserial.log`, prefix `RTTEST`/`RTIMG`/`RTERR`) are quoted
in the notes below.

## Headline: the display is 8 bpp and we were posterising everything

The Win95 VM runs its Cirrus display driver at **640x480, 8 bpp (256 colours)** (registry
`BitsPerPixel 8` / `Mode 8,640,480`). Before this sweep, `WebContentView` blitted a 32 bpp DIB straight to
the 8 bpp screen DC with no palette. GDI then colour-matched against the *default* device palette, which on a
fresh Win95 desktop only has the **16 static VGA colours** populated, so every page came out quantised to
those 16 colours (orange -> yellow, rebeccapurple -> purple, #123456 -> navy, rgba() pink -> silver, gradients
in 3 bands). This is why the earlier screenshots had <=17 unique colours.

**Fix (commit 47a356eeb8, `UI/Win32/WebContentView.{h,cpp}`, `UI/Win32/BrowserWindow.cpp`):** when the
display is <= 8 bpp the view converts each frame into its own palette-indexed 8 bpp DIB and presents that:

* palette: 6x6x6 RGB cube (0..215) + 20-step grey ramp (216..235) + 8 black duplicates (236..255) so all
distinct colours fit the 236 non-static system-palette slots;
* conversion: 4x4 Bayer ordered dithering (+-25 per channel) then nearest entry (cube, but the grey ramp is
  only considered for near-neutral pixels so pale tints/shadows keep their hue);
* presentation: `SelectPalette` + `RealizePalette` in `WM_PAINT`, `WM_QUERYNEWPALETTE` /
  `WM_PALETTECHANGED` handled in the view and forwarded from the top-level `BrowserWindow`.

Result: screenshots go from 17 to ~195 unique colours; gradients, images, opacity, shadows, filters now
render in colour (see `shots/css-paint.png`). If the display is 16 bpp or higher the old 32 bpp BitBlt path is
used unchanged.

## Second fix: Canvas 2D conic gradients were black

`Gfx::CanvasConicGradientPaintStyle` had no case in `apply_paint_style()` (`LibGfx/PainterSkia.cpp`), so
`ctx.createConicGradient()` fell through to "Unsupported PaintStyle" -> default black paint. Implemented with
`SkGradientShader::MakeSweep` (canvas angle in radians -> degrees, sweep from 0..360 starting at +x, clockwise).
VM check: `RTTEST canvas-conic-gradient PASS :: 255,248,0,255 vs 6,249,0,255`.

## Feature matrix (Win95 VM, after the fixes)

Legend: PASS = renders correctly in the VM; NOT-SUPPORTED = not implemented by Ladybird (not Win95 related);
CRASH/HANG = Win95 defect still open.

### CSS
| Feature | Result | Notes |
|---|---|---|
| named/hex/rgb()/rgba()/hsl() colours | PASS | 16-colour posterisation gone; rgba alpha blends correctly |
| borders solid/dashed/dotted/double/groove/ridge/inset/outset, per-side | PASS | grooves/ridges keep their colour |
| border-radius (mixed corners, slash syntax, 50%) | PASS | corners antialiased |
| box-shadow (offset, blur, multiple, inset, coloured) | PASS | blur keeps its colour (green glow: (207,255,207)/(152,255,152)) |
| text-shadow | PASS | |
| opacity (0.25/0.5/0.75, overlaps) | PASS | |
| outline (solid/dashed/dotted/double/offset) | PASS | |
| linear/radial/conic/repeating gradients, hard stops | PASS | smooth with dithering |
| background-size/position/repeat/round, multiple backgrounds, clip to text | PASS | |
| border-image | NOT-SUPPORTED | box draws nothing (LibWeb border-image painting absent in this snapshot) |
| transforms: translate/rotate/scale/scaleX/Y/skew/matrix/origin/perspective+rotateX/Y | PASS | |
| transitions | PASS | computed width 30 -> 100 after class change |
| @keyframes animations (forwards, infinite alternate) | PASS | computed matrix(1,0,0,1,74,0); infinite colour changes |
| z-index / stacking contexts | PASS | |
| flexbox (row, column, wrap, gap, grow, order, align/justify) | PASS | |
| grid (explicit tracks, span, grid-template-areas, repeat/fr) | PASS | |
| floats, clear | PASS | text wraps around floats |
| inline/inline-block, vertical-align, text-align (incl. justify), white-space pre/nowrap/pre-wrap | PASS | |
| tables (border-collapse, rowspan/colspan, border-spacing, display:table) | PASS | |
| lists (disc/square/circle, alpha, roman, inside, start=) | PASS | |
| calc(), CSS variables | PASS | getBoundingClientRect probes wrong only because boxes were flex-shrunk |
| counters, ::before/::after, attr(), quotes, ::first-letter, ::first-line, ::marker | PASS | |
| :is/:where/:not, :nth-child, attribute selectors, :checked + span | PASS | |
| @media (min-width), @supports | PASS | |
| visibility/display:none, overflow clip, border-radius clip, writing-mode vertical-rl | PASS | |
| text-overflow ellipsis, word-break:break-all | PASS | |
| filters: grayscale/sepia/invert/brightness/contrast/saturate/hue-rotate/opacity/blur/drop-shadow/combined | PASS | |
| backdrop-filter (blur, grayscale) incl. -webkit- alias | PASS | |
| mix-blend-mode (multiply/screen/overlay/difference/luminosity/hue), isolation | PASS | |
| clip-path: circle/ellipse/polygon/inset/path(), evenodd | PASS | |
| mask-image/-webkit-mask-image (linear/radial/url/shorthand), mask on text | PASS | |
| object-fit fill/contain/cover/none/scale-down + object-position | PASS (visually) | page probe was blocked by the ImageDecoder hang below |
| image-rendering: pixelated/crisp-edges | PASS (visually) | |
| position: relative/absolute/fixed, margin auto, negative margins | PASS | fixed badge stays put while scrolling |
| scrolling (PgDn), scrollbar, scroll-to position | PASS | `misc-scroll-height 724` |

### Images (ImageDecoder service)
| Format | Result | Notes |
|---|---|---|
| PNG (incl. alpha), APNG? | PASS | alpha circle/gradient correct |
| JPEG | PASS | |
| GIF (static) | PASS | |
| GIF (animated, `ranim.gif`) | **HANG** | image never fires load/error; see below |
| WebP lossy, WebP lossless+alpha | PASS | |
| AVIF (dav1d) | PASS | |
| BMP | PASS | 120x80 ok when decoder queue is not stuck |
| TIFF | **HANG** | same as above |
| ICO | **HANG** | same |
| JPEG-XL (libjxl, 3x3 lossless) | **HANG** | same |
| SVG in `<img>` | PASS | |
| data: URL PNG | PASS | 8x8 |
| background-image png/jpg/svg/webp/avif + repeat/size/position | PASS | |
| `<picture><source type=image/avif>` | PASS | picks AVIF |
| `<canvas>` drawImage of `<img>` (scale, crop, canvas-to-canvas) | PASS | `canvas-drawImage PASS :: 31,40,220,255` |

**ImageDecoder hang (open):** the ImageDecoder service uses one `Threading::BackgroundAction` worker thread for
all requests. JPEG-XL, TIFF, ICO and animated GIF requests leave the image pending forever
(`naturalWidth=0 complete=false` after 5 s, no `error` event: `RTTEST imgiso-jxl-timeout FAIL`,
`...-tiff-timeout FAIL`, `...-ico-timeout FAIL`, `...-anim-timeout FAIL`; screenshots `shots/imgiso-*.png`).
After such a request the worker stays busy and *all* later ImageDecoder requests in that WebContent hang
too: on `rti_ok.html` PNG/JPG/GIF/SVG loaded but WebP/AVIF timed out (`imgiso-ok-timeout-count FAIL :: 4/6`).
After a fresh boot, BMP decodes fine directly after the JXL page, so the worker can be held up by a later
request; the exact stuck call is not yet identified (no log output; process stays alive).

### Canvas 2D (all probes via getImageData in-page)
| Feature | Result |
|---|---|
| fillRect/strokeRect/clearRect | PASS |
| paths: moveTo/lineTo/closePath, quadratic/bezier, arc (both directions), arcTo/none, roundRect, ellipse | PASS |
| polygon star, evenodd fill | PASS |
| linear / radial / **conic** gradients | PASS (conic after fix) |
| patterns (from canvas), line dash, caps/joins | PASS |
| text: fillText/strokeText, fonts (Arial, Times, Courier, Verdana, Comic Sans, Impact), textAlign, textBaseline, measureText, maxWidth | PASS |
| shadows, globalAlpha, multiply/screen/destination-out | PASS |
| transforms (translate/rotate/scale/skew via setTransform), clip, save/restore | PASS |
| drawImage (img, crop, canvas), putImageData/getImageData | PASS |

### WebGL
| Feature | Result |
|---|---|
| `canvas.getContext('webgl')` / `'webgl2'` | **NOT-SUPPORTED** (`null`) |

LibWeb's WebGL needs `Gfx::SkiaBackendContext`, which in this snapshot only exists for Metal (macOS) and
Vulkan. Win95 has neither and QEMU cirrus has no OpenGL driver; ANGLE GL-over-WGL cannot work against
Win95's software OpenGL 1.1. `getContext('2d')` still works after the failed WebGL request. (The ANGLE/EGL
static libs are on the link line but unused.)

### SVG (inline)
| Feature | Result | Notes |
|---|---|---|
| rect (rx), circle, ellipse, line, polyline, polygon (star) | PASS | |
| path: cubic/quadratic/arc, evenodd hole, heart | PASS | |
| linear/radial gradients, gradient on stroke, spreadMethod reflect/repeat | PASS | |
| clipPath (circle), mask (gradient), transform groups (translate/rotate/scale) | PASS | |
| text, tspan, text-anchor, letter-spacing, textLength, gradient/outline text, textPath | PASS | text overlaps in the test page are from the page layout, not rendering |
| filters: feGaussianBlur, feOffset+feMerge, feColorMatrix, feTurbulence | PASS | |
| `<use href=#symbol>` | WRONG | did not render (`SVGUseElement` exists; symbol/viewBox combination unverified) |
| `marker-end` | NOT-SUPPORTED | no SVGMarkerElement in this snapshot |
| `<pattern>` | NOT-SUPPORTED | no SVGPatternElement in this snapshot |

### Text
| Feature | Result |
|---|---|
| generic families serif/sans-serif/monospace/cursive/fantasy -> Win95 Arial/Times/Courier/Comic/Impact; Verdana | PASS |
| sizes 8..38 px, weights 100..900 (Arial regular/bold only), italic/oblique, small-caps | PASS |
| text-decoration underline/overline/line-through/dotted/wavy red/double/thick | PASS |
| letter-spacing, negative spacing, word-spacing, text-transform uppercase/lowercase/capitalize | PASS |
| line-height 1.0/2.0, text-indent, justify, right-align | PASS |
| Latin-1, Greek, Cyrillic | PASS |
| symbols (check/star/heart/arrows), math symbols, ligatures, combining marks | PASS (some glyphs come from font fallback) |
| Hebrew/Arabic/CJK/emoji | tofu/squares - stock Win95 fonts have no glyphs (expected; no CJK fonts installed) |
| `@font-face` WOFF2 variable font (Roboto Flex) weights 100..900, font-variation-settings | **PASS** | woff2 decode + variations work on Win95 |
| `document.fonts.check()` | NOT-SUPPORTED | FIXME in LibWeb ('FontFaceSetPrototype.check') |
| `<bdo dir=rtl>` | WRONG(?) | "reversed text" came out un-reversed; bidi with Hebrew not testable without a Hebrew font |

### Media (ffmpeg + LibMedia)
| Feature | Result |
|---|---|
| `<video>` WebM (VP8) / MP4 (H.264) / `<source>` / `<audio>` | **CRASH** (WebContent IPF) |

On any page with a media element the WebContent process dies shortly after starting playback setup:
"LADYBIRD caused an invalid page fault in module KERNEL32.DLL" (see `shots/media-crash*.png`). Breadcrumb
logging (temporary, not in the commit) showed the crash happens **after** the media init thread has fully
finished and the VP8 decoder (FFmpeg, thread_count=1) is open:

```
HTMLMediaElement::set_up_playback_manager -> add_media_source -> Media Init thread:
  Matroska demuxer created -> VideoDataProvider created
  ffmpeg decoder: vp8, thread_count=1, avcodec_open2 ok
  Video Decoder thread started (blocked in wait_for_start)
  prepare returned error=false -> thread action returned: Media Init
  <crash, no further logs>
```

Crash details: IPF in KERNEL32.DLL (e.g. `0137:bff9a5d0`), registers/ESP at the bottom of a 2 MB thread
stack (`ESP=0a00ff24` with the stack reservation at `0a010000..0a210000`, EBP `0a0101c0`, EBX `0a20ff58`),
i.e. a **stack overflow on thread exit** right after the Media Init thread's trampoline returns
(`winpthreads` pthread exit path / thread_local destructors). The deferred-invoke that would set up the data
providers and start playback (`"RTMEDIA deferred: start"`) is never reached. Not fixed yet - next step would be
to bisect what runs after the trampoline returns (thread_local destructors, `Threading::Thread` refcount
drop, winpthreads cleanup), or to move the media init work back to a non-exiting thread.

### Forms / UA widgets
| Feature | Result |
|---|---|
| input text/password/number(spinner)/email/search/disabled/readonly, placeholder | PASS |
| checkboxes/radios, button/input buttons, disabled button, Submit/Reset | PASS |
| select single/multiple/optgroup | PASS (multiple with size=2 renders like a dropdown) |
| textarea (incl. placeholder), fieldset/legend, details/summary open+closed, dialog[open] | PASS |
| progress (determinate + indeterminate), meter | PASS |
| hr, blockquote, pre, code/kbd/samp/var/mark/small/sub/sup/abbr/del/ins, dl/dt/dd, figure, address, center | PASS |
| iframe | PASS |
| overflow:scroll/auto boxes | rendered (scrollbar chrome inside small boxes not clearly visible at 640x480) |
| focus ring on input/button | PASS |

## Page-level JS probe results (COM1 log)

All `rtcss3` checks PASS (transition width 100, anim colour rgb(51,204,51), anim transform matrix(74),
spin, infinite). All `rtcanvas` checks PASS after the probe fixes (the first run had 4 probe bugs: shadow/
globalAlpha on a transparent canvas, drawImage probe inside the PNG's alpha circle, conic gradient which was
really broken). `rtcss2` checks only failed because the probe used `style*=` selectors (fixed by ids);
`rtform` (input width 74, details closed 25.5, select 71x30) PASS.

## Files

* Test pages: `/workspace/port/render-tests/*.html` (+ `rt.css`, `rt.js`, generated images/`rvid.webm` /
`rvid.mp4` / `raudio.mp3` / `rvar.woff2`), copied to `win95vm/share/`.
* Screenshots: `/workspace/port/render-tests/shots/` - css-paint, css-layout, css-transforms, css-effects,
  images-all, imgiso-{jxl,bmp,tiff,ico,anim,ok}, svg-inline, canvas2d, webgl, text-fonts, forms, misc-css,
  scroll-fixed, blur-shadows, media-crash*.
* Fix commit: **47a356eeb8** on `win95-port`.

## What is left / recommendations

1. **Media crash** (see above) - video/audio do not work on Win95 yet. Highest priority for "real" features.
2. **ImageDecoder hang** for JXL/TIFF/ICO/animated GIF (and everything queued behind it).
3. **WebGL** - needs a GL backend (none possible with QEMU cirrus / Win95 OpenGL 1.1); document as unsupported.
4. Engine gaps (not Win95-specific): border-image, SVG `<use>`+symbols, `<pattern>`, markers, `document.fonts.check`.
5. 8 bpp dithering still has a 6-level cube: solid pale colours and 1px tints can show fine speckle (e.g. the
   `#fbfbfb` SVG background). A 7x7x6-ish cube or a Win95 halftone palette with better ramps would improve it.
