/* src_image.c - still images and animated GIFs, decoded in the sandboxed
 * picture helper (picdec.h).
 *
 * Still images arrive once (scaled down to what the screen can show), are
 * uploaded to the GPU, and the helper and the pixel block are gone again:
 * zero cost afterwards. A GIF's helper stays and hands over one frame at a
 * time, the next one prepared while the current one shows. */
#include "common.h"
#include "config.h"
#include "source.h"
#include "sandbox.h"
#include "picdec.h"
#include "ps_blit.h"

#define OPEN_WAIT_MS 15000 /* a huge picture can take a few seconds */

static struct {
    Sandboxed helper;
    HANDLE kick, done, map;
    PicShare *sh;
    BYTE *pix; /* the shared pixel block (read only here) */
    ID3D11Texture2D *tex;
    ID3D11ShaderResourceView *srv;
    ID3D11PixelShader *ps;
    UINT w, h;
    BOOL gif, broken;
    double due; /* animation time the next GIF frame is due, <0 = not started */
    UINT delay_cs; /* the shown frame's delay */
} im;

ID3D11PixelShader *picture_shader(void)
{
    ID3D11PixelShader *ps = NULL;
    ID3D11Device_CreatePixelShader(gfx.dev, g_ps_blit, sizeof g_ps_blit, NULL, &ps);
    return ps;
}

static BOOL make_texture(const BYTE *init)
{
    D3D11_TEXTURE2D_DESC d;
    D3D11_SUBRESOURCE_DATA sd;
    memset(&d, 0, sizeof d);
    d.Width = im.w;
    d.Height = im.h;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.Usage = init ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DYNAMIC;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    d.CPUAccessFlags = init ? 0 : D3D11_CPU_ACCESS_WRITE;
    sd.pSysMem = init;
    sd.SysMemPitch = im.w * 4;
    sd.SysMemSlicePitch = 0;
    return SUCCEEDED(ID3D11Device_CreateTexture2D(gfx.dev, &d, init ? &sd : NULL, &im.tex)) &&
           SUCCEEDED(ID3D11Device_CreateShaderResourceView(gfx.dev, (ID3D11Resource *)im.tex, NULL, &im.srv));
}

/* Ends the helper and lets go of everything shared with it. */
static void helper_end(void)
{
    if (im.sh) {
        im.sh->quit = 1;
        if (im.kick)
            SetEvent(im.kick);
        if (im.helper.process)
            WaitForSingleObject(im.helper.process, 500);
    }
    sandbox_end(&im.helper);
    if (im.pix)
        UnmapViewOfFile(im.pix);
    if (im.map)
        CloseHandle(im.map);
    if (im.sh)
        UnmapViewOfFile(im.sh);
    if (im.kick)
        CloseHandle(im.kick);
    if (im.done)
        CloseHandle(im.done);
    im.pix = NULL;
    im.map = im.kick = im.done = NULL;
    im.sh = NULL;
}

static void im_close(void)
{
    helper_end();
    RELEASE(im.srv);
    RELEASE(im.tex);
    RELEASE(im.ps);
    memset(&im, 0, sizeof im);
}

/* Waits for the helper's next answer; FALSE if it failed or stopped. */
static BOOL wait_done(DWORD ms)
{
    HANDLE w[2] = {im.done, im.helper.process};
    DWORD r = WaitForMultipleObjects(2, w, FALSE, ms);
    return r == WAIT_OBJECT_0 && im.sh->state != PIC_FAILED;
}

static void upload(void)
{
    D3D11_MAPPED_SUBRESOURCE m;
    UINT y;
    if (FAILED(ID3D11DeviceContext_Map(gfx.ctx, (ID3D11Resource *)im.tex, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)))
        return;
    for (y = 0; y < im.h; y++)
        memcpy((BYTE *)m.pData + (SIZE_T)y * m.RowPitch, im.pix + (SIZE_T)y * im.w * 4, (SIZE_T)im.w * 4);
    ID3D11DeviceContext_Unmap(gfx.ctx, (ID3D11Resource *)im.tex, 0);
}

/* Asks the helper for the next GIF frame, to have it ready when it is due. */
static void ask_next(void)
{
    InterlockedIncrement(&im.sh->want);
    SetEvent(im.kick);
}

