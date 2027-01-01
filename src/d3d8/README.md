# Direct3D 8

This experimental frontend adapts [DXVK’s D3D8 implementation](https://github.com/doitsujin/dxvk/tree/e4fd172b13c2c78a533c186617ec9895e20eae51/src/d3d8).
The rectangle copy code also draws on [DXVK’s D3D9 bridge](https://github.com/doitsujin/dxvk/blob/e4fd172b13c2c78a533c186617ec9895e20eae51/src/d3d9/d3d9_bridge.cpp).
The [original zlib/libpng notice](../../docs/licenses/dxvk.txt) credits Philip Rebohle, Joshua Ashton, Robin Kertels and Jeffrey Ellison.

The DLL wraps Mullion’s public D3D9 interfaces and uses Mullion’s COM, logging and configuration helpers.
DXVK’s private D3D9 compatibility hooks are unavailable here. For example, partial render-target readbacks
use a full D3D9 readback followed by a CPU copy of the requested rectangles.

The window test [d3d8_triangle](../../tests/d3d8/d3d8_triangle.cpp) covers fixed-function and shader drawing,
readback, presentation and reset. It does not establish application compatibility or Wine test parity.
