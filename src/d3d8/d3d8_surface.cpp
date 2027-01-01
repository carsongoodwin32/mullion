// Adapted for Mullion from DXVK e4fd172b, src/d3d8. See docs/licenses/dxvk.txt.
#include "d3d8_surface.hpp"
#include "d3d8_device.hpp"

#include "d3d8_util.hpp"

namespace mullion {

  D3D8Surface::D3D8Surface(
          D3D8Device*                     pDevice,
    const D3DPOOL                         Pool,
          IDirect3DBaseTexture8*          pTexture,
          Com<d3d9::IDirect3DSurface9>&&  pSurface)
    : D3D8SurfaceBase (pDevice, Pool, std::move(pSurface), pTexture) {
  }

  // A surface does not need to be attached to a texture
  D3D8Surface::D3D8Surface(
          D3D8Device*                     pDevice,
    const D3DPOOL                         Pool,
          Com<d3d9::IDirect3DSurface9>&&  pSurface)
    : D3D8Surface (pDevice, Pool, nullptr, std::move(pSurface)) {
  }

  HRESULT STDMETHODCALLTYPE D3D8Surface::GetDesc(D3DSURFACE_DESC* pDesc) {
    if (unlikely(pDesc == nullptr))
      return D3DERR_INVALIDCALL;

    d3d9::D3DSURFACE_DESC desc;
    HRESULT res = GetD3D9()->GetDesc(&desc);
    if (unlikely(FAILED(res)))
      return res;

    ConvertSurfaceDesc8(&desc, pDesc);
    pDesc->Pool = m_pool;

    return D3D_OK;
  }

  HRESULT STDMETHODCALLTYPE D3D8Surface::LockRect(
      D3DLOCKED_RECT* pLockedRect,
      CONST RECT*     pRect,
      DWORD           Flags) {
    if (!pLockedRect)
      return D3DERR_INVALIDCALL;

    // Standalone surfaces and cube faces validate the rectangle and clear
    // the result on failure. 2D texture levels retain the texture lock rules.
    if (!m_container || m_container->GetType() == D3DRTYPE_CUBETEXTURE) {
      *pLockedRect = {};
      if (pRect) {
        d3d9::D3DSURFACE_DESC desc;
        HRESULT hr = GetD3D9()->GetDesc(&desc);
        if (FAILED(hr))
          return hr;
        if (pRect->left < 0 || pRect->top < 0 || pRect->left >= pRect->right ||
            pRect->top >= pRect->bottom || UINT(pRect->right) > desc.Width ||
            UINT(pRect->bottom) > desc.Height)
          return D3DERR_INVALIDCALL;
      }
    }
    return GetD3D9()->LockRect(reinterpret_cast<d3d9::D3DLOCKED_RECT*>(pLockedRect), pRect, Flags);
  }

  HRESULT STDMETHODCALLTYPE D3D8Surface::UnlockRect() {
    return GetD3D9()->UnlockRect();
  }

  // Adapted from DXVK e4fd172b, src/d3d9/d3d9_bridge.cpp. Mullion already implements the GPU transfers
  // on IDirect3DDevice9. Use locks for copies between CPU-accessible surfaces.
  static HRESULT CopyLockedRect(
      d3d9::IDirect3DSurface9* src, const RECT& from,
      d3d9::IDirect3DSurface9* dst, const RECT& to, D3DFORMAT format) {
    const UINT block = IsDXTFormat(format) ? 4 : 1;
    const size_t bytes = size_t(from.right - from.left) / block * GetFormatStride(format);
    if (!bytes)
      return D3DERR_INVALIDCALL;

    d3d9::D3DLOCKED_RECT read, write;
    HRESULT hr = src->LockRect(&read, &from, D3DLOCK_READONLY);
    if (FAILED(hr))
      return hr;
    hr = dst->LockRect(&write, &to, 0);
    if (SUCCEEDED(hr)) {
      const UINT rows = UINT(from.bottom - from.top) / block;
      auto* in = static_cast<const BYTE*>(read.pBits);
      auto* out = static_cast<BYTE*>(write.pBits);
      for (UINT y = 0; y < rows; ++y)
        std::memcpy(out + size_t(y) * write.Pitch, in + size_t(y) * read.Pitch, bytes);
      hr = dst->UnlockRect();
    }
    HRESULT unlocked = src->UnlockRect();
    return FAILED(hr) ? hr : unlocked;
  }

