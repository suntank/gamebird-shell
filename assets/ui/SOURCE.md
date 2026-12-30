# UI background

`systemback.png` is copied unchanged from the user-supplied Pixel TFT theme's
`art/systemback.png`. GameBird Shell scales it to fill its 240×240 menus, with
white labels and blue controls. See [the original theme credits and artwork
license](../system-art/SOURCE.md) (attribution, share alike, noncommercial use).

## Tweetrix

`Tweetrix.png` is the original 35×28 transparent sprite from the Game Bird
website (`src/img/Tweetrix.png`). The copies in PySnake and Hungry Hatchling
are byte-for-byte identical. This is Game Bird artwork, separate from Pixel TFT.

CMake embeds the PNG in the shell so the kit uses the same sprite without
the optional theme. The menu header, setup screens, Nest, Game Bird system
and missing covers all use this artwork. Replace this file and rebuild to
update the sprite. The header's blink and wing animation use its pixel layout.

## Game Bird boot splash

`splash.png` is the original, unchanged artwork supplied by the Game Bird
project owner for the boot splash. It is separate from the Pixel TFT theme
wallpaper above; the theme's attribution and licence do not describe this
image.

`../boot/splash.rgb565` is generated from that PNG by
`tools/prepare-boot-splash.py`: the complete image is fitted to 240×240 with
nearest-neighbour sampling and encoded as row-major, little-endian RGB565.
The raw asset is committed so the console does not need Pillow or a PNG decoder
to display it during early boot. Regenerate it from the repository root with:

```sh
python3 tools/prepare-boot-splash.py assets/ui/splash.png assets/boot/splash.rgb565
```

Pillow is a developer-only requirement for that command. Add `--check` to
verify the committed asset without changing it.

## Menu wallpaper cache

`systemback.rgb565` contains the exact 240×240 pixels produced by the shell's
PNG decoder for `systemback.png`, with the same artwork credits and license.
The last four bytes hold a little-endian CRC32 of the PNG followed by those
pixels. If either file changes, the shell can fall back to decoding the PNG.

Regenerate on a little-endian development machine from the checkout root.

```sh
cmake --build build --target pack_wallpaper
./build/pack_wallpaper assets/ui/systemback.png
```
