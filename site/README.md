# The website

A static site: the launch page, and the converter running in the browser (`convert/`,
[how it works](../docs/WEB_CONVERTER.md)). It needs no server code and loads nothing from other sites. The one
request that leaves it is `convert/version.html`, which asks GitHub for the newest version number.

## Build

```sh
. /path/to/emsdk/emsdk_env.sh     # emcc, for the converter
site/build.sh                     # needs Node; writes build/site
python3 -m http.server -d build/site
```

`SITE_REPO` sets the GitHub address the links point to. All links inside the site are relative, so it
works at a domain's root or in a folder.

## Files

| Path | What it is |
|---|---|
| `index.html`, `style.css`, `main.js` | The launch page, the scroll story and the feature menu |
| `clam.svg` | The Clamshell Labs logo, as the browser tab icon. The page has the same drawing inline. |
| `qr.svg` | QR code for `releases/latest/download/pif3ds.cia`, so it always gets the newest release. It holds the full address: if the repository moves, make it again with `segno --error l --no-error-boost`. |
| `viewer.js` | The 3DS and DNA Splicer in 3D (three.js) |
| `phone.js`, `phone-frames.js` | The same scene for phones, played from pictures, and the script that makes them |
| `share-image.js` | Makes the picture that link previews show |
| `model/` | Their models. **Not covered by the repository's license:** see `model/LICENSE.txt`. The 3DS is non-commercial, so the site can't have ads or paid downloads. |
| `convert/` | The web converter: page, web worker, and `web_main.cpp` around `src/convert` |
| `fonts/` | PIF Sans and PIF Label, the converter page's own pixel fonts. The launch page uses Nunito (npm). |

## Pictures (never committed)

Screenshots show Infinite Fusion's art, so `site/art` is ignored by git, like all game data. The build
stops and names any picture that is missing. The published site does include them, so say "no game files in the code",
not "in the repo", if the built site lives in a branch here. Point `SITE_ART` at a folder that has them:

- `logo.png` game logo (`make home-menu-art` fetches the source)
- `home.png` HOME Menu's bottom screen at 640x480
- `title_*`, `game_*`, `fuse_*`, `pick_*`, `party_*`, `fly_*`, `char_*`: emulator screenshots,
  `_top.png` 400x240 and `_bot.png` 320x240, at 1x
- `converter.png` the web converter, ready to convert
- `phone/` the 3DS opening, frame by frame, for phones: `node site/phone-frames.js` makes them from a finished
  build. Run it again when the 3D scene or its screens change.
- `share-battle.jpg` the picture apps show for a link to the site: `node site/share-image.js` makes it from a
  finished build. Give it a new name when it changes, as apps keep old ones.
- `st0.webp` to `st4.webp` stills of the 3DS closed, opening, on the HOME Menu, on the title screen
  and in the game, for browsers without WebGL
