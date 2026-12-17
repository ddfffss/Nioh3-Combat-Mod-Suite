#pragma once
// Display-only language. Driven by YokaiMorphRevival.ini Language=auto|zh|en
// (0 = auto via GetUserDefaultUILanguage() + glyph probe, 1 = force EN, 2 = force ZH).
#include <windows.h>
#include <string.h>
#ifdef _MSC_VER
#pragma comment(lib, "gdi32.lib")
#endif

// Mode values: 0 = Auto (Windows UI language), 1 = Force EN, 2 = Force ZH.
static volatile LONG g_style_lang_mode = 0;

static const wchar_t* StyleProbeCjkFace(void) {
    // 0 = unprobed, 1 = none, 2 = Microsoft YaHei, 3 = SimHei
    static volatile LONG probed = 0;
    LONG cur = InterlockedCompareExchange(&probed, 0, 0);
    if (!cur) {
        cur = 1;
        HDC dc = CreateCompatibleDC(NULL);
        if (dc) {
            static const wchar_t* const kFaces[2] = { L"Microsoft YaHei", L"SimHei" };
            for (int i = 0; i < 2; ++i) {
                HFONT font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                         0, 0, ANTIALIASED_QUALITY, 0, kFaces[i]);
                if (font) {
                    HGDIOBJ old = SelectObject(dc, font);
                    WORD ids[2] = { 0xffff, 0xffff };
                    if (GetGlyphIndicesW(dc, L"\x534e\x4e3d", 2, ids, GGI_MARK_NONEXISTING_GLYPHS) == 2 &&
                        ids[0] != 0xffff && ids[1] != 0xffff) {
                        cur = i + 2;
                        SelectObject(dc, old);
                        DeleteObject(font);
                        break;
                    }
                    SelectObject(dc, old);
                    DeleteObject(font);
                }
            }
            DeleteDC(dc);
        }
        InterlockedCompareExchange(&probed, cur, 0);
    }
    if (cur == 2) return L"Microsoft YaHei";
    if (cur == 3) return L"SimHei";
    return NULL;
}

static const wchar_t* StyleFace(void) {
    LONG mode = InterlockedCompareExchange(&g_style_lang_mode, 0, 0);
    if (mode == 1) return NULL; // Force English -> Georgia font, zero YaHei dependency
    if (mode == 0) {
        // Auto: Chinese Windows UI language -> Chinese (if CJK font present), else English
        if ((GetUserDefaultUILanguage() & 0x03FFu) != 0x0004u) return NULL;
    }
    return StyleProbeCjkFace();
}
#define STYLE_TR(en, zh) (StyleFace() ? (zh) : (en))
