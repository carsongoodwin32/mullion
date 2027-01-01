// A D3D8 application can load the runtime by ordinal, draw a textured triangle,
// read it back with CopyRects, and present a second frame with a different
// texel. The background must survive outside the triangle.
#include <windows.h>
#include <d3d8.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstring>
#include <initializer_list>

using Microsoft::WRL::ComPtr;

#define CHECK(call)                                                            \
  do {                                                                         \
    HRESULT hr = (call);                                                       \
    if (FAILED(hr)) {                                                          \
      printf("failed: %s at line %d returned %#lx\n", #call, __LINE__,         \
             (unsigned long)hr);                                               \
      return false;                                                            \
    }                                                                          \
  } while (0)

// Copy a rectangle from the shader output to an offset in the previous
// readback. A bad second rectangle must reject the batch before the first
// changes a pixel.
static bool check_copy(IDirect3DDevice8 *device, IDirect3DSurface8 *back,
                       IDirect3DSurface8 *image) {
  const RECT rects[] = {{10, 10, 14, 14}, {62, 62, 66, 66}};
  const POINT points[] = {{50, 50}, {0, 0}};
  if (device->CopyRects(back, rects, 2, image, points) != D3DERR_INVALIDCALL) {
    printf("failed: accepted out-of-bounds rectangle\n");
    return false;
  }
  auto check = [&](DWORD wanted) {
    D3DLOCKED_RECT lock{};
    CHECK(image->LockRect(&lock, nullptr, D3DLOCK_READONLY));
    auto row = reinterpret_cast<const DWORD *>(static_cast<BYTE *>(lock.pBits) +
                                               52 * lock.Pitch);
    DWORD inside = row[52] & 0xffffff, outside = row[54] & 0xffffff;
    CHECK(image->UnlockRect());
    printf("offset copy %06lx outside %06lx\n", inside, outside);
    if (inside != wanted || outside != 0x204060) {
      printf("failed: expected %06lx and 204060\n", wanted);
      return false;
    }
    return true;
  };
  if (!check(0x204060))
    return false;
  CHECK(device->CopyRects(back, rects, 1, image, points));
  return check(0xffff00);
}

static bool check_declaration(IDirect3DDevice8 *device) {
  DWORD handle = 0;
  const DWORD invalid[] = {D3DVSD_STREAM(0), D3DVSD_REG(17, D3DVSDT_FLOAT3),
                           D3DVSD_END()};
  if (device->CreateVertexShader(invalid, nullptr, &handle, 0) !=
      D3DERR_INVALIDCALL) {
    printf("failed: accepted register beyond v16\n");
    return false;
  }
  const DWORD decl[] = {D3DVSD_STREAM(0),
                        D3DVSD_REG(D3DVSDE_POSITION, D3DVSDT_FLOAT3),
                        D3DVSD_END()};
  // mov oPos, v1 reads an input absent from this declaration.
  const DWORD missing[] = {D3DVS_VERSION(1, 1), D3DSIO_MOV, 0xc00f0000,
                           0x90e40001, D3DSIO_END};
  if (device->CreateVertexShader(decl, missing, &handle, 0) !=
      D3DERR_INVALIDCALL) {
    printf("failed: accepted undeclared shader input\n");
    return false;
  }
  CHECK(device->CreateVertexShader(decl, nullptr, &handle, 0));
  DWORD copy[3]{}, size = sizeof(copy);
  CHECK(device->GetVertexShaderDeclaration(handle, copy, &size));
  CHECK(device->DeleteVertexShader(handle));
  if (size != sizeof(decl) || std::memcmp(decl, copy, sizeof(decl))) {
    printf("failed: declaration did not round trip\n");
    return false;
  }
  return true;
}

static bool draw_triangle(IDirect3DDevice8 *device, const void *vertices,
                          UINT stride) {
  CHECK(device->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff204060, 1, 0));
  CHECK(device->BeginScene());
  CHECK(device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, vertices, stride));
  CHECK(device->EndScene());
  return true;
}

static bool set_stages(IDirect3DDevice8 *device) {
  CHECK(device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE));
  CHECK(device->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_TEX1));
  CHECK(device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
  CHECK(device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE));
  CHECK(device->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_POINT));
  CHECK(device->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP));
  DWORD op = 0, address = 0;
  CHECK(device->GetTextureStageState(0, D3DTSS_COLOROP, &op));
  CHECK(device->GetTextureStageState(0, D3DTSS_ADDRESSU, &address));
  if (op != D3DTOP_SELECTARG1 || address != D3DTADDRESS_CLAMP) {
    printf("failed: stage op %lu, address %lu\n", op, address);
    return false;
  }

  return true;
}

