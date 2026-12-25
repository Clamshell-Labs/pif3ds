#!/bin/sh
# Builds the website into build/site. Needs Node, and emcc (emsdk) for the web converter.
#   site/build.sh && python3 -m http.server -d build/site
# SITE_ART  folder with the pictures listed in site/README.md (default: site/art, never committed)
# SITE_REPO the GitHub address the page links to
# SITE_URL  the address the site will have: link previews need the picture's full address
set -e
cd "$(dirname "$0")/.."
art=${SITE_ART:-site/art}
repo=${SITE_REPO:-https://github.com/clamshell-labs/pif3ds}
url=${SITE_URL:-https://clamshell-labs.github.io/pif3ds}
out=build/site
command -v emcc >/dev/null || { echo "emcc not found: install emsdk (docs/WEB_CONVERTER.md)"; exit 1; }
missing=$(grep -rhoE 'art/[a-z0-9_]+\.(png|webp|jpg)' site/index.html | sort -u | while read -r f; do [ -f "$art/${f#art/}" ] || echo "$f"; done)
[ -f "$art/phone/game.webp" ] || missing="$missing phone/"
[ -z "$missing" ] || { echo "Missing pictures in $art (site/README.md):" $missing; exit 1; }

rm -rf $out && mkdir -p $out/art $out/fonts $out/model $out/convert build/webobj
(cd site && npm ci --silent)
site/node_modules/.bin/esbuild site/viewer.js --bundle --minify --format=esm --outfile=$out/viewer.js --log-level=warning
site/node_modules/.bin/esbuild site/main.js site/phone.js site/style.css --minify --outdir=$out --log-level=warning
cp -r "$art"/*.png "$art"/*.webp "$art"/*.jpg "$art"/phone $out/art/
cp site/clam.svg site/qr.svg $out/
cp site/model/* $out/model/
cp site/fonts/* $out/fonts/
cp site/node_modules/@fontsource-variable/nunito/files/nunito-latin-wght-normal.woff2 $out/fonts/nunito.woff2
cp site/node_modules/@fontsource-variable/nunito/LICENSE $out/fonts/nunito-LICENSE.txt
cp -r site/convert/ui site/convert/convert.css site/convert/convert.js site/convert/worker.js $out/convert/
cp assets/ui/fusion_lab/pattern_dna_tile.png $out/convert/ui/pattern.png
sed "s#__REPO__#$repo#g;s#__SITE__#$url#g" site/index.html > $out/index.html
sed "s#__REPO__#$repo#g;s#__SITE__#$url#g" site/convert/index.html > $out/convert/index.html
sed "s#__SLUG__#${repo#https://github.com/}#" site/convert/version.html > $out/convert/version.html

# The converter itself, as WebAssembly. No threads: they need headers that GitHub Pages can't send.
flags="-std=c++17 -O3 -Wall -Wextra -fno-exceptions -fno-rtti -Isrc -sUSE_ZLIB=1"
embuilder build zlib >/dev/null 2>&1
ls site/convert/web_main.cpp src/convert/*.cpp src/audio/decoder.cpp src/core/inflate.cpp src/core/crc32.cpp |
  xargs -P "$(nproc)" -I{} sh -c 'o=build/webobj/$(basename {} .cpp).o; [ "$o" -nt {} ] && [ -z "$(find src/convert src/audio src/core -name "*.h" -newer "$o")" ] || emcc '"$flags"' -c {} -o "$o"'
em++ -O3 build/webobj/*.o -o $out/convert/converter.js -sUSE_ZLIB=1 -lworkerfs.js \
  -sENVIRONMENT=worker -sMODULARIZE=1 -sEXPORT_NAME=PifConverter -sFORCE_FILESYSTEM=1 \
  -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=2GB -sSTACK_SIZE=8MB \
  -sEXPORTED_RUNTIME_METHODS=ccall,FS,WORKERFS,HEAPU8
du -sh $out
