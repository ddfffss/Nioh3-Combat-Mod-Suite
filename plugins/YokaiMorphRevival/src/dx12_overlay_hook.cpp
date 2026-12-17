#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wincodec.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

#include "safetyhook.hpp"

#include "combat_hud_renderer.hpp"
#include "dx12_overlay_hook.hpp"
#include "shrine_attunement_menu.hpp"

namespace yokai {

namespace {

// ---------------------------------------------------------------------------
// Precompiled DXBC Shader Bytecode (vs_5_0 / ps_5_0, compiled with fxc.exe /O3)
// Zero runtime dependency on d3dcompiler_47.dll!
// ---------------------------------------------------------------------------
alignas(4) constexpr uint8_t kOverlayVsBytecode[] = {
     68,  88,  66,  67, 103,  61,  90, 238, 212,  63, 251, 175,
    144, 152, 222,  48, 188, 195, 185,   3,   1,   0,   0,   0,
     12,   4,   0,   0,   5,   0,   0,   0,  52,   0,   0,   0,
    124,   1,   0,   0, 236,   1,   0,   0,  96,   2,   0,   0,
    112,   3,   0,   0,  82,  68,  69,  70,  64,   1,   0,   0,
      1,   0,   0,   0, 104,   0,   0,   0,   1,   0,   0,   0,
     60,   0,   0,   0,   0,   5, 254, 255,   0, 129,   0,   0,
     21,   1,   0,   0,  82,  68,  49,  49,  60,   0,   0,   0,
     24,   0,   0,   0,  32,   0,   0,   0,  40,   0,   0,   0,
     36,   0,   0,   0,  12,   0,   0,   0,   0,   0,   0,   0,
     92,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      1,   0,   0,   0,   1,   0,   0,   0,  67, 111, 110, 115,
    116,  97, 110, 116, 115,   0, 171, 171,  92,   0,   0,   0,
      2,   0,   0,   0, 128,   0,   0,   0,  16,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0, 208,   0,   0,   0,
      0,   0,   0,   0,   8,   0,   0,   0,   2,   0,   0,   0,
    228,   0,   0,   0,   0,   0,   0,   0, 255, 255, 255, 255,
      0,   0,   0,   0, 255, 255, 255, 255,   0,   0,   0,   0,
      8,   1,   0,   0,   8,   0,   0,   0,   8,   0,   0,   0,
      0,   0,   0,   0, 228,   0,   0,   0,   0,   0,   0,   0,
    255, 255, 255, 255,   0,   0,   0,   0, 255, 255, 255, 255,
      0,   0,   0,   0, 117,  73, 110, 118,  86, 105, 101, 119,
    112, 111, 114, 116,   0, 102, 108, 111,  97, 116,  50,   0,
      1,   0,   3,   0,   1,   0,   2,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0, 221,   0,   0,   0,
    117,  67, 111, 108, 111, 114,  80,  97, 114,  97, 109, 115,
      0,  77, 105,  99, 114, 111, 115, 111, 102, 116,  32,  40,
     82,  41,  32,  72,  76,  83,  76,  32,  83, 104,  97, 100,
    101, 114,  32,  67, 111, 109, 112, 105, 108, 101, 114,  32,
     49,  48,  46,  49,   0, 171, 171, 171,  73,  83,  71,  78,
    104,   0,   0,   0,   3,   0,   0,   0,   8,   0,   0,   0,
     80,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      3,   0,   0,   0,   0,   0,   0,   0,   3,   3,   0,   0,
     89,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      3,   0,   0,   0,   1,   0,   0,   0,   3,   3,   0,   0,
     98,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      3,   0,   0,   0,   2,   0,   0,   0,  15,  15,   0,   0,
     80,  79,  83,  73,  84,  73,  79,  78,   0,  84,  69,  88,
     67,  79,  79,  82,  68,   0,  67,  79,  76,  79,  82,   0,
     79,  83,  71,  78, 108,   0,   0,   0,   3,   0,   0,   0,
      8,   0,   0,   0,  80,   0,   0,   0,   0,   0,   0,   0,
      1,   0,   0,   0,   3,   0,   0,   0,   0,   0,   0,   0,
     15,   0,   0,   0,  92,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   3,   0,   0,   0,   1,   0,   0,   0,
      3,  12,   0,   0, 101,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   3,   0,   0,   0,   2,   0,   0,   0,
     15,   0,   0,   0,  83,  86,  95,  80,  79,  83,  73,  84,
     73,  79,  78,   0,  84,  69,  88,  67,  79,  79,  82,  68,
      0,  67,  79,  76,  79,  82,   0, 171,  83,  72,  69,  88,
      8,   1,   0,   0,  80,   0,   1,   0,  66,   0,   0,   0,
    106,   8,   0,   1,  89,   0,   0,   4,  70, 142,  32,   0,
      0,   0,   0,   0,   1,   0,   0,   0,  95,   0,   0,   3,
     50,  16,  16,   0,   0,   0,   0,   0,  95,   0,   0,   3,
     50,  16,  16,   0,   1,   0,   0,   0,  95,   0,   0,   3,
    242,  16,  16,   0,   2,   0,   0,   0, 103,   0,   0,   4,
    242,  32,  16,   0,   0,   0,   0,   0,   1,   0,   0,   0,
    101,   0,   0,   3,  50,  32,  16,   0,   1,   0,   0,   0,
    101,   0,   0,   3, 242,  32,  16,   0,   2,   0,   0,   0,
     50,   0,   0,  10,  18,  32,  16,   0,   0,   0,   0,   0,
     10,  16,  16,   0,   0,   0,   0,   0,  10, 128,  32,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   1,  64,   0,   0,
      0,   0, 128, 191,  50,   0,   0,  11,  34,  32,  16,   0,
      0,   0,   0,   0,  26,  16,  16, 128,  65,   0,   0,   0,
      0,   0,   0,   0,  26, 128,  32,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   1,  64,   0,   0,   0,   0, 128,  63,
     54,   0,   0,   8, 194,  32,  16,   0,   0,   0,   0,   0,
      2,  64,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0, 128,  63,  54,   0,   0,   5,
     50,  32,  16,   0,   1,   0,   0,   0,  70,  16,  16,   0,
      1,   0,   0,   0,  54,   0,   0,   5, 242,  32,  16,   0,
      2,   0,   0,   0,  70,  30,  16,   0,   2,   0,   0,   0,
     62,   0,   0,   1,  83,  84,  65,  84, 148,   0,   0,   0,
      6,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      6,   0,   0,   0,   2,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   1,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   3,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0
};

alignas(4) constexpr uint8_t kOverlayPsBytecode[] = {
     68,  88,  66,  67,  84, 204, 200, 148,   1,  11, 137,  88,
    246,   5,  98, 255, 241, 198,  68,  79,   1,   0,   0,   0,
    180,   4,   0,   0,   5,   0,   0,   0,  52,   0,   0,   0,
    200,   1,   0,   0,  60,   2,   0,   0, 112,   2,   0,   0,
     24,   4,   0,   0,  82,  68,  69,  70, 140,   1,   0,   0,
      1,   0,   0,   0, 180,   0,   0,   0,   3,   0,   0,   0,
     60,   0,   0,   0,   0,   5, 255, 255,   0, 129,   0,   0,
     97,   1,   0,   0,  82,  68,  49,  49,  60,   0,   0,   0,
     24,   0,   0,   0,  32,   0,   0,   0,  40,   0,   0,   0,
     36,   0,   0,   0,  12,   0,   0,   0,   0,   0,   0,   0,
    156,   0,   0,   0,   3,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      1,   0,   0,   0,   1,   0,   0,   0, 165,   0,   0,   0,
      2,   0,   0,   0,   5,   0,   0,   0,   4,   0,   0,   0,
    255, 255, 255, 255,   0,   0,   0,   0,   1,   0,   0,   0,
     13,   0,   0,   0, 170,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   1,   0,   0,   0,   1,   0,   0,   0,
    103,  83,  97, 109, 112, 108, 101, 114,   0, 103,  84, 101,
    120,   0,  67, 111, 110, 115, 116,  97, 110, 116, 115,   0,
    170,   0,   0,   0,   2,   0,   0,   0, 204,   0,   0,   0,
     16,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
     28,   1,   0,   0,   0,   0,   0,   0,   8,   0,   0,   0,
      0,   0,   0,   0,  48,   1,   0,   0,   0,   0,   0,   0,
    255, 255, 255, 255,   0,   0,   0,   0, 255, 255, 255, 255,
      0,   0,   0,   0,  84,   1,   0,   0,   8,   0,   0,   0,
      8,   0,   0,   0,   2,   0,   0,   0,  48,   1,   0,   0,
      0,   0,   0,   0, 255, 255, 255, 255,   0,   0,   0,   0,
    255, 255, 255, 255,   0,   0,   0,   0, 117,  73, 110, 118,
     86, 105, 101, 119, 112, 111, 114, 116,   0, 102, 108, 111,
     97, 116,  50,   0,   1,   0,   3,   0,   1,   0,   2,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
     41,   1,   0,   0, 117,  67, 111, 108, 111, 114,  80,  97,
    114,  97, 109, 115,   0,  77, 105,  99, 114, 111, 115, 111,
    102, 116,  32,  40,  82,  41,  32,  72,  76,  83,  76,  32,
     83, 104,  97, 100, 101, 114,  32,  67, 111, 109, 112, 105,
    108, 101, 114,  32,  49,  48,  46,  49,   0, 171, 171, 171,
     73,  83,  71,  78, 108,   0,   0,   0,   3,   0,   0,   0,
      8,   0,   0,   0,  80,   0,   0,   0,   0,   0,   0,   0,
      1,   0,   0,   0,   3,   0,   0,   0,   0,   0,   0,   0,
     15,   0,   0,   0,  92,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   3,   0,   0,   0,   1,   0,   0,   0,
      3,   3,   0,   0, 101,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   3,   0,   0,   0,   2,   0,   0,   0,
     15,  15,   0,   0,  83,  86,  95,  80,  79,  83,  73,  84,
     73,  79,  78,   0,  84,  69,  88,  67,  79,  79,  82,  68,
      0,  67,  79,  76,  79,  82,   0, 171,  79,  83,  71,  78,
     44,   0,   0,   0,   1,   0,   0,   0,   8,   0,   0,   0,
     32,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      3,   0,   0,   0,   0,   0,   0,   0,  15,   0,   0,   0,
     83,  86,  95,  84,  65,  82,  71,  69,  84,   0, 171, 171,
     83,  72,  69,  88, 160,   1,   0,   0,  80,   0,   0,   0,
    104,   0,   0,   0, 106,   8,   0,   1,  89,   0,   0,   4,
     70, 142,  32,   0,   0,   0,   0,   0,   1,   0,   0,   0,
     90,   0,   0,   3,   0,  96,  16,   0,   0,   0,   0,   0,
     88,  24,   0,   4,   0, 112,  16,   0,   0,   0,   0,   0,
     85,  85,   0,   0,  98,  16,   0,   3,  50,  16,  16,   0,
      1,   0,   0,   0,  98,  16,   0,   3, 242,  16,  16,   0,
      2,   0,   0,   0, 101,   0,   0,   3, 242,  32,  16,   0,
      0,   0,   0,   0, 104,   0,   0,   2,   2,   0,   0,   0,
     69,   0,   0, 139, 194,   0,   0, 128,  67,  85,  21,   0,
    242,   0,  16,   0,   0,   0,   0,   0,  70,  16,  16,   0,
      1,   0,   0,   0,  70, 126,  16,   0,   0,   0,   0,   0,
      0,  96,  16,   0,   0,   0,   0,   0,  56,   0,   0,   7,
    242,   0,  16,   0,   0,   0,   0,   0,  70,  14,  16,   0,
      0,   0,   0,   0,  70,  30,  16,   0,   2,   0,   0,   0,
     52,   0,   0,  10, 114,   0,  16,   0,   1,   0,   0,   0,
     70,   2,  16,   0,   0,   0,   0,   0,   2,  64,   0,   0,
    172, 197,  39,  55, 172, 197,  39,  55, 172, 197,  39,  55,
      0,   0,   0,   0,  47,   0,   0,   5, 114,   0,  16,   0,
      1,   0,   0,   0,  70,   2,  16,   0,   1,   0,   0,   0,
     56,   0,   0,  10, 114,   0,  16,   0,   1,   0,   0,   0,
     70,   2,  16,   0,   1,   0,   0,   0,   2,  64,   0,   0,
    205, 204,  12,  64, 205, 204,  12,  64, 205, 204,  12,  64,
      0,   0,   0,   0,  25,   0,   0,   5, 114,   0,  16,   0,
      1,   0,   0,   0,  70,   2,  16,   0,   1,   0,   0,   0,
     56,   0,   0,   8, 114,   0,  16,   0,   1,   0,   0,   0,
     70,   2,  16,   0,   1,   0,   0,   0, 246, 143,  32,   0,
      0,   0,   0,   0,   0,   0,   0,   0,  49,   0,   0,   8,
    130,   0,  16,   0,   1,   0,   0,   0,   1,  64,   0,   0,
      0,   0,   0,  63,  42, 128,  32,   0,   0,   0,   0,   0,
      0,   0,   0,   0,  55,   0,   0,   9, 114,  32,  16,   0,
      0,   0,   0,   0, 246,  15,  16,   0,   1,   0,   0,   0,
     70,   2,  16,   0,   1,   0,   0,   0,  70,   2,  16,   0,
      0,   0,   0,   0,  54,   0,   0,   5, 130,  32,  16,   0,
      0,   0,   0,   0,  58,   0,  16,   0,   0,   0,   0,   0,
     62,   0,   0,   1,  83,  84,  65,  84, 148,   0,   0,   0,
     11,   0,   0,   0,   2,   0,   0,   0,   0,   0,   0,   0,
      3,   0,   0,   0,   7,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   1,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   1,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   1,   0,   0,   0,   1,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0
};

// Local WIC GUID definitions (avoids linking windowscodecs.lib / uuid.lib)
constexpr GUID kClsidWicImagingFactory = {
    0xcacaf262u, 0x9370u, 0x4615u, {0xa1u, 0x3bu, 0x9fu, 0x55u, 0x39u, 0xdau, 0x4cu, 0x0au}
};
constexpr GUID kGuidWicPixelFormat32bppRGBA = {
    0xf5c7ad2du, 0x6a8du, 0x43ddu, {0xa7u, 0xa8u, 0xa2u, 0x99u, 0x35u, 0x26u, 0x1au, 0xe9u}
};

// ---------------------------------------------------------------------------
// Dynamic OS API Loader (ZERO static imports outside KERNEL32.dll!)
// ---------------------------------------------------------------------------
struct DynOsApi {
    using FnD3D12CreateDevice             = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
    using FnD3D12SerializeRootSignature   = HRESULT(WINAPI*)(const D3D12_ROOT_SIGNATURE_DESC*, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob**, ID3DBlob**);
    using FnCreateDXGIFactory1            = HRESULT(WINAPI*)(REFIID, void**);

    using FnRegisterClassExW              = ATOM(WINAPI*)(const WNDCLASSEXW*);
    using FnUnregisterClassW              = BOOL(WINAPI*)(LPCWSTR, HINSTANCE);
    using FnCreateWindowExW               = HWND(WINAPI*)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
    using FnDestroyWindow                 = BOOL(WINAPI*)(HWND);
    using FnDefWindowProcW                = LRESULT(WINAPI*)(HWND, UINT, WPARAM, LPARAM);
    using FnSetWindowLongPtrW             = LONG_PTR(WINAPI*)(HWND, int, LONG_PTR);
    using FnGetWindowLongPtrW             = LONG_PTR(WINAPI*)(HWND, int);
    using FnCallWindowProcW               = LRESULT(WINAPI*)(WNDPROC, HWND, UINT, WPARAM, LPARAM);
    using FnGetClientRect                 = BOOL(WINAPI*)(HWND, LPRECT);
    using FnScreenToClient                = BOOL(WINAPI*)(HWND, LPPOINT);
    using FnGetCursorPos                  = BOOL(WINAPI*)(LPPOINT);
    using FnShowCursor                    = int(WINAPI*)(BOOL);
    using FnIsWindow                      = BOOL(WINAPI*)(HWND);

    using FnCreateCompatibleDC            = HDC(WINAPI*)(HDC);
    using FnDeleteDC                      = BOOL(WINAPI*)(HDC);
    using FnCreateFontW                   = HFONT(WINAPI*)(int, int, int, int, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, LPCWSTR);
    using FnSelectObject                  = HGDIOBJ(WINAPI*)(HDC, HGDIOBJ);
    using FnDeleteObject                  = BOOL(WINAPI*)(HGDIOBJ);
    using FnGetGlyphOutlineW              = DWORD(WINAPI*)(HDC, UINT, UINT, LPGLYPHMETRICS, DWORD, LPVOID, const MAT2*);
    using FnGetTextMetricsW               = BOOL(WINAPI*)(HDC, LPTEXTMETRICW);
    using FnCreateDIBSection              = HBITMAP(WINAPI*)(HDC, const BITMAPINFO*, UINT, VOID**, HANDLE, DWORD);
    using FnSetTextColor                  = COLORREF(WINAPI*)(HDC, COLORREF);
    using FnSetBkMode                     = int(WINAPI*)(HDC, int);
    using FnExtTextOutW                   = BOOL(WINAPI*)(HDC, int, int, UINT, const RECT*, LPCWSTR, UINT, const INT*);
    using FnGetTextExtentPoint32W         = BOOL(WINAPI*)(HDC, LPCWSTR, int, LPSIZE);
    using FnGdiFlush                      = BOOL(WINAPI*)();

    using FnCoInitializeEx                = HRESULT(WINAPI*)(LPVOID, DWORD);
    using FnCoUninitialize                = void(WINAPI*)();
    using FnCoCreateInstance              = HRESULT(WINAPI*)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);

    HMODULE h_d3d12  = nullptr;
    HMODULE h_dxgi   = nullptr;
    HMODULE h_user32 = nullptr;
    HMODULE h_gdi32  = nullptr;
    HMODULE h_ole32  = nullptr;

    FnD3D12CreateDevice           pD3D12CreateDevice           = nullptr;
    FnD3D12SerializeRootSignature pD3D12SerializeRootSignature = nullptr;
    FnCreateDXGIFactory1          pCreateDXGIFactory1          = nullptr;

    FnRegisterClassExW            pRegisterClassExW            = nullptr;
    FnUnregisterClassW            pUnregisterClassW            = nullptr;
    FnCreateWindowExW             pCreateWindowExW             = nullptr;
    FnDestroyWindow               pDestroyWindow               = nullptr;
    FnDefWindowProcW              pDefWindowProcW              = nullptr;
    FnSetWindowLongPtrW           pSetWindowLongPtrW           = nullptr;
    FnGetWindowLongPtrW           pGetWindowLongPtrW           = nullptr;
    FnCallWindowProcW             pCallWindowProcW             = nullptr;
    FnGetClientRect               pGetClientRect               = nullptr;
    FnScreenToClient              pScreenToClient              = nullptr;
    FnGetCursorPos                pGetCursorPos                = nullptr;
    FnShowCursor                  pShowCursor                  = nullptr;
    FnIsWindow                    pIsWindow                    = nullptr;

