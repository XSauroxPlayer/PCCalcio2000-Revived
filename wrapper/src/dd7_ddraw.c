/* The port's renderer, game side: IDirectDraw7, IDirectDrawSurface7, IDirectDrawClipper. See dd7.h. */
#include "dd7.h"
#include <intrin.h>
#include "port.h"
#include "log.h"
#include <stdlib.h>

CRITICAL_SECTION g_dd7_lock;

void dd7_init(void) { InitializeCriticalSection(&g_dd7_lock); }
static const IDirectDraw7Vtbl dd_vtbl;
static const IDirectDrawSurface7Vtbl surf_vtbl;
static const IDirectDrawSurfaceVtbl surf1_vtbl;
static const IDirectDrawClipperVtbl clip_vtbl;
static const IDirectDrawGammaControlVtbl gamma_vtbl;
static const IDirectDrawPaletteVtbl pal_vtbl;


BOOL dd7_gpu(void)
{
    if (gpu_ready()) return TRUE;
    HWND hwnd = game_window();
    if (!hwnd) {
        log_once("dd7: no game window yet for the Direct3D 9 device");
        return FALSE;
    }
    return gpu_init(hwnd);
}

/* ---- pixel formats ---- */

static void pf_of(int format, DDPIXELFORMAT *pf)
{
    ZeroMemory(pf, sizeof *pf);
    pf->dwSize = sizeof *pf;
    if (GPU_FMT_IS_DXT(format)) {
        pf->dwFlags = DDPF_FOURCC;
        pf->dwFourCC = format;
        return;
    }
    switch (format) {
    case GPU_FMT_D16:
        pf->dwFlags = DDPF_ZBUFFER; pf->dwZBufferBitDepth = 16; pf->dwZBitMask = 0xffff; return;
    case GPU_FMT_D24X8:
        pf->dwFlags = DDPF_ZBUFFER; pf->dwZBufferBitDepth = 32; pf->dwZBitMask = 0xffffff; return;
    case GPU_FMT_D24S8:
        pf->dwFlags = DDPF_ZBUFFER | DDPF_STENCILBUFFER; pf->dwZBufferBitDepth = 32; pf->dwStencilBitDepth = 8;
        pf->dwZBitMask = 0xffffff; pf->dwStencilBitMask = 0xff000000; return;
    }
    pf->dwFlags = DDPF_RGB;
    switch (format) {
    case GPU_FMT_P8: pf->dwFlags |= DDPF_PALETTEINDEXED8; pf->dwRGBBitCount = 8; break;
    case GPU_FMT_A8R8G8B8: pf->dwFlags |= DDPF_ALPHAPIXELS; pf->dwRGBAlphaBitMask = 0xff000000; /* fall through */
    case GPU_FMT_X8R8G8B8: pf->dwRGBBitCount = 32; pf->dwRBitMask = 0xff0000; pf->dwGBitMask = 0xff00; pf->dwBBitMask = 0xff; break;
    case GPU_FMT_R8G8B8: pf->dwRGBBitCount = 24; pf->dwRBitMask = 0xff0000; pf->dwGBitMask = 0xff00; pf->dwBBitMask = 0xff; break;
    case GPU_FMT_R5G6B5: pf->dwRGBBitCount = 16; pf->dwRBitMask = 0xf800; pf->dwGBitMask = 0x7e0; pf->dwBBitMask = 0x1f; break;
    case GPU_FMT_A1R5G5B5: pf->dwFlags |= DDPF_ALPHAPIXELS; pf->dwRGBAlphaBitMask = 0x8000; /* fall through */
    case GPU_FMT_X1R5G5B5: pf->dwRGBBitCount = 16; pf->dwRBitMask = 0x7c00; pf->dwGBitMask = 0x3e0; pf->dwBBitMask = 0x1f; break;
    case GPU_FMT_A4R4G4B4: pf->dwFlags |= DDPF_ALPHAPIXELS; pf->dwRGBAlphaBitMask = 0xf000;
        pf->dwRGBBitCount = 16; pf->dwRBitMask = 0xf00; pf->dwGBitMask = 0xf0; pf->dwBBitMask = 0xf; break;
    }
}

static int format_of(const DDPIXELFORMAT *pf)
{
    if (pf->dwFlags & DDPF_ZBUFFER) {
        if (pf->dwZBufferBitDepth == 16) return GPU_FMT_D16;
        return (pf->dwFlags & DDPF_STENCILBUFFER) || pf->dwStencilBitDepth ? GPU_FMT_D24S8 : GPU_FMT_D24X8;
    }
    if (pf->dwFlags & DDPF_FOURCC) return GPU_FMT_IS_DXT((int)pf->dwFourCC) ? (int)pf->dwFourCC : 0;
    if (pf->dwFlags & DDPF_PALETTEINDEXED8) return GPU_FMT_P8;
    if (!(pf->dwFlags & DDPF_RGB)) return 0;
    BOOL alpha = (pf->dwFlags & DDPF_ALPHAPIXELS) && pf->dwRGBAlphaBitMask;
    if (pf->dwRGBBitCount == 32) return alpha ? GPU_FMT_A8R8G8B8 : GPU_FMT_X8R8G8B8;
    if (pf->dwRGBBitCount == 24 && pf->dwRBitMask == 0xff0000) return GPU_FMT_R8G8B8;
    if (pf->dwRGBBitCount == 16) {
        if (pf->dwRBitMask == 0xf800) return GPU_FMT_R5G6B5;
        if (pf->dwRBitMask == 0x7c00) return alpha ? GPU_FMT_A1R5G5B5 : GPU_FMT_X1R5G5B5;
        if (pf->dwRBitMask == 0xf00) return GPU_FMT_A4R4G4B4;
    }
    return 0;
}

static int shift_of(DWORD m) { int s = 0; if (!m) return 0; while (!(m & 1)) { m >>= 1; s++; } return s; }
static int bits_of(DWORD m) { int n = 0; while (m) { n += m & 1; m >>= 1; } return n; }

static DWORD chan_get(DWORD p, DWORD mask, DWORD fallback)
{
    if (!mask) return fallback;
    int b = bits_of(mask);
    return ((p & mask) >> shift_of(mask)) * 255 / ((1u << b) - 1);
}

static DWORD chan_put(DWORD v, DWORD mask)
{
    if (!mask) return 0;
    return (v * ((1u << bits_of(mask)) - 1) / 255) << shift_of(mask) & mask;
}

static DWORD to_argb(const DDPIXELFORMAT *pf, DWORD p)
{
    return chan_get(p, (pf->dwFlags & DDPF_ALPHAPIXELS) ? pf->dwRGBAlphaBitMask : 0, 255) << 24 |
           chan_get(p, pf->dwRBitMask, 0) << 16 | chan_get(p, pf->dwGBitMask, 0) << 8 | chan_get(p, pf->dwBBitMask, 0);
}

static DWORD from_argb(const DDPIXELFORMAT *pf, DWORD c)
{
    return chan_put(c >> 24, (pf->dwFlags & DDPF_ALPHAPIXELS) ? pf->dwRGBAlphaBitMask : 0) |
           chan_put(c >> 16 & 255, pf->dwRBitMask) | chan_put(c >> 8 & 255, pf->dwGBitMask) | chan_put(c & 255, pf->dwBBitMask);
}

static DWORD get_px(const BYTE *p, int bpp)
{
    return bpp == 4 ? *(const DWORD *)p : bpp == 3 ? p[0] | p[1] << 8 | p[2] << 16 : bpp == 2 ? *(const WORD *)p : *p;
}
static void put_px(BYTE *p, int bpp, DWORD v)
{
    if (bpp == 4) *(DWORD *)p = v;
    else if (bpp == 3) { *(WORD *)p = (WORD)v; p[2] = (BYTE)(v >> 16); }
    else if (bpp == 2) *(WORD *)p = (WORD)v;
    else *p = (BYTE)v;
}

DWORD fvf_stride(DWORD fvf)
{
    DWORD n = 0;
    switch (fvf & D3DFVF_POSITION_MASK) {
    case D3DFVF_XYZ: n = 12; break;
    case D3DFVF_XYZRHW: n = 16; break;
    case D3DFVF_XYZB1: n = 16; break;
    case D3DFVF_XYZB2: n = 20; break;
    case D3DFVF_XYZB3: n = 24; break;
    case D3DFVF_XYZB4: n = 28; break;
    case D3DFVF_XYZB5: n = 32; break;
    }
    if (fvf & D3DFVF_NORMAL) n += 12;
    if (fvf & D3DFVF_RESERVED1) n += 4;
    if (fvf & D3DFVF_DIFFUSE) n += 4;
    if (fvf & D3DFVF_SPECULAR) n += 4;
    DWORD tex = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    for (DWORD i = 0; i < tex; i++) {
        static const DWORD size[4] = { 8, 12, 16, 4 };
        n += size[fvf >> (16 + i * 2) & 3];
    }
    return n;
}

/* ---- surfaces: memory and GPU copies ---- */

static void ensure_cpu(Surface *s)
{
    if (s->kind == S_TARGET && s->gpu_newer && s->target) {
        gpu_target_read(s->target, s->mem, s->desc.lPitch);
        s->gpu_newer = FALSE;
    }
}

static void cpu_changed(Surface *s)
{
    if (s->kind == S_TARGET) s->cpu_newer = TRUE;
    else if (s->kind == S_TEXTURE) s->top->dirty = TRUE;
}

void surface_to_gpu(Surface *s)
{
    if (s && s->kind == S_TARGET && s->cpu_newer && s->target) {
        gpu_target_write(s->target, s->mem, s->desc.lPitch);
        s->cpu_newer = FALSE;
    }
}

void surface_drawn(Surface *s)
{
    if (s && s->kind == S_TARGET) s->gpu_newer = TRUE;
}

/* A texture level as 32-bit pixels, the colour key's ones with alpha 0. */
static DWORD *level_argb(const Surface *l, const Surface *top)
{
    DWORD w = l->desc.dwWidth, h = l->desc.dwHeight;
    DWORD *out = malloc(w * h * 4);
    for (DWORD y = 0; out && y < h; y++)
        for (DWORD x = 0; x < w; x++) {
            DWORD p = get_px(l->mem + y * l->desc.lPitch + x * l->bpp, l->bpp);
            BOOL key = top->has_ckey && p >= top->ckey.dwColorSpaceLowValue && p <= top->ckey.dwColorSpaceHighValue;
            out[y * w + x] = key ? 0 : to_argb(&l->desc.ddpfPixelFormat, p);
        }
    return out;
}

void surface_sync_texture(Surface *s)
{
    if (!s || s->kind != S_TEXTURE) return;
    Surface *top = s->top;
    BOOL keyed = top->has_ckey && !GPU_FMT_IS_DXT(top->format);
    if (top->tex && keyed != top->tex_keyed) {
        gpu_tex_free(top->tex);
        top->tex = NULL;
    }
    if (!top->tex) {
        if (!dd7_gpu()) return;
        int levels = 0;
        for (Surface *l = top; l; l = l->next) levels++;
        top->tex = gpu_tex_create(top->desc.dwWidth, top->desc.dwHeight, levels,
                                  keyed ? GPU_FMT_A8R8G8B8 : top->format == GPU_FMT_R8G8B8 ? GPU_FMT_X8R8G8B8 : top->format);
        top->tex_keyed = keyed;
        top->dirty = TRUE;
        if (!top->tex) return;
    }
    if (!top->dirty) return;
    int level = 0;
    for (Surface *l = top; l; l = l->next, level++) {
        if (level && g_log_level >= 2) {   /* tests: a mipmap level the game left empty */
            DWORD size = l->desc.lPitch * l->desc.dwHeight, i = 0;
            while (i < size && !l->mem[i]) i++;
            if (i == size) log_debug("dd7: texture %p %lux%lu: level %d (%lux%lu) is empty", top, top->desc.dwWidth,
                                     top->desc.dwHeight, level, l->desc.dwWidth, l->desc.dwHeight);
            else if (level == 1 && l->desc.dwWidth >= 4)
                log_debug("dd7: texture %p %lux%lu format %d: level 0 %08lx %08lx level 1 %08lx %08lx", top,
                          top->desc.dwWidth, top->desc.dwHeight, top->format, ((DWORD *)top->mem)[0],
                          ((DWORD *)top->mem)[1], ((DWORD *)l->mem)[0], ((DWORD *)l->mem)[1]);
        }
        if (keyed || top->format == GPU_FMT_R8G8B8) {
            DWORD *px = level_argb(l, top);
            if (px) gpu_tex_upload(top->tex, level, px, l->desc.dwWidth * 4, l->desc.dwWidth, l->desc.dwHeight);
            free(px);
        } else
            gpu_tex_upload(top->tex, level, l->mem, l->desc.lPitch, l->desc.dwWidth, l->desc.dwHeight);
    }
    top->dirty = FALSE;
}

