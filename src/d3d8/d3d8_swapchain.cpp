// Adapted for Mullion from DXVK e4fd172b, src/d3d8. See docs/licenses/dxvk.txt.
#include "d3d8_swapchain.hpp"

namespace mullion {

  // UT2004 passes explicit full rectangles on a windowed DISCARD chain.
  // D3D9 requires null rectangles here. Only substitute them when equivalent.
  bool IsFullWindowPresent(d3d9::IDirect3DSwapChain9* chain,
                           const RECT* src, const RECT* dst, HWND window) {
    d3d9::D3DPRESENT_PARAMETERS params;
    if (FAILED(chain->GetPresentParameters(&params)) || !params.Windowed
        || params.SwapEffect != d3d9::D3DSWAPEFFECT_DISCARD)
      return false;

    RECT buffer = { 0, 0, LONG(params.BackBufferWidth), LONG(params.BackBufferHeight) };
    if (src && !EqualRect(src, &buffer))
      return false;

    RECT client;
    return !dst || (GetClientRect(window ? window : params.hDeviceWindow, &client)
                 && EqualRect(dst, &client));
  }

  D3D8SwapChain::D3D8SwapChain(
          D3D8Device*                      pDevice,
          D3DPRESENT_PARAMETERS*           pPresentationParameters,
          Com<d3d9::IDirect3DSwapChain9>&& pSwapChain)
    : D3D8SwapChainBase(pDevice, std::move(pSwapChain)) {
    m_backBuffers.resize(pPresentationParameters->BackBufferCount);
  }

  HRESULT STDMETHODCALLTYPE D3D8SwapChain::Present(const RECT *src, const RECT *dst, HWND hWnd, const RGNDATA *dirtyRegion) {
    if ((src || dst) && !dirtyRegion && IsFullWindowPresent(GetD3D9(), src, dst, hWnd))
      src = dst = nullptr;

    return GetD3D9()->Present(src, dst, hWnd, dirtyRegion, 0);
  }

  HRESULT STDMETHODCALLTYPE D3D8SwapChain::GetBackBuffer(
      UINT                BackBuffer,
      D3DBACKBUFFER_TYPE  Type,
      IDirect3DSurface8** ppBackBuffer) {
    if (unlikely(ppBackBuffer == nullptr))
      return D3DERR_INVALIDCALL;

    // Same logic as in D3D8Device::GetBackBuffer
    if (BackBuffer >= m_backBuffers.size())
      return D3DERR_INVALIDCALL;
    if (!m_backBuffers[BackBuffer]) {
      Com<d3d9::IDirect3DSurface9> pSurface9;
      HRESULT res = GetD3D9()->GetBackBuffer(BackBuffer, static_cast<d3d9::D3DBACKBUFFER_TYPE>(Type), &pSurface9);
      if (unlikely(FAILED(res)))
        return res;

      m_backBuffers[BackBuffer] = new D3D8Surface(GetParent(), D3DPOOL_DEFAULT, std::move(pSurface9));
    }

    *ppBackBuffer = m_backBuffers[BackBuffer].ref();

    return D3D_OK;
  }

}