    FnCreateCompatibleDC          pCreateCompatibleDC          = nullptr;
    FnDeleteDC                    pDeleteDC                    = nullptr;
    FnCreateFontW                 pCreateFontW                 = nullptr;
    FnSelectObject                pSelectObject                = nullptr;
    FnDeleteObject                pDeleteObject                = nullptr;
    FnGetGlyphOutlineW            pGetGlyphOutlineW            = nullptr;
    FnGetTextMetricsW             pGetTextMetricsW             = nullptr;
    FnCreateDIBSection            pCreateDIBSection            = nullptr;
    FnSetTextColor                pSetTextColor                = nullptr;
    FnSetBkMode                   pSetBkMode                   = nullptr;
    FnExtTextOutW                 pExtTextOutW                 = nullptr;
    FnGetTextExtentPoint32W       pGetTextExtentPoint32W       = nullptr;
    FnGdiFlush                    pGdiFlush                    = nullptr;

    FnCoInitializeEx              pCoInitializeEx              = nullptr;
    FnCoUninitialize              pCoUninitialize              = nullptr;
    FnCoCreateInstance            pCoCreateInstance            = nullptr;

    template <typename T>
    static void LoadProc(HMODULE mod, const char* name, T& out) noexcept {
        if (mod != nullptr) {
            out = reinterpret_cast<T>(GetProcAddress(mod, name));
        }
    }

    bool ResolveDx12AlreadyLoaded() noexcept {
        h_d3d12 = GetModuleHandleW(L"d3d12.dll");
        h_dxgi  = GetModuleHandleW(L"dxgi.dll");
        if (h_d3d12 == nullptr || h_dxgi == nullptr) {
            return false;
        }
        LoadProc(h_d3d12, "D3D12CreateDevice", pD3D12CreateDevice);
        LoadProc(h_d3d12, "D3D12SerializeRootSignature", pD3D12SerializeRootSignature);
        LoadProc(h_dxgi, "CreateDXGIFactory1", pCreateDXGIFactory1);
        return pD3D12CreateDevice != nullptr &&
               pD3D12SerializeRootSignature != nullptr &&
               pCreateDXGIFactory1 != nullptr;
    }

    bool ResolveUser32() noexcept {
        if (h_user32 == nullptr) {
            h_user32 = GetModuleHandleA("user32.dll");
            if (h_user32 == nullptr) {
                h_user32 = LoadLibraryA("user32.dll");
            }
        }
        LoadProc(h_user32, "RegisterClassExW", pRegisterClassExW);
        LoadProc(h_user32, "UnregisterClassW", pUnregisterClassW);
        LoadProc(h_user32, "CreateWindowExW", pCreateWindowExW);
        LoadProc(h_user32, "DestroyWindow", pDestroyWindow);
        LoadProc(h_user32, "DefWindowProcW", pDefWindowProcW);
        LoadProc(h_user32, "SetWindowLongPtrW", pSetWindowLongPtrW);
        LoadProc(h_user32, "GetWindowLongPtrW", pGetWindowLongPtrW);
        LoadProc(h_user32, "CallWindowProcW", pCallWindowProcW);
        LoadProc(h_user32, "GetClientRect", pGetClientRect);
        LoadProc(h_user32, "ScreenToClient", pScreenToClient);
        LoadProc(h_user32, "GetCursorPos", pGetCursorPos);
        LoadProc(h_user32, "ShowCursor", pShowCursor);
        LoadProc(h_user32, "IsWindow", pIsWindow);
        return pRegisterClassExW != nullptr &&
               pUnregisterClassW != nullptr &&
               pCreateWindowExW != nullptr &&
               pDestroyWindow != nullptr &&
               pDefWindowProcW != nullptr;
    }

    [[nodiscard]] bool HasWndProcApi() const noexcept {
        return pSetWindowLongPtrW != nullptr &&
               pGetWindowLongPtrW != nullptr &&
               pCallWindowProcW != nullptr &&
               pGetClientRect != nullptr &&
               pScreenToClient != nullptr &&
               pIsWindow != nullptr;
    }

    bool ResolveGdi32() noexcept {
        if (h_gdi32 == nullptr) {
            h_gdi32 = GetModuleHandleW(L"gdi32.dll");
            if (h_gdi32 == nullptr) {
                h_gdi32 = LoadLibraryW(L"gdi32.dll");
            }
        }
        LoadProc(h_gdi32, "CreateCompatibleDC", pCreateCompatibleDC);
        LoadProc(h_gdi32, "DeleteDC", pDeleteDC);
        LoadProc(h_gdi32, "CreateFontW", pCreateFontW);
        LoadProc(h_gdi32, "SelectObject", pSelectObject);
        LoadProc(h_gdi32, "DeleteObject", pDeleteObject);
        LoadProc(h_gdi32, "GetGlyphOutlineW", pGetGlyphOutlineW);
        LoadProc(h_gdi32, "GetTextMetricsW", pGetTextMetricsW);
        LoadProc(h_gdi32, "CreateDIBSection", pCreateDIBSection);
        LoadProc(h_gdi32, "SetTextColor", pSetTextColor);
        LoadProc(h_gdi32, "SetBkMode", pSetBkMode);
        LoadProc(h_gdi32, "ExtTextOutW", pExtTextOutW);
        LoadProc(h_gdi32, "GetTextExtentPoint32W", pGetTextExtentPoint32W);
        LoadProc(h_gdi32, "GdiFlush", pGdiFlush);
        return pCreateCompatibleDC != nullptr &&
               pDeleteDC != nullptr &&
               pCreateFontW != nullptr &&
               pSelectObject != nullptr &&
               pDeleteObject != nullptr &&
               pGetGlyphOutlineW != nullptr &&
               pGetTextMetricsW != nullptr;
    }

