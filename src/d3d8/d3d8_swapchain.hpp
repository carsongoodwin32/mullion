// Adapted for Mullion from DXVK e4fd172b, src/d3d8. See docs/licenses/dxvk.txt.
#pragma once

#include "d3d8_device_child.hpp"
#include "d3d8_surface.hpp"

namespace mullion {

  bool IsFullWindowPresent(d3d9::IDirect3DSwapChain9* chain,
                           const RECT* src, const RECT* dst, HWND window);

  using D3D8SwapChainBase = D3D8DeviceChild<d3d9::IDirect3DSwapChain9, IDirect3DSwapChain8>;
  class D3D8SwapChain final : public D3D8SwapChainBase {

  public:

    D3D8SwapChain(
            D3D8Device*                      pDevice,
            D3DPRESENT_PARAMETERS*           pPresentationParameters,
            Com<d3d9::IDirect3DSwapChain9>&& pSwapChain);

    HRESULT STDMETHODCALLTYPE Present(const RECT *src, const RECT *dst, HWND hWnd, const RGNDATA *dirtyRegion) final;

    HRESULT STDMETHODCALLTYPE GetBackBuffer(
        UINT                BackBuffer,
        D3DBACKBUFFER_TYPE  Type,
        IDirect3DSurface8** ppBackBuffer) final;

  private:

    std::vector<Com<D3D8Surface, false>> m_backBuffers;

  };

}
