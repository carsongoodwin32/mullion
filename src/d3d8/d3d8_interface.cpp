// Adapted for Mullion from DXVK e4fd172b, src/d3d8. See docs/licenses/dxvk.txt.
#include "d3d8_interface.hpp"

#include "d3d8_device.hpp"
#include "d3d8_texture.hpp"

#include <cstring>

namespace mullion {

  D3D8Interface::D3D8Interface()
    : m_d3d9(Com<d3d9::IDirect3D9>::transfer(d3d9::Direct3DCreate9(D3D_SDK_VERSION))),
      m_d3d8Options(Config::getInstance()) {
    if (!m_d3d9)
      throw MTLD3DError("D3D8: Direct3DCreate9 failed");

    m_adapterCount = m_d3d9->GetAdapterCount();
    m_adapterModes.reserve(m_adapterCount);

    for (UINT adapter = 0; adapter < m_adapterCount; adapter++) {
      m_adapterModes.emplace_back();

      // cache adapter modes and mode counts for each d3d9 format
      for (d3d9::D3DFORMAT fmt : ADAPTER_FORMATS) {
        const UINT modeCount = m_d3d9->GetAdapterModeCount(adapter, fmt);
        for (UINT mode = 0; mode < modeCount; mode++) {

          d3d9::D3DDISPLAYMODE display;
          if (SUCCEEDED(m_d3d9->EnumAdapterModes(adapter, fmt, mode, &display)))
            m_adapterModes[adapter].push_back(display);
        }
      }
    }
  }

  HRESULT STDMETHODCALLTYPE D3D8Interface::QueryInterface(REFIID riid, void** ppvObject) {
    if (ppvObject == nullptr)
      return E_POINTER;

    *ppvObject = nullptr;

    if (riid == __uuidof(IUnknown)
     || riid == __uuidof(IDirect3D8)) {
      *ppvObject = ref(this);
      return S_OK;
    }

    Logger::warn("D3D8Interface::QueryInterface: Unknown interface query");
    Logger::warn(str::format(riid));
    return E_NOINTERFACE;
  }

  HRESULT STDMETHODCALLTYPE D3D8Interface::GetAdapterIdentifier(
          UINT Adapter,
          DWORD Flags,
          D3DADAPTER_IDENTIFIER8* pIdentifier) {
    if (unlikely(pIdentifier == nullptr))
      return D3DERR_INVALIDCALL;

    // This flag now has the opposite effect.
    // Either way, WHQLevel will be 1 with Direct3D9Ex
    if (Flags & D3DENUM_NO_WHQL_LEVEL)
      Flags &= ~D3DENUM_WHQL_LEVEL;
    else
      Flags |= D3DENUM_WHQL_LEVEL;

    d3d9::D3DADAPTER_IDENTIFIER9 identifier9;
    HRESULT res = m_d3d9->GetAdapterIdentifier(Adapter, Flags, &identifier9);
    if (unlikely(FAILED(res)))
      return res;

    strncpy(pIdentifier->Driver, identifier9.Driver, MAX_DEVICE_IDENTIFIER_STRING);
    strncpy(pIdentifier->Description, identifier9.Description, MAX_DEVICE_IDENTIFIER_STRING);

    pIdentifier->DriverVersion    = identifier9.DriverVersion;
    pIdentifier->VendorId         = identifier9.VendorId;
    pIdentifier->DeviceId         = identifier9.DeviceId;
    pIdentifier->SubSysId         = identifier9.SubSysId;
    pIdentifier->Revision         = identifier9.Revision;
    pIdentifier->DeviceIdentifier = identifier9.DeviceIdentifier;

    pIdentifier->WHQLLevel = identifier9.WHQLLevel;

    return D3D_OK;
  }

  HRESULT STDMETHODCALLTYPE D3D8Interface::EnumAdapterModes(
          UINT Adapter,
          UINT Mode,
          D3DDISPLAYMODE* pMode) {
    if (Adapter >= m_adapterCount || Mode >= m_adapterModes[Adapter].size() || pMode == nullptr) {
      return D3DERR_INVALIDCALL;
    }

    pMode->Width       = m_adapterModes[Adapter][Mode].Width;
    pMode->Height      = m_adapterModes[Adapter][Mode].Height;
    pMode->RefreshRate = m_adapterModes[Adapter][Mode].RefreshRate;
    pMode->Format      = static_cast<D3DFORMAT>(m_adapterModes[Adapter][Mode].Format);

    return D3D_OK;
  }

  HRESULT STDMETHODCALLTYPE D3D8Interface::CreateDevice(
        UINT Adapter,
        D3DDEVTYPE DeviceType,
        HWND hFocusWindow,
        DWORD BehaviorFlags,
        D3DPRESENT_PARAMETERS* pPresentationParameters,
        IDirect3DDevice8** ppReturnedDeviceInterface) {
    InitReturnPtr(ppReturnedDeviceInterface);

    if (unlikely(ppReturnedDeviceInterface == nullptr))
      return D3DERR_INVALIDCALL;

    HRESULT res = ValidatePresentationParameters(pPresentationParameters);
    if (unlikely(FAILED(res)))
      return res;

    Com<d3d9::IDirect3DDevice9> pDevice9;
    d3d9::D3DPRESENT_PARAMETERS params = ConvertPresentParameters9(pPresentationParameters);
    // CrossOver cannot attach a Metal view to Wine's desktop window. Use
    // Mullion's private presentation window for desktop rendering instead.
    HWND focus = hFocusWindow;
    if (params.Windowed) {
      HWND desktop = GetDesktopWindow();
      if (params.hDeviceWindow == desktop)
        params.hDeviceWindow = nullptr;
      if (focus == desktop)
        focus = nullptr;
    }
    res = m_d3d9->CreateDevice(
      Adapter,
      static_cast<d3d9::D3DDEVTYPE>(DeviceType),
      focus,
      BehaviorFlags,
      &params,
      &pDevice9
    );
    if (unlikely(FAILED(res)))
      return res;

    try {
      *ppReturnedDeviceInterface = ref(new D3D8Device(
        this, std::move(pDevice9),
        DeviceType, hFocusWindow, BehaviorFlags,
        pPresentationParameters
      ));
    } catch (const std::bad_alloc&) {
      return E_OUTOFMEMORY;
    } catch (const MTLD3DError& e) {
      Logger::err(e.message());
      return D3DERR_NOTAVAILABLE;
    }

    return D3D_OK;
  }

  HRESULT D3D8Interface::ValidatePresentationParameters(
        const D3DPRESENT_PARAMETERS* pPresentationParameters) {
    if (unlikely(pPresentationParameters == nullptr))
      return D3DERR_INVALIDCALL;

    // D3DSWAPEFFECT_COPY can not be used with more than one back buffer.
    // This is also technically true for D3DSWAPEFFECT_COPY_VSYNC, however
    // RC Cars depends on it not being rejected.
    if (unlikely(pPresentationParameters->SwapEffect == D3DSWAPEFFECT_COPY
              && pPresentationParameters->BackBufferCount > 1))
      return D3DERR_INVALIDCALL;

    // In D3D8 nothing except D3DPRESENT_INTERVAL_DEFAULT can be used
    // as a flag for windowed presentation.
    if (unlikely(pPresentationParameters->Windowed
              && pPresentationParameters->FullScreen_PresentationInterval != D3DPRESENT_INTERVAL_DEFAULT))
      return D3DERR_INVALIDCALL;

    return D3D_OK;
  }

}