    bool ResolveOle32() noexcept {
        if (h_ole32 == nullptr) {
            h_ole32 = GetModuleHandleW(L"ole32.dll");
            if (h_ole32 == nullptr) {
                h_ole32 = LoadLibraryW(L"ole32.dll");
            }
        }
        LoadProc(h_ole32, "CoInitializeEx", pCoInitializeEx);
        LoadProc(h_ole32, "CoUninitialize", pCoUninitialize);
        LoadProc(h_ole32, "CoCreateInstance", pCoCreateInstance);
        return pCoInitializeEx != nullptr &&
               pCoUninitialize != nullptr &&
               pCoCreateInstance != nullptr;
    }
};

template <typename T>
void SafeRelease(T*& ptr) noexcept {
    if (ptr != nullptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

// ---------------------------------------------------------------------------
// UTF-8 -> UTF-32 Decoder
// ---------------------------------------------------------------------------
uint32_t DecodeNextUtf8(std::string_view s, std::size_t& idx) noexcept {
    if (idx >= s.size()) return 0u;
    const uint8_t b0 = static_cast<uint8_t>(s[idx++]);
    if ((b0 & 0x80u) == 0u) {
        return b0;
    }
    if ((b0 & 0xE0u) == 0xC0u && idx < s.size()) {
        const uint8_t b1 = static_cast<uint8_t>(s[idx]);
        if ((b1 & 0xC0u) == 0x80u) {
            ++idx;
            return ((static_cast<uint32_t>(b0 & 0x1Fu)) << 6) | static_cast<uint32_t>(b1 & 0x3Fu);
        }
    } else if ((b0 & 0xF0u) == 0xE0u && idx + 1u < s.size()) {
        const uint8_t b1 = static_cast<uint8_t>(s[idx]);
        const uint8_t b2 = static_cast<uint8_t>(s[idx + 1u]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
            idx += 2u;
            return ((static_cast<uint32_t>(b0 & 0x0Fu)) << 12) |
                   ((static_cast<uint32_t>(b1 & 0x3Fu)) << 6) |
                   static_cast<uint32_t>(b2 & 0x3Fu);
        }
    } else if ((b0 & 0xF8u) == 0xF0u && idx + 2u < s.size()) {
        const uint8_t b1 = static_cast<uint8_t>(s[idx]);
        const uint8_t b2 = static_cast<uint8_t>(s[idx + 1u]);
        const uint8_t b3 = static_cast<uint8_t>(s[idx + 2u]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u) {
            idx += 3u;
            return ((static_cast<uint32_t>(b0 & 0x07u)) << 18) |
                   ((static_cast<uint32_t>(b1 & 0x3Fu)) << 12) |
                   ((static_cast<uint32_t>(b2 & 0x3Fu)) << 6) |
                   static_cast<uint32_t>(b3 & 0x3Fu);
        }
    }
    return static_cast<uint32_t>('?');
}

// ---------------------------------------------------------------------------
// Dynamic On-Demand GDI CJK Font Atlas (Microsoft YaHei / SimHei)
// ---------------------------------------------------------------------------
struct CachedGlyph {
    float u0        = 0.0f;
    float v0        = 0.0f;
    float u1        = 0.0f;
    float v1        = 0.0f;
    float width     = 0.0f;
    float height    = 0.0f;
    float offset_x  = 0.0f;
    float offset_y  = 0.0f;
    float advance_x = 0.0f;
    bool  has_quad  = false;
};

class GdiFontAtlas {
public:
    static constexpr uint32_t kAtlasSize   = 1024u;
    static constexpr uint32_t kScratchSize = 96u;

    bool Initialize(DynOsApi* api) {
        api_ = api;
        if (api_ == nullptr || !api_->ResolveGdi32()) {
            return false;
        }
        hdc_ = api_->pCreateCompatibleDC(nullptr);
        if (hdc_ == nullptr) {
            return false;
        }
        pixels_.assign(static_cast<std::size_t>(kAtlasSize) * kAtlasSize * 4u, 0u);

        if (api_->pCreateDIBSection != nullptr) {
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth       = static_cast<LONG>(kScratchSize);
            bmi.bmiHeader.biHeight      = -static_cast<LONG>(kScratchSize);
            bmi.bmiHeader.biPlanes      = 1;
            bmi.bmiHeader.biBitCount    = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            scratch_bmp_ = api_->pCreateDIBSection(hdc_, &bmi, DIB_RGB_COLORS, &scratch_bits_, nullptr, 0u);
            if (scratch_bmp_ != nullptr) {
                old_bmp_ = api_->pSelectObject(hdc_, scratch_bmp_);
            }
        }

        dirty_       = true;
        dirty_y_min_ = 0u;
        dirty_y_max_ = kAtlasSize;
        initialized_ = true;
        return true;
    }

    void Shutdown() noexcept {
        if (api_ != nullptr && api_->h_gdi32 != nullptr) {
            if (hdc_ != nullptr) {
                if (old_bmp_ != nullptr && api_->pSelectObject != nullptr) {
                    api_->pSelectObject(hdc_, old_bmp_);
                }
                for (auto& kv : fonts_) {
                    if (kv.second.hfont != nullptr && api_->pDeleteObject != nullptr) {
                        api_->pDeleteObject(kv.second.hfont);
                    }
                }
                fonts_.clear();
                if (scratch_bmp_ != nullptr && api_->pDeleteObject != nullptr) {
                    api_->pDeleteObject(scratch_bmp_);
                }
                if (api_->pDeleteDC != nullptr) {
                    api_->pDeleteDC(hdc_);
                }
            }
        }
        hdc_          = nullptr;
        scratch_bmp_  = nullptr;
        old_bmp_      = nullptr;
        scratch_bits_ = nullptr;
        glyphs_.clear();
        pixels_.clear();
        initialized_  = false;
    }

    [[nodiscard]] bool IsReady() const noexcept { return initialized_; }
    [[nodiscard]] bool IsDirty() const noexcept { return dirty_; }
    [[nodiscard]] uint32_t DirtyYMin() const noexcept { return dirty_y_min_; }
    [[nodiscard]] uint32_t DirtyYMax() const noexcept { return dirty_y_max_; }
    [[nodiscard]] const uint8_t* Pixels() const noexcept { return pixels_.data(); }

    void ClearDirty() noexcept {
        dirty_       = false;
        dirty_y_min_ = kAtlasSize;
        dirty_y_max_ = 0u;
    }

    [[nodiscard]] static uint16_t QuantizePxSize(float size) noexcept {
        const int rounded = static_cast<int>(std::round(size * 0.5f)) * 2;
        return static_cast<uint16_t>(std::clamp(rounded, 12, 56));
    }

    const CachedGlyph& GetOrRasterize(
        uint32_t codepoint,
        uint16_t px_size,
        bool     bold,
        bool     serif     = false,
        bool     prefer_en = false) {
        const bool en_latin = prefer_en && !serif && (codepoint < 0x2E80u);
        const uint64_t key = (static_cast<uint64_t>(codepoint) << 19) |
                             (static_cast<uint64_t>(px_size) << 3) |
                             (en_latin ? 4ULL : 0ULL) |
                             (bold ? 2ULL : 0ULL) |
                             (serif ? 1ULL : 0ULL);
        const auto it = glyphs_.find(key);
        if (it != glyphs_.end()) {
            return it->second;
        }
        CachedGlyph g = RasterizeGlyph(codepoint, px_size, bold, serif, en_latin);
        auto [ins_it, _] = glyphs_.emplace(key, g);
        return ins_it->second;
    }

    [[nodiscard]] float MeasureUtf8Width(
        std::string_view text,
        float            requested_px,
        bool             bold,
        bool             serif     = false,
        bool             prefer_en = false) {
        const uint16_t qpx = QuantizePxSize(requested_px);
        const float scale = requested_px / static_cast<float>(qpx);
        float w = 0.0f;
        std::size_t idx = 0u;
        while (idx < text.size()) {
            const uint32_t cp = DecodeNextUtf8(text, idx);
            if (cp == '\n' || cp == '\r') break;
            const CachedGlyph& g = GetOrRasterize(cp, qpx, bold, serif, prefer_en);
            w += g.advance_x * scale;
        }
        return w;
    }

    void MaybeResetIfFullAtFrameStart() {
        if (!needs_reset_) return;
        std::fill(pixels_.begin(), pixels_.end(), uint8_t{0});
        glyphs_.clear();
        shelf_x_     = 1u;
        shelf_y_     = 1u;
        shelf_h_     = 0u;
        dirty_       = true;
        dirty_y_min_ = 0u;
        dirty_y_max_ = kAtlasSize;
        needs_reset_ = false;
    }

private:
    struct FontEntry {
        HFONT hfont  = nullptr;
        int   ascent = 16;
        int   height = 20;
    };

    FontEntry& GetFont(uint16_t px_size, bool bold, bool serif, bool en_latin) {
        const uint32_t fkey = (static_cast<uint32_t>(px_size) << 3) |
                              (en_latin ? 4u : 0u) |
                              (bold ? 2u : 0u) |
                              (serif ? 1u : 0u);
        const auto it = fonts_.find(fkey);
        if (it != fonts_.end()) {
            return it->second;
        }
        FontEntry entry{};
        const int weight = bold ? FW_SEMIBOLD : FW_NORMAL;
        const wchar_t* primary_face  = serif ? L"Georgia" : (en_latin ? L"Segoe UI" : L"Microsoft YaHei");
        const wchar_t* fallback_face = serif ? L"Times New Roman" : (en_latin ? L"Arial" : L"SimHei");
        entry.hfont = api_->pCreateFontW(
            -static_cast<int>(px_size),
            0,
            0,
            0,
            weight,
            FALSE,
            FALSE,
            FALSE,
            DEFAULT_CHARSET,
            OUT_TT_PRECIS,
            CLIP_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE,
            primary_face);
        if (entry.hfont == nullptr) {
            entry.hfont = api_->pCreateFontW(
                -static_cast<int>(px_size),
                0, 0, 0, weight, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, fallback_face);
        }
        if (entry.hfont != nullptr) {
            HGDIOBJ prev = api_->pSelectObject(hdc_, entry.hfont);
            TEXTMETRICW tm{};
            if (api_->pGetTextMetricsW(hdc_, &tm)) {
                entry.ascent = tm.tmAscent;
                entry.height = tm.tmHeight;
            } else {
                entry.ascent = static_cast<int>(px_size * 0.80f);
                entry.height = static_cast<int>(px_size);
            }
            api_->pSelectObject(hdc_, prev);
        }
        auto [ins, _] = fonts_.emplace(fkey, entry);
        return ins->second;
    }

    bool AllocateShelfRect(uint32_t w, uint32_t h, uint32_t& out_x, uint32_t& out_y) {
        const uint32_t pad = 1u;
        const uint32_t pw  = w + pad;
        const uint32_t ph  = h + pad;
        if (pw >= kAtlasSize || ph >= kAtlasSize) {
            return false;
        }
        if (shelf_x_ + pw > kAtlasSize) {
            shelf_x_ = 1u;
            shelf_y_ += shelf_h_ + pad;
            shelf_h_ = 0u;
        }
        if (shelf_y_ + ph > kAtlasSize) {
            // Defer atlas wipe to the start of the next frame so current-frame UVs stay valid
            needs_reset_ = true;
            return false;
        }
        out_x = shelf_x_;
        out_y = shelf_y_;
        shelf_x_ += pw;
        shelf_h_ = std::max(shelf_h_, ph);
        return true;
    }

    void MarkDirtyRows(uint32_t y0, uint32_t y1) noexcept {
        dirty_       = true;
        dirty_y_min_ = std::min(dirty_y_min_, y0);
        dirty_y_max_ = std::max(dirty_y_max_, std::min(kAtlasSize, y1));
    }

    CachedGlyph RasterizeGlyph(uint32_t codepoint, uint16_t px_size, bool bold, bool serif, bool en_latin) {
        CachedGlyph out{};
        if (!initialized_ || hdc_ == nullptr) {
            out.advance_x = static_cast<float>(px_size) * 0.6f;
            return out;
        }

        const FontEntry& fe = GetFont(px_size, bold, serif, en_latin);
        if (fe.hfont == nullptr) {
            out.advance_x = static_cast<float>(px_size) * 0.6f;
            return out;
        }

        HGDIOBJ prev_font = api_->pSelectObject(hdc_, fe.hfont);

        const UINT wchar_cp = (codepoint <= 0xFFFFu) ? static_cast<UINT>(codepoint) : static_cast<UINT>('?');
        GLYPHMETRICS gm{};
        static constexpr MAT2 kIdentityMat = {
            {0, 1}, {0, 0},
            {0, 0}, {0, 1}
        };

        const DWORD needed = api_->pGetGlyphOutlineW(hdc_, wchar_cp, GGO_GRAY8_BITMAP, &gm, 0u, nullptr, &kIdentityMat);
        if (needed != GDI_ERROR) {
            out.advance_x = static_cast<float>(gm.gmCellIncX);
            if (needed > 0u && gm.gmBlackBoxX > 0u && gm.gmBlackBoxY > 0u) {
                std::vector<uint8_t> gray_buf(needed);
                const DWORD got = api_->pGetGlyphOutlineW(
                    hdc_, wchar_cp, GGO_GRAY8_BITMAP, &gm, needed, gray_buf.data(), &kIdentityMat);
                if (got != GDI_ERROR) {
                    const uint32_t gw = gm.gmBlackBoxX;
                    const uint32_t gh = gm.gmBlackBoxY;
                    const uint32_t src_stride = (gw + 3u) & ~3u;
                    uint32_t ax = 0u;
                    uint32_t ay = 0u;
                    if (AllocateShelfRect(gw, gh, ax, ay)) {
                        for (uint32_t row = 0u; row < gh; ++row) {
                            const uint8_t* src_row = gray_buf.data() + static_cast<std::size_t>(row) * src_stride;
                            uint8_t* dst_row = pixels_.data() + (static_cast<std::size_t>(ay + row) * kAtlasSize + ax) * 4u;
                            for (uint32_t col = 0u; col < gw; ++col) {
                                const uint32_t v = src_row[col];
                                const uint8_t alpha = static_cast<uint8_t>(std::min(255u, (v * 255u + 32u) / 64u));
                                dst_row[col * 4u + 0u] = 255u;
                                dst_row[col * 4u + 1u] = 255u;
                                dst_row[col * 4u + 2u] = 255u;
                                dst_row[col * 4u + 3u] = alpha;
                            }
                        }
                        MarkDirtyRows(ay, ay + gh + 1u);
                        const float inv = 1.0f / static_cast<float>(kAtlasSize);
                        out.u0       = static_cast<float>(ax) * inv;
                        out.v0       = static_cast<float>(ay) * inv;
                        out.u1       = static_cast<float>(ax + gw) * inv;
                        out.v1       = static_cast<float>(ay + gh) * inv;
                        out.width    = static_cast<float>(gw);
                        out.height   = static_cast<float>(gh);
                        out.offset_x = static_cast<float>(gm.gmptGlyphOrigin.x);
                        out.offset_y = static_cast<float>(fe.ascent - gm.gmptGlyphOrigin.y);
                        out.has_quad = true;
                    }
                }
            }
            api_->pSelectObject(hdc_, prev_font);
            return out;
        }

        // Fallback via DIB ExtTextOutW for symbols/OpenType CFF glyphs
        if (scratch_bits_ != nullptr && api_->pExtTextOutW != nullptr &&
            api_->pGetTextExtentPoint32W != nullptr && api_->pSetTextColor != nullptr &&
            api_->pSetBkMode != nullptr) {
            const wchar_t wc = static_cast<wchar_t>(wchar_cp);
            SIZE sz{};
            if (api_->pGetTextExtentPoint32W(hdc_, &wc, 1, &sz) && sz.cx > 0 && sz.cy > 0) {
                const uint32_t gw = static_cast<uint32_t>(std::min<LONG>(sz.cx, static_cast<LONG>(kScratchSize)));
                const uint32_t gh = static_cast<uint32_t>(std::min<LONG>(sz.cy, static_cast<LONG>(kScratchSize)));
                std::memset(scratch_bits_, 0, static_cast<std::size_t>(kScratchSize) * kScratchSize * 4u);
                api_->pSetBkMode(hdc_, TRANSPARENT);
                api_->pSetTextColor(hdc_, RGB(255, 255, 255));
                RECT rc{0, 0, static_cast<LONG>(gw), static_cast<LONG>(gh)};
                api_->pExtTextOutW(hdc_, 0, 0, ETO_CLIPPED, &rc, &wc, 1u, nullptr);
                if (api_->pGdiFlush != nullptr) {
                    api_->pGdiFlush();
                }
                out.advance_x = static_cast<float>(sz.cx);
                uint32_t ax = 0u;
                uint32_t ay = 0u;
                if (AllocateShelfRect(gw, gh, ax, ay)) {
                    const auto* src_px = static_cast<const uint8_t*>(scratch_bits_);
                    for (uint32_t row = 0u; row < gh; ++row) {
                        const uint8_t* src_row = src_px + static_cast<std::size_t>(row) * kScratchSize * 4u;
                        uint8_t* dst_row = pixels_.data() + (static_cast<std::size_t>(ay + row) * kAtlasSize + ax) * 4u;
                        for (uint32_t col = 0u; col < gw; ++col) {
                            const uint8_t lum = src_row[col * 4u + 1u]; // G channel of white-on-black DIB
                            dst_row[col * 4u + 0u] = 255u;
                            dst_row[col * 4u + 1u] = 255u;
                            dst_row[col * 4u + 2u] = 255u;
                            dst_row[col * 4u + 3u] = lum;
                        }
                    }
                    MarkDirtyRows(ay, ay + gh + 1u);
                    const float inv = 1.0f / static_cast<float>(kAtlasSize);
                    out.u0       = static_cast<float>(ax) * inv;
                    out.v0       = static_cast<float>(ay) * inv;
                    out.u1       = static_cast<float>(ax + gw) * inv;
                    out.v1       = static_cast<float>(ay + gh) * inv;
                    out.width    = static_cast<float>(gw);
                    out.height   = static_cast<float>(gh);
                    out.offset_x = 0.0f;
                    out.offset_y = 0.0f;
                    out.has_quad = true;
                }
            }
        }

        if (out.advance_x <= 0.0f) {
            out.advance_x = static_cast<float>(px_size) * 0.5f;
        }
        api_->pSelectObject(hdc_, prev_font);
        return out;
    }

    DynOsApi*                                api_          = nullptr;
    HDC                                      hdc_          = nullptr;
    HBITMAP                                  scratch_bmp_  = nullptr;
    HGDIOBJ                                  old_bmp_      = nullptr;
    void*                                    scratch_bits_ = nullptr;
    bool                                     initialized_  = false;
    bool                                     dirty_        = false;
    bool                                     needs_reset_  = false;
    uint32_t                                 dirty_y_min_  = 0u;
    uint32_t                                 dirty_y_max_  = 0u;
    uint32_t                                 shelf_x_      = 1u;
    uint32_t                                 shelf_y_      = 1u;
    uint32_t                                 shelf_h_      = 0u;
    std::vector<uint8_t>                     pixels_{};
    std::unordered_map<uint32_t, FontEntry>  fonts_{};
    std::unordered_map<uint64_t, CachedGlyph> glyphs_{};
};

// ---------------------------------------------------------------------------
// DX12 Vertex & Draw Batch Structs
// ---------------------------------------------------------------------------
struct OverlayVertex {
    float    x;
    float    y;
    float    u;
    float    v;
    uint32_t color;
};

struct OverlayBatch {
    uint32_t    index_start = 0u;
    uint32_t    index_count = 0u;
    uint32_t    srv_slot    = 0u;
    UiBlendMode blend       = UiBlendMode::Alpha;
    D3D12_RECT  scissor{};
};

struct RetiredUpload {
    ID3D12Resource* resource    = nullptr;
    uint64_t        fence_value = 0u;
};

struct ObservedQueueEntry {
    ID3D12Device*       device = nullptr;
    ID3D12CommandQueue* queue  = nullptr;
    uint64_t            epoch  = 0u;
};

// Pure-C SEH helpers (zero C++ destructors inside __try)
using SehRenderCallback = void (*)(void* ctx, IDXGISwapChain* sc, UINT sync_interval, UINT flags);
using SehResizeCallback = void (*)(void* ctx, IDXGISwapChain* sc);
using SehExecCallback   = void (*)(void* ctx, ID3D12CommandQueue* queue);

bool SehInvokeRender(SehRenderCallback cb, void* ctx, IDXGISwapChain* sc, UINT sync_interval, UINT flags) noexcept {
    __try {
        cb(ctx, sc, sync_interval, flags);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehInvokeResize(SehResizeCallback cb, void* ctx, IDXGISwapChain* sc) noexcept {
    __try {
        cb(ctx, sc);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehInvokeExec(SehExecCallback cb, void* ctx, ID3D12CommandQueue* queue) noexcept {
    __try {
        cb(ctx, queue);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehQueryQueueDeviceIfDirect(ID3D12CommandQueue* queue, ID3D12Device** out_dev) noexcept {
    __try {
        if (queue == nullptr || out_dev == nullptr) return false;
        const D3D12_COMMAND_QUEUE_DESC desc = queue->GetDesc();
        if (desc.Type != D3D12_COMMAND_LIST_TYPE_DIRECT) return false;
        ID3D12Device* dev = nullptr;
        if (FAILED(queue->GetDevice(__uuidof(ID3D12Device), reinterpret_cast<void**>(&dev))) || dev == nullptr) {
            return false;
        }
        *out_dev = dev;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehVerifyQueueMatchesDevice(ID3D12CommandQueue* queue, ID3D12Device* expected_dev) noexcept {
    __try {
        if (queue == nullptr || expected_dev == nullptr) return false;
        if (queue->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT) return false;
        ID3D12Device* q_dev = nullptr;
        if (FAILED(queue->GetDevice(__uuidof(ID3D12Device), reinterpret_cast<void**>(&q_dev))) || q_dev == nullptr) {
            return false;
        }
        const bool match = (q_dev == expected_dev);
        q_dev->Release();
        return match;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

DXGI_FORMAT NormalizeRtvFormat(DXGI_FORMAT fmt) noexcept {
    switch (fmt) {
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
        case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
        default: return fmt;
    }
}

void GetColorParamsForFormat(DXGI_FORMAT fmt, float& out_linearize, float& out_scale) noexcept {
    switch (fmt) {
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
            out_linearize = 1.0f;
            out_scale     = 1.0f;
            break;
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
            // Linear scRGB HDR: linearize sRGB UI colors & lift to ~200 nit paper white
            out_linearize = 1.0f;
            out_scale     = 2.5f;
            break;
        default:
            out_linearize = 0.0f;
            out_scale     = 1.0f;
            break;
    }
}

// Singleton active instance pointer for SafetyHook static detours & WndProc subclass
std::atomic<void*>             g_active_impl{nullptr};
std::atomic<WNDPROC>           g_saved_orig_wndproc{nullptr};
std::atomic<DynOsApi::FnCallWindowProcW> g_saved_call_wndproc{nullptr};
thread_local bool              t_in_our_execute_command_lists = false;

[[nodiscard]] bool IsOverlayMenuKey(uintptr_t vk) noexcept {
    switch (vk) {
        case 'L':
        case VK_ESCAPE:
        case VK_TAB:
        case VK_RETURN:
        case VK_SPACE:
        case 'Q':
        case 'E':
        case 'R':
        case '1':
        case '2':
        case 'W':
        case 'A':
        case 'S':
        case 'D':
        case VK_UP:
        case VK_DOWN:
        case VK_LEFT:
        case VK_RIGHT:
            return true;
        default:
            return false;
    }
}

[[nodiscard]] bool IsDirectionalNavKey(uintptr_t vk) noexcept {
    switch (vk) {
        case 'W':
        case 'A':
        case 'S':
        case 'D':
        case VK_UP:
        case VK_DOWN:
        case VK_LEFT:
        case VK_RIGHT:
            return true;
        default:
            return false;
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Asset Path Resolution & Dynamic WIC PNG Loader
// ---------------------------------------------------------------------------
namespace ui_assets {

std::string ResolveSoulCoreIconRelPath(uint32_t soul_core_id) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "icons/sc_%u.png", soul_core_id);
    return std::string(buf);
}

std::string ResolveOrbSoulCoreIconRelPath(uint32_t soul_core_id) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "ui/orb_icon_sc_%u.png", soul_core_id);
    return std::string(buf);
}

const char* ResolveOrbUltBgRelPath(BurstForm form) noexcept {
    switch (form) {
        case BurstForm::Brute:   return kOrbUltBgBrute;
        case BurstForm::Feral:   return kOrbUltBgFeral;
        case BurstForm::Phantom: return kOrbUltBgPhantom;
        default:                 return kOrbUltBgBrute;
    }
}

const char* ResolveOrbUltGlowRelPath(BurstForm form) noexcept {
    switch (form) {
        case BurstForm::Brute:   return kOrbUltGlowBrute;
        case BurstForm::Feral:   return kOrbUltGlowFeral;
        case BurstForm::Phantom: return kOrbUltGlowPhantom;
        default:                 return kOrbUltGlowBrute;
    }
}

std::string ResolveOrbGsIconRelPath(uint32_t gs_id, std::string_view badge_key) {
    if (!badge_key.empty()) {
        if (badge_key == "ame_no_mitori" || badge_key == "icon_shugo_102") return "ui/orb_icon_gs_ame_no_mitori.png";
        if (badge_key == "makami"        || badge_key == "icon_shugo_101") return "ui/orb_icon_gs_makami.png";
        if (badge_key == "kagewani"      || badge_key == "icon_shugo_103") return "ui/orb_icon_gs_kagewani.png";
        if (badge_key == "baku"          || badge_key == "icon_shugo_122") return "ui/orb_icon_gs_baku.png";
        if (badge_key == "hakutaku"      || badge_key == "icon_shugo_106") return "ui/orb_icon_gs_hakutaku.png";
        if (badge_key == "kurama_tengu"  || badge_key == "icon_shugo_119") return "ui/orb_icon_gs_kurama_tengu.png";
        if (badge_key == "nekomata"      || badge_key == "icon_shugo_20")  return "ui/orb_icon_gs_nekomata.png";
        if (badge_key == "tengen_kujaku" || badge_key == "icon_shugo_17")  return "ui/orb_icon_gs_tengen_kujaku.png";
        if (badge_key == "enko"          || badge_key == "icon_shugo_15")  return "ui/orb_icon_gs_enko.png";
        if (badge_key == "shin_roku"     || badge_key == "icon_shugo_22")  return "ui/orb_icon_gs_shin_roku.png";
        if (badge_key == "ho_oh"         || badge_key == "icon_shugo_123") return "ui/orb_icon_gs_ho_oh.png";
        if (badge_key == "kongojishi"    || badge_key == "icon_shugo_18")  return "ui/orb_icon_gs_kongojishi.png";
    }
    switch (gs_id) {
        case 1002u:
        case 102u:  return "ui/orb_icon_gs_ame_no_mitori.png";
        case 1001u:
        case 101u:  return "ui/orb_icon_gs_makami.png";
        case 1003u:
        case 103u:  return "ui/orb_icon_gs_kagewani.png";
        case 1004u:
        case 122u:  return "ui/orb_icon_gs_baku.png";
        case 1005u:
        case 106u:  return "ui/orb_icon_gs_hakutaku.png";
        case 273u:  return "ui/orb_icon_gs_kurama_tengu.png";
        case 197u:  return "ui/orb_icon_gs_nekomata.png";
        case 115u:  return "ui/orb_icon_gs_tengen_kujaku.png";
        case 359u:  return "ui/orb_icon_gs_enko.png";
        case 292u:  return "ui/orb_icon_gs_shin_roku.png";
        case 349u:  return "ui/orb_icon_gs_ho_oh.png";
        case 3u:    return "ui/orb_icon_gs_kongojishi.png";
        default:    return std::string(kOrbIconGsAmeNoMitori);
    }
}

const char* ResolveBurstEmblemRelPath(BurstForm form) noexcept {
    switch (form) {
        case BurstForm::Brute:   return kBurstBrute;
        case BurstForm::Feral:   return kBurstFeral;
        case BurstForm::Phantom: return kBurstPhantom;
        default:                 return kBurstBrute;
    }
}

std::string ResolveButtonIconRelPath(std::string_view icon_id_or_path, const char* fallback_rel) {
    if (icon_id_or_path.empty()) {
        return std::string((fallback_rel != nullptr) ? fallback_rel : kBtnKbmAlt);
    }
    if (icon_id_or_path.find('/') != std::string_view::npos ||
        (icon_id_or_path.size() >= 4u && icon_id_or_path.substr(icon_id_or_path.size() - 4u) == ".png")) {
        return std::string(icon_id_or_path);
    }
    return "buttons/" + std::string(icon_id_or_path) + ".png";
}

std::string ResolveGsBadgeRelPath(std::string_view badge_key) {
    if (badge_key.empty()) {
        return std::string(kIconFallbackYokai);
    }
    if (badge_key.size() >= 4u && badge_key.substr(badge_key.size() - 4u) == ".png") {
        return std::string(badge_key);
    }
    if (badge_key.rfind("gs_badge_", 0u) == 0u) {
        return "ui/" + std::string(badge_key) + ".png";
    }
    if (badge_key.rfind("icon_shugo_", 0u) == 0u) {
        return "spirits/" + std::string(badge_key) + ".png";
    }
    // Phase-1 Proxy Guardian Spirits -> verified native 4K RDB icons in spirits/
    if (badge_key == "makami")        return "spirits/icon_shugo_101.png";
    if (badge_key == "ame_no_mitori") return "spirits/icon_shugo_102.png";
    if (badge_key == "kagewani")      return "spirits/icon_shugo_103.png";
    if (badge_key == "baku")          return "spirits/icon_shugo_122.png";
    if (badge_key == "hakutaku")      return "spirits/icon_shugo_106.png";

    // Native 7 Guardian Spirits -> custom Nioh 3 medallions in ui/gs_badge_<key>.png
    return "ui/gs_badge_" + std::string(badge_key) + ".png";
}

std::filesystem::path ResolveAssetDiskPath(
    const std::filesystem::path& assets_root,
    std::string_view             relative_path) {
    if (assets_root.empty() || relative_path.empty()) {
        return {};
    }
    // Reject path traversal
    if (relative_path.find("..") != std::string_view::npos) {
        return {};
    }
    std::string clean(relative_path);
    std::replace(clean.begin(), clean.end(), '/', '\\');
    return assets_root / std::filesystem::path(clean);
}

bool DecodePngFileRgba(
    const std::filesystem::path& png_path,
    uint32_t&                    out_width,
    uint32_t&                    out_height,
    std::vector<uint8_t>&        out_rgba) {
    out_width  = 0u;
    out_height = 0u;
    out_rgba.clear();

    std::error_code ec;
    if (png_path.empty() || !std::filesystem::exists(png_path, ec) || ec) {
        return false;
    }

    DynOsApi os{};
    if (!os.ResolveOle32()) {
        return false;
    }

    const HRESULT hr_co = os.pCoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool need_uninit = (hr_co == S_OK || hr_co == S_FALSE);
    if (FAILED(hr_co) && hr_co != RPC_E_CHANGED_MODE) {
        return false;
    }

    bool ok = false;
    IWICImagingFactory*     factory   = nullptr;
    IWICBitmapDecoder*      decoder   = nullptr;
    IWICBitmapFrameDecode*  frame     = nullptr;
    IWICFormatConverter*    converter = nullptr;

    do {
        if (FAILED(os.pCoCreateInstance(
                kClsidWicImagingFactory,
                nullptr,
                CLSCTX_INPROC_SERVER,
                __uuidof(IWICImagingFactory),
                reinterpret_cast<void**>(&factory))) ||
            factory == nullptr) {
            break;
        }
        if (FAILED(factory->CreateDecoderFromFilename(
                png_path.c_str(),
                nullptr,
                GENERIC_READ,
                WICDecodeMetadataCacheOnLoad,
                &decoder)) ||
            decoder == nullptr) {
            break;
        }
        if (FAILED(decoder->GetFrame(0u, &frame)) || frame == nullptr) {
            break;
        }
        UINT w = 0u;
        UINT h = 0u;
        if (FAILED(frame->GetSize(&w, &h)) || w == 0u || h == 0u || w > 4096u || h > 4096u) {
            break;
        }
        if (FAILED(factory->CreateFormatConverter(&converter)) || converter == nullptr) {
            break;
        }
        if (FAILED(converter->Initialize(
                frame,
                kGuidWicPixelFormat32bppRGBA,
                WICBitmapDitherTypeNone,
                nullptr,
                0.0,
                WICBitmapPaletteTypeCustom))) {
            break;
        }

        const UINT stride = w * 4u;
        const std::size_t total = static_cast<std::size_t>(stride) * static_cast<std::size_t>(h);
        out_rgba.resize(total);
        if (FAILED(converter->CopyPixels(nullptr, stride, static_cast<UINT>(total), out_rgba.data()))) {
            out_rgba.clear();
            break;
        }
        out_width  = w;
        out_height = h;
        ok         = true;
    } while (false);

    SafeRelease(converter);
    SafeRelease(frame);
    SafeRelease(decoder);
    SafeRelease(factory);
    if (need_uninit) {
        os.pCoUninitialize();
    }
    return ok;
}

} // namespace ui_assets

// ---------------------------------------------------------------------------
// Dx12OverlayHook::Impl
// ---------------------------------------------------------------------------
struct Dx12OverlayHook::Impl {
    static constexpr uint32_t kMaxBackBuffers         = 8u;
    static constexpr uint32_t kMaxSrvDescriptors      = 1024u;
    static constexpr uint32_t kSrvWhiteSlot           = 0u;
    static constexpr uint32_t kSrvFontAtlasSlot       = 1u;
#if YMR_STYLE_CAPTURE
    static constexpr uint32_t kSrvStyleSlot           = 2u;
    static constexpr uint32_t kFirstTextureSrvSlot    = 3u;
    ID3D12Resource* style_tex = nullptr;
    uint64_t style_serial = 0;
#else
    static constexpr uint32_t kFirstTextureSrvSlot    = 2u;
#endif
    static constexpr uint32_t kMaxTextureLoadsPerFrame = 8u;
    static constexpr uint32_t kMaxConsecutiveFaults   = 3u;

    struct FrameContext {
#if YMR_STYLE_CAPTURE
        ID3D12Resource*         style_upload   = nullptr;
#endif
        ID3D12Resource*         back_buffer    = nullptr;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv_handle{};
        ID3D12CommandAllocator* cmd_allocator  = nullptr;
        ID3D12Resource*         vertex_buffer  = nullptr;
        uint8_t*                vb_mapped      = nullptr;
        uint32_t                vb_capacity    = 0u; // in vertices
        ID3D12Resource*         index_buffer   = nullptr;
        uint8_t*                ib_mapped      = nullptr;
        uint32_t                ib_capacity    = 0u; // in indices
        uint64_t                fence_value    = 0u;
    };

    struct TextureRecord {
        enum class State : uint8_t { Ready, Failed };
        State           state    = State::Failed;
        ID3D12Resource* resource = nullptr;
        uint32_t        srv_slot = kSrvWhiteSlot;
        uint32_t        width    = 0u;
        uint32_t        height   = 0u;
    };

    // Lifecycle & configuration
    UiSharedBridge*       bridge          = nullptr;
    std::filesystem::path assets_dir{};
    OverlayLogSinkFn      log_sink        = nullptr;
    DynOsApi              os{};

    std::atomic<bool>     stop_requested{false};
    std::atomic<bool>     detached_on_unload{false};
    std::atomic<bool>     hooks_installed{false};
    std::atomic<bool>     overlay_active{false};
    std::atomic<bool>     wndproc_installed{false};
    std::atomic<bool>     fault_tripped{false};
    std::atomic<uint64_t> rendered_frames{0u};
    std::atomic<uint64_t> present_epoch{0u};
    std::atomic<HWND>     subclassed_hwnd{nullptr};
    std::atomic<WNDPROC>  orig_wndproc{nullptr};
    std::atomic<uint32_t> atomic_view_w{1920u};
    std::atomic<uint32_t> atomic_view_h{1080u};
    uint32_t              consecutive_faults = 0u;

    std::thread           init_thread{};
    std::mutex            render_mutex{};
    std::mutex            queue_mutex{};

    // SafetyHook Inline hooks
    SafetyHookInline      hook_present{};
    SafetyHookInline      hook_resize_buffers{};
    SafetyHookInline      hook_execute_cmd_lists{};

    // Observed DIRECT command queues keyed by ID3D12Device* (Streamline/DLSS-FG safe)
    std::array<ObservedQueueEntry, 8> observed_queues{};

    // Active DX12 objects
    IDXGISwapChain*              bound_swapchain      = nullptr;
    ID3D12Device*                device               = nullptr;
    DXGI_FORMAT                  rtv_format           = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT                  swapchain_rtv_format = DXGI_FORMAT_UNKNOWN;
    uint32_t                     buffer_count      = 0u;
    uint32_t                     viewport_w        = 0u;
    uint32_t                     viewport_h        = 0u;
    ID3D12DescriptorHeap*        rtv_heap          = nullptr;
    ID3D12DescriptorHeap*        srv_heap          = nullptr;
    uint32_t                     rtv_inc_size      = 0u;
    uint32_t                     srv_inc_size      = 0u;
    ID3D12RootSignature*         root_sig          = nullptr;
    ID3D12PipelineState*         pso_alpha         = nullptr;
    ID3D12PipelineState*         pso_additive      = nullptr;
    ID3D12GraphicsCommandList*   cmd_list          = nullptr;
    ID3D12Fence*                 fence             = nullptr;
    HANDLE                       fence_event       = nullptr;
    uint64_t                     next_fence_value  = 0u;

    std::array<FrameContext, kMaxBackBuffers> frames{};
    bool                         swapchain_ready   = false;
    bool                         pipeline_ready    = false;

    // Static white & dynamic font atlas GPU resources
    ID3D12Resource*              white_tex         = nullptr;
    bool                         white_uploaded    = false;
    ID3D12Resource*              font_tex          = nullptr;
    bool                         font_tex_in_psr   = false;
    GdiFontAtlas                 font_atlas{};

    // Lazy texture cache
    uint32_t                     next_srv_slot     = kFirstTextureSrvSlot;
    uint32_t                     fallback_srv_slot = kSrvWhiteSlot;
    bool                         fallback_attempted = false;
    std::unordered_map<std::string, TextureRecord> textures{};
    std::vector<RetiredUpload>   retired_uploads{};

    // Per-frame scratch geometry & UI subsystems
    UiDrawList                   draw_list{};
    std::vector<OverlayVertex>   cpu_verts{};
    std::vector<uint32_t>        cpu_indices{};
    std::vector<OverlayBatch>    cpu_batches{};
    CombatHudRenderer            combat_hud{};
    ShrineAttunementMenu         shrine_menu{};
    LARGE_INTEGER                qpc_freq{};
    LARGE_INTEGER                last_qpc{};
    bool                         has_qpc           = false;

    void Log(const char* fmt, ...) const noexcept {
        if (log_sink == nullptr) return;
        char buf[512];
        va_list args;
        va_start(args, fmt);
        const int n = std::vsnprintf(buf, sizeof(buf), fmt, args);
        va_end(args);
        if (n > 0) {
            log_sink(buf);
        }
    }

    // ---- Safe Dynamic Win32 WndProc Subclass (ZERO static user32.dll imports!) ----
    static LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = static_cast<Impl*>(g_active_impl.load(std::memory_order_acquire));
        WNDPROC orig = (self != nullptr)
                           ? self->orig_wndproc.load(std::memory_order_acquire)
                           : g_saved_orig_wndproc.load(std::memory_order_acquire);
        DynOsApi::FnCallWindowProcW fn_call = (self != nullptr && self->os.pCallWindowProcW != nullptr)
                                                  ? self->os.pCallWindowProcW
                                                  : g_saved_call_wndproc.load(std::memory_order_acquire);

        if (self != nullptr && msg == WM_NCDESTROY) {
            self->UninstallWndProc();
            if (orig != nullptr && fn_call != nullptr) {
                return fn_call(orig, hwnd, msg, wp, lp);
            }
            return 0;
        }

        if (self != nullptr &&
            self->bridge != nullptr &&
            !self->stop_requested.load(std::memory_order_acquire) &&
            !self->fault_tripped.load(std::memory_order_acquire) &&
            self->subclassed_hwnd.load(std::memory_order_acquire) == hwnd) {
            const float view_w = static_cast<float>(self->atomic_view_w.load(std::memory_order_acquire));
            const float view_h = static_cast<float>(self->atomic_view_h.load(std::memory_order_acquire));
            float client_w = view_w;
            float client_h = view_h;
            if (self->os.pGetClientRect != nullptr) {
                RECT rc{};
                if (self->os.pGetClientRect(hwnd, &rc)) {
                    const int cw = rc.right - rc.left;
                    const int ch = rc.bottom - rc.top;
                    if (cw > 1 && ch > 1) {
                        client_w = static_cast<float>(cw);
                        client_h = static_cast<float>(ch);
                    }
                }
            }

            LPARAM mapped_lp = lp;
            const bool is_mouse_msg =
                (msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP ||
                 msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP || msg == WM_MOUSEWHEEL);
            if (is_mouse_msg) {
                POINT pt{};
                pt.x = static_cast<LONG>(static_cast<int16_t>(static_cast<uint16_t>(lp & 0xFFFFu)));
                pt.y = static_cast<LONG>(static_cast<int16_t>(static_cast<uint16_t>((static_cast<uintptr_t>(lp) >> 16) & 0xFFFFu)));
                // Win32 WM_MOUSEWHEEL packs SCREEN coords into lParam -> convert to client coords dynamically!
                if (msg == WM_MOUSEWHEEL && self->os.pScreenToClient != nullptr) {
                    (void)self->os.pScreenToClient(hwnd, &pt);
                }
                // Map client coords -> SwapChain viewport coords so banner & menu hit-tests stay 1:1 even in scaled windowed mode
                if (client_w > 1.0f && client_h > 1.0f && view_w > 1.0f && view_h > 1.0f) {
                    pt.x = static_cast<LONG>(std::lround(static_cast<float>(pt.x) * (view_w / client_w)));
                    pt.y = static_cast<LONG>(std::lround(static_cast<float>(pt.y) * (view_h / client_h)));
                }
                const uint16_t vx16 = static_cast<uint16_t>(static_cast<int16_t>(std::clamp<LONG>(pt.x, -32768L, 32767L)));
                const uint16_t vy16 = static_cast<uint16_t>(static_cast<int16_t>(std::clamp<LONG>(pt.y, -32768L, 32767L)));
                mapped_lp = static_cast<LPARAM>((static_cast<uintptr_t>(vy16) << 16) | static_cast<uintptr_t>(vx16));
            }

            if (Dx12OverlayHook::ProcessOverlayWindowMessage(
                    *self->bridge,
                    static_cast<uint32_t>(msg),
                    static_cast<uintptr_t>(wp),
                    static_cast<intptr_t>(mapped_lp),
                    view_w,
                    view_h)) {
                return 0;
            }
        }

        if (orig != nullptr && fn_call != nullptr) {
            return fn_call(orig, hwnd, msg, wp, lp);
        }
        if (self != nullptr && self->os.pDefWindowProcW != nullptr) {
            return self->os.pDefWindowProcW(hwnd, msg, wp, lp);
        }
        return 0;
    }

    void InstallWndProc(HWND hwnd) noexcept {
        if (hwnd == nullptr) {
            return;
        }
        if (subclassed_hwnd.load(std::memory_order_acquire) == hwnd &&
            wndproc_installed.load(std::memory_order_acquire)) {
            return;
        }
        if (!os.ResolveUser32() || !os.HasWndProcApi()) {
            return;
        }
        if (!os.pIsWindow(hwnd)) {
            return;
        }

        UninstallWndProc();

        g_saved_call_wndproc.store(os.pCallWindowProcW, std::memory_order_release);
        const LONG_PTR cur = os.pGetWindowLongPtrW(hwnd, GWLP_WNDPROC);
        if (cur == 0 || cur == reinterpret_cast<LONG_PTR>(&OverlayWndProc)) {
            return;
        }
        // Pre-seed orig_wndproc BEFORE swapping GWLP_WNDPROC to eliminate any startup message race
        orig_wndproc.store(reinterpret_cast<WNDPROC>(cur), std::memory_order_release);
        g_saved_orig_wndproc.store(reinterpret_cast<WNDPROC>(cur), std::memory_order_release);
        subclassed_hwnd.store(hwnd, std::memory_order_release);

        const LONG_PTR prev = os.pSetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&OverlayWndProc));
        if (prev == 0) {
            subclassed_hwnd.store(nullptr, std::memory_order_release);
            orig_wndproc.store(nullptr, std::memory_order_release);
            return;
        }
        if (prev != reinterpret_cast<LONG_PTR>(&OverlayWndProc)) {
            orig_wndproc.store(reinterpret_cast<WNDPROC>(prev), std::memory_order_release);
            g_saved_orig_wndproc.store(reinterpret_cast<WNDPROC>(prev), std::memory_order_release);
        }
        wndproc_installed.store(true, std::memory_order_release);
        Log("[DX12Overlay] Subclassed game HWND=0x%llX for KBM/Mouse Shrine input.",
            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(hwnd)));
    }

    void UninstallWndProc() noexcept {
        const HWND hwnd = subclassed_hwnd.exchange(nullptr, std::memory_order_acq_rel);
        const WNDPROC orig = orig_wndproc.load(std::memory_order_acquire);
        wndproc_installed.store(false, std::memory_order_release);
        if (hwnd == nullptr || orig == nullptr) {
            return;
        }
        if (os.pIsWindow != nullptr && os.pGetWindowLongPtrW != nullptr && os.pSetWindowLongPtrW != nullptr &&
            os.pIsWindow(hwnd)) {
            const LONG_PTR cur = os.pGetWindowLongPtrW(hwnd, GWLP_WNDPROC);
            if (cur == reinterpret_cast<LONG_PTR>(&OverlayWndProc)) {
                (void)os.pSetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(orig));
                Log("[DX12Overlay] Restored original game WndProc on HWND=0x%llX.",
                    static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(hwnd)));
            }
        }
    }

    // ---- Static SafetyHook Detours ----
    static HRESULT STDMETHODCALLTYPE DetourPresent(IDXGISwapChain* sc, UINT sync_interval, UINT flags) {
        auto* self = static_cast<Impl*>(g_active_impl.load(std::memory_order_acquire));
        if (self != nullptr) {
            if (!self->stop_requested.load(std::memory_order_acquire) &&
                (flags & DXGI_PRESENT_TEST) == 0u &&
                !self->fault_tripped.load(std::memory_order_acquire)) {
                const bool ok = SehInvokeRender(&Impl::OnPresentEntry, self, sc, sync_interval, flags);
                t_in_our_execute_command_lists = false;
                if (!ok) {
                    self->HandleSehFault("Present");
                }
            }
            return self->hook_present.stdcall<HRESULT>(sc, sync_interval, flags);
        }
        return S_OK;
    }

    static HRESULT STDMETHODCALLTYPE DetourResizeBuffers(
        IDXGISwapChain* sc,
        UINT            buffer_count_arg,
        UINT            width_arg,
        UINT            height_arg,
        DXGI_FORMAT     new_format,
        UINT            swapchain_flags) {
        auto* self = static_cast<Impl*>(g_active_impl.load(std::memory_order_acquire));
        if (self != nullptr) {
            if (!self->stop_requested.load(std::memory_order_acquire)) {
                const bool ok = SehInvokeResize(&Impl::OnResizeBuffersEntry, self, sc);
                if (!ok) {
                    self->HandleSehFault("ResizeBuffers");
                }
            }
            return self->hook_resize_buffers.stdcall<HRESULT>(
                sc, buffer_count_arg, width_arg, height_arg, new_format, swapchain_flags);
        }
        return S_OK;
    }

    static void STDMETHODCALLTYPE DetourExecuteCommandLists(
        ID3D12CommandQueue*         queue,
        UINT                        num_lists,
        ID3D12CommandList* const*   lists) {
        auto* self = static_cast<Impl*>(g_active_impl.load(std::memory_order_acquire));
        if (self != nullptr) {
            if (!t_in_our_execute_command_lists &&
                !self->stop_requested.load(std::memory_order_acquire) &&
                !self->fault_tripped.load(std::memory_order_acquire)) {
                (void)SehInvokeExec(&Impl::OnExecuteCommandListsEntry, self, queue);
            }
            self->hook_execute_cmd_lists.stdcall<void>(queue, num_lists, lists);
        }
    }

    static void OnPresentEntry(void* ctx, IDXGISwapChain* sc, UINT, UINT) {
        static_cast<Impl*>(ctx)->HandlePresent(sc);
    }

    static void OnResizeBuffersEntry(void* ctx, IDXGISwapChain* sc) {
        static_cast<Impl*>(ctx)->HandleResizeBuffers(sc);
    }

    static void OnExecuteCommandListsEntry(void* ctx, ID3D12CommandQueue* queue) {
        static_cast<Impl*>(ctx)->HandleExecuteCommandLists(queue);
    }

    void HandleSehFault(const char* stage) noexcept {
        ++consecutive_faults;
        Log("[DX12Overlay] SEH fault caught in %s (count=%u/%u).", stage, consecutive_faults, kMaxConsecutiveFaults);
        if (consecutive_faults >= kMaxConsecutiveFaults) {
            fault_tripped.store(true, std::memory_order_release);
            overlay_active.store(false, std::memory_order_release);
            if (bridge != nullptr) {
                bridge->SetShrineMenuVisible(false);
                bridge->SetShrineBannerVisible(false);
                bridge->SetOverlayEnabled(false);
            }
            Log("[DX12Overlay] Fault circuit breaker tripped — overlay safely disabled.");
        }
    }

    // ---- Background Hook Installation (Off Loader Lock) ----
    static DWORD SehRunInitWorker(Impl* self) noexcept {
        __try {
            self->InitWorkerBodyCpp();
            return 0;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return GetExceptionCode();
        }
    }

    __declspec(noinline) void InitWorkerBodyCpp() {
        try {
            // Wait until game has loaded dxgi.dll + d3d12.dll (checks every 50ms up to 30s)
            for (int attempt = 0; attempt < 600 && !stop_requested.load(std::memory_order_acquire); ++attempt) {
                if (os.ResolveDx12AlreadyLoaded()) {
                    // Interruptible 600ms settle window so Streamline / sl.interposer finishes wrapping DXGI
                    for (int w = 0; w < 6 && !stop_requested.load(std::memory_order_acquire); ++w) {
                        Sleep(100);
                    }
                    break;
                }
                Sleep(50);
            }

            if (stop_requested.load(std::memory_order_acquire)) {
                return;
            }

            if (!os.ResolveDx12AlreadyLoaded()) {
                Log("[DX12Overlay] d3d12.dll/dxgi.dll not loaded after timeout; overlay skipped gracefully.");
                if (bridge != nullptr) {
                    bridge->SetOverlayEnabled(false);
                }
                return;
            }

            // Probe loaded third-party overlay/interposer/proxy modules via KERNEL32 GetModuleHandleW
            {
                struct OverlayModuleProbe {
                    const wchar_t* wide_name;
                    const char*    narrow_name;
                };
                static constexpr OverlayModuleProbe kOverlayProbes[] = {
                    { L"sl.interposer.dll",         "sl.interposer.dll" },
                    { L"RTSSHooks64.dll",           "RTSSHooks64.dll" },
                    { L"ReShade64.dll",             "ReShade64.dll" },
                    { L"SpecialK64.dll",            "SpecialK64.dll" },
                    { L"gameoverlayrenderer64.dll", "gameoverlayrenderer64.dll" },
                    { L"nvspcap64.dll",             "nvspcap64.dll" },
                    { L"amdihk64.dll",              "amdihk64.dll" },
                    { L"OverlayHook64.dll",         "OverlayHook64.dll" },
                };
                char detected_buf[320]{};
                size_t pos = 0u;
                for (const auto& probe : kOverlayProbes) {
                    if (GetModuleHandleW(probe.wide_name) != nullptr) {
                        const int written = std::snprintf(
                            detected_buf + pos,
                            sizeof(detected_buf) - pos,
                            "%s%s",
                            pos == 0u ? "" : ", ",
                            probe.narrow_name);
                        if (written > 0 && pos + static_cast<size_t>(written) < sizeof(detected_buf)) {
                            pos += static_cast<size_t>(written);
                        }
                    }
                }
                if (pos == 0u) {
                    std::snprintf(detected_buf, sizeof(detected_buf), "none");
                }
                Log("[DX12 ENV] Loaded overlays/interposers: %s", detected_buf);
            }

            void* fn_present = nullptr;
            void* fn_resize  = nullptr;
            void* fn_exec    = nullptr;
            if (!ResolveDummyVtableSlots(fn_present, fn_resize, fn_exec)) {
                Log("[DX12Overlay] Dummy SwapChain vtable resolution failed; overlay disabled safely.");
                if (bridge != nullptr) {
                    bridge->SetOverlayEnabled(false);
                }
                return;
            }

            if (stop_requested.load(std::memory_order_acquire)) {
                return;
            }

            // Create all 3 hooks StartDisabled so live DX12 threads can NEVER enter Detour*
            // before hook_present / hook_resize_buffers / hook_execute_cmd_lists hold valid trampolines!
            auto hp = safetyhook::InlineHook::create(fn_present, &DetourPresent, safetyhook::InlineHook::StartDisabled);
            auto hr = safetyhook::InlineHook::create(fn_resize, &DetourResizeBuffers, safetyhook::InlineHook::StartDisabled);
            auto he = safetyhook::InlineHook::create(fn_exec, &DetourExecuteCommandLists, safetyhook::InlineHook::StartDisabled);
            if (!hp.has_value() || !hr.has_value() || !he.has_value()) {
                hook_execute_cmd_lists.reset();
                hook_resize_buffers.reset();
                hook_present.reset();
                hooks_installed.store(false, std::memory_order_release);
                overlay_active.store(false, std::memory_order_release);
                if (bridge != nullptr) {
                    bridge->SetOverlayEnabled(false);
                }
                Log("[DX12Overlay] SafetyHookInline creation failed on DX12/DXGI vtable slots; rolled back. Set EnableOverlayUI=0 in plugins\\YokaiMorphRevival.ini to bypass overlay/frame-gen conflicts.");
                return;
            }

            hook_present           = std::move(*hp);
            hook_resize_buffers    = std::move(*hr);
            hook_execute_cmd_lists = std::move(*he);

            if (stop_requested.load(std::memory_order_acquire) ||
                !hook_execute_cmd_lists.enable().has_value() ||
                !hook_resize_buffers.enable().has_value() ||
                !hook_present.enable().has_value()) {
                hook_execute_cmd_lists.reset();
                hook_resize_buffers.reset();
                hook_present.reset();
                hooks_installed.store(false, std::memory_order_release);
                overlay_active.store(false, std::memory_order_release);
                if (bridge != nullptr) {
                    bridge->SetOverlayEnabled(false);
                }
                Log("[DX12Overlay] SafetyHookInline enable failed or cancelled; rolled back cleanly. Set EnableOverlayUI=0 in plugins\\YokaiMorphRevival.ini to bypass overlay/frame-gen conflicts.");
                return;
            }

            hooks_installed.store(true, std::memory_order_release);
            Log("[DX12Overlay] Installed DX12/DXGI hooks (Present=0x%llX Resize=0x%llX Exec=0x%llX).",
                static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(fn_present)),
                static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(fn_resize)),
                static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(fn_exec)));
        } catch (const std::exception& ex) {
            hook_execute_cmd_lists.reset();
            hook_resize_buffers.reset();
            hook_present.reset();
            hooks_installed.store(false, std::memory_order_release);
            overlay_active.store(false, std::memory_order_release);
            fault_tripped.store(true, std::memory_order_release);
            if (bridge != nullptr) {
                bridge->SetOverlayEnabled(false);
            }
            Log("[DX12 INIT] C++ exception during overlay init (%s); rolled back hooks and disabled overlay. Set EnableOverlayUI=0 in plugins\\YokaiMorphRevival.ini to bypass overlay/frame-gen conflicts.",
                ex.what() != nullptr ? ex.what() : "unknown");
        } catch (...) {
            hook_execute_cmd_lists.reset();
            hook_resize_buffers.reset();
            hook_present.reset();
            hooks_installed.store(false, std::memory_order_release);
            overlay_active.store(false, std::memory_order_release);
            fault_tripped.store(true, std::memory_order_release);
            if (bridge != nullptr) {
                bridge->SetOverlayEnabled(false);
            }
            Log("[DX12 INIT] Unknown C++ exception during overlay init; rolled back hooks and disabled overlay. Set EnableOverlayUI=0 in plugins\\YokaiMorphRevival.ini to bypass overlay/frame-gen conflicts.");
        }
    }

    void InitWorkerProc() {
        const DWORD seh_code = SehRunInitWorker(this);
        if (seh_code != 0) {
            hook_execute_cmd_lists.reset();
            hook_resize_buffers.reset();
            hook_present.reset();
            hooks_installed.store(false, std::memory_order_release);
            overlay_active.store(false, std::memory_order_release);
            fault_tripped.store(true, std::memory_order_release);
            if (bridge != nullptr) {
                bridge->SetOverlayEnabled(false);
            }
            Log("[DX12 INIT] Fatal SEH exception 0x%08lX during overlay init; rolled back hooks and disabled overlay. Set EnableOverlayUI=0 in plugins\\YokaiMorphRevival.ini to bypass overlay/frame-gen conflicts.",
                static_cast<unsigned long>(seh_code));
        }
    }

    static LRESULT CALLBACK DummyWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = static_cast<Impl*>(g_active_impl.load(std::memory_order_acquire));
        if (self != nullptr && self->os.pDefWindowProcW != nullptr) {
            return self->os.pDefWindowProcW(hwnd, msg, wp, lp);
        }
        return 0;
    }

    bool ResolveDummyVtableSlots(void*& out_present, void*& out_resize, void*& out_exec) {
        out_present = nullptr;
        out_resize  = nullptr;
        out_exec    = nullptr;

        if (!os.ResolveUser32()) {
            return false;
        }

        const wchar_t* kClassName = L"YMR_V3_DummyDx12OverlayClass";
        WNDCLASSEXW wc{};
        wc.cbSize        = sizeof(wc);
        wc.style         = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc   = &DummyWndProc;
        wc.hInstance     = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClassName;
        const ATOM atom = os.pRegisterClassExW(&wc);
        if (atom == 0) {
            return false;
        }

        HWND hwnd = os.pCreateWindowExW(
            0u, kClassName, L"YMR_Dummy", WS_OVERLAPPEDWINDOW,
            0, 0, 160, 120, nullptr, nullptr, wc.hInstance, nullptr);
        if (hwnd == nullptr) {
            os.pUnregisterClassW(kClassName, wc.hInstance);
            return false;
        }

        IDXGIFactory1*      factory          = nullptr;
        IDXGIFactory6*      factory6         = nullptr;
        IDXGIAdapter1*      selected_adapter = nullptr;
        ID3D12Device*       dev              = nullptr;
        ID3D12CommandQueue* queue            = nullptr;
        IDXGISwapChain*     sc               = nullptr;
        bool                used_high_perf   = false;
        DXGI_ADAPTER_DESC1  selected_desc{};
        bool                ok               = false;

        do {
            if (FAILED(os.pCreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))) || !factory) {
                break;
            }

            // Prefer high-performance discrete GPU on dual-GPU / Optimus laptops via IDXGIFactory6
            if (SUCCEEDED(factory->QueryInterface(__uuidof(IDXGIFactory6), reinterpret_cast<void**>(&factory6))) && factory6 != nullptr) {
                for (UINT idx = 0u; idx < 8u; ++idx) {
                    IDXGIAdapter1* cand = nullptr;
                    const HRESULT enum_hr = factory6->EnumAdapterByGpuPreference(
                        idx,
                        DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                        __uuidof(IDXGIAdapter1),
                        reinterpret_cast<void**>(&cand));
                    if (FAILED(enum_hr) || cand == nullptr) {
                        break;
                    }
                    DXGI_ADAPTER_DESC1 desc{};
                    const HRESULT desc_hr = cand->GetDesc1(&desc);
                    if (FAILED(desc_hr) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0u) {
                        SafeRelease(cand);
                        continue;
                    }
                    const HRESULT dev_hr = os.pD3D12CreateDevice(
                        cand,
                        D3D_FEATURE_LEVEL_11_0,
                        __uuidof(ID3D12Device),
                        reinterpret_cast<void**>(&dev));
                    if (SUCCEEDED(dev_hr) && dev != nullptr) {
                        selected_adapter = cand;
                        selected_desc    = desc;
                        used_high_perf   = true;
                        break;
                    }
                    SafeRelease(cand);
                }
            }

            if (dev == nullptr) {
                const HRESULT fallback_hr = os.pD3D12CreateDevice(
                    nullptr,
                    D3D_FEATURE_LEVEL_11_0,
                    __uuidof(ID3D12Device),
                    reinterpret_cast<void**>(&dev));
                if (FAILED(fallback_hr) || !dev) {
                    Log("[DX12 INIT] Dummy device creation failed on default adapter (hr=0x%08lX).",
                        static_cast<unsigned long>(fallback_hr));
                    break;
                }
                Log("[DX12 INIT] Dummy device created on default adapter (fallback from high-performance preference).");
            } else if (used_high_perf) {
                char adapter_name[256]{};
                const int n = WideCharToMultiByte(
                    CP_UTF8, 0, selected_desc.Description, -1,
                    adapter_name, static_cast<int>(sizeof(adapter_name)),
                    nullptr, nullptr);
                if (n <= 0) {
                    std::snprintf(adapter_name, sizeof(adapter_name), "Unknown");
                }
                Log("[DX12 INIT] Dummy device created on high-performance adapter: %s (Vendor=0x%04X Device=0x%04X)",
                    adapter_name,
                    static_cast<unsigned int>(selected_desc.VendorId),
                    static_cast<unsigned int>(selected_desc.DeviceId));
            }
            D3D12_COMMAND_QUEUE_DESC qd{};
            qd.Type     = D3D12_COMMAND_LIST_TYPE_DIRECT;
            qd.Flags    = D3D12_COMMAND_QUEUE_FLAG_NONE;
            if (FAILED(dev->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), reinterpret_cast<void**>(&queue))) || !queue) {
                break;
            }

            DXGI_SWAP_CHAIN_DESC sd{};
            sd.BufferCount       = 2u;
            sd.BufferDesc.Width  = 160u;
            sd.BufferDesc.Height = 120u;
            sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            sd.BufferUsage       = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            sd.OutputWindow      = hwnd;
            sd.SampleDesc.Count  = 1u;
            sd.Windowed          = TRUE;
            sd.SwapEffect        = DXGI_SWAP_EFFECT_FLIP_DISCARD;

            if (FAILED(factory->CreateSwapChain(queue, &sd, &sc)) || !sc) {
                break;
            }

            auto* sc_vtable = *reinterpret_cast<void***>(sc);
            auto* q_vtable  = *reinterpret_cast<void***>(queue);
            out_present = sc_vtable[8];  // IDXGISwapChain::Present
            out_resize  = sc_vtable[13]; // IDXGISwapChain::ResizeBuffers
            out_exec    = q_vtable[10];  // ID3D12CommandQueue::ExecuteCommandLists
            ok = (out_present != nullptr && out_resize != nullptr && out_exec != nullptr);
        } while (false);

        SafeRelease(sc);
        SafeRelease(queue);
        SafeRelease(dev);
        SafeRelease(selected_adapter);
        SafeRelease(factory6);
        SafeRelease(factory);
        os.pDestroyWindow(hwnd);
        os.pUnregisterClassW(kClassName, wc.hInstance);
        return ok;
    }

    // ---- Streamline-Safe Command Queue Capture ----
    void HandleExecuteCommandLists(ID3D12CommandQueue* queue) {
        ID3D12Device* dev = nullptr;
        if (!SehQueryQueueDeviceIfDirect(queue, &dev) || dev == nullptr) {
            return;
        }
        const uint64_t epoch = present_epoch.load(std::memory_order_acquire);
        {
            std::scoped_lock lock(queue_mutex);
            ObservedQueueEntry* target = nullptr;
            ObservedQueueEntry* oldest = &observed_queues[0];
            for (auto& e : observed_queues) {
                if (e.device == dev) {
                    target = &e;
                    break;
                }
                if (e.device == nullptr && target == nullptr) {
                    target = &e;
                }
                if (e.epoch < oldest->epoch) {
                    oldest = &e;
                }
            }
            if (target == nullptr) {
                target = oldest;
            }
            target->device = dev;
            target->queue  = queue;
            target->epoch  = epoch;
        }
        dev->Release();
    }

    ID3D12CommandQueue* FindVerifiedDirectQueue(ID3D12Device* expected_dev) {
        const uint64_t cur_epoch = present_epoch.load(std::memory_order_acquire);
        ID3D12CommandQueue* candidate = nullptr;
        {
            std::scoped_lock lock(queue_mutex);
            for (const auto& e : observed_queues) {
                if (e.device == expected_dev && e.queue != nullptr &&
                    (cur_epoch <= e.epoch + 2u)) {
                    candidate = e.queue;
                    break;
                }
            }
        }
        if (candidate == nullptr) {
            return nullptr;
        }
        if (!SehVerifyQueueMatchesDevice(candidate, expected_dev)) {
            return nullptr;
        }
        return candidate;
    }

    void ClearObservedQueues() {
        std::scoped_lock lock(queue_mutex);
        for (auto& e : observed_queues) {
            e = ObservedQueueEntry{};
        }
    }

    // ---- GPU Sync & Cleanup ----
    void WaitForGpuIdle(ID3D12CommandQueue* queue_opt) noexcept {
        if (fence == nullptr || fence_event == nullptr) {
            return;
        }
        if (queue_opt != nullptr && device != nullptr && SehVerifyQueueMatchesDevice(queue_opt, device)) {
            const uint64_t fv = ++next_fence_value;
            if (SUCCEEDED(queue_opt->Signal(fence, fv))) {
                if (fence->GetCompletedValue() < fv) {
                    if (SUCCEEDED(fence->SetEventOnCompletion(fv, fence_event))) {
                        WaitForSingleObject(fence_event, 1500u);
                    }
                }
                return;
            }
        }
        if (next_fence_value > 0u && fence->GetCompletedValue() < next_fence_value) {
            if (SUCCEEDED(fence->SetEventOnCompletion(next_fence_value, fence_event))) {
                WaitForSingleObject(fence_event, 1500u);
            }
        }
    }

    void FlushRetiredUploads(bool force_all) noexcept {
        const uint64_t completed = (!force_all && fence != nullptr) ? fence->GetCompletedValue() : UINT64_MAX;
        std::size_t write_idx = 0u;
        for (std::size_t i = 0u; i < retired_uploads.size(); ++i) {
            if (force_all || retired_uploads[i].fence_value <= completed) {
                SafeRelease(retired_uploads[i].resource);
            } else {
                retired_uploads[write_idx++] = retired_uploads[i];
            }
        }
        retired_uploads.resize(write_idx);
    }

    void ReleaseBackBufferResources() noexcept {
        for (auto& f : frames) {
#if YMR_STYLE_CAPTURE
            SafeRelease(f.style_upload);
#endif
            SafeRelease(f.back_buffer);
            SafeRelease(f.cmd_allocator);
            if (f.vertex_buffer != nullptr) {
                f.vertex_buffer->Unmap(0u, nullptr);
                f.vb_mapped = nullptr;
                SafeRelease(f.vertex_buffer);
            }
            if (f.index_buffer != nullptr) {
                f.index_buffer->Unmap(0u, nullptr);
                f.ib_mapped = nullptr;
                SafeRelease(f.index_buffer);
            }
            f.vb_capacity = 0u;
            f.ib_capacity = 0u;
            f.fence_value = 0u;
        }
        SafeRelease(rtv_heap);
        buffer_count         = 0u;
        viewport_w           = 0u;
        viewport_h           = 0u;
        swapchain_rtv_format = DXGI_FORMAT_UNKNOWN;
        swapchain_ready      = false;
    }

    void ReleaseAllDeviceResources() noexcept {
        FlushRetiredUploads(true);
        ReleaseBackBufferResources();
        for (auto& kv : textures) {
            SafeRelease(kv.second.resource);
        }
        textures.clear();
        next_srv_slot      = kFirstTextureSrvSlot;
        fallback_srv_slot  = kSrvWhiteSlot;
        fallback_attempted = false;

#if YMR_STYLE_CAPTURE
        SafeRelease(style_tex);
        style_serial = 0;
        C1StyleClose();
#endif
        SafeRelease(white_tex);
        white_uploaded = false;
        SafeRelease(font_tex);
        font_tex_in_psr = false;
        font_atlas.Shutdown();

        SafeRelease(cmd_list);
        SafeRelease(pso_alpha);
        SafeRelease(pso_additive);
        SafeRelease(root_sig);
        SafeRelease(srv_heap);
        SafeRelease(fence);
        if (fence_event != nullptr) {
            CloseHandle(fence_event);
            fence_event = nullptr;
        }
        SafeRelease(device);
        bound_swapchain = nullptr;
        rtv_format      = DXGI_FORMAT_UNKNOWN;
        pipeline_ready  = false;
    }

    void HandleResizeBuffers(IDXGISwapChain* sc) {
        std::scoped_lock lock(render_mutex);
        if (sc != bound_swapchain) {
            return;
        }
        ID3D12CommandQueue* q = (device != nullptr) ? FindVerifiedDirectQueue(device) : nullptr;
        WaitForGpuIdle(q);
        FlushRetiredUploads(true);
        ReleaseBackBufferResources();
        ClearObservedQueues();
    }

    // ---- Pipeline & Swapchain Initialization ----
    bool EnsureDevicePipeline(ID3D12Device* dev, DXGI_FORMAT fmt, ID3D12CommandQueue* queue) {
        if (pipeline_ready && device == dev && rtv_format == fmt) {
            return true;
        }

        if (device != dev) {
            if (device != nullptr) {
                WaitForGpuIdle(nullptr);
            }
            ReleaseAllDeviceResources();
            device = dev;
            device->AddRef();
        } else {
            // Only format changed: drain GPU work referencing live PSOs before releasing them
            WaitForGpuIdle(queue);
            pipeline_ready = false;
            SafeRelease(pso_alpha);
            SafeRelease(pso_additive);
        }

        rtv_format = fmt;

        if (srv_heap == nullptr) {
            D3D12_DESCRIPTOR_HEAP_DESC shd{};
            shd.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            shd.NumDescriptors = kMaxSrvDescriptors;
            shd.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            if (FAILED(device->CreateDescriptorHeap(&shd, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void**>(&srv_heap)))) {
                return false;
            }
            srv_inc_size = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        }

        if (fence == nullptr) {
            if (FAILED(device->CreateFence(0u, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), reinterpret_cast<void**>(&fence)))) {
                return false;
            }
            fence_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            if (fence_event == nullptr) {
                return false;
            }
        }

        if (root_sig == nullptr) {
            D3D12_DESCRIPTOR_RANGE range{};
            range.RangeType                         = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            range.NumDescriptors                    = 1u;
            range.BaseShaderRegister                = 0u;
            range.RegisterSpace                     = 0u;
            range.OffsetInDescriptorsFromTableStart = 0u;

            D3D12_ROOT_PARAMETER params[2]{};
            params[0].ParameterType            = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            params[0].Constants.ShaderRegister = 0u;
            params[0].Constants.RegisterSpace  = 0u;
            params[0].Constants.Num32BitValues = 4u;
            params[0].ShaderVisibility         = D3D12_SHADER_VISIBILITY_ALL;

            params[1].ParameterType                       = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[1].DescriptorTable.NumDescriptorRanges = 1u;
            params[1].DescriptorTable.pDescriptorRanges   = &range;
            params[1].ShaderVisibility                    = D3D12_SHADER_VISIBILITY_PIXEL;

            D3D12_STATIC_SAMPLER_DESC sampler{};
            sampler.Filter           = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            sampler.AddressU         = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sampler.AddressV         = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sampler.AddressW         = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sampler.ComparisonFunc   = D3D12_COMPARISON_FUNC_ALWAYS;
            sampler.MaxLOD           = D3D12_FLOAT32_MAX;
            sampler.ShaderRegister   = 0u;
            sampler.RegisterSpace    = 0u;
            sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

            D3D12_ROOT_SIGNATURE_DESC rsd{};
            rsd.NumParameters     = 2u;
            rsd.pParameters       = params;
            rsd.NumStaticSamplers = 1u;
            rsd.pStaticSamplers   = &sampler;
            rsd.Flags             = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

            ID3DBlob* sig_blob = nullptr;
            ID3DBlob* err_blob = nullptr;
            const HRESULT hr_ser = os.pD3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig_blob, &err_blob);
            if (FAILED(hr_ser) || sig_blob == nullptr) {
                Log("[DX12Overlay] D3D12SerializeRootSignature failed hr=0x%08X err=%s",
                    static_cast<unsigned>(hr_ser),
                    (err_blob && err_blob->GetBufferPointer()) ? static_cast<const char*>(err_blob->GetBufferPointer()) : "<none>");
                SafeRelease(err_blob);
                SafeRelease(sig_blob);
                return false;
            }
            SafeRelease(err_blob);
            const HRESULT hr_rs = device->CreateRootSignature(
                0u, sig_blob->GetBufferPointer(), sig_blob->GetBufferSize(),
                __uuidof(ID3D12RootSignature), reinterpret_cast<void**>(&root_sig));
            SafeRelease(sig_blob);
            if (FAILED(hr_rs) || root_sig == nullptr) {
                Log("[DX12Overlay] CreateRootSignature failed hr=0x%08X", static_cast<unsigned>(hr_rs));
                return false;
            }
        }

        // Create Alpha & Additive PSOs matching current backbuffer RTV format
        static constexpr D3D12_INPUT_ELEMENT_DESC kInputElems[3] = {
            {"POSITION", 0u, DXGI_FORMAT_R32G32_FLOAT,   0u, 0u,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u},
            {"TEXCOORD", 0u, DXGI_FORMAT_R32G32_FLOAT,   0u, 8u,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u},
            {"COLOR",    0u, DXGI_FORMAT_R8G8B8A8_UNORM, 0u, 16u, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0u},
        };

        auto create_pso = [&](bool additive, ID3D12PipelineState*& out_pso) -> bool {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
            pd.pRootSignature        = root_sig;
            pd.VS                    = {kOverlayVsBytecode, sizeof(kOverlayVsBytecode)};
            pd.PS                    = {kOverlayPsBytecode, sizeof(kOverlayPsBytecode)};
            pd.InputLayout           = {kInputElems, 3u};
            pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            pd.NumRenderTargets      = 1u;
            pd.RTVFormats[0]         = rtv_format;
            pd.SampleDesc.Count      = 1u;
            pd.SampleMask            = UINT_MAX;

            pd.RasterizerState.FillMode              = D3D12_FILL_MODE_SOLID;
            pd.RasterizerState.CullMode              = D3D12_CULL_MODE_NONE;
            pd.RasterizerState.DepthClipEnable       = TRUE;

            D3D12_RENDER_TARGET_BLEND_DESC& rt = pd.BlendState.RenderTarget[0];
            rt.BlendEnable           = TRUE;
            rt.SrcBlend              = D3D12_BLEND_SRC_ALPHA;
            rt.DestBlend             = additive ? D3D12_BLEND_ONE : D3D12_BLEND_INV_SRC_ALPHA;
            rt.BlendOp               = D3D12_BLEND_OP_ADD;
            rt.SrcBlendAlpha         = D3D12_BLEND_ONE;
            rt.DestBlendAlpha        = D3D12_BLEND_INV_SRC_ALPHA;
            rt.BlendOpAlpha          = D3D12_BLEND_OP_ADD;
            rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

            const HRESULT hr_pso = device->CreateGraphicsPipelineState(
                &pd, __uuidof(ID3D12PipelineState), reinterpret_cast<void**>(&out_pso));
            if (FAILED(hr_pso) || out_pso == nullptr) {
                Log("[DX12Overlay] CreateGraphicsPipelineState(add=%d) failed hr=0x%08X vs=%zu ps=%zu",
                    additive ? 1 : 0, static_cast<unsigned>(hr_pso),
                    sizeof(kOverlayVsBytecode), sizeof(kOverlayPsBytecode));
                return false;
            }
            return true;
        };

        if (!create_pso(false, pso_alpha) || !create_pso(true, pso_additive)) {
            return false;
        }

        if (!font_atlas.IsReady()) {
            (void)font_atlas.Initialize(&os);
        }

        pipeline_ready = true;
        return true;
    }

    bool EnsureSwapChainResources(IDXGISwapChain* sc, const DXGI_SWAP_CHAIN_DESC& sd, DXGI_FORMAT fmt, ID3D12CommandQueue* queue) {
        if (swapchain_ready && bound_swapchain == sc &&
            swapchain_rtv_format == fmt &&
            viewport_w == sd.BufferDesc.Width && viewport_h == sd.BufferDesc.Height &&
            buffer_count == std::min<uint32_t>(sd.BufferCount, kMaxBackBuffers)) {
            return true;
        }

        if (swapchain_ready) {
            WaitForGpuIdle(queue);
            FlushRetiredUploads(true);
        }
        ReleaseBackBufferResources();
        bound_swapchain      = sc;
        swapchain_rtv_format = fmt;
        buffer_count         = std::min<uint32_t>(sd.BufferCount, kMaxBackBuffers);
        viewport_w           = sd.BufferDesc.Width;
        viewport_h           = sd.BufferDesc.Height;
        atomic_view_w.store(viewport_w, std::memory_order_release);
        atomic_view_h.store(viewport_h, std::memory_order_release);
        if (buffer_count == 0u || viewport_w < 320u || viewport_h < 240u) {
            return false;
        }
        if (sd.OutputWindow != nullptr) {
            InstallWndProc(sd.OutputWindow);
        }

        D3D12_DESCRIPTOR_HEAP_DESC rhd{};
        rhd.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rhd.NumDescriptors = buffer_count;
        if (FAILED(device->CreateDescriptorHeap(&rhd, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void**>(&rtv_heap)))) {
            return false;
        }
        rtv_inc_size = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

        D3D12_CPU_DESCRIPTOR_HANDLE rtv_cpu = rtv_heap->GetCPUDescriptorHandleForHeapStart();
        D3D12_RENDER_TARGET_VIEW_DESC rtv_desc{};
        rtv_desc.Format        = fmt;
        rtv_desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;

        for (uint32_t i = 0u; i < buffer_count; ++i) {
            if (FAILED(sc->GetBuffer(i, __uuidof(ID3D12Resource), reinterpret_cast<void**>(&frames[i].back_buffer))) ||
                frames[i].back_buffer == nullptr) {
                ReleaseBackBufferResources();
                return false;
            }
            frames[i].rtv_handle = rtv_cpu;
            device->CreateRenderTargetView(frames[i].back_buffer, &rtv_desc, rtv_cpu);
            rtv_cpu.ptr += rtv_inc_size;

            if (FAILED(device->CreateCommandAllocator(
                    D3D12_COMMAND_LIST_TYPE_DIRECT,
                    __uuidof(ID3D12CommandAllocator),
                    reinterpret_cast<void**>(&frames[i].cmd_allocator))) ||
                frames[i].cmd_allocator == nullptr) {
                ReleaseBackBufferResources();
                return false;
            }
        }

        if (cmd_list == nullptr) {
            if (FAILED(device->CreateCommandList(
                    0u,
                    D3D12_COMMAND_LIST_TYPE_DIRECT,
                    frames[0].cmd_allocator,
                    pso_alpha,
                    __uuidof(ID3D12GraphicsCommandList),
                    reinterpret_cast<void**>(&cmd_list))) ||
                cmd_list == nullptr) {
                ReleaseBackBufferResources();
                return false;
            }
            cmd_list->Close();
        }

        swapchain_ready = true;
        return true;
    }

    // ---- GPU Texture Creation & Upload Helpers ----
    D3D12_CPU_DESCRIPTOR_HANDLE SrvCpuHandle(uint32_t slot) const noexcept {
        D3D12_CPU_DESCRIPTOR_HANDLE h = srv_heap->GetCPUDescriptorHandleForHeapStart();
        h.ptr += static_cast<SIZE_T>(slot) * srv_inc_size;
        return h;
    }

    D3D12_GPU_DESCRIPTOR_HANDLE SrvGpuHandle(uint32_t slot) const noexcept {
        D3D12_GPU_DESCRIPTOR_HANDLE h = srv_heap->GetGPUDescriptorHandleForHeapStart();
        h.ptr += static_cast<UINT64>(slot) * srv_inc_size;
        return h;
    }

    bool CreateTexture2DResource(uint32_t w, uint32_t h, uint32_t srv_slot, ID3D12Resource*& out_tex) {
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = D3D12_HEAP_TYPE_DEFAULT;

        D3D12_RESOURCE_DESC rd{};
        rd.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        rd.Width            = w;
        rd.Height           = h;
        rd.DepthOrArraySize = 1u;
        rd.MipLevels        = 1u;
        rd.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
        rd.SampleDesc.Count = 1u;
        rd.Layout           = D3D12_TEXTURE_LAYOUT_UNKNOWN;

        if (FAILED(device->CreateCommittedResource(
                &hp, D3D12_HEAP_FLAG_NONE, &rd,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                __uuidof(ID3D12Resource), reinterpret_cast<void**>(&out_tex))) ||
            out_tex == nullptr) {
            return false;
        }

        D3D12_SHADER_RESOURCE_VIEW_DESC svd{};
        svd.Format                  = DXGI_FORMAT_R8G8B8A8_UNORM;
        svd.ViewDimension           = D3D12_SRV_DIMENSION_TEXTURE2D;
        svd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        svd.Texture2D.MipLevels     = 1u;
        device->CreateShaderResourceView(out_tex, &svd, SrvCpuHandle(srv_slot));
        return true;
    }

    bool RecordTextureUpload(
        ID3D12Resource* dst_tex,
        uint32_t        w,
        uint32_t        h,
        const uint8_t*  rgba_pixels,
        bool            already_in_psr,
        uint64_t        retire_fence_val,
        ID3D12Resource** per_frame = nullptr) {
        const uint32_t row_bytes = w * 4u;
        const uint32_t row_pitch = (row_bytes + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u) &
                                   ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u);
        const UINT64 upload_bytes = static_cast<UINT64>(row_pitch) * static_cast<UINT64>(h);

        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = D3D12_HEAP_TYPE_UPLOAD;

        D3D12_RESOURCE_DESC bd{};
        bd.Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER;
        bd.Width            = upload_bytes;
        bd.Height           = 1u;
        bd.DepthOrArraySize = 1u;
        bd.MipLevels        = 1u;
        bd.Format           = DXGI_FORMAT_UNKNOWN;
        bd.SampleDesc.Count = 1u;
        bd.Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        // The style bitmap has fixed dimensions and the caller already waited for fc.fence_value.
        ID3D12Resource* staging = per_frame ? *per_frame : nullptr;
        if (!staging && (FAILED(device->CreateCommittedResource(
                &hp, D3D12_HEAP_FLAG_NONE, &bd,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                __uuidof(ID3D12Resource), reinterpret_cast<void**>(&staging))) ||
            staging == nullptr)) {
            return false;
        }

        void* mapped = nullptr;
        D3D12_RANGE empty_range{0u, 0u};
        if (FAILED(staging->Map(0u, &empty_range, &mapped)) || mapped == nullptr) {
            if (per_frame) *per_frame = nullptr;
            staging->Release();
            return false;
        }
        auto* dst_bytes = static_cast<uint8_t*>(mapped);
        for (uint32_t y = 0u; y < h; ++y) {
            std::memcpy(
                dst_bytes + static_cast<std::size_t>(y) * row_pitch,
                rgba_pixels + static_cast<std::size_t>(y) * row_bytes,
                row_bytes);
        }
        staging->Unmap(0u, nullptr);

        if (already_in_psr) {
            D3D12_RESOURCE_BARRIER to_copy{};
            to_copy.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            to_copy.Transition.pResource   = dst_tex;
            to_copy.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            to_copy.Transition.StateAfter  = D3D12_RESOURCE_STATE_COPY_DEST;
            to_copy.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            cmd_list->ResourceBarrier(1u, &to_copy);
        }

        D3D12_TEXTURE_COPY_LOCATION src_loc{};
        src_loc.pResource                          = staging;
        src_loc.Type                               = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src_loc.PlacedFootprint.Offset             = 0u;
        src_loc.PlacedFootprint.Footprint.Format   = DXGI_FORMAT_R8G8B8A8_UNORM;
        src_loc.PlacedFootprint.Footprint.Width    = w;
        src_loc.PlacedFootprint.Footprint.Height   = h;
        src_loc.PlacedFootprint.Footprint.Depth    = 1u;
        src_loc.PlacedFootprint.Footprint.RowPitch = row_pitch;

        D3D12_TEXTURE_COPY_LOCATION dst_loc{};
        dst_loc.pResource        = dst_tex;
        dst_loc.Type             = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst_loc.SubresourceIndex = 0u;

        cmd_list->CopyTextureRegion(&dst_loc, 0u, 0u, 0u, &src_loc, nullptr);

        D3D12_RESOURCE_BARRIER to_psr{};
        to_psr.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        to_psr.Transition.pResource   = dst_tex;
        to_psr.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        to_psr.Transition.StateAfter  = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        to_psr.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        cmd_list->ResourceBarrier(1u, &to_psr);

        if (per_frame) *per_frame = staging;
        else retired_uploads.push_back(RetiredUpload{staging, retire_fence_val});
        return true;
    }

