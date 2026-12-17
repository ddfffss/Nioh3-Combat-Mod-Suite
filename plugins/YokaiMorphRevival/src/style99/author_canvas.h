#pragma once
#include <stdint.h>
#ifdef _MSC_VER
#pragma warning(push)
// MIT SmPopPush2 clears its destination and copies at most sizeof(label)-1.
#pragma warning(disable:4996)
#endif
#include "author/style_meter_fx.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif
// Owned by Score on the combat thread. Copied with C1's UI snapshot. No game pointers.
typedef struct C1StyleFx {
    SmPopQ pops;
    unsigned combo;
    int mile, milePts, mileKind, versPct;
    double now, mileAt, shakeAt;
} C1StyleFx;

// Render thread only. Valid until the next render or device release.
typedef struct C1StyleImage {
    const uint8_t* rgba;
    unsigned w, h;
    uint64_t serial;
    float x, y, width, height;
    int rank;
} C1StyleImage;
#ifdef __cplusplus
extern "C" {
#endif
int C1StyleDraw(C1StyleImage* out, int rank, int bar, const C1StyleFx* fx, float width, float height, float dtSeconds);
void C1StyleHide(void);
void C1StyleClose(void);
// Language mode: 0 = Auto (Windows UI locale), 1 = Force EN, 2 = Force ZH.
void C1StyleSetLanguage(int lang_mode);
int C1StyleGetLanguage(void);
int C1StyleIsChinese(void);
const wchar_t* C1StyleFontFace(void);
const char* C1StyleTranslateName(const char* en);
const char* C1StyleTranslatePopup(const char* en, char* buf, size_t cap);
#ifdef __cplusplus
}
#endif
