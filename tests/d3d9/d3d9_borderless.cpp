// d3d9.borderless keeps the requested fullscreen mode visible to the application, while the window covers
// the adapter's desktop. Leaving fullscreen returns the window and cursor to the application.
#include "d3d9_check.hpp"
#include <d3d9.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

int
main() {
  unsigned wrong = 0;
  auto expect = [&](bool ok, const char *what) {
    if (!ok) {
      printf("wrong: %s\n", what);
      ++wrong;
    }
  };

  ComPtr<IDirect3D9> d3d;
  d3d.Attach(Direct3DCreate9(D3D_SDK_VERSION));
  HWND window = CreateWindowA("static", "d3d9_borderless", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 80, 80, 320, 240,
                              nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
  MONITORINFO monitor{};
  monitor.cbSize = sizeof(monitor);
  RECT saved{}, clip{}, rect{};
  if (!d3d || !window || !GetMonitorInfoW(d3d->GetAdapterMonitor(0), &monitor) || !GetWindowRect(window, &saved) ||
      !GetClipCursor(&clip))
    return 1;
  // Cursor capture follows the final window position on the window thread.
  auto wait_for_clip = [&](const RECT &expected) {
    const auto start = GetTickCount64();
    do {
      MSG message{};
      while (PeekMessageW(&message, window, WM_TIMER, WM_TIMER, PM_REMOVE))
        DispatchMessageW(&message);
      if (GetClipCursor(&rect) && EqualRect(&rect, &expected))
        return true;
      MsgWaitForMultipleObjects(0, nullptr, FALSE, USER_TIMER_MINIMUM, QS_TIMER);
    } while (GetTickCount64() - start < 1000);
    return false;
  };
  const LONG style = GetWindowLongW(window, GWL_STYLE);
  const LONG exstyle = GetWindowLongW(window, GWL_EXSTYLE);
  D3DPRESENT_PARAMETERS params{};
  params.hDeviceWindow = window;
  params.BackBufferWidth = monitor.rcMonitor.right - monitor.rcMonitor.left;
  params.BackBufferHeight = monitor.rcMonitor.bottom - monitor.rcMonitor.top;
  params.BackBufferFormat = D3DFMT_X8R8G8B8;
  params.SwapEffect = D3DSWAPEFFECT_DISCARD;
  ComPtr<IDirect3DDevice9> device;
  CHECK(d3d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING, &params, &device));
  auto check_window = [&] {
    expect(GetWindowRect(window, &rect) && EqualRect(&rect, &monitor.rcMonitor), "window does not cover the desktop");
    expect(!(GetWindowLongW(window, GWL_STYLE) & WS_OVERLAPPEDWINDOW), "window still has a frame");
    expect(!(GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_TOPMOST), "window is topmost");
  };
  check_window();
  CHECK(device->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff205070, 1.0f, 0));
  CHECK(device->Present(nullptr, nullptr, nullptr, nullptr));
  SendMessageW(window, WM_ACTIVATEAPP, FALSE, 0);
  expect(device->TestCooperativeLevel() == D3D_OK && !IsIconic(window), "focus loss interrupted presentation");
  expect(GetClipCursor(&rect) && EqualRect(&rect, &clip), "focus loss left the cursor confined");
  SendMessageW(window, WM_ACTIVATEAPP, TRUE, 0);
  if (GetForegroundWindow() == window) {
    expect(wait_for_clip(monitor.rcMonitor), "cursor was not confined on activation");
    SetCursor(LoadCursorA(nullptr, IDC_ARROW));
    SendMessageW(window, WM_SETCURSOR, WPARAM(window), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
    expect(!GetCursor(), "client cursor reappeared");
    SetCursor(LoadCursorA(nullptr, IDC_ARROW));
    SendMessageW(window, WM_MOUSEMOVE, 0, 0);
    expect(!GetCursor(), "captured pointer remained visible after motion");

    BYTE keys[256]{};
    if (GetKeyboardState(keys)) {
      const BYTE control = keys[VK_CONTROL], shift = keys[VK_SHIFT];
      keys[VK_CONTROL] = keys[VK_SHIFT] = 0x80;
      SetKeyboardState(keys);
      SendMessageW(window, WM_KEYDOWN, 'M', 0);
      expect(GetClipCursor(&rect) && EqualRect(&rect, &clip) && GetCursor(), "shortcut did not release the mouse");
      SendMessageW(window, WM_KEYDOWN, 'M', 1u << 30);
      expect(GetCursor() != nullptr, "repeating the shortcut recaptured the mouse");
      SendMessageW(window, WM_KEYDOWN, 'M', 0);
      keys[VK_CONTROL] = control;
      keys[VK_SHIFT] = shift;
      SetKeyboardState(keys);
      expect(wait_for_clip(monitor.rcMonitor) && !GetCursor(),
             "shortcut did not recapture the mouse");
    }
  }

  params.BackBufferWidth = 800;
  params.BackBufferHeight = 600;
  CHECK(device->Reset(&params));
  check_window();
  if (GetForegroundWindow() == window) {
    expect(GetClipCursor(&rect) && EqualRect(&rect, &clip), "Reset did not release the old native clip");
    RECT small{monitor.rcMonitor.left, monitor.rcMonitor.top, monitor.rcMonitor.left + 800, monitor.rcMonitor.top + 600};
    expect(ClipCursor(&small), "could not simulate a game clipping to the render size");
    CHECK(device->Present(nullptr, nullptr, nullptr, nullptr));
    expect(wait_for_clip(monitor.rcMonitor), "a later render-sized clip survived Present");
    CHECK(device->Reset(&params));
    ClipCursor(nullptr);
    CHECK(device->Present(nullptr, nullptr, nullptr, nullptr));
    expect(wait_for_clip(monitor.rcMonitor), "a later release survived Present");
    CHECK(device->Reset(&params));
    SendMessageW(window, WM_ACTIVATEAPP, FALSE, 0);
    Sleep(2 * USER_TIMER_MINIMUM);
    MSG pending{};
    while (PeekMessageW(&pending, window, WM_TIMER, WM_TIMER, PM_REMOVE))
      DispatchMessageW(&pending);
    CHECK(device->Present(nullptr, nullptr, nullptr, nullptr));
    expect(GetClipCursor(&rect) && EqualRect(&rect, &clip), "background frame recaptured the cursor");
    SendMessageW(window, WM_ACTIVATEAPP, TRUE, 0);
    SetWindowPos(window, nullptr, 80, 80, 640, 480, SWP_NOZORDER | SWP_NOACTIVATE);
    RECT moved{};
    GetWindowRect(window, &moved);
    expect(wait_for_clip(moved), "clip did not follow the moved client area");
    const auto &r = monitor.rcMonitor;
    SetWindowPos(window, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    CHECK(device->Present(nullptr, nullptr, nullptr, nullptr));
    expect(wait_for_clip(monitor.rcMonitor), "clip was not refreshed after the window resized");
  }
  params.BackBufferWidth = 640;
  params.BackBufferHeight = 480;
  CHECK(device->Reset(&params));
  check_window();
  D3DDISPLAYMODE mode{};
  CHECK(device->GetDisplayMode(0, &mode));
  expect(!params.Windowed && mode.Width == 640 && mode.Height == 480, "lost the requested presentation mode");
  auto check_restored = [&] {
    expect(GetWindowRect(window, &rect) && EqualRect(&rect, &saved), "original window rectangle was not restored");
    expect(GetWindowLongW(window, GWL_STYLE) == style && GetWindowLongW(window, GWL_EXSTYLE) == exstyle,
           "original window styles were not restored");
    expect(GetClipCursor(&rect) && EqualRect(&rect, &clip), "cursor confinement outlived the borderless window");
  };
  params.Windowed = TRUE;
  CHECK(device->Reset(&params));
  check_restored();
  params.Windowed = FALSE;
  CHECK(device->Reset(&params));
  check_window();
  device.Reset();
  check_restored();
  DestroyWindow(window);
  printf("%s: %u wrong results\n", wrong ? "failed" : "passed", wrong);
  return wrong != 0;
}