static Surface *surface_new(DDraw *dd, const DDSURFACEDESC2 *d, int kind, int format, int w, int h)
{
    Surface *s = calloc(1, sizeof *s);
    s->iface.lpVtbl = (IDirectDrawSurface7Vtbl *)&surf_vtbl;
    s->iface1.lpVtbl = (IDirectDrawSurfaceVtbl *)&surf1_vtbl;
    s->gamma.lpVtbl = (IDirectDrawGammaControlVtbl *)&gamma_vtbl;
    s->ref = 1;
    s->dd = dd;
    s->kind = kind;
    s->format = format;
    s->top = s;
    s->desc = *d;
    s->desc.dwSize = sizeof s->desc;
    s->desc.dwFlags |= DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT | DDSD_PITCH;
    s->desc.dwWidth = w;
    s->desc.dwHeight = h;
    pf_of(format, &s->desc.ddpfPixelFormat);
    s->bpp = format == GPU_FMT_P8 ? 1 : format == GPU_FMT_R8G8B8 ? 3 : format == GPU_FMT_D16 || (format >= GPU_FMT_R5G6B5 && format <= GPU_FMT_A4R4G4B4) ? 2 : 4;
    s->desc.lPitch = (w * s->bpp + 3) & ~3;
    int rows = h;
    if (GPU_FMT_IS_DXT(format)) {   /* lPitch here: a row of 4x4 blocks; the game is told the linear size */
        s->desc.lPitch = max(1, (w + 3) / 4) * GPU_FMT_DXT_BLOCK(format);
        rows = max(1, (h + 3) / 4);
    }
    s->desc.lpSurface = NULL;
    if (d->dwFlags & DDSD_CKSRCBLT) {
        s->has_ckey = TRUE;
        s->ckey = d->ddckCKSrcBlt;
    }
    if (!(s->desc.ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) && kind != S_PLAIN)
        s->desc.ddsCaps.dwCaps |= DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM;
    /* four spare lines: games write a little past the end of a picture, where video memory had room */
    if (kind != S_DEPTH) s->mem = calloc(s->desc.lPitch, rows + 4);
    return s;
}

static void surface_free(Surface *s)
{
    if (s == g_dd7_target) g_dd7_target = NULL;
    surface_free_private(s);
    for (Surface *l = s->next; l; ) {
        Surface *n = l->next;
        surface_free_private(l);
        free(l->mem);
        free(l);
        l = n;
    }
    gpu_tex_free(s->tex);
    gpu_target_free(s->target);
    if (s->depth) IDirectDrawSurface7_Release(&s->depth->iface);
    if (s->back) {   /* still held by the game: it goes with its last Release */
        s->back->owner = NULL;
        if (s->back->ref <= 0) surface_free(s->back);
    }
    if (s->clipper) IDirectDrawClipper_Release(s->clipper);
    if (s->palette) IDirectDrawPalette_Release(&s->palette->iface);
    if (s->dc) {
        SelectObject(s->dc, s->old_bitmap);
        DeleteDC(s->dc);
        DeleteObject(s->dib);
    }
    free(s->mem);
    free(s);
}

static void desktop_size(DWORD *w, DWORD *h)
{
    *w = GetSystemMetrics(SM_CXSCREEN);
    *h = GetSystemMetrics(SM_CYSCREEN);
}

static HRESULT create_surface(DDraw *dd, DDSURFACEDESC2 *d, Surface **out)
{
    DWORD caps = d->ddsCaps.dwCaps;
    DWORD w = (d->dwFlags & DDSD_WIDTH) ? d->dwWidth : 0, h = (d->dwFlags & DDSD_HEIGHT) ? d->dwHeight : 0;
    int format = (d->dwFlags & DDSD_PIXELFORMAT) ? format_of(&d->ddpfPixelFormat) : GPU_FMT_X8R8G8B8;
    int kind = (caps & DDSCAPS_PRIMARYSURFACE) ? S_PRIMARY : (caps & DDSCAPS_ZBUFFER) ? S_DEPTH :
               (caps & DDSCAPS_TEXTURE) ? S_TEXTURE : (caps & DDSCAPS_3DDEVICE) ? S_TARGET : S_PLAIN;
    if (kind == S_DEPTH && !(d->dwFlags & DDSD_PIXELFORMAT)) format = GPU_FMT_D16;
    if (!format) {
        log_once("dd7: CreateSurface: unsupported pixel format (flags %lx, %lu bits)", d->ddpfPixelFormat.dwFlags,
                 d->ddpfPixelFormat.dwRGBBitCount);
        return DDERR_INVALIDPIXELFORMAT;
    }
    if (format == GPU_FMT_P8) kind = S_PLAIN;   /* pictures the game copies with Blt */
    if (kind == S_PRIMARY) {   /* the display mode the game set (full screen), else the desktop */
        if (dd->mode_w) {
            w = dd->mode_w;
            h = dd->mode_h;
            format = dd->mode_bpp == 16 ? GPU_FMT_R5G6B5 : GPU_FMT_X8R8G8B8;
        } else {
            desktop_size(&w, &h);
            format = GPU_FMT_X8R8G8B8;
        }
    }
    if (!w || !h) return DDERR_INVALIDPARAMS;

    Surface *s = surface_new(dd, d, kind, format, w, h);
    if (kind == S_TARGET || kind == S_DEPTH) {
        if (!dd7_gpu() || !(s->target = gpu_target_create(w, h, format, kind == S_DEPTH))) {
            surface_free(s);
            return DDERR_OUTOFVIDEOMEMORY;
        }
    }
    if (kind == S_TEXTURE && (caps & DDSCAPS_MIPMAP)) {
        DWORD levels = (d->dwFlags & DDSD_MIPMAPCOUNT) ? d->dwMipMapCount : 0;
        if (!levels) for (DWORD m = max(w, h); m; m >>= 1) levels++;
        s->desc.dwFlags |= DDSD_MIPMAPCOUNT;
        s->desc.dwMipMapCount = levels;
        Surface *prev = s;
        for (DWORD i = 1; i < levels; i++) {
            DDSURFACEDESC2 ld = s->desc;
            ld.ddsCaps.dwCaps2 |= DDSCAPS2_MIPMAPSUBLEVEL;
            ld.dwMipMapCount = levels - i;
            Surface *l = surface_new(dd, &ld, S_TEXTURE, format, max(w >> i, 1), max(h >> i, 1));
            l->top = s;
            l->level = i;
            l->ref = 0;   /* owned by the first level */
            prev->next = l;
            prev = l;
        }
    }
    if (kind == S_PRIMARY && (caps & DDSCAPS_FLIP) && (d->dwFlags & DDSD_BACKBUFFERCOUNT) && d->dwBackBufferCount) {
        DDSURFACEDESC2 bd = { sizeof bd };
        bd.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        bd.ddsCaps.dwCaps = DDSCAPS_BACKBUFFER | DDSCAPS_3DDEVICE | (caps & DDSCAPS_3DDEVICE);
        bd.dwWidth = w;
        bd.dwHeight = h;
        bd.ddpfPixelFormat = s->desc.ddpfPixelFormat;
        Surface *b;
        HRESULT hr = create_surface(dd, &bd, &b);
        if (FAILED(hr)) {
            surface_free(s);
            return hr;
        }
        s->back = b;
        b->owner = s;
        b->ref = 0;   /* the primary holds it, not a reference */
    }
    log_debug("dd7: surface %p kind %d %lux%lu format %d caps %08lx", s, kind, w, h, format, caps);
    *out = s;
    return DD_OK;
}

/* ---- IDirectDrawPalette ---- */

static HRESULT WINAPI pal_QueryInterface(IDirectDrawPalette *This, REFIID riid, LPVOID *obj)
{
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IDirectDrawPalette)) { *obj = NULL; return E_NOINTERFACE; }
    *obj = This;
    IDirectDrawPalette_AddRef(This);
    return S_OK;
}

static ULONG WINAPI pal_AddRef(IDirectDrawPalette *This) { return InterlockedIncrement(&((Palette *)This)->ref); }

static ULONG WINAPI pal_Release(IDirectDrawPalette *This)
{
    LONG r = InterlockedDecrement(&((Palette *)This)->ref);
    if (!r) free(This);
    return r;
}

static HRESULT WINAPI pal_GetCaps(IDirectDrawPalette *This, LPDWORD caps)
{
    *caps = DDPCAPS_8BIT | DDPCAPS_ALLOW256;
    return DD_OK;
}

static HRESULT WINAPI pal_GetEntries(IDirectDrawPalette *This, DWORD f, DWORD first, DWORD n, LPPALETTEENTRY e)
{
    if (!e || first > 256 || n > 256 - first) return DDERR_INVALIDPARAMS;
    memcpy(e, ((Palette *)This)->e + first, n * sizeof *e);
    return DD_OK;
}

static HRESULT WINAPI pal_Initialize(IDirectDrawPalette *This, LPDIRECTDRAW dd, DWORD f, LPPALETTEENTRY e) { return DDERR_ALREADYINITIALIZED; }

static HRESULT WINAPI pal_SetEntries(IDirectDrawPalette *This, DWORD f, DWORD first, DWORD n, LPPALETTEENTRY e)
{
    if (!e || first > 256 || n > 256 - first) return DDERR_INVALIDPARAMS;
    memcpy(((Palette *)This)->e + first, e, n * sizeof *e);
    return DD_OK;
}

static const IDirectDrawPaletteVtbl pal_vtbl = {
    pal_QueryInterface, pal_AddRef, pal_Release, pal_GetCaps, pal_GetEntries, pal_Initialize, pal_SetEntries,
};

/* ---- IDirectDrawSurface7 ---- */

/* ---- IDirectDrawGammaControl ----

   dcd3d.dll asks the primary surface for it when it creates its device and refuses to go on without it. The desktop's
   gamma is not the game's to change: the ramp is kept but not applied. */
static HRESULT WINAPI gamma_QueryInterface(IDirectDrawGammaControl *This, REFIID riid, LPVOID *obj)
{
    return IDirectDrawSurface7_QueryInterface(&DD7_CONTAINER(This, Surface, gamma)->iface, riid, obj);
}

static ULONG WINAPI gamma_AddRef(IDirectDrawGammaControl *This)
{
    return IDirectDrawSurface7_AddRef(&DD7_CONTAINER(This, Surface, gamma)->iface);
}

static ULONG WINAPI gamma_Release(IDirectDrawGammaControl *This)
{
    return IDirectDrawSurface7_Release(&DD7_CONTAINER(This, Surface, gamma)->iface);
}

static DDGAMMARAMP g_ramp;

static HRESULT WINAPI gamma_GetGammaRamp(IDirectDrawGammaControl *This, DWORD flags, LPDDGAMMARAMP ramp)
{
    if (!g_ramp.red[255])
        for (int i = 0; i < 256; i++) g_ramp.red[i] = g_ramp.green[i] = g_ramp.blue[i] = (WORD)(i * 257);
    *ramp = g_ramp;
    return DD_OK;
}

static HRESULT WINAPI gamma_SetGammaRamp(IDirectDrawGammaControl *This, DWORD flags, LPDDGAMMARAMP ramp)
{
    g_ramp = *ramp;
    log_debug("dd7: SetGammaRamp: %04x %04x %04x %04x", ramp->red[32], ramp->red[64], ramp->red[128], ramp->red[255]);
    return DD_OK;
}

static const IDirectDrawGammaControlVtbl gamma_vtbl = {
    gamma_QueryInterface, gamma_AddRef, gamma_Release, gamma_GetGammaRamp, gamma_SetGammaRamp,
};