#if YMR_STYLE_CAPTURE
    bool UploadStyle(FrameContext& fc, uint64_t fence_id, bool& uploaded) {
        const auto& img = draw_list.style_image;
        if (!img.rgba || !img.serial) return false;
        if (!style_tex && !CreateTexture2DResource(img.w, img.h, kSrvStyleSlot, style_tex)) return false;
        if (style_serial == img.serial) return true;
        if (!RecordTextureUpload(style_tex, img.w, img.h, img.rgba, style_serial!=0, fence_id, &fc.style_upload)) return false;
        if (!style_serial) Log("[STYLE ATLAS] AhmxdNYC v1.8.96 %ux%u rank=%d original sprites queued, 30%% 1800ms",img.w,img.h,img.rank);
        style_serial = img.serial;
        uploaded = true;
        return true;
    }
#endif

    uint32_t ResolveTextureSrvSlot(
        const std::string& key,
        uint32_t&          loads_this_frame,
        uint64_t           retire_fv,
        bool&              did_gpu_uploads) {
        if (key.empty()) {
            return kSrvWhiteSlot;
        }
        const auto it = textures.find(key);
        if (it != textures.end()) {
            return (it->second.state == TextureRecord::State::Ready) ? it->second.srv_slot : fallback_srv_slot;
        }

        // Preload fallback icon first before anything else
        if (!fallback_attempted && key != ui_assets::kIconFallbackYokai) {
            fallback_attempted = true;
            const uint32_t fb = ResolveTextureSrvSlot(
                ui_assets::kIconFallbackYokai, loads_this_frame, retire_fv, did_gpu_uploads);
            if (fb != kSrvWhiteSlot) {
                fallback_srv_slot = fb;
            }
        }

        if (loads_this_frame >= kMaxTextureLoadsPerFrame || next_srv_slot >= kMaxSrvDescriptors) {
            return fallback_srv_slot;
        }

        ++loads_this_frame;
        const auto disk_path = ui_assets::ResolveAssetDiskPath(assets_dir, key);
        uint32_t tw = 0u;
        uint32_t th = 0u;
        std::vector<uint8_t> rgba{};
        if (!ui_assets::DecodePngFileRgba(disk_path, tw, th, rgba)) {
            textures.emplace(key, TextureRecord{TextureRecord::State::Failed, nullptr, fallback_srv_slot, 0u, 0u});
            return fallback_srv_slot;
        }

        const uint32_t slot = next_srv_slot++;
        ID3D12Resource* tex = nullptr;
        if (!CreateTexture2DResource(tw, th, slot, tex)) {
            textures.emplace(key, TextureRecord{TextureRecord::State::Failed, nullptr, fallback_srv_slot, 0u, 0u});
            return fallback_srv_slot;
        }
        if (!RecordTextureUpload(tex, tw, th, rgba.data(), false, retire_fv)) {
            SafeRelease(tex);
            textures.emplace(key, TextureRecord{TextureRecord::State::Failed, nullptr, fallback_srv_slot, 0u, 0u});
            return fallback_srv_slot;
        }

        did_gpu_uploads = true;
        textures.emplace(key, TextureRecord{TextureRecord::State::Ready, tex, slot, tw, th});
        if (key == ui_assets::kIconFallbackYokai) {
            fallback_srv_slot = slot;
        }
        return slot;
    }

    // ---- DrawList -> Batched Vertices / Indices ----
    void AppendQuad(
        float x0, float y0, float x1, float y1,
        float u0, float v0, float u1, float v1,
        uint32_t c_tl, uint32_t c_tr, uint32_t c_bl, uint32_t c_br,
        uint32_t srv_slot, UiBlendMode blend, const D3D12_RECT& scissor) {
        const uint32_t base_v = static_cast<uint32_t>(cpu_verts.size());
        const uint32_t base_i = static_cast<uint32_t>(cpu_indices.size());

        cpu_verts.push_back(OverlayVertex{x0, y0, u0, v0, c_tl});
        cpu_verts.push_back(OverlayVertex{x1, y0, u1, v0, c_tr});
        cpu_verts.push_back(OverlayVertex{x1, y1, u1, v1, c_br});
        cpu_verts.push_back(OverlayVertex{x0, y1, u0, v1, c_bl});

        cpu_indices.push_back(base_v + 0u);
        cpu_indices.push_back(base_v + 1u);
        cpu_indices.push_back(base_v + 2u);
        cpu_indices.push_back(base_v + 0u);
        cpu_indices.push_back(base_v + 2u);
        cpu_indices.push_back(base_v + 3u);

        MergeBatch(base_i, 6u, srv_slot, blend, scissor);
    }

    void AppendDiamond(
        const UiRect& r, uint32_t col, uint32_t srv_slot, UiBlendMode blend, const D3D12_RECT& scissor) {
        const uint32_t base_v = static_cast<uint32_t>(cpu_verts.size());
        const uint32_t base_i = static_cast<uint32_t>(cpu_indices.size());

        cpu_verts.push_back(OverlayVertex{r.CenterX(), r.y,        0.5f, 0.0f, col}); // Top
        cpu_verts.push_back(OverlayVertex{r.Right(),   r.CenterY(), 1.0f, 0.5f, col}); // Right
        cpu_verts.push_back(OverlayVertex{r.CenterX(), r.Bottom(),  0.5f, 1.0f, col}); // Bottom
        cpu_verts.push_back(OverlayVertex{r.x,         r.CenterY(), 0.0f, 0.5f, col}); // Left

        cpu_indices.push_back(base_v + 0u);
        cpu_indices.push_back(base_v + 1u);
        cpu_indices.push_back(base_v + 2u);
        cpu_indices.push_back(base_v + 0u);
        cpu_indices.push_back(base_v + 2u);
        cpu_indices.push_back(base_v + 3u);

        MergeBatch(base_i, 6u, srv_slot, blend, scissor);
    }

    void MergeBatch(uint32_t start, uint32_t count, uint32_t srv_slot, UiBlendMode blend, const D3D12_RECT& sc) {
        if (!cpu_batches.empty()) {
            auto& last = cpu_batches.back();
            if (last.srv_slot == srv_slot &&
                last.blend == blend &&
                last.scissor.left == sc.left &&
                last.scissor.top == sc.top &&
                last.scissor.right == sc.right &&
                last.scissor.bottom == sc.bottom &&
                last.index_start + last.index_count == start) {
                last.index_count += count;
                return;
            }
        }
        cpu_batches.push_back(OverlayBatch{start, count, srv_slot, blend, sc});
    }

    void EmitTextCommand(const UiDrawCommand& cmd, const D3D12_RECT& scissor, bool prefer_en) {
        if (!font_atlas.IsReady() || cmd.text.empty()) {
            return;
        }
        const uint16_t qpx = GdiFontAtlas::QuantizePxSize(cmd.font_size);
        const float scale = cmd.font_size / static_cast<float>(qpx);

        // Decode UTF-8 & optionally truncate with "..." if exceeding max_width
        std::vector<uint32_t> cps{};
        cps.reserve(cmd.text.size());
        std::size_t idx = 0u;
        while (idx < cmd.text.size()) {
            const uint32_t cp = DecodeNextUtf8(cmd.text, idx);
            if (cp == '\n' || cp == '\r') break;
            cps.push_back(cp);
        }
        if (cps.empty()) return;

        float total_w = 0.0f;
        for (uint32_t cp : cps) {
            total_w += font_atlas.GetOrRasterize(cp, qpx, cmd.font_bold, cmd.font_serif, prefer_en).advance_x * scale;
        }

        if (cmd.max_width > 4.0f && total_w > cmd.max_width) {
            const float dot_w = font_atlas.GetOrRasterize(static_cast<uint32_t>('.'), qpx, cmd.font_bold, cmd.font_serif, prefer_en).advance_x * scale * 3.0f;
            float acc = 0.0f;
            std::size_t keep = 0u;
            for (; keep < cps.size(); ++keep) {
                const float adv = font_atlas.GetOrRasterize(cps[keep], qpx, cmd.font_bold, cmd.font_serif, prefer_en).advance_x * scale;
                if (acc + adv + dot_w > cmd.max_width) break;
                acc += adv;
            }
            cps.resize(keep);
            cps.push_back('.');
            cps.push_back('.');
            cps.push_back('.');
            total_w = acc + dot_w;
        }

        float start_x = cmd.rect.x;
        if (cmd.text_align == UiTextAlign::Center) {
            start_x -= total_w * 0.5f;
        } else if (cmd.text_align == UiTextAlign::Right) {
            start_x -= total_w;
        }
        const float base_y = cmd.rect.y;

        auto emit_pass = [&](float dx, float dy, uint32_t col_rgba) {
            float pen_x = start_x + dx;
            for (uint32_t cp : cps) {
                const CachedGlyph& g = font_atlas.GetOrRasterize(cp, qpx, cmd.font_bold, cmd.font_serif, prefer_en);
                if (g.has_quad) {
                    const float gx0 = std::floor(pen_x + g.offset_x * scale);
                    const float gy0 = std::floor(base_y + dy + g.offset_y * scale);
                    const float gx1 = gx0 + g.width * scale;
                    const float gy1 = gy0 + g.height * scale;
                    AppendQuad(gx0, gy0, gx1, gy1, g.u0, g.v0, g.u1, g.v1,
                               col_rgba, col_rgba, col_rgba, col_rgba,
                               kSrvFontAtlasSlot, UiBlendMode::Alpha, scissor);
                }
                pen_x += g.advance_x * scale;
            }
        };

        if (cmd.text_shadow) {
            const float sh = std::max(1.0f, cmd.font_size * 0.075f);
            const uint8_t orig_a = static_cast<uint8_t>((cmd.color_tl.rgba >> 24) & 0xFFu);
            const uint8_t sh_a   = static_cast<uint8_t>((static_cast<uint32_t>(orig_a) * 195u) / 255u);
            emit_pass(sh, sh, UiColor::FromRgba(0u, 0u, 0u, sh_a).rgba);
        }
        emit_pass(0.0f, 0.0f, cmd.color_tl.rgba);
    }

    bool EnsureDynamicBuffers(FrameContext& fc, uint32_t needed_v, uint32_t needed_i) {
        if (fc.vb_capacity < needed_v) {
            if (fc.vertex_buffer != nullptr) {
                fc.vertex_buffer->Unmap(0u, nullptr);
                fc.vb_mapped = nullptr;
                SafeRelease(fc.vertex_buffer);
            }
            const uint32_t cap = std::max<uint32_t>(needed_v * 2u, 4096u);
            D3D12_HEAP_PROPERTIES hp{};
            hp.Type = D3D12_HEAP_TYPE_UPLOAD;
            D3D12_RESOURCE_DESC rd{};
            rd.Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER;
            rd.Width            = static_cast<UINT64>(cap) * sizeof(OverlayVertex);
            rd.Height           = 1u;
            rd.DepthOrArraySize = 1u;
            rd.MipLevels        = 1u;
            rd.Format           = DXGI_FORMAT_UNKNOWN;
            rd.SampleDesc.Count = 1u;
            rd.Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if (FAILED(device->CreateCommittedResource(
                    &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                    __uuidof(ID3D12Resource), reinterpret_cast<void**>(&fc.vertex_buffer))) || !fc.vertex_buffer) {
                return false;
            }
            D3D12_RANGE r{0u, 0u};
            if (FAILED(fc.vertex_buffer->Map(0u, &r, reinterpret_cast<void**>(&fc.vb_mapped))) || !fc.vb_mapped) {
                SafeRelease(fc.vertex_buffer);
                return false;
            }
            fc.vb_capacity = cap;
        }

        if (fc.ib_capacity < needed_i) {
            if (fc.index_buffer != nullptr) {
                fc.index_buffer->Unmap(0u, nullptr);
                fc.ib_mapped = nullptr;
                SafeRelease(fc.index_buffer);
            }
            const uint32_t cap = std::max<uint32_t>(needed_i * 2u, 8192u);
            D3D12_HEAP_PROPERTIES hp{};
            hp.Type = D3D12_HEAP_TYPE_UPLOAD;
            D3D12_RESOURCE_DESC rd{};
            rd.Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER;
            rd.Width            = static_cast<UINT64>(cap) * sizeof(uint32_t);
            rd.Height           = 1u;
            rd.DepthOrArraySize = 1u;
            rd.MipLevels        = 1u;
            rd.Format           = DXGI_FORMAT_UNKNOWN;
            rd.SampleDesc.Count = 1u;
            rd.Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if (FAILED(device->CreateCommittedResource(
                    &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                    __uuidof(ID3D12Resource), reinterpret_cast<void**>(&fc.index_buffer))) || !fc.index_buffer) {
                return false;
            }
            D3D12_RANGE r{0u, 0u};
            if (FAILED(fc.index_buffer->Map(0u, &r, reinterpret_cast<void**>(&fc.ib_mapped))) || !fc.ib_mapped) {
                SafeRelease(fc.index_buffer);
                return false;
            }
            fc.ib_capacity = cap;
        }
        return true;
    }

    // ---- Main Per-Frame DX12 Present Handler ----
    void HandlePresent(IDXGISwapChain* sc) {
        if (sc == nullptr || bridge == nullptr) {
            return;
        }
        present_epoch.fetch_add(1u, std::memory_order_release);

        if (!bridge->IsOverlayEnabled()) {
            if (bridge->IsShrineMenuVisible()) {
                bridge->SetShrineMenuVisible(false);
            }
            return;
        }

        std::scoped_lock lock(render_mutex);
        if (stop_requested.load(std::memory_order_acquire) || fault_tripped.load(std::memory_order_acquire)) {
            return;
        }

        DXGI_SWAP_CHAIN_DESC sd{};
        if (FAILED(sc->GetDesc(&sd)) || sd.BufferDesc.Width < 320u || sd.BufferDesc.Height < 240u) {
            return;
        }

        ID3D12Device* sc_dev = nullptr;
        if (FAILED(sc->GetDevice(__uuidof(ID3D12Device), reinterpret_cast<void**>(&sc_dev))) || sc_dev == nullptr) {
            return; // Not a DX12 swapchain (e.g., DX11 overlay or dummy)
        }

        // Streamline / DLSS-FG Safety: verify a DIRECT queue owned by THIS EXACT device!
        ID3D12CommandQueue* queue = FindVerifiedDirectQueue(sc_dev);
        if (queue == nullptr) {
            static uint32_t s_miss_logs = 0u;
            if (s_miss_logs < 3u) {
                ++s_miss_logs;
                Log("[DX12Overlay] Skipping Present: no verified DIRECT queue for device 0x%llX.",
                    static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(sc_dev)));
            }
            sc_dev->Release();
            return;
        }

        IDXGISwapChain3* sc3 = nullptr;
        if (FAILED(sc->QueryInterface(__uuidof(IDXGISwapChain3), reinterpret_cast<void**>(&sc3))) || sc3 == nullptr) {
            sc_dev->Release();
            return;
        }

        const DXGI_FORMAT fmt = NormalizeRtvFormat(sd.BufferDesc.Format);
        const bool ok_pipe = EnsureDevicePipeline(sc_dev, fmt, queue);
        const bool ok_sc   = ok_pipe && EnsureSwapChainResources(sc, sd, fmt, queue);
        sc_dev->Release();
        if (!ok_sc) {
            static uint32_t s_init_logs = 0u;
            if (s_init_logs < 3u) {
                ++s_init_logs;
                Log("[DX12Overlay] Init failed: pipe=%d sc=%d fmt=%u (%ux%u buf=%u).",
                    ok_pipe ? 1 : 0, ok_sc ? 1 : 0, static_cast<unsigned>(fmt),
                    sd.BufferDesc.Width, sd.BufferDesc.Height, sd.BufferCount);
            }
            sc3->Release();
            return;
        }

        const uint32_t frame_idx = sc3->GetCurrentBackBufferIndex();
        sc3->Release();
        if (frame_idx >= buffer_count) {
            return;
        }

        // Compute delta time
        float dt = 1.0f / 60.0f;
        LARGE_INTEGER now{};
        if (QueryPerformanceCounter(&now)) {
            if (!has_qpc) {
                QueryPerformanceFrequency(&qpc_freq);
                last_qpc = now;
                has_qpc  = true;
            } else if (qpc_freq.QuadPart > 0) {
                const double sec = static_cast<double>(now.QuadPart - last_qpc.QuadPart) / static_cast<double>(qpc_freq.QuadPart);
                last_qpc = now;
                dt = static_cast<float>(std::clamp(sec, 0.001, 0.1));
            }
        }

        // Build resolution-independent UI DrawList
        const float vw = static_cast<float>(viewport_w);
        const float vh = static_cast<float>(viewport_h);
        draw_list.Clear(vw, vh);

        const UiFrameSnapshot snap = bridge->CopyFrameSnapshot();
        const bool drew_shrine = shrine_menu.UpdateAndRender(draw_list, *bridge, snap, vw, vh, dt);
        const bool drew_hud    = combat_hud.Render(draw_list, *bridge, snap, vw, vh, dt);

        overlay_active.store(true, std::memory_order_release);
        consecutive_faults = 0u;

        if ((!drew_shrine && !drew_hud) || draw_list.Commands().empty()) {
            FlushRetiredUploads(false);
            return;
        }

        FrameContext& fc = frames[frame_idx];
        if (fc.fence_value != 0u && fence->GetCompletedValue() < fc.fence_value) {
            if (SUCCEEDED(fence->SetEventOnCompletion(fc.fence_value, fence_event))) {
                const DWORD wr = WaitForSingleObject(fence_event, 500u);
                if (wr != WAIT_OBJECT_0) {
                    return; // Skip frame cleanly rather than risking allocator stomp
                }
            }
        }
        FlushRetiredUploads(false);

        if (FAILED(fc.cmd_allocator->Reset())) {
            return;
        }
        if (FAILED(cmd_list->Reset(fc.cmd_allocator, pso_alpha))) {
            return;
        }

        const uint64_t this_frame_fv = next_fence_value + 1u;
        bool did_gpu_uploads = false;

        // Upload 1x1 white texture once
        if (!white_uploaded) {
            if (white_tex == nullptr) {
                (void)CreateTexture2DResource(1u, 1u, kSrvWhiteSlot, white_tex);
            }
            if (white_tex != nullptr) {
                const uint8_t white_px[4] = {255u, 255u, 255u, 255u};
                if (RecordTextureUpload(white_tex, 1u, 1u, white_px, false, this_frame_fv)) {
                    white_uploaded  = true;
                    did_gpu_uploads = true;
                }
            }
        }

        // Convert DrawList commands to batched GPU vertices & indices (lazy-loading up to 4 PNGs/frame)
        font_atlas.MaybeResetIfFullAtFrameStart();
        cpu_verts.clear();
        cpu_indices.clear();
        cpu_batches.clear();
        uint32_t loads_this_frame = 0u;
        const D3D12_RECT full_scissor{0, 0, static_cast<LONG>(viewport_w), static_cast<LONG>(viewport_h)};

        for (const auto& cmd : draw_list.Commands()) {
            D3D12_RECT sc_rect = full_scissor;
            if (cmd.has_clip) {
                sc_rect.left   = std::clamp(static_cast<LONG>(std::floor(cmd.clip_rect.x)), 0L, static_cast<LONG>(viewport_w));
                sc_rect.top    = std::clamp(static_cast<LONG>(std::floor(cmd.clip_rect.y)), 0L, static_cast<LONG>(viewport_h));
                sc_rect.right  = std::clamp(static_cast<LONG>(std::ceil(cmd.clip_rect.Right())), sc_rect.left, static_cast<LONG>(viewport_w));
                sc_rect.bottom = std::clamp(static_cast<LONG>(std::ceil(cmd.clip_rect.Bottom())), sc_rect.top, static_cast<LONG>(viewport_h));
                if (sc_rect.right <= sc_rect.left || sc_rect.bottom <= sc_rect.top) {
                    continue;
                }
            }

            if (cmd.kind == UiDrawCommand::Kind::Quad) {
                uint32_t srv;
#if YMR_STYLE_CAPTURE
                if (cmd.texture_key == UiDrawList::kMeter) {
                    if (!UploadStyle(fc, this_frame_fv, did_gpu_uploads)) continue;
                    srv = kSrvStyleSlot;
                } else
#endif
                {
                    srv = ResolveTextureSrvSlot(cmd.texture_key, loads_this_frame, this_frame_fv, did_gpu_uploads);
                }
                AppendQuad(
                    cmd.rect.x, cmd.rect.y, cmd.rect.Right(), cmd.rect.Bottom(),
                    cmd.u0, cmd.v0, cmd.u1, cmd.v1,
                    cmd.color_tl.rgba, cmd.color_tr.rgba, cmd.color_bl.rgba, cmd.color_br.rgba,
                    srv, cmd.blend, sc_rect);
            } else if (cmd.kind == UiDrawCommand::Kind::Diamond) {
                const uint32_t srv = ResolveTextureSrvSlot(cmd.texture_key, loads_this_frame, this_frame_fv, did_gpu_uploads);
                AppendDiamond(cmd.rect, cmd.color_tl.rgba, srv, cmd.blend, sc_rect);
            } else if (cmd.kind == UiDrawCommand::Kind::NineSlice) {
                const uint32_t srv = ResolveTextureSrvSlot(cmd.texture_key, loads_this_frame, this_frame_fv, did_gpu_uploads);
                const float ms = cmd.slice_margin_src;
                const float md = std::min(cmd.slice_margin_dst, std::min(cmd.rect.w, cmd.rect.h) * 0.45f);
                const float u_m = (cmd.slice_src_w > 1.0f) ? std::clamp(ms / cmd.slice_src_w, 0.01f, 0.45f) : 0.1f;
                const float v_m = (cmd.slice_src_h > 1.0f) ? std::clamp(ms / cmd.slice_src_h, 0.01f, 0.45f) : 0.1f;

                const float xs[4] = {cmd.rect.x, cmd.rect.x + md, cmd.rect.Right() - md, cmd.rect.Right()};
                const float ys[4] = {cmd.rect.y, cmd.rect.y + md, cmd.rect.Bottom() - md, cmd.rect.Bottom()};
                const float us[4] = {0.0f, u_m, 1.0f - u_m, 1.0f};
                const float vs[4] = {0.0f, v_m, 1.0f - v_m, 1.0f};

                for (int gy = 0; gy < 3; ++gy) {
                    for (int gx = 0; gx < 3; ++gx) {
                        AppendQuad(
                            xs[gx], ys[gy], xs[gx + 1], ys[gy + 1],
                            us[gx], vs[gy], us[gx + 1], vs[gy + 1],
                            cmd.color_tl.rgba, cmd.color_tr.rgba, cmd.color_bl.rgba, cmd.color_br.rgba,
                            srv, cmd.blend, sc_rect);
                    }
                }
            } else if (cmd.kind == UiDrawCommand::Kind::Text) {
                EmitTextCommand(cmd, sc_rect, snap.ui_is_english || bridge->IsUiEnglish());
            }
        }

        // Upload dirty CJK glyph atlas AFTER all text commands rasterized new glyphs!
        if (font_atlas.IsReady() && (font_atlas.IsDirty() || font_tex == nullptr)) {
            if (font_tex == nullptr) {
                (void)CreateTexture2DResource(GdiFontAtlas::kAtlasSize, GdiFontAtlas::kAtlasSize, kSrvFontAtlasSlot, font_tex);
                font_tex_in_psr = false;
            }
            if (font_tex != nullptr) {
                if (RecordTextureUpload(
                        font_tex,
                        GdiFontAtlas::kAtlasSize,
                        GdiFontAtlas::kAtlasSize,
                        font_atlas.Pixels(),
                        font_tex_in_psr,
                        this_frame_fv)) {
                    font_tex_in_psr = true;
                    did_gpu_uploads = true;
                    font_atlas.ClearDirty();
                }
            }
        }

        auto flush_uploads_before_early_return = [&]() {
            if (!did_gpu_uploads) {
                cmd_list->Close();
                return;
            }
            // Execute recorded COPY_DEST -> PIXEL_SHADER_RESOURCE uploads so no texture stays stuck in COPY_DEST
            if (SUCCEEDED(cmd_list->Close())) {
                ID3D12CommandList* upload_lists[1] = {cmd_list};
                t_in_our_execute_command_lists = true;
                queue->ExecuteCommandLists(1u, upload_lists);
                t_in_our_execute_command_lists = false;
                next_fence_value = this_frame_fv;
                if (SUCCEEDED(queue->Signal(fence, this_frame_fv))) {
                    fc.fence_value = this_frame_fv;
                }
            }
        };

        if (cpu_verts.empty() || cpu_indices.empty() || cpu_batches.empty()) {
            flush_uploads_before_early_return();
            return;
        }

        if (!EnsureDynamicBuffers(fc, static_cast<uint32_t>(cpu_verts.size()), static_cast<uint32_t>(cpu_indices.size()))) {
            flush_uploads_before_early_return();
            return;
        }

        std::memcpy(fc.vb_mapped, cpu_verts.data(), cpu_verts.size() * sizeof(OverlayVertex));
        std::memcpy(fc.ib_mapped, cpu_indices.data(), cpu_indices.size() * sizeof(uint32_t));

        // Transition BackBuffer: PRESENT -> RENDER_TARGET
        D3D12_RESOURCE_BARRIER to_rt{};
        to_rt.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        to_rt.Transition.pResource   = fc.back_buffer;
        to_rt.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
        to_rt.Transition.StateAfter  = D3D12_RESOURCE_STATE_RENDER_TARGET;
        to_rt.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        cmd_list->ResourceBarrier(1u, &to_rt);

        cmd_list->OMSetRenderTargets(1u, &fc.rtv_handle, FALSE, nullptr);

        D3D12_VIEWPORT vp{};
        vp.TopLeftX = 0.0f;
        vp.TopLeftY = 0.0f;
        vp.Width    = vw;
        vp.Height   = vh;
        vp.MinDepth = 0.0f;
        vp.MaxDepth = 1.0f;
        cmd_list->RSSetViewports(1u, &vp);

        ID3D12DescriptorHeap* heaps[1] = {srv_heap};
        cmd_list->SetDescriptorHeaps(1u, heaps);
        cmd_list->SetGraphicsRootSignature(root_sig);

        float color_lin = 0.0f;
        float color_scl = 1.0f;
        GetColorParamsForFormat(rtv_format, color_lin, color_scl);
        const float root_consts[4] = {2.0f / vw, 2.0f / vh, color_lin, color_scl};
        cmd_list->SetGraphicsRoot32BitConstants(0u, 4u, root_consts, 0u);

        D3D12_VERTEX_BUFFER_VIEW vbv{};
        vbv.BufferLocation = fc.vertex_buffer->GetGPUVirtualAddress();
        vbv.StrideInBytes  = sizeof(OverlayVertex);
        vbv.SizeInBytes    = static_cast<UINT>(cpu_verts.size() * sizeof(OverlayVertex));
        cmd_list->IASetVertexBuffers(0u, 1u, &vbv);

        D3D12_INDEX_BUFFER_VIEW ibv{};
        ibv.BufferLocation = fc.index_buffer->GetGPUVirtualAddress();
        ibv.Format         = DXGI_FORMAT_R32_UINT;
        ibv.SizeInBytes    = static_cast<UINT>(cpu_indices.size() * sizeof(uint32_t));
        cmd_list->IASetIndexBuffer(&ibv);
        cmd_list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        UiBlendMode active_blend = UiBlendMode::Alpha;
        for (const auto& b : cpu_batches) {
            if (b.blend != active_blend) {
                active_blend = b.blend;
                cmd_list->SetPipelineState(active_blend == UiBlendMode::Additive ? pso_additive : pso_alpha);
            }
            cmd_list->RSSetScissorRects(1u, &b.scissor);
            cmd_list->SetGraphicsRootDescriptorTable(1u, SrvGpuHandle(b.srv_slot));
            cmd_list->DrawIndexedInstanced(b.index_count, 1u, b.index_start, 0, 0u);
        }

        // Transition BackBuffer: RENDER_TARGET -> PRESENT
        D3D12_RESOURCE_BARRIER to_present{};
        to_present.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        to_present.Transition.pResource   = fc.back_buffer;
        to_present.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        to_present.Transition.StateAfter  = D3D12_RESOURCE_STATE_PRESENT;
        to_present.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        cmd_list->ResourceBarrier(1u, &to_present);

        if (FAILED(cmd_list->Close())) {
            return;
        }

        // Execute on verified DIRECT queue (guarded against re-entering our own ExecuteCommandLists hook!)
        ID3D12CommandList* lists[1] = {cmd_list};
        t_in_our_execute_command_lists = true;
        queue->ExecuteCommandLists(1u, lists);
        t_in_our_execute_command_lists = false;

        next_fence_value = this_frame_fv;
        if (SUCCEEDED(queue->Signal(fence, this_frame_fv))) {
            fc.fence_value = this_frame_fv;
        }
        rendered_frames.fetch_add(1u, std::memory_order_relaxed);
    }
};