static bool check_frame(IDirect3DDevice8 *device, IDirect3DTexture8 *texture,
                        IDirect3DSurface8 *image, DWORD color,
                        bool copy = false) {
  D3DLOCKED_RECT bits{};
  CHECK(texture->LockRect(0, &bits, nullptr, 0));
  for (int y = 0; y != 2; ++y) {
    auto row = reinterpret_cast<DWORD *>(static_cast<BYTE *>(bits.pBits) +
                                         y * bits.Pitch);
    row[0] = color;
    row[1] = 0xff0000ff;
  }
  CHECK(texture->UnlockRect(0));
  ComPtr<IDirect3DTexture8> uploaded;
  if (copy) {
    CHECK(device->CreateTexture(2, 2, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
                                &uploaded));
    ComPtr<IDirect3DSurface8> src, dst;
    CHECK(texture->GetSurfaceLevel(0, &src));
    CHECK(uploaded->GetSurfaceLevel(0, &dst));
    const RECT columns[] = {{0, 0, 1, 2}, {1, 0, 2, 2}};
    CHECK(device->CopyRects(src.Get(), columns, 2, dst.Get(), nullptr));
    texture = uploaded.Get();
  }
  CHECK(device->SetTexture(0, texture));
  struct Vertex {
    float x, y, z, rhw, u, v;
  };
  const Vertex triangle[] = {
      {4, 4, 0.5f, 1, 0, 0}, {60, 4, 0.5f, 1, 1, 0}, {4, 60, 0.5f, 1, 0, 1}};
  if (!draw_triangle(device, triangle, sizeof(Vertex)))
    return false;
  ComPtr<IDirect3DSurface8> back;
  CHECK(device->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &back));
  CHECK(device->CopyRects(back.Get(), nullptr, 0, image, nullptr));
  CHECK(image->LockRect(&bits, nullptr, D3DLOCK_READONLY));
  auto pixel = [&](int x, int y) {
    return reinterpret_cast<const DWORD *>(
               static_cast<const BYTE *>(bits.pBits) + y * bits.Pitch)[x] &
           0xffffff;
  };
  DWORD left = pixel(12, 12), right = pixel(40, 12), outside = pixel(52, 52);
  CHECK(image->UnlockRect());
  printf("triangle %06lx %06lx, background %06lx\n", left, right, outside);
  if (left != (color & 0xffffff) || right != 0x0000ff || outside != 0x204060) {
    printf("failed: expected %06lx 0000ff, background 204060\n",
           color & 0xffffff);
    return false;
  }
  CHECK(device->Present(nullptr, nullptr, nullptr, nullptr));
  CHECK(device->SetTexture(0, nullptr));
  return true;
}

static bool check_shader(IDirect3DDevice8 *device, IDirect3DSurface8 *image,
                         DWORD version, DWORD pixel_version) {
  // mov oPos, v0. Both shader versions must draw the same pixels.
  const DWORD decl[] = {D3DVSD_STREAM(0),
                        D3DVSD_REG(D3DVSDE_POSITION, D3DVSDT_FLOAT4),
                        D3DVSD_END()};
  const DWORD vs[] = {version, D3DSIO_MOV, 0xc00f0000, 0x90e40000, D3DSIO_END};
  const float triangle[][4] = {{-0.875f, 0.875f, 0.5f, 1},
                               {0.875f, 0.875f, 0.5f, 1},
                               {-0.875f, -0.875f, 0.5f, 1}};
  DWORD vertex = 0;
  CHECK(device->CreateVertexShader(decl, vs, &vertex, 0));
  DWORD copy[sizeof(vs) / sizeof(DWORD)]{}, size = sizeof(copy);
  CHECK(device->GetVertexShaderFunction(vertex, copy, &size));
  if (size != sizeof(vs) || std::memcmp(copy, vs, size)) {
    printf("failed: vertex shader %#lx did not round trip\n", version);
    return false;
  }
  CHECK(device->SetVertexShader(vertex));

  // mov r0, c0 must override the texture stages for both ps_1_0 and ps_1_4.
  // Wine d3d8 device.c test_shader checks GetPixelShaderFunction byte for byte.
  // The END in the comment is data and must survive the round trip.
  const DWORD shader[] = {pixel_version, D3DSHADER_COMMENT(1), D3DSIO_END,
                          D3DSIO_MOV, 0x800f0000, 0xa0e40000, D3DSIO_END};
  const float yellow[] = {1, 1, 0, 1};
  DWORD handle = 0;
  CHECK(device->CreatePixelShader(shader, &handle));
  DWORD ps_copy[sizeof(shader) / sizeof(DWORD)]{};
  size = 0;
  CHECK(device->GetPixelShaderFunction(handle, nullptr, &size));
  if (size != sizeof(shader)) {
    printf("failed: pixel shader %#lx returned size %lu\n", pixel_version, size);
    return false;
  }
  CHECK(device->GetPixelShaderFunction(handle, ps_copy, &size));
  if (size != sizeof(shader) || std::memcmp(ps_copy, shader, size)) {
    printf("failed: pixel shader %#lx did not round trip\n", pixel_version);
    return false;
  }
  CHECK(device->SetPixelShader(handle));
  CHECK(device->SetPixelShaderConstant(0, yellow, 1));
  if (!draw_triangle(device, triangle, sizeof(triangle[0])))
    return false;
  ComPtr<IDirect3DSurface8> back;
  CHECK(device->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &back));
  if (!check_copy(device, back.Get(), image))
    return false;
  CHECK(device->Present(nullptr, nullptr, nullptr, nullptr));
  CHECK(device->SetPixelShader(0));
  CHECK(device->DeletePixelShader(handle));
  CHECK(device->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_TEX1));
  CHECK(device->DeleteVertexShader(vertex));
  return true;
}

