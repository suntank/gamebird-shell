# Game Bird menu and boot artwork

The shell draws its own menu background. See the
[console artwork notice](../system-art/SOURCE.md) for the separate
illustrations and historical Pixel TFT attribution.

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
project owner for the boot splash.

`../boot/splash.rgb565` is generated from that PNG by
`tools/prepare-boot-splash.py`. The complete image is fitted to 240×240 with
nearest-neighbour sampling and encoded as row-major, little-endian RGB565.
The raw asset is committed so the console does not need Pillow or a PNG decoder
to display it during early boot. Run this command from the repository root to regenerate it.

```sh
python3 tools/prepare-boot-splash.py assets/ui/splash.png assets/boot/splash.rgb565
```

Pillow is a developer-only requirement for that command. Add `--check` to
verify the committed asset without changing it.

## Optional developer wallpaper

Developers can use a local `assets/ui/systemback.png` to test custom
wallpapers. The kit excludes both that file and its optional RGB565 cache.
The cache holds 240×240 pixels followed by a little-endian CRC32 of the PNG
and pixels. If the checksum fails the shell decodes the PNG.

To create a cache for your local PNG, run these commands on a little-endian
development machine.

```sh
cmake --build build --target pack_wallpaper
./build/pack_wallpaper assets/ui/systemback.png
```