static HRESULT WINAPI surf_QueryInterface(IDirectDrawSurface7 *This, REFIID riid, LPVOID *obj)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDirectDrawSurface7)) {
        *obj = This;
        IDirectDrawSurface7_AddRef(This);
        return S_OK;
    }
    if (IsEqualIID(riid, &IID_IDirectDrawSurface)) {
        *obj = &SURF(This)->iface1;
        IDirectDrawSurface7_AddRef(This);
        return S_OK;
    }
    if (IsEqualIID(riid, &IID_IDirectDrawGammaControl) && SURF(This)->kind == S_PRIMARY) {
        *obj = &SURF(This)->gamma;
        IDirectDrawSurface7_AddRef(This);
        return S_OK;
    }
    log_once("dd7: surface QueryInterface %s: not supported", fmt_guid(riid));
    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI surf_AddRef(IDirectDrawSurface7 *This)
{
    Surface *s = SURF(This);
    if (s->top != s) return InterlockedIncrement(&s->top->ref);
    return InterlockedIncrement(&s->ref);
}

static ULONG WINAPI surf_Release(IDirectDrawSurface7 *This)
{
    Surface *s = SURF(This)->top;
    LONG r = InterlockedDecrement(&s->ref);
    if (r <= 0 && s->owner) {   /* a back buffer lives as long as its primary */
        InterlockedExchange(&s->ref, 0);
        return 0;
    }
    if (r == 0) {
        LOCKED_ENTER();
        surface_free(s);
        LOCKED_LEAVE();
    }
    return r;
}

static HRESULT WINAPI surf_AddAttachedSurface(IDirectDrawSurface7 *This, LPDIRECTDRAWSURFACE7 a)
{
    Surface *s = SURF(This), *z = SURF(a);
    if (!z || z->kind != S_DEPTH) return DDERR_CANNOTATTACHSURFACE;
    LOCKED_ENTER();
    IDirectDrawSurface7_AddRef(a);
    if (s->depth) IDirectDrawSurface7_Release(&s->depth->iface);
    s->depth = z;
    if (s == g_dd7_target) {
        gpu_set_targets(s->target, z->target);
        device_targets_changed();
    }
    LOCKED_LEAVE();
    return DD_OK;
}

static HRESULT WINAPI surf_DeleteAttachedSurface(IDirectDrawSurface7 *This, DWORD flags, LPDIRECTDRAWSURFACE7 a)
{
    Surface *s = SURF(This);
    if (!s->depth || (a && SURF(a) != s->depth)) return DDERR_SURFACENOTATTACHED;
    LOCKED_ENTER();
    IDirectDrawSurface7_Release(&s->depth->iface);
    s->depth = NULL;
    if (s == g_dd7_target) {
        gpu_set_targets(s->target, NULL);
        device_targets_changed();
    }
    LOCKED_LEAVE();
    return DD_OK;
}

static HRESULT WINAPI surf_AddOverlayDirtyRect(IDirectDrawSurface7 *This, LPRECT r) { return DDERR_UNSUPPORTED; }

static void full_rect(const Surface *s, const RECT *r, RECT *out)
{
    if (r) *out = *r;
    else SetRect(out, 0, 0, s->desc.dwWidth, s->desc.dwHeight);
}

/* The 256 colours of an 8-bit surface as pixels of `dst`. */
static void palette_pixels(const Surface *src, const Surface *dst, DWORD *lut)
{
    static BOOL warned;
    if (!src->palette && !warned) { warned = TRUE; log_line("dd7: Blt from an 8-bit surface without a palette"); }
    for (int i = 0; i < 256; i++) {
        PALETTEENTRY e = src->palette ? src->palette->e[i] : (PALETTEENTRY){ (BYTE)i, (BYTE)i, (BYTE)i };
        lut[i] = from_argb(&dst->desc.ddpfPixelFormat, 0xff000000 | e.peRed << 16 | e.peGreen << 8 | e.peBlue);
    }
}

/* Copy between surfaces in memory: stretch, source colour key, format conversion. */
static void copy_pixels(Surface *dst, const RECT *dr, Surface *src, const RECT *sr, BOOL key, DWORD klo, DWORD khi)
{
    int dw = dr->right - dr->left, dh = dr->bottom - dr->top, sw = sr->right - sr->left, sh = sr->bottom - sr->top;
    if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;
    BOOL same = dst->format == src->format;
    if (same && !key && dw == sw && dh == sh) {
        for (int y = 0; y < dh; y++)
            memmove(dst->mem + (dr->top + y) * dst->desc.lPitch + dr->left * dst->bpp,
                    src->mem + (sr->top + y) * src->desc.lPitch + sr->left * src->bpp, dw * dst->bpp);
        return;
    }
    if (dst->format == GPU_FMT_P8 && !same) {
        log_once("dd7: Blt from format %d to an 8-bit surface: not supported", src->format);
        return;
    }
    DWORD lut[256];
    if (src->format == GPU_FMT_P8 && !same) palette_pixels(src, dst, lut);
    for (int y = 0; y < dh; y++) {
        int yy = dr->top + y, sy = sr->top + y * sh / dh;
        if (yy < 0 || yy >= (int)dst->desc.dwHeight || sy < 0 || sy >= (int)src->desc.dwHeight) continue;
        BYTE *drow = dst->mem + yy * dst->desc.lPitch;
        const BYTE *srow = src->mem + sy * src->desc.lPitch;
        for (int x = 0; x < dw; x++) {
            int xx = dr->left + x, sx = sr->left + x * sw / dw;
            if (xx < 0 || xx >= (int)dst->desc.dwWidth || sx < 0 || sx >= (int)src->desc.dwWidth) continue;
            DWORD p = get_px(srow + sx * src->bpp, src->bpp);
            if (key && p >= klo && p <= khi) continue;
            if (same) ;
            else if (src->bpp == 1) p = lut[p];
            else p = from_argb(&dst->desc.ddpfPixelFormat, to_argb(&src->desc.ddpfPixelFormat, p));
            put_px(drow + xx * dst->bpp, dst->bpp, p);
        }
    }
}

static void fill_pixels(Surface *s, const RECT *r, DWORD v)
{
    for (LONG y = max(r->top, 0); y < min(r->bottom, (LONG)s->desc.dwHeight); y++)
        for (LONG x = max(r->left, 0); x < min(r->right, (LONG)s->desc.dwWidth); x++)
            put_px(s->mem + y * s->desc.lPitch + x * s->bpp, s->bpp, v);
}

static BOOL dxt_blt(Surface *dst, const RECT *dr, Surface *src, const RECT *sr);

void surface_copy(Surface *dst, const RECT *dr, Surface *src, const RECT *sr)
{
    if (!dst->mem || !src->mem) return;
    ensure_cpu(src);
    ensure_cpu(dst);
    if (!dxt_blt(dst, dr, src, sr)) copy_pixels(dst, dr, src, sr, FALSE, 0, 0);
    cpu_changed(dst);
}

/* ---- compressed (DXT) surfaces ---- */

