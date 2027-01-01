// Adapted for Mullion from DXVK e4fd172b, src/d3d8. See docs/licenses/dxvk.txt.
#pragma once

#include "d3d8_include.hpp"
#include "d3d8_options.hpp"
#include "d3d8_resource.hpp"

namespace mullion {

  template <typename D3D9, typename D3D8>
  class D3D8Buffer : public D3D8Resource<D3D9, D3D8> {

  public:

    D3D8Buffer(
            D3D8Device*     pDevice,
            Com<D3D9>&&     pBuffer,
            D3DPOOL         Pool,
            DWORD           Usage,
            UINT            Length)
      : D3D8Resource<D3D9, D3D8> (pDevice, Pool, std::move(pBuffer))
      , m_usage                  (Usage)
      , m_length                 (Length) {
      m_options = this->GetParent()->GetOptions();
    }

    HRESULT STDMETHODCALLTYPE Lock(
            UINT   OffsetToLock,
            UINT   SizeToLock,
            BYTE** ppbData,
            DWORD  Flags) final {

      auto lock = this->GetParent()->LockDevice();
      if (!ppbData)
        return D3DERR_INVALIDCALL;
      *ppbData = nullptr;

      // D3D8 permits nested buffer locks. Reuse the underlying mapping only
      // within its range and access rights. D3D9 commits on the final unlock.
      if (m_locks) {
        if (OffsetToLock < m_offset || OffsetToLock > m_end ||
            (SizeToLock ? SizeToLock > m_end - OffsetToLock : m_end != m_length) ||
            (m_readOnly && !(Flags & D3DLOCK_READONLY)) || m_locks == UINT_MAX)
          return D3DERR_INVALIDCALL;
        *ppbData = m_data + (OffsetToLock - m_offset);
        ++m_locks;
        return D3D_OK;
      }

      if (unlikely(m_options->forceLegacyBuffers &&
                !((m_usage & D3DUSAGE_DYNAMIC) && (m_usage & D3DUSAGE_WRITEONLY))))
        Flags &= ~D3DLOCK_DISCARD;

      HRESULT hr = this->GetD3D9()->Lock(OffsetToLock, SizeToLock, reinterpret_cast<void**>(ppbData), Flags);
      if (SUCCEEDED(hr)) {
        m_data = *ppbData;
        m_offset = OffsetToLock;
        m_end = SizeToLock ? OffsetToLock + SizeToLock : m_length;
        m_readOnly = Flags & D3DLOCK_READONLY;
        m_locks = 1;
      }
      return hr;
    }

    HRESULT STDMETHODCALLTYPE Unlock() final {
      auto lock = this->GetParent()->LockDevice();
      if (!m_locks)
        return D3DERR_INVALIDCALL;
      if (--m_locks)
        return D3D_OK;
      m_data = nullptr;
      return this->GetD3D9()->Unlock();
    }

    void STDMETHODCALLTYPE PreLoad() final {
      this->GetD3D9()->PreLoad();
    }

  protected:

    const D3D8Options* m_options = nullptr;
    const DWORD        m_usage   = 0;

  private:
    const UINT m_length;
    BYTE* m_data = nullptr;
    UINT m_offset = 0;
    UINT m_end = 0;
    UINT m_locks = 0;
    bool m_readOnly = false;

  };

  using D3D8VertexBufferBase = D3D8Buffer<d3d9::IDirect3DVertexBuffer9, IDirect3DVertexBuffer8>;
  class D3D8VertexBuffer : public D3D8VertexBufferBase {

  public:

    D3D8VertexBuffer(
            D3D8Device*                         pDevice,
            Com<d3d9::IDirect3DVertexBuffer9>&& pBuffer,
            D3DPOOL                             Pool,
            DWORD                               Usage,
            UINT                                Length);

    D3DRESOURCETYPE STDMETHODCALLTYPE GetType() final;

    HRESULT STDMETHODCALLTYPE GetDesc(D3DVERTEXBUFFER_DESC* pDesc) final;

  };

  using D3D8IndexBufferBase = D3D8Buffer<d3d9::IDirect3DIndexBuffer9, IDirect3DIndexBuffer8>;
  class D3D8IndexBuffer final : public D3D8IndexBufferBase {

  public:

    D3D8IndexBuffer(
            D3D8Device*                        pDevice,
            Com<d3d9::IDirect3DIndexBuffer9>&& pBuffer,
            D3DPOOL                            Pool,
            DWORD                              Usage,
            UINT                               Length);

    D3DRESOURCETYPE STDMETHODCALLTYPE GetType() final;

    HRESULT STDMETHODCALLTYPE GetDesc(D3DINDEXBUFFER_DESC* pDesc) final;

  };

}