static BOOL im_open(const WCHAR *path, SourceInfo *info)
{
    SECURITY_ATTRIBUTES inh = {sizeof inh, NULL, TRUE};
    HANDLE file, share, self = NULL, pass[5], theirs = NULL;
    WCHAR args[96];
    SIZE_T size;
    BOOL ok;

    memset(&im, 0, sizeof im);
    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, &inh, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        log_line(L"image: cannot open %s (%u)", path, GetLastError());
        return FALSE;
    }
    share = CreateFileMappingW(INVALID_HANDLE_VALUE, &inh, PAGE_READWRITE, 0, sizeof(PicShare), NULL);
    im.kick = CreateEventW(&inh, FALSE, FALSE, NULL);
    im.done = CreateEventW(&inh, FALSE, FALSE, NULL);
    DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &self, SYNCHRONIZE, TRUE, 0);
    im.sh = share ? (PicShare *)MapViewOfFile(share, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(PicShare)) : NULL;
    ok = im.sh && im.kick && im.done && self;
    if (ok) {
        im.sh->file = (UINT64)(ULONG_PTR)file;
        im.sh->screen_w = (UINT)GetSystemMetrics(SM_CXVIRTUALSCREEN);
        im.sh->screen_h = (UINT)GetSystemMetrics(SM_CYVIRTUALSCREEN);
        wsprintfW(args, L"%s %u %u %u %u", PICTURE_FLAG, (UINT)(ULONG_PTR)share, (UINT)(ULONG_PTR)im.kick,
                  (UINT)(ULONG_PTR)im.done, (UINT)(ULONG_PTR)self);
        pass[0] = share;
        pass[1] = im.kick;
        pass[2] = im.done;
        pass[3] = self;
        pass[4] = file;
        ok = sandbox_start(args, pass, 5, SANDBOX_MB, &im.helper);
    }
    /* The helper has its own copies now. */
    CloseHandle(file);
    if (share)
        CloseHandle(share);
    if (self)
        CloseHandle(self);

    /* 1. Its size, checked here too: the helper is not trusted. */
    ok = ok && wait_done(OPEN_WAIT_MS) && im.sh->state == PIC_SIZED;
    if (ok) {
        im.gif = im.sh->gif != 0;
        im.w = im.sh->out_w;
        im.h = im.sh->out_h;
        ok = im.w && im.h && im.w <= (im.gif ? PIC_MAX_GIF : PIC_MAX_STILL) &&
             im.h <= (im.gif ? PIC_MAX_GIF : PIC_MAX_STILL);
    }
    /* 2. The pixel block, and the first picture. */
    if (ok) {
        size = (SIZE_T)im.w * im.h * 4;
        im.map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, (DWORD)((UINT64)size >> 32),
                                    (DWORD)size, NULL);
        im.pix = im.map ? (BYTE *)MapViewOfFile(im.map, FILE_MAP_READ, 0, 0, size) : NULL;
        ok = im.pix && DuplicateHandle(GetCurrentProcess(), im.map, im.helper.process, &theirs, FILE_MAP_WRITE,
                                       FALSE, 0);
    }
    if (ok) {
        im.sh->pixels = (UINT64)(ULONG_PTR)theirs;
        ask_next();
        ok = wait_done(OPEN_WAIT_MS) && im.sh->ready >= 1;
    }
    if (ok)
        ok = (im.ps = picture_shader()) != NULL && make_texture(im.gif ? NULL : im.pix);
    if (!ok) {
        log_line(L"image: cannot show %s (0x%08X)", path, im.sh ? (UINT)im.sh->error : 0u);
        im_close();
        return FALSE;
    }
    if (im.gif) {
        upload();
        im.delay_cs = im.sh->delay_cs;
        im.due = -1;
        ask_next();
    } else {
        helper_end(); /* the picture is on the GPU now */
    }
    info->animated = im.gif;
    info->full_res = TRUE;
    return TRUE;
}

static BOOL im_draw(const FrameInfo *f, BOOL force)
{
    FrameConsts c;
    BOOL changed = force;
    if (!im.srv || !gfx.rtv)
        return FALSE;
    if (im.gif) {
        if (im.due < 0)
            im.due = f->time + im.delay_cs / 100.0; /* the first frame shows from now */
        if (f->time >= im.due && im.sh && im.sh->ready == im.sh->want) {
            double d;
            upload();
            im.delay_cs = im.sh->delay_cs;
            d = im.delay_cs / 100.0;
            im.due += d;
            if (im.due < f->time)
                im.due = f->time + d; /* fell behind: don't race to catch up */
            ask_next();
            changed = TRUE;
        }
    }
    if (!changed)
        return FALSE;
    gfx_consts(&c, f);
    gfx_fit(im.w, im.h, source_fit, c.fit);
    gfx_draw(im.ps, im.srv, &c);
    return TRUE;
}

/* A GIF's helper that stopped: the engine shows a built-in instead. */
static BOOL im_failed(void)
{
    if (!im.gif || im.broken || !im.helper.process)
        return FALSE;
    if (WaitForSingleObject(im.helper.process, 0) == WAIT_OBJECT_0 || im.sh->state == PIC_FAILED) {
        log_line(L"image: the picture helper stopped");
        im.broken = TRUE;
        return TRUE;
    }
    return FALSE;
}

const Source src_image = {im_open, im_close, im_draw, NULL, im_failed};