static DWORD rgb565_argb(WORD c)
{
    DWORD r = c >> 11 & 31, g = c >> 5 & 63, b = c & 31;
    return 0xff000000 | (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
}

static DWORD mix(DWORD a, DWORD b, int wa, int wb, int div)
{
    DWORD out = 0xff000000;
    for (int sh = 0; sh < 24; sh += 8)
        out |= (((a >> sh & 255) * wa + (b >> sh & 255) * wb) / div) << sh;
    return out;
}

/* One 4x4 block to ARGB pixels (out: 16 values, row by row). DXT2/4 (alpha premultiplied) decode as DXT3/5. */
static void dxt_block(int format, const BYTE *b, DWORD *out)
{
    DWORD alpha[16];
    for (int i = 0; i < 16; i++) alpha[i] = 255;
    if (format == GPU_FMT_DXT2 || format == GPU_FMT_DXT3) {
        for (int i = 0; i < 16; i++) alpha[i] = (b[i / 2] >> (i & 1) * 4 & 15) * 17;
        b += 8;
    } else if (format != GPU_FMT_DXT1) {
        DWORD a[8] = { b[0], b[1] };
        if (a[0] > a[1]) for (int i = 1; i < 7; i++) a[i + 1] = ((7 - i) * a[0] + i * a[1]) / 7;
        else { for (int i = 1; i < 5; i++) a[i + 1] = ((5 - i) * a[0] + i * a[1]) / 5; a[6] = 0; a[7] = 255; }
        ULONGLONG bits = 0;
        for (int i = 0; i < 6; i++) bits |= (ULONGLONG)b[2 + i] << 8 * i;
        for (int i = 0; i < 16; i++) alpha[i] = a[bits >> 3 * i & 7];
        b += 8;
    }
    WORD c0 = b[0] | b[1] << 8, c1 = b[2] | b[3] << 8;
    DWORD c[4] = { rgb565_argb(c0), rgb565_argb(c1) };
    if (c0 > c1 || format != GPU_FMT_DXT1) { c[2] = mix(c[0], c[1], 2, 1, 3); c[3] = mix(c[0], c[1], 1, 2, 3); }
    else { c[2] = mix(c[0], c[1], 1, 1, 2); c[3] = 0; }   /* DXT1 with 1-bit alpha: index 3 is transparent black */
    DWORD idx = b[4] | b[5] << 8 | b[6] << 16 | (DWORD)b[7] << 24;
    for (int i = 0; i < 16; i++) {
        DWORD p = c[idx >> 2 * i & 3];
        out[i] = alpha[i] == 255 ? p : (p & 0xffffff) | alpha[i] << 24;
    }
}

/* A DXT surface's rectangle `sr` drawn into an RGB surface's `dr` (stretched, nearest pixel). */
static void dxt_to_rgb(Surface *dst, const RECT *dr, Surface *src, const RECT *sr)
{
    int w = src->desc.dwWidth, h = src->desc.dwHeight, bw = max(1, (w + 3) / 4), bh = max(1, (h + 3) / 4);
    DWORD *argb = malloc(sizeof(DWORD) * bw * 4 * bh * 4);
    if (!argb) return;
    for (int by = 0; by < bh; by++)
        for (int bx = 0; bx < bw; bx++) {
            DWORD px[16];
            dxt_block(src->format, src->mem + by * src->desc.lPitch + bx * GPU_FMT_DXT_BLOCK(src->format), px);
            for (int i = 0; i < 16; i++) argb[(by * 4 + i / 4) * bw * 4 + bx * 4 + i % 4] = px[i];
        }
    int dw = dr->right - dr->left, dh = dr->bottom - dr->top, sw = sr->right - sr->left, sh = sr->bottom - sr->top;
    for (int y = 0; y < dh; y++) {
        const DWORD *srow = argb + (sr->top + y * sh / dh) * bw * 4 + sr->left;
        BYTE *drow = dst->mem + (dr->top + y) * dst->desc.lPitch + dr->left * dst->bpp;
        for (int x = 0; x < dw; x++)
            put_px(drow + x * dst->bpp, dst->bpp, from_argb(&dst->desc.ddpfPixelFormat, srow[x * sw / dw]));
    }
    free(argb);
}

/* ---- compression: drivers of the time compressed a picture blitted into a DXT texture; a game of the time fills its DXT1 and
   DXT3 textures that way (a 32-bit surface of the loaded picture, then Blt) ---- */

static WORD argb_565(DWORD c) { return (WORD)((c >> 8 & 0xf800) | (c >> 5 & 0x7e0) | (c >> 3 & 0x1f)); }

static int dist2(DWORD a, DWORD b)
{
    int d = 0;
    for (int sh = 0; sh < 24; sh += 8) {
        int x = (int)(a >> sh & 255) - (int)(b >> sh & 255);
        d += x * x;
    }
    return d;
}

/* The colour part of a block: the two ends of the box the block's colours fill (its diagonal turned the way the
   colours lean), each pixel to the nearest of the four colours. `alpha_bit`: DXT1 with transparent pixels (alpha
   under 128 become index 3 of the three-colour mode). */
static void dxt_encode_colour(const DWORD *px, BOOL alpha_bit, BYTE *out)
{
    int lo[3] = { 255, 255, 255 }, hi[3] = { 0, 0, 0 }, sum[3] = { 0 }, n = 0;
    for (int i = 0; i < 16; i++) {
        if (alpha_bit && px[i] >> 24 < 128) continue;
        for (int c = 0; c < 3; c++) {
            int v = px[i] >> (16 - 8 * c) & 255;
            lo[c] = min(lo[c], v); hi[c] = max(hi[c], v); sum[c] += v;
        }
        n++;
    }
    if (!n) { lo[0] = lo[1] = lo[2] = hi[0] = hi[1] = hi[2] = 0; }
    /* the diagonal: red and blue against green, by the sign of their covariance */
    if (n) {
        int cov[3] = { 0 };
        for (int i = 0; i < 16; i++) {
            if (alpha_bit && px[i] >> 24 < 128) continue;
            int g = (int)(px[i] >> 8 & 255) * n - sum[1];
            cov[0] += ((int)(px[i] >> 16 & 255) * n - sum[0]) / 16 * (g / 16);
            cov[2] += ((int)(px[i] & 255) * n - sum[2]) / 16 * (g / 16);
        }
        for (int c = 0; c < 3; c += 2)
            if (cov[c] < 0) { int t = lo[c]; lo[c] = hi[c]; hi[c] = t; }
    }
    DWORD a = 0xff000000 | hi[0] << 16 | hi[1] << 8 | hi[2], b = 0xff000000 | lo[0] << 16 | lo[1] << 8 | lo[2];
    WORD c0 = argb_565(a), c1 = argb_565(b);
    BOOL transparent = FALSE;
    for (int i = 0; alpha_bit && i < 16; i++) transparent |= px[i] >> 24 < 128;
    if (transparent ? c0 > c1 : c0 < c1) { WORD t = c0; c0 = c1; c1 = t; }
    DWORD pal[4] = { rgb565_argb(c0), rgb565_argb(c1) };
    int colours = 4;
    if (transparent || c0 == c1) { pal[2] = mix(pal[0], pal[1], 1, 1, 2); colours = 3; }
    else { pal[2] = mix(pal[0], pal[1], 2, 1, 3); pal[3] = mix(pal[0], pal[1], 1, 2, 3); }
    DWORD idx = 0;
    for (int i = 0; i < 16; i++) {
        int best = 0;
        if (transparent && px[i] >> 24 < 128) best = 3;
        else
            for (int k = 1, bd = dist2(px[i], pal[0]); k < colours; k++) {
                int d = dist2(px[i], pal[k]);
                if (d < bd) { bd = d; best = k; }
            }
        idx |= (DWORD)best << 2 * i;
    }
    out[0] = (BYTE)c0; out[1] = (BYTE)(c0 >> 8); out[2] = (BYTE)c1; out[3] = (BYTE)(c1 >> 8);
    out[4] = (BYTE)idx; out[5] = (BYTE)(idx >> 8); out[6] = (BYTE)(idx >> 16); out[7] = (BYTE)(idx >> 24);
}

static void dxt_encode(int format, const DWORD *px, BYTE *out)
{
    if (format == GPU_FMT_DXT2 || format == GPU_FMT_DXT3) {
        ZeroMemory(out, 8);
        for (int i = 0; i < 16; i++) out[i / 2] |= (BYTE)(((px[i] >> 24) * 15 + 127) / 255 << (i & 1) * 4);
        out += 8;
    } else if (format != GPU_FMT_DXT1) {   /* DXT4/5: 8 alpha levels between the block's lowest and highest */
        int amin = 255, amax = 0;
        for (int i = 0; i < 16; i++) { amin = min(amin, (int)(px[i] >> 24)); amax = max(amax, (int)(px[i] >> 24)); }
        out[0] = (BYTE)amax;
        out[1] = (BYTE)amin;
        ULONGLONG bits = 0;
        for (int i = 0; i < 16; i++) {
            int a = px[i] >> 24, step = amax > amin ? ((a - amin) * 7 + (amax - amin) / 2) / (amax - amin) : 7;
            static const int code[8] = { 1, 7, 6, 5, 4, 3, 2, 0 };   /* 7 steps from a1 (code 1) up to a0 (code 0) */
            bits |= (ULONGLONG)code[step] << 3 * i;
        }
        for (int i = 0; i < 6; i++) out[2 + i] = (BYTE)(bits >> 8 * i);
        out += 8;
    }
    dxt_encode_colour(px, format == GPU_FMT_DXT1, out);
}

/* An RGB surface's rectangle `sr` compressed into a DXT surface's `dr` (stretched, nearest pixel); `dr` covers
   whole blocks. */
static void rgb_to_dxt(Surface *dst, const RECT *dr, Surface *src, const RECT *sr)
{
    int dw = dr->right - dr->left, dh = dr->bottom - dr->top, sw = sr->right - sr->left, sh = sr->bottom - sr->top;
    if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;
    BOOL has_alpha = src->desc.ddpfPixelFormat.dwFlags & DDPF_ALPHAPIXELS;
    for (int by = dr->top / 4; by < (dr->bottom + 3) / 4; by++)
        for (int bx = dr->left / 4; bx < (dr->right + 3) / 4; bx++) {
            DWORD px[16];
            for (int i = 0; i < 16; i++) {
                int x = min(max(bx * 4 + i % 4 - dr->left, 0), dw - 1), y = min(max(by * 4 + i / 4 - dr->top, 0), dh - 1);
                const BYTE *p = src->mem + (sr->top + y * sh / dh) * src->desc.lPitch + (sr->left + x * sw / dw) * src->bpp;
                px[i] = to_argb(&src->desc.ddpfPixelFormat, get_px(p, src->bpp));
                if (!has_alpha) px[i] |= 0xff000000;
            }
            dxt_encode(dst->format, px, dst->mem + by * dst->desc.lPitch + bx * GPU_FMT_DXT_BLOCK(dst->format));
        }
}

/* Blt with a compressed surface: a whole copy between the same format, or decompression into an RGB surface. */
static BOOL dxt_blt(Surface *dst, const RECT *dr, Surface *src, const RECT *sr)
{
    BOOL sd = GPU_FMT_IS_DXT(src->format), dd = GPU_FMT_IS_DXT(dst->format);
    if (!sd && !dd) return FALSE;
    if (sd && dd && src->format == dst->format && src->desc.dwWidth == dst->desc.dwWidth &&
        src->desc.dwHeight == dst->desc.dwHeight && EqualRect(dr, sr) && !dr->left && !dr->top &&
        dr->right == (LONG)dst->desc.dwWidth && dr->bottom == (LONG)dst->desc.dwHeight)
        memcpy(dst->mem, src->mem, src->desc.lPitch * max(1, (src->desc.dwHeight + 3) / 4));
    else if (sd && !dd)
        dxt_to_rgb(dst, dr, src, sr);
    else if (!sd && dd && (src->bpp == 2 || src->bpp == 4))
        rgb_to_dxt(dst, dr, src, sr);
    else
        log_once("dd7: Blt from format %08x to %08x: not supported", src->format, dst->format);
    return TRUE;
}

static HRESULT blt(Surface *dst, LPRECT dr_in, Surface *src, LPRECT sr_in, DWORD flags, LPDDBLTFX fx)
{
    if (dst->kind == S_PRIMARY) {
        if (!src) return DD_OK;
        RECT dr, *pdr = NULL;
        if (dr_in) {   /* the game's screen: its window is at 0,0 there, as large as the mode (game.c) */
            dr = *dr_in;
            if (game_rect_to_client(&dr)) pdr = &dr;
        }
        if (src->kind == S_TARGET) {
            surface_to_gpu(src);
            gpu_present(src->target, sr_in, pdr);
        } else if (src->mem && (src->format == GPU_FMT_X8R8G8B8 || src->format == GPU_FMT_A8R8G8B8 ||
                                src->format == GPU_FMT_R5G6B5)) {
            RECT sr;
            full_rect(src, sr_in, &sr);
            const BYTE *px = src->mem + sr.top * src->desc.lPitch + sr.left * src->bpp;
            int w = sr.right - sr.left, h = sr.bottom - sr.top;
            int format = src->format == GPU_FMT_R5G6B5 ? GPU_FMT_R5G6B5 : GPU_FMT_X8R8G8B8;
            LONG mw, mh;
            game_mode(&mw, &mh);
            if (!pdr || dr_in->right - dr_in->left != w || dr_in->bottom - dr_in->top != h ||
                !gpu_present_part(px, src->desc.lPitch, dr_in->left, dr_in->top, w, h, format, mw, mh))
                gpu_present_pixels(px, src->desc.lPitch, w, h, format, pdr);
        } else log_once("dd7: Blt to the primary from surface kind %d format %d: not supported", src->kind, src->format);
        return DD_OK;
    }
    RECT dr;
    full_rect(dst, dr_in, &dr);
    if (flags & DDBLT_DEPTHFILL) {
        if (g_dd7_target && g_dd7_target->depth == dst) {
            D3DRECT r = { dr.left, dr.top, dr.right, dr.bottom };
            float z = fx ? (float)fx->dwFillDepth / (dst->format == GPU_FMT_D16 ? 65535.0f : 16777215.0f) : 1.0f;
            gpu_clear(1, &r, D3DCLEAR_ZBUFFER, 0, z > 1.0f ? 1.0f : z, 0);
        }
        return DD_OK;
    }
    if (flags & DDBLT_COLORFILL) {
        DWORD v = fx ? fx->dwFillColor : 0;
        if (dst == g_dd7_target) {
            surface_to_gpu(dst);
            D3DRECT r = { dr.left, dr.top, dr.right, dr.bottom };
            gpu_clear(1, &r, D3DCLEAR_TARGET, to_argb(&dst->desc.ddpfPixelFormat, v), 1.0f, 0);
            surface_drawn(dst);
        } else if (dst->mem) {
            ensure_cpu(dst);
            fill_pixels(dst, &dr, v);
            cpu_changed(dst);
        }
        return DD_OK;
    }
    if (!src || !src->mem || !dst->mem) {
        log_once("dd7: Blt flags %08lx between kinds %d and %d: not supported", flags, dst->kind, src ? src->kind : -1);
        return DD_OK;
    }
    RECT sr;
    full_rect(src, sr_in, &sr);
    BOOL key = FALSE;
    DWORD klo = 0, khi = 0;
    if ((flags & DDBLT_KEYSRCOVERRIDE) && fx) {
        key = TRUE; klo = fx->ddckSrcColorkey.dwColorSpaceLowValue; khi = fx->ddckSrcColorkey.dwColorSpaceHighValue;
    } else if ((flags & DDBLT_KEYSRC) && src->has_ckey) {
        key = TRUE; klo = src->ckey.dwColorSpaceLowValue; khi = src->ckey.dwColorSpaceHighValue;
    }
    if (khi < klo) khi = klo;
    ensure_cpu(src);
    ensure_cpu(dst);
    if (!dxt_blt(dst, &dr, src, &sr)) copy_pixels(dst, &dr, src, &sr, key, klo, khi);
    cpu_changed(dst);
    return DD_OK;
}

static HRESULT WINAPI surf_Blt(IDirectDrawSurface7 *This, LPRECT dr, LPDIRECTDRAWSURFACE7 src, LPRECT sr, DWORD flags,
                               LPDDBLTFX fx)
{
    log_debug("dd7: Blt %p kind %d %s from %p %s flags %lx (%p)", This, SURF(This)->kind, dr ? fmt_rect(dr) : "all", src,
              sr ? fmt_rect(sr) : "all", flags, _ReturnAddress());
    LOCKED_ENTER();
    HRESULT hr = blt(SURF(This), dr, src ? SURF(src) : NULL, sr, flags, fx);
    LOCKED_LEAVE();
    return hr;
}

static HRESULT WINAPI surf_BltBatch(IDirectDrawSurface7 *This, LPDDBLTBATCH b, DWORD n, DWORD f) { return DDERR_UNSUPPORTED; }

static HRESULT WINAPI surf_BltFast(IDirectDrawSurface7 *This, DWORD x, DWORD y, LPDIRECTDRAWSURFACE7 src, LPRECT sr_in,
                                   DWORD flags)
{
    if (!src) return DDERR_INVALIDPARAMS;
    RECT sr, dr;
    full_rect(SURF(src), sr_in, &sr);
    SetRect(&dr, x, y, x + sr.right - sr.left, y + sr.bottom - sr.top);
    LOCKED_ENTER();
    HRESULT hr = blt(SURF(This), &dr, SURF(src), &sr, (flags & DDBLTFAST_SRCCOLORKEY) ? DDBLT_KEYSRC : 0, NULL);
    LOCKED_LEAVE();
    return hr;
}

static HRESULT WINAPI surf_EnumAttachedSurfaces(IDirectDrawSurface7 *This, LPVOID ctx, LPDDENUMSURFACESCALLBACK7 cb)
{
    Surface *s = SURF(This), *list[3] = { s->depth, s->back, s->next };
    for (int i = 0; i < 3; i++) {
        if (!list[i]) continue;
        IDirectDrawSurface7_AddRef(&list[i]->iface);
        DDSURFACEDESC2 d = list[i]->desc;
        if (cb(&list[i]->iface, &d, ctx) == DDENUMRET_CANCEL) break;
    }
    return DD_OK;
}

static HRESULT WINAPI surf_EnumOverlayZOrders(IDirectDrawSurface7 *This, DWORD f, LPVOID c, LPDDENUMSURFACESCALLBACK7 cb) { return DDERR_UNSUPPORTED; }

static HRESULT WINAPI surf_Flip(IDirectDrawSurface7 *This, LPDIRECTDRAWSURFACE7 target, DWORD flags)
{
    dd7_trace_frame_end();
    Surface *s = SURF(This);
    log_debug("dd7: Flip %p (%p)", s, _ReturnAddress());
    if (!s->back) return DDERR_NOTFLIPPABLE;
    LOCKED_ENTER();
    surface_to_gpu(s->back);
    gpu_present(s->back->target, NULL, NULL);
    LOCKED_LEAVE();
    return DD_OK;
}

static HRESULT WINAPI surf_GetAttachedSurface(IDirectDrawSurface7 *This, LPDDSCAPS2 caps, LPDIRECTDRAWSURFACE7 *out)
{
    Surface *s = SURF(This), *r = NULL;
    DWORD want = caps ? caps->dwCaps : 0;
    if ((want & DDSCAPS_ZBUFFER) && s->depth) r = s->depth;
    else if ((want & (DDSCAPS_BACKBUFFER | DDSCAPS_FLIP)) && s->back) r = s->back;
    else if ((want & (DDSCAPS_MIPMAP | DDSCAPS_TEXTURE)) && s->next) r = s->next;
    if (!r) {
        *out = NULL;
        return DDERR_NOTFOUND;
    }
    IDirectDrawSurface7_AddRef(&r->iface);
    *out = &r->iface;
    return DD_OK;
}

static HRESULT WINAPI surf_GetBltStatus(IDirectDrawSurface7 *This, DWORD f) { return DD_OK; }
static HRESULT WINAPI surf_GetFlipStatus(IDirectDrawSurface7 *This, DWORD f) { return DD_OK; }

static HRESULT WINAPI surf_GetCaps(IDirectDrawSurface7 *This, LPDDSCAPS2 caps)
{
    *caps = SURF(This)->desc.ddsCaps;
    return DD_OK;
}

static HRESULT WINAPI surf_GetClipper(IDirectDrawSurface7 *This, LPDIRECTDRAWCLIPPER *out)
{
    Surface *s = SURF(This);
    if (!s->clipper) return DDERR_NOCLIPPERATTACHED;
    IDirectDrawClipper_AddRef(s->clipper);
    *out = s->clipper;
    return DD_OK;
}

static HRESULT WINAPI surf_GetColorKey(IDirectDrawSurface7 *This, DWORD flags, LPDDCOLORKEY key)
{
    Surface *s = SURF(This);
    if (!s->has_ckey || !(flags & DDCKEY_SRCBLT)) return DDERR_NOCOLORKEY;
    *key = s->ckey;
    return DD_OK;
}

static HRESULT WINAPI surf_SetColorKey(IDirectDrawSurface7 *This, DWORD flags, LPDDCOLORKEY key)
{
    Surface *s = SURF(This);
    if (!(flags & DDCKEY_SRCBLT)) {
        log_once("dd7: SetColorKey flags %lx: only source keys are kept", flags);
        return DD_OK;
    }
    s->has_ckey = key != NULL;
    if (key) s->ckey = *key;
    if (s->kind == S_TEXTURE) s->top->dirty = TRUE;
    return DD_OK;
}

/* GetDC: the pixels go to a 32-bit DIB (8-bit surfaces: an 8-bit one) and come back at ReleaseDC. */
static HRESULT WINAPI surf_GetDC(IDirectDrawSurface7 *This, HDC *out)
{
    Surface *s = SURF(This);
    if (!s->mem || s->dc) return DDERR_DCALREADYCREATED;
    LOCKED_ENTER();
    ensure_cpu(s);
    int w = s->desc.dwWidth, h = s->desc.dwHeight;
    struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } bi = { { sizeof bi.h, w, -h, 1, (WORD)(s->bpp == 1 ? 8 : 32) } };
    if (s->bpp == 1 && s->palette)
        for (int i = 0; i < 256; i++)
            bi.c[i] = (RGBQUAD){ s->palette->e[i].peBlue, s->palette->e[i].peGreen, s->palette->e[i].peRed };
    s->dib = CreateDIBSection(NULL, (BITMAPINFO *)&bi, DIB_RGB_COLORS, &s->dib_bits, NULL, 0);
    s->dc = CreateCompatibleDC(NULL);
    s->old_bitmap = SelectObject(s->dc, s->dib);
    for (int y = 0; s->bpp == 1 && y < h; y++)
        memcpy((BYTE *)s->dib_bits + y * ((w + 3) & ~3), s->mem + y * s->desc.lPitch, w);
    for (int y = 0; s->bpp != 1 && y < h; y++)
        for (int x = 0; x < w; x++)
            ((DWORD *)s->dib_bits)[y * w + x] = to_argb(&s->desc.ddpfPixelFormat, get_px(s->mem + y * s->desc.lPitch + x * s->bpp, s->bpp)) & 0xffffff;
    LOCKED_LEAVE();
    *out = s->dc;
    return DD_OK;
}