// INTZ is a depth texture. Bind its surface for depth writes, then
// switch back to sampling the texture.
static bool check_depth(IDirect3D8 *api, IDirect3DDevice8 *device) {
  constexpr auto intz = static_cast<D3DFORMAT>(MAKEFOURCC('I', 'N', 'T', 'Z'));
  CHECK(api->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8,
                               D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_TEXTURE, intz));
  ComPtr<IDirect3DTexture8> texture;
  CHECK(device->CreateTexture(64, 64, 1, D3DUSAGE_DEPTHSTENCIL, intz,
                              D3DPOOL_DEFAULT, &texture));
  ComPtr<IDirect3DSurface8> depth, back;
  CHECK(texture->GetSurfaceLevel(0, &depth));
  CHECK(device->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &back));
  CHECK(device->SetRenderTarget(back.Get(), depth.Get()));
  CHECK(device->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, 0.5f, 0));
  CHECK(device->SetRenderTarget(back.Get(), nullptr));
  CHECK(device->SetTexture(0, texture.Get()));
  CHECK(device->SetTexture(0, nullptr));
  return true;
}

static bool check_locks(IDirect3DDevice8 *device) {
  ComPtr<IDirect3DVertexBuffer8> buffer;
  CHECK(device->CreateVertexBuffer(64, 0, 0, D3DPOOL_MANAGED, &buffer));
  BYTE *outer = nullptr, *inner = nullptr;
  CHECK(buffer->Lock(8, 32, &outer, 0));
  CHECK(buffer->Lock(16, 4, &inner, 0));
  if (inner != outer + 8) {
    printf("failed: nested buffer lock returned a different mapping\n");
    return false;
  }
  inner[0] = 42;
  CHECK(buffer->Unlock());
  CHECK(buffer->Unlock());
  CHECK(buffer->Lock(16, 4, &inner, D3DLOCK_READONLY));
  bool preserved = inner[0] == 42;
  CHECK(buffer->Unlock());
  if (!preserved)
    printf("failed: nested buffer write was lost\n");
  return preserved;
}

static bool check_present_rects(IDirect3DDevice8 *device, D3DPRESENT_PARAMETERS params) {
  RECT source{0, 0, LONG(params.BackBufferWidth), LONG(params.BackBufferHeight)};
  RECT client;
  if (!GetClientRect(params.hDeviceWindow, &client))
    return false;

  CHECK(device->Present(&source, &client, params.hDeviceWindow, nullptr));
  CHECK(device->Present(&source, nullptr, nullptr, nullptr));
  CHECK(device->Present(nullptr, &client, nullptr, nullptr));

  ComPtr<IDirect3DSwapChain8> chain;
  CHECK(device->CreateAdditionalSwapChain(&params, &chain));
  CHECK(chain->Present(&source, &client, nullptr, nullptr));

  // A partial rectangle must not silently become a full DISCARD present.
  --source.right;
  ++client.left;
  if (device->Present(&source, nullptr, nullptr, nullptr) != D3DERR_INVALIDCALL ||
      chain->Present(nullptr, &client, nullptr, nullptr) != D3DERR_INVALIDCALL) {
    printf("failed: partial DISCARD present succeeded\n");
    return false;
  }
  return true;
}