// ---------------------------------------------------------------------------
// Dx12OverlayHook Public Facade
// ---------------------------------------------------------------------------
Dx12OverlayHook::Dx12OverlayHook() : impl_(std::make_unique<Impl>()) {}

Dx12OverlayHook::~Dx12OverlayHook() {
    if (impl_ && impl_->detached_on_unload.load(std::memory_order_acquire)) {
        // Intentional leak during DLL_PROCESS_DETACH / CRT static teardown so destructors
        // never invoke SafetyHook/mutex/COM cleanup on half-dead process state.
        (void)impl_.release();
        return;
    }
    Shutdown(false);
}

bool Dx12OverlayHook::Initialize(
    UiSharedBridge*              bridge,
    const std::filesystem::path& assets_dir,
    OverlayLogSinkFn             log_sink,
    bool                         enabled) {
    if (!impl_ || bridge == nullptr) {
        return false;
    }

    Shutdown(false);

    impl_->bridge     = bridge;
    impl_->assets_dir = assets_dir;
    impl_->log_sink   = log_sink;
    impl_->detached_on_unload.store(false, std::memory_order_release);
    impl_->stop_requested.store(false, std::memory_order_release);
    impl_->fault_tripped.store(false, std::memory_order_release);
    impl_->consecutive_faults = 0u;

    bridge->SetOverlayEnabled(enabled);
    if (!enabled) {
        impl_->Log("[DX12Overlay] Disabled via config (EnableOverlayUI=0). Zero DX12 hooks installed.");
        return true;
    }

    g_active_impl.store(impl_.get(), std::memory_order_release);
    impl_->init_thread = std::thread([this]() {
        impl_->InitWorkerProc();
    });
    return true;
}

