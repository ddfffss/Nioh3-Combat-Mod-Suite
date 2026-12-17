// AhmxdNYC Style Meter v1.8.96 (MIT). Reuse original WIC atlas, SmCompose,
// and SmBarStep under the C1 render mutex. No trainer, separate HWND or input.
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "msimg32.lib")
#pragma warning(push, 3)
#include "reference/style_meter.h"
#include "author_canvas.h"
#include "author/style_atlas_gen.h"
#include "author/rank_bytes.inc"
static int g_cfg_sm_scale = 100;
static void Log(const char* fmt, ...) { (void)fmt; }
#include "author/style_meter_draw.h"
#pragma warning(pop)

typedef struct Art {
    SmCanvas canvas;
    HDC dc;
    HBITMAP image;
    uint32_t* pixels;
    uint8_t* rgba;
    SmShownBar bar;
    int upFrom, combo, redraw, failed;
    double upAt, comboEnd, last;
    uint64_t serial;
} Art;
static Art a;

void C1StyleSetLanguage(int lang_mode) {
    LONG clamped = (lang_mode == 1) ? 1L : ((lang_mode == 2) ? 2L : 0L);
    InterlockedExchange(&g_style_lang_mode, clamped);
    a.redraw = 1;
}
int C1StyleGetLanguage(void) {
    return (int)InterlockedCompareExchange(&g_style_lang_mode, 0, 0);
}
int C1StyleIsChinese(void) {
    return StyleFace() != NULL ? 1 : 0;
}
const wchar_t* C1StyleFontFace(void) {
    const wchar_t* face = StyleFace();
    return face ? face : L"Georgia";
}
const char* C1StyleTranslateName(const char* en) {
    return en ? StyleName(en) : "";
}
const char* C1StyleTranslatePopup(const char* en, char* buf, size_t cap) {
    if (!en) return "";
    return StylePopup(en, buf, cap);
}