static HRESULT WINAPI surf_ReleaseDC(IDirectDrawSurface7 *This, HDC dc)
{
    Surface *s = SURF(This);
    if (!s->dc || dc != s->dc) return DDERR_INVALIDPARAMS;
    LOCKED_ENTER();
    GdiFlush();
    int w = s->desc.dwWidth, h = s->desc.dwHeight;
    for (int y = 0; s->bpp == 1 && y < h; y++)
        memcpy(s->mem + y * s->desc.lPitch, (BYTE *)s->dib_bits + y * ((w + 3) & ~3), w);
    for (int y = 0; s->bpp != 1 && y < h; y++)
        for (int x = 0; x < w; x++)
            put_px(s->mem + y * s->desc.lPitch + x * s->bpp, s->bpp,
                   from_argb(&s->desc.ddpfPixelFormat, ((DWORD *)s->dib_bits)[y * w + x] | 0xff000000));
    SelectObject(s->dc, s->old_bitmap);
    DeleteDC(s->dc);
    DeleteObject(s->dib);
    s->dc = NULL;
    s->dib = NULL;
    cpu_changed(s);
    LOCKED_LEAVE();
    return DD_OK;
}

static HRESULT WINAPI surf_GetOverlayPosition(IDirectDrawSurface7 *This, LPLONG x, LPLONG y) { return DDERR_NOTAOVERLAYSURFACE; }
static HRESULT WINAPI surf_GetPalette(IDirectDrawSurface7 *This, LPDIRECTDRAWPALETTE *p)
{
    Surface *s = SURF(This);
    if (!s->palette) return DDERR_NOPALETTEATTACHED;
    *p = &s->palette->iface;
    IDirectDrawPalette_AddRef(*p);
    return DD_OK;
}

static HRESULT WINAPI surf_GetPixelFormat(IDirectDrawSurface7 *This, LPDDPIXELFORMAT pf)
{
    *pf = SURF(This)->desc.ddpfPixelFormat;
    return DD_OK;
}

/* Compressed surfaces: DirectDraw gives their size in bytes (DDSD_LINEARSIZE) in place of the pitch. */
static void linear_size(const Surface *s, DDSURFACEDESC2 *d)
{
    if (!GPU_FMT_IS_DXT(s->format)) return;
    d->dwFlags = (d->dwFlags & ~DDSD_PITCH) | DDSD_LINEARSIZE;
    d->dwLinearSize = s->desc.lPitch * max(1, (s->desc.dwHeight + 3) / 4);
}

static HRESULT WINAPI surf_GetSurfaceDesc(IDirectDrawSurface7 *This, LPDDSURFACEDESC2 d)
{
    if (!d) return DDERR_INVALIDPARAMS;
    DWORD size = d->dwSize ? d->dwSize : sizeof *d;
    memcpy(d, &SURF(This)->desc, min(size, sizeof *d));
    d->dwSize = size;
    linear_size(SURF(This), d);
    return DD_OK;
}