void Dx12OverlayHook::Shutdown(bool from_dll_detach) noexcept {
    if (!impl_) {
        return;
    }
    try {
        impl_->stop_requested.store(true, std::memory_order_release);
        if (from_dll_detach) {
            impl_->detached_on_unload.store(true, std::memory_order_release);
            g_active_impl.store(nullptr, std::memory_order_release);
            impl_->hooks_installed.store(false, std::memory_order_release);
            impl_->overlay_active.store(false, std::memory_order_release);
            if (impl_->init_thread.joinable()) {
                impl_->init_thread.detach();
            }
            return;
        }

        if (impl_->detached_on_unload.load(std::memory_order_acquire)) {
            return;
        }

        if (impl_->init_thread.joinable()) {
            impl_->init_thread.join();
        }

        // Restore WndProc subclass FIRST before tearing down DX12 hooks/resources
        impl_->UninstallWndProc();

        // Unhook DX12/DXGI callbacks so no new render threads can enter
        impl_->hook_execute_cmd_lists.reset();
        impl_->hook_resize_buffers.reset();
        impl_->hook_present.reset();
        impl_->hooks_installed.store(false, std::memory_order_release);
        impl_->overlay_active.store(false, std::memory_order_release);

        void* expected = impl_.get();
        g_active_impl.compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel);

        {
            std::scoped_lock lock(impl_->render_mutex);
            impl_->WaitForGpuIdle(nullptr);
            impl_->ReleaseAllDeviceResources();
            impl_->ClearObservedQueues();
            impl_->combat_hud.Reset();
            impl_->shrine_menu.Reset();
        }

        if (impl_->bridge != nullptr) {
            impl_->bridge->SetShrineMenuVisible(false);
            impl_->bridge->SetShrineBannerVisible(false);
        }
    } catch (...) {
    }
}