void C1StyleHide(void) {
    a.bar.rank = -1; a.bar.g = 0.f; a.upFrom = -1; a.upAt = -1.e18;
    a.combo = 0; a.comboEnd = -1.; a.last = -1.; a.redraw = 1;
}
void C1StyleClose(void) {
    if (a.dc) DeleteDC(a.dc);
    if (a.image) DeleteObject(a.image);
    if (a.rgba) HeapFree(GetProcessHeap(), 0, a.rgba);
    if (g_sm_atlas_dc) DeleteDC(g_sm_atlas_dc);
    if (g_sm_atlas_bmp) DeleteObject(g_sm_atlas_bmp);
    g_sm_atlas_dc = 0; g_sm_atlas_bmp = 0;
    memset(&a, 0, sizeof a);
    C1StyleHide();
}
static int Open(void) {
    SmRankPalette(0);
    if (!SmAtlasLoad()) return 0;
    a.canvas = SmCanvasGeom(1080, 1);
    const int w = a.canvas.w, h = a.canvas.h;
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    a.dc = CreateCompatibleDC(0);
    a.image = CreateDIBSection(a.dc, &bi, DIB_RGB_COLORS, (void**)&a.pixels, 0, 0);
    a.rgba = (uint8_t*)HeapAlloc(GetProcessHeap(), 0, (size_t)w*h*4);
    C1StyleHide();
    return a.dc && a.image && a.rgba && a.pixels && SelectObject(a.dc, a.image);
}
static uint8_t straight(unsigned x, unsigned alpha) {
    return x >= alpha ? 255u : (uint8_t)((x*255u + alpha/2u)/alpha);
}
static void Convert(void) {
    // SmCompose produces premultiplied BGRA, C1 uses SRC_ALPHA and RGBA8.
    const size_t n = (size_t)a.canvas.w*a.canvas.h;
    uint32_t* dst = (uint32_t*)a.rgba;
    for (size_t i=0; i<n; ++i) {
        const unsigned p = a.pixels[i], alpha = p>>24;
        if (!alpha) dst[i] = 0;
        else if (alpha == 255) dst[i] = (p&0xff00ff00u) | ((p&255u)<<16) | ((p>>16)&255u);
        else dst[i] = (alpha<<24) | (straight(p&255u, alpha)<<16) |
            (straight((p>>8)&255u, alpha)<<8) | straight((p>>16)&255u, alpha);
    }
}
int C1StyleDraw(C1StyleImage* out, int rank, int bar, const C1StyleFx* fx, float width, float height, float dtSeconds) {
    memset(out,0,sizeof *out);
    if (rank<0 || rank>=SM_RANKS || bar<0 || bar>1000 || width<320 || height<180) { C1StyleHide(); return 0; }
    if (a.failed) return 0;
    if (!a.dc && !Open()) { C1StyleClose(); a.failed = 1; return 0; }
    const double now = fx->now;
    if (a.last > now) C1StyleHide();
    const SmCanvas* c = &a.canvas;
    const int previous = a.bar.rank;
    const float oldFill = a.bar.g;
    if (SmBarStep(&a.bar, rank, (float)bar, (double)dtSeconds*1000.)) {
        a.upAt = now; a.upFrom = previous;
    }
    if (previous>rank) { a.upAt = -1.e18; a.upFrom = -1; }
    SmDrawSt st = {0};
    st.rank = a.bar.rank; st.now = now; st.lifeMs = SM_POP_LIFE_MS;
    st.scale = 1.f; st.gauge = a.bar.g; st.prevRank = a.upFrom; st.upMs = now-a.upAt;
    st.npops = fx->pops.n; memcpy(st.pops, fx->pops.p, sizeof st.pops);
    if (fx->shakeAt>0) SmShake(now-fx->shakeAt,&st.dx,&st.dy);
    const int oldCombo=a.combo;
    if (fx->combo>=2) { a.combo=(int)fx->combo; a.comboEnd=-1.; }
    else if (a.combo && a.comboEnd<0) a.comboEnd=now;
    st.comboA = a.combo ? (a.comboEnd<0 ? 1.f : 1.f-(float)((now-a.comboEnd)/1000.)) : 0.f;
    if (st.comboA<=0.f) { st.comboA=0.f; a.combo=0; a.comboEnd=-1.; }
    st.combo=a.combo;
    st.mile=fx->mile; st.milePts=fx->milePts; st.mileKind=fx->mileKind; st.versPct=fx->versPct;
    st.mileMs=fx->mile ? now-fx->mileAt : -1.;
    st.mileA=st.mileMs<0 ? 0.f : st.mileMs<1600 ? 1.f : st.mileMs<2200 ? 1.f-(float)((st.mileMs-1600)/600.) : 0.f;
    // Keep an extra frame after each fade so the last alpha sample is cleared.
    const int animated = st.npops || st.combo!=oldCombo || a.comboEnd>=0 || st.mileA>0.f || st.upMs<SM_UP_MS ||
        (fx->shakeAt>0 && now-fx->shakeAt<SM_SHAKE_MS);
    if ((now!=a.last && (a.redraw || animated)) || previous!=st.rank || oldFill!=st.gauge || !a.serial) {
        SmCompose(a.dc, a.pixels, c, &st); GdiFlush();
        Convert(); ++a.serial;
    }
    a.last=now; a.redraw=animated;
    const float k=fminf(height/1080.f, width/1440.f);
    // Author's SM_DEF_X=200, SM_DEF_Y=270. Scale the entire padded canvas together.
    out->x=roundf(width*.2f-k*(c->mx+c->g.w));
    out->y=roundf(height*.27f-k*(c->my+c->g.pad+(int)(SM_LETTER_H_1080P*SM_LK*SM_SIZE_K)/2));
    out->width=k*c->w; out->height=k*c->h; out->w=(unsigned)c->w; out->h=(unsigned)c->h;
    out->rgba=a.rgba; out->serial=a.serial; out->rank=st.rank;
    return 1;
}