static HRESULT WINAPI surf_Initialize(IDirectDrawSurface7 *This, LPDIRECTDRAW dd, LPDDSURFACEDESC2 d) { return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI surf_IsLost(IDirectDrawSurface7 *This) { return DD_OK; }
static HRESULT WINAPI surf_Restore(IDirectDrawSurface7 *This) { return DD_OK; }

static HRESULT WINAPI surf_Lock(IDirectDrawSurface7 *This, LPRECT r, LPDDSURFACEDESC2 d, DWORD flags, HANDLE ev)
{
    Surface *s = SURF(This);
    if (!s->mem) {
        log_once("dd7: Lock of a surface of kind %d (from %p): not supported", s->kind, _ReturnAddress());
        return DDERR_UNSUPPORTED;
    }
    LOCKED_ENTER();
    ensure_cpu(s);
    s->lock_flags = flags;
    LOCKED_LEAVE();
    DWORD size = d->dwSize ? d->dwSize : sizeof *d;
    memcpy(d, &s->desc, min(size, sizeof *d));
    d->dwSize = size;
    d->dwFlags |= DDSD_LPSURFACE;
    d->lpSurface = s->mem + (r ? r->top * s->desc.lPitch + r->left * s->bpp : 0);
    if (GPU_FMT_IS_DXT(s->format))
        d->lpSurface = s->mem + (r ? r->top / 4 * s->desc.lPitch + r->left / 4 * GPU_FMT_DXT_BLOCK(s->format) : 0);
    linear_size(s, d);
    log_debug("dd7: Lock %p kind %d %lux%lu pitch %ld rect %s flags %lx from %p -> %p (memory %p..%p)", s, s->kind,
              s->desc.dwWidth, s->desc.dwHeight, s->desc.lPitch, r ? fmt_rect(r) : "all", flags, _ReturnAddress(),
              d->lpSurface, s->mem,
              s->mem + s->desc.lPitch * s->desc.dwHeight);
    return DD_OK;
}

static HRESULT WINAPI surf_Unlock(IDirectDrawSurface7 *This, LPRECT r)
{
    Surface *s = SURF(This);
    if (s->lock_flags & DDLOCK_READONLY) return DD_OK;
    cpu_changed(s);
    if (s->kind == S_PRIMARY) {   /* written straight to the screen */
        LOCKED_ENTER();
        if (dd7_gpu())
            gpu_present_pixels(s->mem, s->desc.lPitch, s->desc.dwWidth, s->desc.dwHeight,
                               s->format == GPU_FMT_R5G6B5 ? GPU_FMT_R5G6B5 : GPU_FMT_X8R8G8B8, NULL);
        LOCKED_LEAVE();
    }
    return DD_OK;
}

static HRESULT WINAPI surf_SetClipper(IDirectDrawSurface7 *This, LPDIRECTDRAWCLIPPER c)
{
    Surface *s = SURF(This);
    if (c) IDirectDrawClipper_AddRef(c);
    if (s->clipper) IDirectDrawClipper_Release(s->clipper);
    s->clipper = c;
    return DD_OK;
}

static HRESULT WINAPI surf_SetOverlayPosition(IDirectDrawSurface7 *This, LONG x, LONG y) { return DDERR_NOTAOVERLAYSURFACE; }
static HRESULT WINAPI surf_SetPalette(IDirectDrawSurface7 *This, LPDIRECTDRAWPALETTE p)
{
    Surface *s = SURF(This);
    LOCKED_ENTER();
    if (p) IDirectDrawPalette_AddRef(p);
    if (s->palette) IDirectDrawPalette_Release(&s->palette->iface);
    s->palette = (Palette *)p;
    LOCKED_LEAVE();
    return DD_OK;
}
static HRESULT WINAPI surf_UpdateOverlay(IDirectDrawSurface7 *This, LPRECT a, LPDIRECTDRAWSURFACE7 b, LPRECT c, DWORD d, LPDDOVERLAYFX e) { return DDERR_NOTAOVERLAYSURFACE; }
static HRESULT WINAPI surf_UpdateOverlayDisplay(IDirectDrawSurface7 *This, DWORD f) { return DDERR_NOTAOVERLAYSURFACE; }
static HRESULT WINAPI surf_UpdateOverlayZOrder(IDirectDrawSurface7 *This, DWORD f, LPDIRECTDRAWSURFACE7 s) { return DDERR_NOTAOVERLAYSURFACE; }

static HRESULT WINAPI surf_GetDDInterface(IDirectDrawSurface7 *This, LPVOID *out)
{
    DDraw *dd = SURF(This)->dd;
    IDirectDraw7_AddRef(&dd->iface);
    *out = &dd->iface;
    return DD_OK;
}

static HRESULT WINAPI surf_PageLock(IDirectDrawSurface7 *This, DWORD f) { return DD_OK; }
static HRESULT WINAPI surf_PageUnlock(IDirectDrawSurface7 *This, DWORD f) { return DD_OK; }
static HRESULT WINAPI surf_SetSurfaceDesc(IDirectDrawSurface7 *This, LPDDSURFACEDESC2 d, DWORD f) { return DDERR_UNSUPPORTED; }
/* Private data (D3DX keeps its texture information on its textures): a list on the surface. With
   DDSPD_IUNKNOWNPOINTER the data is an interface pointer, held while stored. */
static PrivData **priv_find(Surface *s, REFGUID g)
{
    PrivData **p = &s->priv;
    while (*p && !IsEqualGUID(&(*p)->guid, g)) p = &(*p)->next;
    return p;
}

static void priv_free(PrivData *d)
{
    if (d->flags & DDSPD_IUNKNOWNPOINTER) (*(IUnknown **)d->data)->lpVtbl->Release(*(IUnknown **)d->data);
    free(d);
}

void surface_free_private(Surface *s)
{
    while (s->priv) {
        PrivData *n = s->priv->next;
        priv_free(s->priv);
        s->priv = n;
    }
}

static HRESULT WINAPI surf_SetPrivateData(IDirectDrawSurface7 *This, REFGUID g, LPVOID p, DWORD n, DWORD f)
{
    Surface *s = SURF(This);
    if (!g || (n && !p)) return DDERR_INVALIDPARAMS;
    if ((f & DDSPD_IUNKNOWNPOINTER) && (n != sizeof(IUnknown *) || !p)) return DDERR_INVALIDPARAMS;
    PrivData *d = malloc(offsetof(PrivData, data) + n);
    if (!d) return DDERR_OUTOFMEMORY;
    d->guid = *g;
    d->size = n;
    d->flags = f & DDSPD_IUNKNOWNPOINTER;
    memcpy(d->data, (f & DDSPD_IUNKNOWNPOINTER) ? (void *)&p : p, n);
    if (d->flags) (*(IUnknown **)d->data)->lpVtbl->AddRef(*(IUnknown **)d->data);
    LOCKED_ENTER();
    PrivData **old = priv_find(s, g);
    if (*old) {
        d->next = (*old)->next;
        priv_free(*old);
    } else {
        d->next = NULL;
    }
    *old = d;
    LOCKED_LEAVE();
    return DD_OK;
}

static HRESULT WINAPI surf_GetPrivateData(IDirectDrawSurface7 *This, REFGUID g, LPVOID p, LPDWORD n)
{
    if (!g || !n) return DDERR_INVALIDPARAMS;
    LOCKED_ENTER();
    PrivData *d = *priv_find(SURF(This), g);
    HRESULT hr = DD_OK;
    if (!d) hr = DDERR_NOTFOUND;
    else if (!p || *n < d->size) hr = DDERR_MOREDATA;
    else memcpy(p, d->data, d->size);
    if (d) *n = d->size;
    LOCKED_LEAVE();
    return hr;
}

static HRESULT WINAPI surf_FreePrivateData(IDirectDrawSurface7 *This, REFGUID g)
{
    LOCKED_ENTER();
    PrivData **p = priv_find(SURF(This), g), *d = *p;
    if (d) {
        *p = d->next;
        priv_free(d);
    }
    LOCKED_LEAVE();
    return d ? DD_OK : DDERR_NOTFOUND;
}
static HRESULT WINAPI surf_GetUniquenessValue(IDirectDrawSurface7 *This, LPDWORD v) { *v = 1; return DD_OK; }
static HRESULT WINAPI surf_ChangeUniquenessValue(IDirectDrawSurface7 *This) { return DD_OK; }
static HRESULT WINAPI surf_SetPriority(IDirectDrawSurface7 *This, DWORD p) { return DD_OK; }
static HRESULT WINAPI surf_GetPriority(IDirectDrawSurface7 *This, LPDWORD p) { *p = 0; return DD_OK; }
static HRESULT WINAPI surf_SetLOD(IDirectDrawSurface7 *This, DWORD l) { return DD_OK; }
static HRESULT WINAPI surf_GetLOD(IDirectDrawSurface7 *This, LPDWORD l) { *l = 0; return DD_OK; }

static const IDirectDrawSurface7Vtbl surf_vtbl = {
    surf_QueryInterface, surf_AddRef, surf_Release, surf_AddAttachedSurface, surf_AddOverlayDirtyRect, surf_Blt,
    surf_BltBatch, surf_BltFast, surf_DeleteAttachedSurface, surf_EnumAttachedSurfaces, surf_EnumOverlayZOrders,
    surf_Flip, surf_GetAttachedSurface, surf_GetBltStatus, surf_GetCaps, surf_GetClipper, surf_GetColorKey,
    surf_GetDC, surf_GetFlipStatus, surf_GetOverlayPosition, surf_GetPalette, surf_GetPixelFormat,
    surf_GetSurfaceDesc, surf_Initialize, surf_IsLost, surf_Lock, surf_ReleaseDC, surf_Restore, surf_SetClipper,
    surf_SetColorKey, surf_SetOverlayPosition, surf_SetPalette, surf_Unlock, surf_UpdateOverlay,
    surf_UpdateOverlayDisplay, surf_UpdateOverlayZOrder, surf_GetDDInterface, surf_PageLock, surf_PageUnlock,
    surf_SetSurfaceDesc, surf_SetPrivateData, surf_GetPrivateData, surf_FreePrivateData, surf_GetUniquenessValue,
    surf_ChangeUniquenessValue, surf_SetPriority, surf_GetPriority, surf_SetLOD, surf_GetLOD,
};

/* ---- IDirectDrawClipper ---- */

/* ---- IDirectDrawSurface (the first version) on the same surface ----

   The methods take the same arguments as IDirectDrawSurface7's, with the older structures (DDSURFACEDESC, DDSCAPS), which
   the IDirectDrawSurface7 methods read and write by their dwSize: they are called with the surface's own interface. */
#define S1(p) DD7_CONTAINER(p, Surface, iface1)
#define S7(p) ((p) ? &S1(p)->iface : NULL)
#define V1_FWD(name, params, args) static HRESULT WINAPI s1_##name params { return surf_##name args; }

static HRESULT WINAPI s1_QueryInterface(IDirectDrawSurface *This, REFIID riid, LPVOID *obj) { return surf_QueryInterface(S7(This), riid, obj); }
static ULONG WINAPI s1_AddRef(IDirectDrawSurface *This) { return surf_AddRef(S7(This)); }
static ULONG WINAPI s1_Release(IDirectDrawSurface *This) { return surf_Release(S7(This)); }
V1_FWD(AddAttachedSurface, (IDirectDrawSurface *This, LPDIRECTDRAWSURFACE a), (S7(This), S7(a)))
V1_FWD(AddOverlayDirtyRect, (IDirectDrawSurface *This, LPRECT r), (S7(This), r))
V1_FWD(Blt, (IDirectDrawSurface *This, LPRECT dr, LPDIRECTDRAWSURFACE src, LPRECT sr, DWORD f, LPDDBLTFX fx), (S7(This), dr, S7(src), sr, f, fx))
V1_FWD(BltBatch, (IDirectDrawSurface *This, LPDDBLTBATCH b, DWORD n, DWORD f), (S7(This), b, n, f))
V1_FWD(BltFast, (IDirectDrawSurface *This, DWORD x, DWORD y, LPDIRECTDRAWSURFACE src, LPRECT sr, DWORD f), (S7(This), x, y, S7(src), sr, f))
V1_FWD(DeleteAttachedSurface, (IDirectDrawSurface *This, DWORD f, LPDIRECTDRAWSURFACE a), (S7(This), f, S7(a)))
static HRESULT WINAPI s1_EnumAttachedSurfaces(IDirectDrawSurface *This, LPVOID c, LPDDENUMSURFACESCALLBACK cb) { return DDERR_UNSUPPORTED; }
static HRESULT WINAPI s1_EnumOverlayZOrders(IDirectDrawSurface *This, DWORD f, LPVOID c, LPDDENUMSURFACESCALLBACK cb) { return DDERR_UNSUPPORTED; }
V1_FWD(Flip, (IDirectDrawSurface *This, LPDIRECTDRAWSURFACE t, DWORD f), (S7(This), S7(t), f))
static HRESULT WINAPI s1_GetAttachedSurface(IDirectDrawSurface *This, LPDDSCAPS caps, LPDIRECTDRAWSURFACE *out)
{
    DDSCAPS2 c2 = { caps ? caps->dwCaps : 0 };
    LPDIRECTDRAWSURFACE7 s7;
    HRESULT hr = surf_GetAttachedSurface(S7(This), &c2, &s7);
    *out = SUCCEEDED(hr) ? (LPDIRECTDRAWSURFACE)&SURF(s7)->iface1 : NULL;
    return hr;
}
V1_FWD(GetBltStatus, (IDirectDrawSurface *This, DWORD f), (S7(This), f))
static HRESULT WINAPI s1_GetCaps(IDirectDrawSurface *This, LPDDSCAPS caps)
{
    DDSCAPS2 c2;
    HRESULT hr = surf_GetCaps(S7(This), &c2);
    caps->dwCaps = c2.dwCaps;
    return hr;
}
V1_FWD(GetClipper, (IDirectDrawSurface *This, LPDIRECTDRAWCLIPPER *c), (S7(This), c))
V1_FWD(GetColorKey, (IDirectDrawSurface *This, DWORD f, LPDDCOLORKEY k), (S7(This), f, k))
V1_FWD(GetDC, (IDirectDrawSurface *This, HDC *dc), (S7(This), dc))
V1_FWD(GetFlipStatus, (IDirectDrawSurface *This, DWORD f), (S7(This), f))
V1_FWD(GetOverlayPosition, (IDirectDrawSurface *This, LPLONG x, LPLONG y), (S7(This), x, y))
V1_FWD(GetPalette, (IDirectDrawSurface *This, LPDIRECTDRAWPALETTE *p), (S7(This), p))
V1_FWD(GetPixelFormat, (IDirectDrawSurface *This, LPDDPIXELFORMAT pf), (S7(This), pf))
V1_FWD(GetSurfaceDesc, (IDirectDrawSurface *This, LPDDSURFACEDESC d), (S7(This), (LPDDSURFACEDESC2)d))
V1_FWD(Initialize, (IDirectDrawSurface *This, LPDIRECTDRAW dd, LPDDSURFACEDESC d), (S7(This), dd, (LPDDSURFACEDESC2)d))
V1_FWD(IsLost, (IDirectDrawSurface *This), (S7(This)))
V1_FWD(Lock, (IDirectDrawSurface *This, LPRECT r, LPDDSURFACEDESC d, DWORD f, HANDLE e), (S7(This), r, (LPDDSURFACEDESC2)d, f, e))
V1_FWD(ReleaseDC, (IDirectDrawSurface *This, HDC dc), (S7(This), dc))
V1_FWD(Restore, (IDirectDrawSurface *This), (S7(This)))
V1_FWD(SetClipper, (IDirectDrawSurface *This, LPDIRECTDRAWCLIPPER c), (S7(This), c))
V1_FWD(SetColorKey, (IDirectDrawSurface *This, DWORD f, LPDDCOLORKEY k), (S7(This), f, k))
V1_FWD(SetOverlayPosition, (IDirectDrawSurface *This, LONG x, LONG y), (S7(This), x, y))
V1_FWD(SetPalette, (IDirectDrawSurface *This, LPDIRECTDRAWPALETTE p), (S7(This), p))
static HRESULT WINAPI s1_Unlock(IDirectDrawSurface *This, LPVOID p) { return surf_Unlock(S7(This), NULL); }
V1_FWD(UpdateOverlay, (IDirectDrawSurface *This, LPRECT a, LPDIRECTDRAWSURFACE b, LPRECT c, DWORD d, LPDDOVERLAYFX e), (S7(This), a, S7(b), c, d, e))
V1_FWD(UpdateOverlayDisplay, (IDirectDrawSurface *This, DWORD f), (S7(This), f))
V1_FWD(UpdateOverlayZOrder, (IDirectDrawSurface *This, DWORD f, LPDIRECTDRAWSURFACE s), (S7(This), f, S7(s)))

static const IDirectDrawSurfaceVtbl surf1_vtbl = {
    s1_QueryInterface, s1_AddRef, s1_Release, s1_AddAttachedSurface, s1_AddOverlayDirtyRect, s1_Blt, s1_BltBatch,
    s1_BltFast, s1_DeleteAttachedSurface, s1_EnumAttachedSurfaces, s1_EnumOverlayZOrders, s1_Flip,
    s1_GetAttachedSurface, s1_GetBltStatus, s1_GetCaps, s1_GetClipper, s1_GetColorKey, s1_GetDC, s1_GetFlipStatus,
    s1_GetOverlayPosition, s1_GetPalette, s1_GetPixelFormat, s1_GetSurfaceDesc, s1_Initialize, s1_IsLost, s1_Lock,
    s1_ReleaseDC, s1_Restore, s1_SetClipper, s1_SetColorKey, s1_SetOverlayPosition, s1_SetPalette, s1_Unlock,
    s1_UpdateOverlay, s1_UpdateOverlayDisplay, s1_UpdateOverlayZOrder,
};

typedef struct { IDirectDrawClipper iface; LONG ref; HWND hwnd; } Clipper;

static HRESULT WINAPI clip_QueryInterface(IDirectDrawClipper *This, REFIID riid, LPVOID *obj)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDirectDrawClipper)) {
        *obj = This;
        IDirectDrawClipper_AddRef(This);
        return S_OK;
    }
    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI clip_AddRef(IDirectDrawClipper *This) { return InterlockedIncrement(&((Clipper *)This)->ref); }

