# Yearlight

A native C Pebble watchface: sunlight and the Moon moving across a location-centered
1 px globe (Natural Earth 1:50m), with year stars, sky battery indicator, large clock,
date, local weather, and a day/night progress ruler with rain forecast spans.

**[Get it on the Pebble Appstore](https://apps.repebble.com/d58b889bab2c41cdb5a1b267)**

Bug reports and ideas are welcome in [Issues](https://github.com/alechudson/yearlight/issues).

### What it shows

- **1 px location-centered globe:** Natural Earth 1:50m (`400×200`) coastlines projected with integer fixed-point math, shaded per pixel (dithered on 1-bit B&W screens), with your location pin, sub-solar Sun marker, and sub-lunar Moon marker. Land bits for the current place are checksummed and persisted across relaunches.
- **Year stars & sky indicators:** One star lights per day of the year (four season stars in accent color), with a battery glyph + percentage in the sky (quiet until ≤ 20% or charging) and a subtle Bluetooth-disconnected indicator.
- **Solar progress ruler & rain forecast:** A 1 px hairline tracks sunrise → sunset or sunset → next sunrise across midnight. Forecast wet hours thicken to 3 px bars in the same ink, with the now-dot and its paper halo drawn on top.
- **Settings (phone app):** Fahrenheit/Celsius, 5 themes (Classic, All black, All white, Gray, Black & gray), battery visibility (`Always` / `Low & charging` / `Off`), toggles for Moon, rain ruler, BT disconnect icon, and BT disconnect vibration (respects Quiet Time), plus optional fixed city or `lat, lon` override.
- `!` marks stale weather (≥ 2 h). Missing solar endpoints leave the ruler unfilled with `--:--` labels.

The phone requests yesterday through tomorrow's solar events and hourly precipitation,
so a fresh launch before dawn can locate the start of the night and show upcoming rain
without guessing.

No branding chrome — just the planet, the time, and the sky where you are.

The on-watch and store name is **Yearlight** (`displayName` in `package.json`).
The UUID is unchanged so an already-installed build updates in place.

## Appstore

Live at <https://apps.repebble.com/d58b889bab2c41cdb5a1b267>. To ship an update,
bump `version` in `package.json`, then:

```sh
pebble clean && pebble publish --is-published --no-gif-all-platforms \
  --release-notes "What changed"
```

`pebble clean` matters: an incremental build can keep a stale `appinfo.json`
version. `--no-gif-all-platforms` keeps the time-lapse GIF on the listing instead
of replacing it with a one-minute capture.

### Store preview GIFs

`store/yearlight-emery.gif` (200 × 228) and `store/yearlight-gabbro.gif` (260 × 260)
show all five themes (Classic, All black, All white, Gray, Black & gray) with the
1 px 1:50m globe, Moon/Sun markers, battery indicator, and rain-on-the-ruler.

## Building & running

```sh
pebble build                          # build for all 6 targetPlatforms
pebble install --emulator emery       # install on the emery emulator
pebble install --phone <ip>           # install to a paired phone
```

## Target platforms

Built as a native Pebble C app (~43–45 KB RAM footprint; 10 KB world mask loaded from
flash only on location change):

- **emery** (Pebble Time 2, 200 × 228, color)
- **gabbro** (Pebble Round 2, 260 × 260, color round)
- **basalt** (Pebble Time / Time Steel, 144 × 168, color)
- **chalk** (Pebble Time Round, 180 × 180, color round)
- **diorite** (Pebble 2, 144 × 168, 1-bit B&W dithered)
- **flint** (Pebble 2 Duo, 144 × 168, 1-bit B&W dithered)

```sh
pebble install --emulator gabbro
pebble screenshot --emulator gabbro screenshot_gabbro.png
```

## Stability checks

```sh
node --test tests/*.cjs       # C99 core + phone pkjs test suite
pebble build                  # compile all 6 platform binaries + pkjs bundle
pebble install --emulator emery
pebble screenshot --emulator emery screenshot_emery.png
```

Host-side tests exercise the C99 core (`src/c/yearlight_core.c`) and phone JS
(`src/pkjs/index.js`); they do not replace emulator runs or paired-phone testing.
The solar and lunar positions are approximations, not navigation or astronomical instruments.

## Project layout

```
src/c/main.c                   Pebble watchface UI, framebuffer renderer, and services
src/c/yearlight_core.c         Pure C99 solar/lunar math, 1 px globe, CSV/rain parser, persist chunks
src/c/yearlight_core.h         Core types, preference flags, and declarations
src/c/assets.h                 Per-platform star tables, weather/moon icons, mask hash
src/c/worldmask.c              Host-test 400×200 Natural Earth 1:50m land mask
resources/worldmask.bin        Flash resource 400×200 Natural Earth 1:50m land mask
src/pkjs/index.js              PebbleKit JS: Open-Meteo fetch, rain spans, settings, geocoding
scripts/gen_globe.py           Natural Earth 1:50m rasterizer -> worldmask.c + worldmask.bin
package.json                   Project metadata (UUID, platforms, permissions, resources)
wscript                        Build rules
```

## Documentation

Full SDK docs and tutorials: <https://developer.repebble.com>

## Credits

Inspired by Ren Gianforte's [Day and Night Earth](https://apps.repebble.com/day-and-night-earth-watchface_530bd23d3add7beccc0001e3) watchface ([source](https://github.com/rengianforte/pebble-day-night)). This is a separate implementation, not a fork.

[Weather data by Open-Meteo.com](https://open-meteo.com/) (CC BY 4.0). Globe geography is made with [Natural Earth](https://www.naturalearthdata.com/) 1:50m. Solar position follows [NOAA GML](https://gml.noaa.gov/grad/solcalc/) calculations; lunar coordinates follow Meeus, *Astronomical Algorithms* (ch. 47).

Full notices and contributors are in [CREDITS.md](CREDITS.md).
