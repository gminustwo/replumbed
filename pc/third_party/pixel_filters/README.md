# DS texture filters

Open **Video → Upscaling filter** with F1. Nearest Neighbor is the game's
default. F2 cycles through the six choices and Shift+F2 switches between the
last filter and Nearest Neighbor. **Exclude HUD and text** defaults to on.

## Sources

CMake embeds the GLSL shaders. The preset files document the settings used
by the original shaders. License notices are included with the shaders.

* Nearest Neighbor uses the existing renderer without an upscaling pass.
* Scale2x applies the [original rules](https://www.scale2x.it/algorithm)
  to RGBA texels.
* MMPX 2× comes from Morgan McGuire and Mara Gagiu's
  [paper and sample code](https://jcgt.org/published/0010/02/04/),
  `supplement/code/data-files/MMPX.glc` (see MMPX-LICENSE.txt).
  The OpenGL 3.3 adaptation uses a fragment per output pixel in place of
  a compute invocation per input pixel, preserving the four pixel rules.
* HQ2x uses [Halphon's GLSL shader](https://github.com/libretro/glsl-shaders/blob/4e970d4c16a9ea46ae3426d9c339a47326d85082/hqx/shader-files/hq2x-halphon.glsl).
  It interpolates premultiplied color and alpha with the same weights.
* ScaleFX 3× uses [Sp00kyFox's five passes](https://github.com/libretro/glsl-shaders/blob/4e970d4c16a9ea46ae3426d9c339a47326d85082/scalefx/scalefx.glslp).
  Passes 0 and 1 use floating-point render targets.
* ScaleFX 9× follows the separate [Libretro Slang preset](https://github.com/libretro/slang-shaders/blob/b928704cf8fc74e815509045270bcdbbfce24b29/edge-smoothing/scalefx/scalefx-9x.slangp).
  It uses Sp00kyFox's 2016 shaders in shaders/old twice, with nearest
  sampling and RGBA8 targets. The GLSL 3.3 ports adapt the vertex inputs
  and uniform bindings. The original atlas replaces the stock copy pass.
  Pass 7 differs from pass 3 only in the reference texture, so both use
  the same shader with the corresponding stage input. Each stage triples
  the size. The existing 3× option still uses the newer five-pass version.

## Integration

The renderer decodes background layers, full sprites and 3D textures into
padded atlases before composition. It keeps the original sampling path for
unsupported surfaces or entries that do not fit. The game keeps control of
priority, lighting, blending and final display size.

Protection keeps the world map's 2D labels and the stage's pause menu sharp
while filtering the scenery behind them. It also skips the touch screen,
tagged HUD pieces, other menus and messages. The DS has no general text tag.
Unmarked lettering embedded in level art can still be filtered. The PC
interface is always drawn separately.

**HD graphics** (Shift+F1) switches all graphics packs together, including
models. You can still select packs for each category while HD graphics are off.
3D objects follow the coins, blocks and items pack. Switching filters keeps
the same packs and HD setting. Unreplaced DS textures use the selected filter.

Imported models, tiles, sprites and scenery keep their original textures.
The old filter_hd and filter_stats settings are ignored.

To run the smoke test with Pillow installed, use
`python tools/pc/test_pixel_filters.py <exe> <rom>`. It uses a temporary
profile, a native-speed 1280×720 hidden OpenGL window, and a local EU or US ROM.
Add `--models <path.nsmbmodels>` for each local pack with a Mario model to test.
Add `--elements <path.nsmbhd>` for each local ground pack to test mixed HD and DS artwork.