static ULONG WINAPI clip_Release(IDirectDrawClipper *This)
{
    LONG r = InterlockedDecrement(&((Clipper *)This)->ref);
    if (!r) free(This);
    return r;
}

static HRESULT WINAPI clip_GetClipList(IDirectDrawClipper *This, LPRECT r, LPRGNDATA d, LPDWORD n) { return DDERR_NOCLIPLIST; }

static HRESULT WINAPI clip_GetHWnd(IDirectDrawClipper *This, HWND *out)
{
    *out = ((Clipper *)This)->hwnd;
    return DD_OK;
}

static HRESULT WINAPI clip_Initialize(IDirectDrawClipper *This, LPDIRECTDRAW dd, DWORD f) { return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI clip_IsClipListChanged(IDirectDrawClipper *This, BOOL *b) { *b = FALSE; return DD_OK; }
static HRESULT WINAPI clip_SetClipList(IDirectDrawClipper *This, LPRGNDATA d, DWORD f) { return DD_OK; }

static HRESULT WINAPI clip_SetHWnd(IDirectDrawClipper *This, DWORD f, HWND hwnd)
{
    ((Clipper *)This)->hwnd = hwnd;
    return DD_OK;
}

static const IDirectDrawClipperVtbl clip_vtbl = {
    clip_QueryInterface, clip_AddRef, clip_Release, clip_GetClipList, clip_GetHWnd, clip_Initialize,
    clip_IsClipListChanged, clip_SetClipList, clip_SetHWnd,
};

/* ---- IDirectDraw7 ---- */

static HRESULT WINAPI dd_QueryInterface(IDirectDraw7 *This, REFIID riid, LPVOID *obj)
{
    DDraw *dd = DDRAW(This);
    /* IDirectDraw4 has the first 28 methods of IDirectDraw7, with the same arguments; the base edition's 2D plug-in
       asks it for the display modes. */
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDirectDraw7) || IsEqualIID(riid, &IID_IDirectDraw4)) {
        *obj = &dd->iface;
    } else if (IsEqualIID(riid, &IID_IDirect3D7)) {
        *obj = &dd->d3d;
    } else if (IsEqualIID(riid, &IID_IDirect3D3)) {
        *obj = &dd->d3d3;
    } else if (IsEqualIID(riid, &IID_IDirectDraw2)) {
        *obj = &dd->dd2;
    } else {
        log_once("dd7: DirectDraw QueryInterface %s: not supported", fmt_guid(riid));
        *obj = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&dd->ref);
    return S_OK;
}

static ULONG WINAPI dd_AddRef(IDirectDraw7 *This) { return InterlockedIncrement(&DDRAW(This)->ref); }

static ULONG WINAPI dd_Release(IDirectDraw7 *This)
{
    LONG r = InterlockedDecrement(&DDRAW(This)->ref);
    if (!r) free(This);
    return r;
}

static HRESULT WINAPI dd_Compact(IDirectDraw7 *This) { return DD_OK; }

static HRESULT WINAPI dd_CreateClipper(IDirectDraw7 *This, DWORD f, LPDIRECTDRAWCLIPPER *out, IUnknown *outer)
{
    Clipper *c = calloc(1, sizeof *c);
    c->iface.lpVtbl = (IDirectDrawClipperVtbl *)&clip_vtbl;
    c->ref = 1;
    *out = &c->iface;
    return DD_OK;
}

static HRESULT WINAPI dd_CreatePalette(IDirectDraw7 *This, DWORD f, LPPALETTEENTRY e, LPDIRECTDRAWPALETTE *out, IUnknown *o)
{
    if (!(f & DDPCAPS_8BIT) || !out) {
        log_once("dd7: CreatePalette flags %lx: not supported", f);
        return DDERR_UNSUPPORTED;
    }
    Palette *p = calloc(1, sizeof *p);
    p->iface.lpVtbl = (IDirectDrawPaletteVtbl *)&pal_vtbl;
    p->ref = 1;
    if (e) memcpy(p->e, e, sizeof p->e);
    *out = &p->iface;
    return DD_OK;
}

static HRESULT WINAPI dd_CreateSurface(IDirectDraw7 *This, LPDDSURFACEDESC2 d, LPDIRECTDRAWSURFACE7 *out, IUnknown *o)
{
    if (!d || !out) return DDERR_INVALIDPARAMS;
    Surface *s;
    LOCKED_ENTER();
    HRESULT hr = create_surface(DDRAW(This), d, &s);
    LOCKED_LEAVE();
    *out = SUCCEEDED(hr) ? &s->iface : NULL;
    return hr;
}

static HRESULT WINAPI dd_DuplicateSurface(IDirectDraw7 *This, LPDIRECTDRAWSURFACE7 s, LPDIRECTDRAWSURFACE7 *out) { return DDERR_UNSUPPORTED; }

static void mode_desc(DDSURFACEDESC2 *d, DWORD w, DWORD h, DWORD bpp)
{
    ZeroMemory(d, sizeof *d);
    d->dwSize = sizeof *d;
    d->dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PITCH | DDSD_PIXELFORMAT | DDSD_REFRESHRATE;
    d->dwWidth = w;
    d->dwHeight = h;
    d->lPitch = w * bpp / 8;
    d->dwRefreshRate = 60;
    pf_of(bpp == 16 ? GPU_FMT_R5G6B5 : GPU_FMT_X8R8G8B8, &d->ddpfPixelFormat);
}

/* dcd3d.dll's callback leaves out the modes wider than 1280 pixels (cmp esi, 500h; ja): raised to 16384. It runs
   while the plug-in is being loaded, so it is patched here, before its first call. */
static void widen_mode_limit(BYTE *cb)
{
    static const BYTE limit[] = { 0x81, 0xfe, 0x00, 0x05, 0x00, 0x00 };
    static const DWORD wide = 16384;
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(cb, &mi, sizeof mi) || mi.Type != MEM_IMAGE) return;
    BYTE *end = (BYTE *)mi.BaseAddress + mi.RegionSize;
    for (BYTE *p = cb; p < cb + 0x130 && p + sizeof limit <= end; p++) {
        DWORD old;
        if (memcmp(p, limit, sizeof limit) || !VirtualProtect(p + 2, 4, PAGE_EXECUTE_READWRITE, &old)) continue;
        memcpy(p + 2, &wide, 4);
        VirtualProtect(p + 2, 4, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, sizeof limit);
        log_line("dd7: the plug-in's 1280 pixel limit removed at %p", p);
        return;
    }
}

static HRESULT WINAPI dd_EnumDisplayModes(IDirectDraw7 *This, DWORD flags, LPDDSURFACEDESC2 filter, LPVOID ctx,
                                          LPDDENUMMODESCALLBACK2 cb)
{
    widen_mode_limit((BYTE *)cb);
    DWORD sizes[64][2], n = game_modes(sizes, 64);
    for (DWORD i = 0; i < n; i++) {
        for (DWORD bpp = 16; bpp <= 32; bpp += 16) {
            if (filter && (filter->dwFlags & DDSD_WIDTH) && filter->dwWidth != sizes[i][0]) continue;
            if (filter && (filter->dwFlags & DDSD_HEIGHT) && filter->dwHeight != sizes[i][1]) continue;
            if (filter && (filter->dwFlags & DDSD_PIXELFORMAT) && filter->ddpfPixelFormat.dwRGBBitCount != bpp) continue;
            DDSURFACEDESC2 d;
            mode_desc(&d, sizes[i][0], sizes[i][1], bpp);
            if (cb(&d, ctx) == DDENUMRET_CANCEL) return DD_OK;
        }
    }
    return DD_OK;
}

static HRESULT WINAPI dd_EnumSurfaces(IDirectDraw7 *This, DWORD f, LPDDSURFACEDESC2 d, LPVOID c, LPDDENUMSURFACESCALLBACK7 cb)
{
    log_once("dd7: EnumSurfaces: not supported");
    return DDERR_UNSUPPORTED;
}

static HRESULT WINAPI dd_FlipToGDISurface(IDirectDraw7 *This) { return DD_OK; }

static void fill_caps(DDCAPS *c)
{
    DWORD size = c->dwSize ? c->dwSize : sizeof *c;
    ZeroMemory(c, size);
    c->dwSize = size;
    c->dwCaps = DDCAPS_3D | DDCAPS_BLT | DDCAPS_BLTCOLORFILL | DDCAPS_BLTDEPTHFILL | DDCAPS_BLTSTRETCH |
                DDCAPS_COLORKEY | DDCAPS_CANBLTSYSMEM | DDCAPS_CANCLIP | DDCAPS_CANCLIPSTRETCHED;
    c->dwCaps2 = DDCAPS2_CANRENDERWINDOWED | DDCAPS2_WIDESURFACES | DDCAPS2_NOPAGELOCKREQUIRED | DDCAPS2_FLIPNOVSYNC;
    c->dwCKeyCaps = DDCKEYCAPS_SRCBLT;
    c->dwFXCaps = DDFXCAPS_BLTSTRETCHX | DDFXCAPS_BLTSTRETCHY | DDFXCAPS_BLTSHRINKX | DDFXCAPS_BLTSHRINKY;
    c->dwZBufferBitDepths = DDBD_16 | DDBD_24 | DDBD_32;
    c->dwVidMemTotal = c->dwVidMemFree = 0x40000000;
    c->ddsCaps.dwCaps = DDSCAPS_3DDEVICE | DDSCAPS_TEXTURE | DDSCAPS_ZBUFFER | DDSCAPS_MIPMAP | DDSCAPS_VIDEOMEMORY |
                        DDSCAPS_LOCALVIDMEM | DDSCAPS_PRIMARYSURFACE | DDSCAPS_OFFSCREENPLAIN | DDSCAPS_FLIP |
                        DDSCAPS_BACKBUFFER | DDSCAPS_COMPLEX | DDSCAPS_SYSTEMMEMORY;
}

static HRESULT WINAPI dd_GetCaps(IDirectDraw7 *This, LPDDCAPS hw, LPDDCAPS hel)
{
    if (hw) fill_caps(hw);
    if (hel) fill_caps(hel);
    return DD_OK;
}

static HRESULT WINAPI dd_GetDisplayMode(IDirectDraw7 *This, LPDDSURFACEDESC2 d)
{
    DDraw *dd = DDRAW(This);
    DWORD w, h;
    desktop_size(&w, &h);
    mode_desc(d, dd->mode_w ? dd->mode_w : w, dd->mode_h ? dd->mode_h : h, dd->mode_bpp ? dd->mode_bpp : 32);
    return DD_OK;
}