  HRESULT STDMETHODCALLTYPE D3D8Device::CopyRects(
          IDirect3DSurface8* source, const RECT* rects, UINT count,
          IDirect3DSurface8* destination, const POINT* points) {
    D3D8DeviceLock lock = LockDevice();
    if (!source || !destination || source == destination)
      return D3DERR_INVALIDCALL;

    auto* src = static_cast<D3D8Surface*>(source);
    auto* dst = static_cast<D3D8Surface*>(destination);
    if (src->GetParent() != this || dst->GetParent() != this)
      return D3DERR_INVALIDCALL;

    auto* from = src->GetD3D9();
    auto* to = dst->GetD3D9();
    d3d9::D3DSURFACE_DESC a, b;
    if (FAILED(from->GetDesc(&a)) || FAILED(to->GetDesc(&b)) || a.Format != b.Format)
      return D3DERR_INVALIDCALL;
    const auto format = static_cast<D3DFORMAT>(a.Format);
    if (IsDepthStencilFormat(format))
      return D3DERR_INVALIDCALL;

    RECT whole = {0, 0, LONG(a.Width), LONG(a.Height)};
    if (!rects) {
      if (!points) {
        whole.right = LONG(std::min(a.Width, b.Width));
        whole.bottom = LONG(std::min(a.Height, b.Height));
      }
      count = 1;
      rects = &whole;
      points = nullptr;
    }
    auto origin = [&](UINT i) {
      return points ? points[i] : POINT{rects[i].left, rects[i].top};
    };

    // Validate the entire batch before changing the first destination pixel.
    const LONG block = IsDXTFormat(format) ? 4 : 1;
    for (UINT i = 0; i < count; ++i) {
      const RECT& r = rects[i];
      const POINT p = origin(i);
      if (r.left < 0 || r.top < 0 || r.left >= r.right || r.top >= r.bottom ||
          UINT(r.right) > a.Width || UINT(r.bottom) > a.Height || p.x < 0 || p.y < 0 ||
          UINT(p.x) + UINT(r.right - r.left) > b.Width || UINT(p.y) + UINT(r.bottom - r.top) > b.Height ||
          r.left % block || r.top % block || r.right % block || r.bottom % block || p.x % block || p.y % block)
        return D3DERR_INVALIDCALL;
    }

    // GetRenderTargetData requires a single-sample source. Resolve once for
    // the whole batch, then use the same readback path for every rectangle.
    Com<d3d9::IDirect3DSurface9> resolved;
    if (count && a.MultiSampleType != d3d9::D3DMULTISAMPLE_NONE && b.Pool != d3d9::D3DPOOL_DEFAULT) {
      HRESULT hr = GetD3D9()->CreateRenderTarget(a.Width, a.Height, a.Format, d3d9::D3DMULTISAMPLE_NONE,
                                                0, FALSE, &resolved, nullptr);
      if (FAILED(hr))
        return hr;
      hr = GetD3D9()->StretchRect(from, nullptr, resolved.ptr(), nullptr, d3d9::D3DTEXF_NONE);
      if (FAILED(hr))
        return hr;
      from = resolved.ptr();
    }

    Com<d3d9::IDirect3DSurface9> staging;
    const bool readback = a.Pool == d3d9::D3DPOOL_DEFAULT && b.Pool != d3d9::D3DPOOL_DEFAULT;
    const bool managedUpload = a.Pool == d3d9::D3DPOOL_MANAGED && b.Pool == d3d9::D3DPOOL_DEFAULT;
    if (count && (readback || managedUpload)) {
      if (count == 1 && b.Pool == d3d9::D3DPOOL_SYSTEMMEM && a.Width == b.Width && a.Height == b.Height &&
          UINT(rects->right - rects->left) == a.Width && UINT(rects->bottom - rects->top) == a.Height)
        return GetD3D9()->GetRenderTargetData(from, to);

      HRESULT hr = GetD3D9()->CreateOffscreenPlainSurface(
        a.Width, a.Height, a.Format, d3d9::D3DPOOL_SYSTEMMEM, &staging, nullptr);
      if (FAILED(hr))
        return hr;
      if (readback) {
        hr = GetD3D9()->GetRenderTargetData(from, staging.ptr());
        if (FAILED(hr))
          return hr;
        from = staging.ptr();
      }
    }

    for (UINT i = 0; i < count; ++i) {
      const RECT& r = rects[i];
      const POINT p = origin(i);
      RECT target = {p.x, p.y, p.x + (r.right - r.left), p.y + (r.bottom - r.top)};
      HRESULT hr;
      if (b.Pool != d3d9::D3DPOOL_DEFAULT)
        hr = CopyLockedRect(from, r, to, target, format);
      else if (a.Pool == d3d9::D3DPOOL_DEFAULT)
        hr = GetD3D9()->StretchRect(from, &r, to, &target, d3d9::D3DTEXF_NONE);
      else {
        // UpdateSurface only accepts system memory. Stage the requested part
        // of a managed texture without changing its dirty regions.
        if (managedUpload) {
          hr = CopyLockedRect(from, r, staging.ptr(), r, format);
          if (FAILED(hr))
            return hr;
        }
        hr = GetD3D9()->UpdateSurface(managedUpload ? staging.ptr() : from, &r, to, &p);
      }
      if (FAILED(hr))
        return hr;
    }
    return D3D_OK;
  }

}
