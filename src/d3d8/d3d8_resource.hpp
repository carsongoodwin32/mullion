// Adapted for Mullion from DXVK e4fd172b, src/d3d8. See docs/licenses/dxvk.txt.
#pragma once

#include "d3d8_device_child.hpp"
#include "../util/com/com_private_data.hpp"

namespace mullion {

  template <typename D3D9, typename D3D8>
  class D3D8ResourceBase : public D3D8DeviceChild<D3D9, D3D8> {

  public:

    D3D8ResourceBase(D3D8Device* pDevice, D3DPOOL Pool, Com<D3D9>&& Object)
      : D3D8DeviceChild<D3D9, D3D8>(pDevice, std::move(Object))
      , m_pool                     ( Pool )
      { }

    HRESULT STDMETHODCALLTYPE SetPrivateData(
            REFGUID     refguid,
      const void*       pData,
            DWORD       SizeOfData,
            DWORD       Flags) final {
      HRESULT hr;

      if (Flags & D3DSPD_IUNKNOWN) {
        if(unlikely(SizeOfData != sizeof(IUnknown*)))
          return D3DERR_INVALIDCALL;

        IUnknown* unknown = const_cast<IUnknown*>(reinterpret_cast<const IUnknown*>(pData));
        hr = m_privateData.setInterface(refguid, unknown);
      } else {
        hr = m_privateData.setData(refguid, SizeOfData, pData);
      }

      if (unlikely(FAILED(hr)))
        return D3DERR_INVALIDCALL;

      return D3D_OK;
    }

    HRESULT STDMETHODCALLTYPE GetPrivateData(
            REFGUID     refguid,
            void*       pData,
            DWORD*      pSizeOfData) final {
      if (!pSizeOfData)
        return pData ? D3DERR_INVALIDCALL : D3DERR_NOTFOUND;

      // D3D8 preserves the caller's buffer size when the key is missing.
      UINT size = pData ? *pSizeOfData : 0;
      HRESULT hr = m_privateData.getData(refguid, &size, pData);
      if (hr == DXGI_ERROR_NOT_FOUND)
        return D3DERR_NOTFOUND;
      if (FAILED(hr) && hr != DXGI_ERROR_MORE_DATA)
        return D3DERR_INVALIDCALL;

      *pSizeOfData = size;
      return hr == DXGI_ERROR_MORE_DATA ? D3DERR_MOREDATA : D3D_OK;
    }

    HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID refguid) final {
      HRESULT hr = m_privateData.setData(refguid, 0, nullptr);

      if (unlikely(FAILED(hr)))
        return D3DERR_INVALIDCALL;

      return D3D_OK;
    }

  protected:
    const D3DPOOL m_pool;

  private:
    ComPrivateData m_privateData;
  };

  // Surfaces and volumes have private data but no IDirect3DResource8 vtable or priority.
  template <typename D3D9, typename D3D8>
  class D3D8Resource : public D3D8ResourceBase<D3D9, D3D8> {
  public:
    using D3D8ResourceBase<D3D9, D3D8>::D3D8ResourceBase;

    DWORD STDMETHODCALLTYPE SetPriority(DWORD priority) final {
      DWORD old = m_priority;
      if (this->m_pool == D3DPOOL_MANAGED)
        m_priority = priority;
      return old;
    }

    DWORD STDMETHODCALLTYPE GetPriority() final {
      return m_priority;
    }

    IUnknown* GetInterface(REFIID riid) override {
      if (riid == __uuidof(IDirect3DResource8))
        return this;
      return D3D8ResourceBase<D3D9, D3D8>::GetInterface(riid);
    }

  private:
    DWORD m_priority = 0;
  };
}