static HRESULT WINAPI dd_GetFourCCCodes(IDirectDraw7 *This, LPDWORD n, LPDWORD codes) { *n = 0; return DD_OK; }
static HRESULT WINAPI dd_GetGDISurface(IDirectDraw7 *This, LPDIRECTDRAWSURFACE7 *s) { return DDERR_NOTFOUND; }
static HRESULT WINAPI dd_GetMonitorFrequency(IDirectDraw7 *This, LPDWORD f) { *f = 60; return DD_OK; }
static HRESULT WINAPI dd_GetScanLine(IDirectDraw7 *This, LPDWORD l) { *l = 0; return DD_OK; }
static HRESULT WINAPI dd_GetVerticalBlankStatus(IDirectDraw7 *This, LPBOOL b) { *b = TRUE; return DD_OK; }
static HRESULT WINAPI dd_Initialize(IDirectDraw7 *This, GUID *g) { return DD_OK; }
static HRESULT WINAPI dd_RestoreDisplayMode(IDirectDraw7 *This)
{
    DDraw *dd = DDRAW(This);
    dd->mode_w = dd->mode_h = dd->mode_bpp = 0;
    return DD_OK;
}

static HRESULT WINAPI dd_SetCooperativeLevel(IDirectDraw7 *This, HWND hwnd, DWORD flags)
{
    DDraw *dd = DDRAW(This);
    if (hwnd) dd->hwnd = hwnd;
    dd->fullscreen = (flags & DDSCL_FULLSCREEN) != 0;
    if (!dd->fullscreen) dd->mode_w = dd->mode_h = dd->mode_bpp = 0;
    log_debug("dd7: SetCooperativeLevel %p %lx", hwnd, flags);
    return DD_OK;
}

/* Full screen keeps the desktop's mode: the window covers the monitor and the picture is scaled to it. */
static HRESULT WINAPI dd_SetDisplayMode(IDirectDraw7 *This, DWORD w, DWORD h, DWORD bpp, DWORD rate, DWORD flags)
{
    DDraw *dd = DDRAW(This);
    dd->mode_w = w;
    dd->mode_h = h;
    dd->mode_bpp = bpp;
    log_line("dd7: SetDisplayMode %lux%lux%lu (the desktop mode is kept)", w, h, bpp);
    if (dd->hwnd) game_place_window(dd->hwnd, w, h);
    return DD_OK;
}

static HRESULT WINAPI dd_WaitForVerticalBlank(IDirectDraw7 *This, DWORD f, HANDLE e) { return DD_OK; }

static HRESULT WINAPI dd_GetAvailableVidMem(IDirectDraw7 *This, LPDDSCAPS2 caps, LPDWORD total, LPDWORD free)
{
    if (total) *total = 0x40000000;
    if (free) *free = 0x40000000;
    return DD_OK;
}

static HRESULT WINAPI dd_GetSurfaceFromDC(IDirectDraw7 *This, HDC dc, LPDIRECTDRAWSURFACE7 *s) { return DDERR_NOTFOUND; }
static HRESULT WINAPI dd_RestoreAllSurfaces(IDirectDraw7 *This) { return DD_OK; }
static HRESULT WINAPI dd_TestCooperativeLevel(IDirectDraw7 *This) { return DD_OK; }

static HRESULT WINAPI dd_GetDeviceIdentifier(IDirectDraw7 *This, LPDDDEVICEIDENTIFIER2 id, DWORD flags)
{
    /* The same card on every call, also before Direct3D 9 is made: a well supported one of the time, an NVIDIA
       GeForce2 GTS. */
    ZeroMemory(id, sizeof *id);
    DWORD vendor, device;
    gpu_adapter_name(id->szDescription, sizeof id->szDescription, id->szDriver, sizeof id->szDriver, &vendor, &device);
    id->dwVendorId = 0x10de;
    id->dwDeviceId = 0x0150;
    id->dwWHQLLevel = 1;
    return DD_OK;
}

static HRESULT WINAPI dd_StartModeTest(IDirectDraw7 *This, LPSIZE s, DWORD n, DWORD f) { return DDERR_UNSUPPORTED; }
static HRESULT WINAPI dd_EvaluateMode(IDirectDraw7 *This, DWORD f, DWORD *t) { return DDERR_UNSUPPORTED; }

static const IDirectDraw7Vtbl dd_vtbl = {
    dd_QueryInterface, dd_AddRef, dd_Release, dd_Compact, dd_CreateClipper, dd_CreatePalette, dd_CreateSurface,
    dd_DuplicateSurface, dd_EnumDisplayModes, dd_EnumSurfaces, dd_FlipToGDISurface, dd_GetCaps, dd_GetDisplayMode,
    dd_GetFourCCCodes, dd_GetGDISurface, dd_GetMonitorFrequency, dd_GetScanLine, dd_GetVerticalBlankStatus,
    dd_Initialize, dd_RestoreDisplayMode, dd_SetCooperativeLevel, dd_SetDisplayMode, dd_WaitForVerticalBlank,
    dd_GetAvailableVidMem, dd_GetSurfaceFromDC, dd_RestoreAllSurfaces, dd_TestCooperativeLevel,
    dd_GetDeviceIdentifier, dd_StartModeTest, dd_EvaluateMode,
};

/* ---- IDirectDraw2: the same object; the calls with the same arguments as IDirectDraw7 go to its methods ---- */

#define DD2(p) DD7_CONTAINER(p, DDraw, dd2)
#define DD2_FWD(name, params, args)     static HRESULT WINAPI dd2_##name params { return dd_##name args; }

static HRESULT WINAPI dd2_QueryInterface(IDirectDraw2 *This, REFIID riid, LPVOID *obj) { return dd_QueryInterface(&DD2(This)->iface, riid, obj); }
static ULONG WINAPI dd2_AddRef(IDirectDraw2 *This) { return dd_AddRef(&DD2(This)->iface); }
static ULONG WINAPI dd2_Release(IDirectDraw2 *This) { return dd_Release(&DD2(This)->iface); }
DD2_FWD(Compact, (IDirectDraw2 *This), (&DD2(This)->iface))
DD2_FWD(CreateClipper, (IDirectDraw2 *This, DWORD f, LPDIRECTDRAWCLIPPER *out, IUnknown *o), (&DD2(This)->iface, f, out, o))
DD2_FWD(CreatePalette, (IDirectDraw2 *This, DWORD f, LPPALETTEENTRY e, LPDIRECTDRAWPALETTE *out, IUnknown *o), (&DD2(This)->iface, f, e, out, o))
DD2_FWD(FlipToGDISurface, (IDirectDraw2 *This), (&DD2(This)->iface))
DD2_FWD(GetCaps, (IDirectDraw2 *This, LPDDCAPS hw, LPDDCAPS hel), (&DD2(This)->iface, hw, hel))
DD2_FWD(GetFourCCCodes, (IDirectDraw2 *This, LPDWORD n, LPDWORD codes), (&DD2(This)->iface, n, codes))
DD2_FWD(GetMonitorFrequency, (IDirectDraw2 *This, LPDWORD f), (&DD2(This)->iface, f))
DD2_FWD(GetScanLine, (IDirectDraw2 *This, LPDWORD l), (&DD2(This)->iface, l))
DD2_FWD(GetVerticalBlankStatus, (IDirectDraw2 *This, LPBOOL b), (&DD2(This)->iface, b))
DD2_FWD(Initialize, (IDirectDraw2 *This, GUID *g), (&DD2(This)->iface, g))
DD2_FWD(RestoreDisplayMode, (IDirectDraw2 *This), (&DD2(This)->iface))
DD2_FWD(SetCooperativeLevel, (IDirectDraw2 *This, HWND h, DWORD f), (&DD2(This)->iface, h, f))
DD2_FWD(SetDisplayMode, (IDirectDraw2 *This, DWORD w, DWORD h, DWORD bpp, DWORD rate, DWORD f), (&DD2(This)->iface, w, h, bpp, rate, f))
DD2_FWD(WaitForVerticalBlank, (IDirectDraw2 *This, DWORD f, HANDLE e), (&DD2(This)->iface, f, e))

static HRESULT WINAPI dd2_unsupported(const char *what)
{
    log_once("dd7: IDirectDraw2::%s: not supported", what);
    return DDERR_UNSUPPORTED;
}

static HRESULT WINAPI dd2_CreateSurface(IDirectDraw2 *This, LPDDSURFACEDESC d, LPDIRECTDRAWSURFACE *out, IUnknown *o) { return dd2_unsupported("CreateSurface"); }
static HRESULT WINAPI dd2_DuplicateSurface(IDirectDraw2 *This, LPDIRECTDRAWSURFACE s, LPDIRECTDRAWSURFACE *out) { return dd2_unsupported("DuplicateSurface"); }
static HRESULT WINAPI dd2_EnumDisplayModes(IDirectDraw2 *This, DWORD f, LPDDSURFACEDESC d, LPVOID c, LPDDENUMMODESCALLBACK cb) { return dd2_unsupported("EnumDisplayModes"); }
static HRESULT WINAPI dd2_EnumSurfaces(IDirectDraw2 *This, DWORD f, LPDDSURFACEDESC d, LPVOID c, LPDDENUMSURFACESCALLBACK cb) { return dd2_unsupported("EnumSurfaces"); }
static HRESULT WINAPI dd2_GetGDISurface(IDirectDraw2 *This, LPDIRECTDRAWSURFACE *s) { return DDERR_NOTFOUND; }

static HRESULT WINAPI dd2_GetDisplayMode(IDirectDraw2 *This, LPDDSURFACEDESC d)
{
    DDSURFACEDESC2 d2 = { sizeof d2 };
    dd_GetDisplayMode(&DD2(This)->iface, &d2);
    memcpy(d, &d2, sizeof *d);
    d->dwSize = sizeof *d;
    return DD_OK;
}

static HRESULT WINAPI dd2_GetAvailableVidMem(IDirectDraw2 *This, LPDDSCAPS caps, LPDWORD total, LPDWORD free)
{
    return dd_GetAvailableVidMem(&DD2(This)->iface, NULL, total, free);
}

static const IDirectDraw2Vtbl dd2_vtbl = {
    dd2_QueryInterface, dd2_AddRef, dd2_Release, dd2_Compact, dd2_CreateClipper, dd2_CreatePalette,
    dd2_CreateSurface, dd2_DuplicateSurface, dd2_EnumDisplayModes, dd2_EnumSurfaces, dd2_FlipToGDISurface,
    dd2_GetCaps, dd2_GetDisplayMode, dd2_GetFourCCCodes, dd2_GetGDISurface, dd2_GetMonitorFrequency, dd2_GetScanLine,
    dd2_GetVerticalBlankStatus, dd2_Initialize, dd2_RestoreDisplayMode, dd2_SetCooperativeLevel, dd2_SetDisplayMode,
    dd2_WaitForVerticalBlank, dd2_GetAvailableVidMem,
};

HRESULT WINAPI dd7_DirectDrawCreateEx(GUID *guid, void **out, const GUID *iid, void *outer)
{
    if (!IsEqualIID(iid, &IID_IDirectDraw7)) return DDERR_INVALIDPARAMS;
    DDraw *dd = calloc(1, sizeof *dd);
    dd->iface.lpVtbl = (IDirectDraw7Vtbl *)&dd_vtbl;
    dd->d3d.lpVtbl = (IDirect3D7Vtbl *)&d3d7_vtbl;
    dd->d3d3.lpVtbl = (IDirect3D3Vtbl *)&d3d3_vtbl;
    dd->dd2.lpVtbl = (IDirectDraw2Vtbl *)&dd2_vtbl;
    dd->ref = 1;
    *out = &dd->iface;
    log_line("dd7: DirectDrawCreateEx: the port's renderer (Direct3D 9)");
    return DD_OK;
}

/* The first interface: the engine's plug-ins only ask it for IDirectDraw7 (or 4, or 2), whose methods up to
   there take the same arguments. */
HRESULT WINAPI dd7_DirectDrawCreate(GUID *guid, void **out, void *outer)
{
    IDirectDraw7 *dd;
    HRESULT hr = dd7_DirectDrawCreateEx(guid, (void **)&dd, &IID_IDirectDraw7, outer);
    *out = SUCCEEDED(hr) ? &DDRAW(dd)->dd2 : NULL;
    return hr;
}