bool Dx12OverlayHook::IsHookInstalled() const noexcept {
    return impl_ && impl_->hooks_installed.load(std::memory_order_acquire);
}

bool Dx12OverlayHook::IsOverlayActive() const noexcept {
    return impl_ && impl_->overlay_active.load(std::memory_order_acquire);
}

bool Dx12OverlayHook::IsWndProcInstalled() const noexcept {
    return impl_ && impl_->wndproc_installed.load(std::memory_order_acquire);
}

uint64_t Dx12OverlayHook::RenderedFrameCount() const noexcept {
    return impl_ ? impl_->rendered_frames.load(std::memory_order_relaxed) : 0u;
}

bool Dx12OverlayHook::ProcessOverlayWindowMessage(
    UiSharedBridge& bridge,
    uint32_t        msg,
    uintptr_t       wparam,
    intptr_t        lparam,
    float           view_w,
    float           view_h) noexcept {
    try {
        if (!bridge.IsOverlayEnabled()) {
            return false;
        }

        const bool menu_open  = bridge.IsShrineMenuVisible();
        const bool banner_vis = bridge.IsShrineBannerVisible();

        const auto extract_xy = [lparam]() noexcept -> std::pair<float, float> {
            const int16_t ix = static_cast<int16_t>(static_cast<uint16_t>(static_cast<uintptr_t>(lparam) & 0xFFFFu));
            const int16_t iy = static_cast<int16_t>(static_cast<uint16_t>((static_cast<uintptr_t>(lparam) >> 16) & 0xFFFFu));
            return {static_cast<float>(ix), static_cast<float>(iy)};
        };

        // Outside both Shrine Menu and Shrine Banner: NEVER consume! Only detect explicit KBM activity.
        if (!menu_open && !banner_vis) {
            if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN ||
                msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN ||
                msg == WM_MOUSEWHEEL || msg == WM_XBUTTONDOWN) {
                bridge.NotifyActiveDevice(InputDeviceKind::Kbm);
            }
            return false;
        }

        // Case 1: Native Shrine open, our Shrine Banner is visible (Menu closed).
        // ONLY intercept 'L' key press OR LMB clicks strictly inside our banner rect!
        if (!menu_open && banner_vis) {
            if (msg == WM_MOUSEMOVE) {
                const auto [mx, my] = extract_xy();
                bridge.UpdateMouseMove(mx, my, view_w, view_h);
                bridge.NotifyActiveDevice(InputDeviceKind::Kbm);
                return false; // Keep Nioh 3 native Shrine hover responsive!
            }
            if (msg == WM_LBUTTONDOWN) {
                const auto [mx, my] = extract_xy();
                bridge.NotifyActiveDevice(InputDeviceKind::Kbm);
                if (bridge.IsPointInShrineBanner(mx, my)) {
                    // Immediately latch shrine_menu_visible=true BEFORE next Present so
                    // UI_InputMgr_AfterPoll_4354AF masks polled GetAsyncKeyState(VK_LBUTTON)
                    // (UI node 0x51 + raw_dev key 181) and pre-Present WM_LBUTTONUP is consumed
                    // with zero 1-frame click-through into native YashiroMenu!
                    bridge.SetShrineMenuVisible(true);
                    bridge.SetShrineBannerVisible(false);
                    bridge.UpdateMouseMove(mx, my, view_w, view_h);
                    ShrineMenuInputEvent ev{};
                    ev.source_device       = InputDeviceKind::Kbm;
                    ev.banner_clicked_open = true;
                    bridge.PushMenuInput(ev);
                    return true; // Consume banner click so it never bleeds into Nioh 3!
                }
                return false; // Let player click Nioh 3's native Shrine options freely!
            }
            if (msg == WM_KEYDOWN) {
                bridge.NotifyActiveDevice(InputDeviceKind::Kbm);
                const bool is_repeat = (static_cast<uintptr_t>(lparam) & 0x40000000u) != 0u;
                if (wparam == 'L') {
                    if (!is_repeat) {
                        bridge.SetShrineMenuVisible(true);
                        bridge.SetShrineBannerVisible(false);
                        ShrineMenuInputEvent ev{};
                        ev.source_device = InputDeviceKind::Kbm;
                        ev.toggle_menu   = true;
                        bridge.PushMenuInput(ev);
                    }
                    return true;
                }
                return false;
            }
            return false;
        }

        // Case 2: Our Shrine Menu is OPEN -> intercept & consume mouse + menu keys cleanly!
        switch (msg) {
            case WM_MOUSEMOVE: {
                const auto [mx, my] = extract_xy();
                bridge.NotifyActiveDevice(InputDeviceKind::Kbm);
                bridge.UpdateMouseMove(mx, my, view_w, view_h);
                return true;
            }
            case WM_LBUTTONDOWN: {
                const auto [mx, my] = extract_xy();
                bridge.NotifyActiveDevice(InputDeviceKind::Kbm);
                bridge.UpdateMouseButton(true, true, mx, my, view_w, view_h);
                return true;
            }
            case WM_LBUTTONUP: {
                const auto [mx, my] = extract_xy();
                bridge.UpdateMouseButton(true, false, mx, my, view_w, view_h);
                return true;
            }
            case WM_RBUTTONDOWN: {
                const auto [mx, my] = extract_xy();
                bridge.NotifyActiveDevice(InputDeviceKind::Kbm);
                bridge.UpdateMouseButton(false, true, mx, my, view_w, view_h);
                return true;
            }
            case WM_RBUTTONUP: {
                const auto [mx, my] = extract_xy();
                bridge.UpdateMouseButton(false, false, mx, my, view_w, view_h);
                return true;
            }
            case WM_MOUSEWHEEL: {
                const auto [mx, my] = extract_xy();
                const int16_t delta = static_cast<int16_t>(static_cast<uint16_t>((wparam >> 16) & 0xFFFFu));
                bridge.NotifyActiveDevice(InputDeviceKind::Kbm);
                bridge.AddMouseWheel(static_cast<int32_t>(delta), mx, my, view_w, view_h);
                return true;
            }
            case WM_KEYDOWN: {
                if (!IsOverlayMenuKey(wparam)) {
                    return false;
                }
                bridge.NotifyActiveDevice(InputDeviceKind::Kbm);
                const bool is_repeat = (static_cast<uintptr_t>(lparam) & 0x40000000u) != 0u;
                if (is_repeat && !IsDirectionalNavKey(wparam)) {
                    return true; // Consume repeat without double-triggering toggle/confirm/close
                }

                ShrineMenuInputEvent ev{};
                ev.source_device = InputDeviceKind::Kbm;
                switch (wparam) {
                    case 'L':       ev.toggle_menu   = true; break;
                    case VK_ESCAPE: ev.cancel_b      = true; break;
                    case VK_TAB:    ev.toggle_filter = true; break;
                    case VK_RETURN: ev.confirm_a     = true; break;
                    case VK_SPACE:  ev.unequip_slot  = true; break;
                    case 'Q':       ev.tab_lb           = true; break;
                    case 'E':       ev.tab_rb           = true; break;
                    case 'R':       ev.toggle_style     = true; break;
                    case '1':       ev.direct_style_idx = 0;    break;
                    case '2':       ev.direct_style_idx = 1;    break;
                    case 'W':
                    case VK_UP:     ev.nav_up        = true; break;
                    case 'S':
                    case VK_DOWN:   ev.nav_down      = true; break;
                    case 'A':
                    case VK_LEFT:   ev.nav_left      = true; break;
                    case 'D':
                    case VK_RIGHT:  ev.nav_right     = true; break;
                    default: break;
                }
                if (ev.AnyPressed()) {
                    bridge.PushMenuInput(ev);
                }
                return true;
            }
            case WM_KEYUP: {
                return IsOverlayMenuKey(wparam);
            }
            case WM_CHAR: {
                // Consume text characters corresponding to intercepted menu keys so they never bleed
                if (wparam == '\r' || wparam == '\t' || wparam == ' ' || wparam == 0x1Bu ||
                    wparam == 'l' || wparam == 'L' || wparam == 'q' || wparam == 'Q' ||
                    wparam == 'e' || wparam == 'E' || wparam == 'r' || wparam == 'R' ||
                    wparam == '1' || wparam == '2' || wparam == 'w' || wparam == 'W' ||
                    wparam == 'a' || wparam == 'A' || wparam == 's' || wparam == 'S' ||
                    wparam == 'd' || wparam == 'D') {
                    return true;
                }
                return false;
            }
            default:
                return false;
        }
    } catch (...) {
        return false;
    }
}

} // namespace yokai