static bool check_reset(IDirect3DDevice8 *device, D3DPRESENT_PARAMETERS params,
                        IDirect3DTexture8 *texture, IDirect3DSurface8 *image) {
  CHECK(device->SetRenderState(D3DRS_POINTSIZE_MIN, 0x3f800000));
  CHECK(device->Reset(&params));
  DWORD minimum, shader;
  CHECK(device->GetRenderState(D3DRS_POINTSIZE_MIN, &minimum));
  CHECK(device->GetVertexShader(&shader));
  if (minimum || shader) {
    printf("failed: reset kept minimum point size %#lx or shader %#lx\n",
           minimum, shader);
    return false;
  }
  // The same FVF must be rebound, even though it was current before Reset.
  return set_stages(device) && check_frame(device, texture, image, 0xff00ff00);
}

static bool draw(HWND window, HMODULE runtime) {
  const char *names[] = {"ValidatePixelShader", "ValidateVertexShader",
                         "DebugSetMute", "Direct3DCreate8"};
  for (unsigned i = 0; i < 4; ++i) {
    auto exported = GetProcAddress(runtime, names[i]);
    if (!exported ||
        exported != GetProcAddress(runtime, MAKEINTRESOURCEA(2 + i))) {
      printf("failed: %s missing or wrong ordinal\n", names[i]);
      return false;
    }
  }
  auto create = reinterpret_cast<decltype(&Direct3DCreate8)>(
      GetProcAddress(runtime, "Direct3DCreate8"));
  ComPtr<IDirect3D8> api;
  api.Attach(create(D3D_SDK_VERSION));
  if (!api || !api->GetAdapterCount()) {
    printf("failed: no D3D8 adapter\n");
    return false;
  }

  D3DPRESENT_PARAMETERS params{};
  params.Windowed = TRUE;
  params.hDeviceWindow = window;
  params.BackBufferWidth = 64;
  params.BackBufferHeight = 64;
  params.BackBufferFormat = D3DFMT_X8R8G8B8;
  params.SwapEffect = D3DSWAPEFFECT_DISCARD;
  ComPtr<IDirect3DDevice8> device;
  CHECK(api->CreateDevice(0, D3DDEVTYPE_HAL, window,
                          D3DCREATE_HARDWARE_VERTEXPROCESSING |
                              D3DCREATE_MULTITHREADED,
                          &params, &device));
  ComPtr<IDirect3DSurface8> image;
  CHECK(device->CreateImageSurface(64, 64, D3DFMT_X8R8G8B8, &image));
  ComPtr<IDirect3DTexture8> texture;
  CHECK(device->CreateTexture(2, 2, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
                              &texture));

  if (!check_declaration(device.Get()) || !set_stages(device.Get()))
    return false;
  if (!check_frame(device.Get(), texture.Get(), image.Get(), 0xff00ff00) ||
      !check_shader(device.Get(), image.Get(), D3DVS_VERSION(1, 0), D3DPS_VERSION(1, 0)) ||
      !check_frame(device.Get(), texture.Get(), image.Get(), 0xffff0000) ||
      !check_shader(device.Get(), image.Get(), D3DVS_VERSION(1, 1), D3DPS_VERSION(1, 4)) ||
      !check_frame(device.Get(), texture.Get(), image.Get(), 0xffffff00, true) ||
      !check_depth(api.Get(), device.Get()) || !check_locks(device.Get()) ||
      !check_reset(device.Get(), params, texture.Get(), image.Get()))
    return false;
  texture.Reset();
  image.Reset();
  CHECK(device->Reset(&params));
  if (!check_present_rects(device.Get(), params))
    return false;
  if (device.Reset() || api.Reset()) {
    printf("failed: D3D8 device or interface still referenced\n");
    return false;
  }
  return true;
}

int main() {
  HMODULE runtime = LoadLibraryA("d3d8.dll");
  if (!runtime) {
    printf("failed: cannot load d3d8.dll (%lu)\n", GetLastError());
    return 1;
  }
  HWND window =
      CreateWindowA("STATIC", "d3d8_triangle", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                    0, 0, 160, 160, nullptr, nullptr, nullptr, nullptr);
  if (!window) {
    printf("failed: no window\n");
    return 1;
  }
  bool passed = draw(window, runtime);
  DestroyWindow(window);
  FreeLibrary(runtime);
  if (passed)
    printf(
        "passed: D3D8 exports, declarations, texture stages, vs_1_0, vs_1_1, ps_1_0, ps_1_4, INTZ, "
        "readback and presentation\n");
  return !passed;
}
