/* tjedit - small windows: a new room, and the page of the game's level book
 * (its picture and name: LEVELS/NAME/PREVIEW.* and PAGE.txt) */
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../psxrecomp/runtime/third_party/stb_image.h"
#pragma GCC diagnostic pop
#include <commdlg.h>

/* ---- a window that waits for its answer ---------------------------------------- */
static HWND g_dlg, g_dc_[16];
static int g_dlg_done;                  /* 1 OK, 2 cancelled */
static void (*g_dlg_cmd)(int id, int code);
static void (*g_dlg_paint)(HDC dc);

static LRESULT CALLBACK dlg_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CLOSE: g_dlg_done = 2; return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) g_dlg_done = 1;
        else if (LOWORD(wp) == IDCANCEL) g_dlg_done = 2;
        else if (g_dlg_cmd) g_dlg_cmd(LOWORD(wp), HIWORD(wp));
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        if (g_dlg_paint) g_dlg_paint(dc);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcA(h, msg, wp, lp);
}
static HWND dlg_item(const char* cls, const char* text, DWORD style, int x, int y, int w, int h, int id) {
    HWND c = CreateWindowExA(!strcmp(cls, "EDIT") ? WS_EX_CLIENTEDGE : 0, cls, T(text), WS_CHILD | WS_VISIBLE | style, x, y, w, h,
                             g_dlg, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessageA(c, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    if (id >= 10 && id < 26) g_dc_[id - 10] = c;
    return c;
}
#define DI(id) (g_dc_[(id) - 10])
static void dlg_open(const char* title, int w, int h) {
    static int made;
    if (!made) {
        WNDCLASSA wc = {0};
        wc.lpfnWndProc = dlg_proc;
        wc.hInstance = GetModuleHandleA(NULL);
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = "tjedit_dlg";
        RegisterClassA(&wc);
        made = 1;
    }
    RECT m, r = {0, 0, w, h};
    AdjustWindowRect(&r, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE);
    GetWindowRect(g_main, &m);
    w = r.right - r.left;
    h = r.bottom - r.top;
    g_dlg_cmd = NULL;
    g_dlg_paint = NULL;
    g_dlg_done = 0;
    g_dlg = CreateWindowA("tjedit_dlg", T(title), WS_POPUP | WS_CAPTION | WS_SYSMENU, (m.left + m.right - w) / 2,
                          (m.top + m.bottom - h) / 2, w, h, g_main, NULL, GetModuleHandleA(NULL), NULL);
}
static int dlg_run(HWND focus) {
    ShowWindow(g_dlg, SW_SHOW);
    SetFocus(focus);
    EnableWindow(g_main, FALSE);
    MSG m;
    while (!g_dlg_done && GetMessageA(&m, NULL, 0, 0) > 0)
        if (!IsDialogMessageA(g_dlg, &m)) { TranslateMessage(&m); DispatchMessageA(&m); }
    return g_dlg_done == 1;
}
static void dlg_close(void) {
    EnableWindow(g_main, TRUE);
    DestroyWindow(g_dlg);
    g_dlg = NULL;
    SetFocus(g_gl);
}
static int dlg_int(int id) {
    char b[16];
    GetWindowTextA(DI(id), b, sizeof b);
    return atoi(b);
}

/* ---- a new room ------------------------------------------------------------------ */
static int s_rd_kind[15];
static void room_dlg_cmd(int id, int code) {
    if (code != CBN_SELCHANGE || (id != 10 && id != 13)) return;
    const int t = (int)SendMessageA(DI(13), CB_GETCURSEL, 0, 0) - 1;
    EnableWindow(DI(11), t < 0);
    EnableWindow(DI(12), t < 0);
    if (t >= 0) {
        char s[16];
        snprintf(s, sizeof s, "%d", g_tiny[t].w);
        SetWindowTextA(DI(11), s);
        snprintf(s, sizeof s, "%d", g_tiny[t].d);
        SetWindowTextA(DI(12), s);
        return;
    }
    char b[16];
    snprintf(b, sizeof b, "%d", kLook[s_rd_kind[SendMessageA(DI(10), CB_GETCURSEL, 0, 0)]].d);
    SetWindowTextA(DI(12), b);
}
/* asks which room and how large; 0 if nothing was chosen */
static int room_dialog(int* kind, int* w, int* d, int* tiny) {
    int n = 0;
    for (int k = 0; k < 15; ++k) if (!kind_used(L, k)) s_rd_kind[n++] = k;
    if (!n) { status("The level already has a room of every kind"); return 0; }
    dlg_open("New room", 330, 180);
    dlg_item("STATIC", "Room", 0, 12, 15, 90, 18, -1);
    dlg_item("COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 110, 12, 205, 300, 10);
    dlg_item("STATIC", "Width (tiles)", 0, 12, 45, 95, 18, -1);
    dlg_item("EDIT", "24", ES_NUMBER | WS_TABSTOP, 110, 42, 50, 22, 11);
    dlg_item("STATIC", "Depth (tiles)", 0, 170, 45, 90, 18, -1);
    dlg_item("EDIT", "", ES_NUMBER | WS_TABSTOP, 265, 42, 50, 22, 12);
    dlg_item("STATIC", "Depths of 6 to 12 look like the game's own rooms.", 0, 12, 74, 310, 18, -1);
    dlg_item("STATIC", "Inside", 0, 12, 105, 90, 18, -1);
    dlg_item("COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 110, 102, 205, 400, 13);
    SendMessageA(DI(13), CB_ADDSTRING, 0, (LPARAM)T("Empty"));
    for (int i = 0; i < tiny_scan(); ++i) {
        char s[64];
        snprintf(s, sizeof s, "Tiny Toon: %s", T(g_tiny[i].name));
        SendMessageA(DI(13), CB_ADDSTRING, 0, (LPARAM)s);
    }
    SendMessageA(DI(13), CB_SETCURSEL, 0, 0);
    dlg_item("BUTTON", "OK", BS_DEFPUSHBUTTON | WS_TABSTOP, 130, 140, 90, 26, IDOK);
    dlg_item("BUTTON", "Cancel", WS_TABSTOP, 226, 140, 90, 26, IDCANCEL);
    for (int i = 0; i < n; ++i) SendMessageA(DI(10), CB_ADDSTRING, 0, (LPARAM)T(kRoomNames[s_rd_kind[i]]));
    SendMessageA(DI(10), CB_SETCURSEL, 0, 0);
    g_dlg_cmd = room_dlg_cmd;
    room_dlg_cmd(10, CBN_SELCHANGE);
    int ok = 0;
    while (!ok && dlg_run(DI(10))) {
        *kind = s_rd_kind[SendMessageA(DI(10), CB_GETCURSEL, 0, 0)];
        *w = dlg_int(11);
        *d = dlg_int(12);
        *tiny = (int)SendMessageA(DI(13), CB_GETCURSEL, 0, 0) - 1;
        ok = *tiny >= 0 || (*w >= 8 && *d >= 5 && *d <= 40 && *w * *d <= 4000);
        if (!ok) {
            MessageBoxA(g_dlg, T("Width at least 8, depth 5 to 40, 4000 tiles in all at most."), "tjedit", MB_ICONINFORMATION);
            g_dlg_done = 0;
        }
    }
    dlg_close();
    return ok;
}

/* ---- pictures ---------------------------------------------------------------------- */
typedef struct { int w, h; uint8_t* rgb; } Pic;     /* rows from the top */
#define COVER_W 224     /* the picture's place on the page: 223 x 168 */
#define COVER_H 168

static void paint(void);
static int g_shot;      /* paint() only draws the room, into g_shot_pic */
static Pic g_shot_pic;
static void shot_read(int vw, int vh) {
    int w = vw, h = vh;
    if (w * COVER_H > h * COVER_W) w = h * COVER_W / COVER_H;
    else h = w * COVER_H / COVER_W;
    uint8_t* b = (uint8_t*)malloc((size_t)w * (size_t)h * 3 + 1);
    uint8_t* t = (uint8_t*)malloc((size_t)w * (size_t)h * 3 + 1);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels((vw - w) / 2, (vh - h) / 2, w, h, GL_RGB, GL_UNSIGNED_BYTE, b);
    for (int y = 0; y < h; ++y) memcpy(t + 3 * w * y, b + 3 * w * (h - 1 - y), (size_t)(3 * w));
    free(b);
    free(g_shot_pic.rgb);
    g_shot_pic = (Pic){w, h, t};
}
/* only what the room fills, in the shape of the page's picture: no empty
 * bands round it */
static void shot_trim(Pic* p) {
    int y0 = 0, y1 = p->h, x0 = 0, x1 = p->w;
    for (int pass = 0; pass < 4; ++pass) {      /* top, bottom, left, right */
        const int rows = pass < 2;
        while (y1 - y0 > 80 && x1 - x0 > 80) {
            const int at = pass == 0 ? y0 : pass == 1 ? y1 - 1 : pass == 2 ? x0 : x1 - 1;
            const int a = rows ? x0 : y0, b = rows ? x1 : y1;
            int empty = 0;
            for (int k = a; k < b; ++k) {
                const uint8_t* c = p->rgb + 3 * (rows ? at * p->w + k : k * p->w + at);
                empty += abs(c[0] - 168) < 3 && abs(c[1] - 176) < 3 && abs(c[2] - 240) < 3;
            }
            if (empty * 4 < b - a) break;
            *(pass == 0 ? &y0 : pass == 1 ? &y1 : pass == 2 ? &x0 : &x1) += pass & 1 ? -1 : 1;
        }
    }
    int w = x1 - x0, h = y1 - y0;
    if (w * 168 > h * 223) { const int n = h * 223 / 168; x0 += (w - n) / 2; w = n; }
    else { const int n = w * 168 / 223; y0 += (h - n) / 2; h = n; }
    if (w < 1 || h < 1) return;
    for (int y = 0; y < h; ++y) memmove(p->rgb + 3 * y * w, p->rgb + 3 * ((y0 + y) * p->w + x0), 3u * (size_t)w);
    p->w = w;
    p->h = h;
}
static Pic view_shot(void) {            /* the room as it is seen now; the caller frees it */
    const int psel = g_psel, sel = g_sel;
    g_psel = g_sel = -1;
    g_shot = 1;
    paint();
    g_shot = 0;
    g_psel = psel;
    g_sel = sel;
    Pic p = g_shot_pic;
    if (p.rgb) shot_trim(&p);
    g_shot_pic.rgb = NULL;
    return p;
}

static void level_path(char* p, size_t cap, const char* name, const char* file) {
    snprintf(p, cap, "%s/RESOURCE/LEVELS/%s/%s", g_data, name, file);
}
static const char* const kCoverExt[3] = {"PREVIEW.png", "PREVIEW.jpg", "PREVIEW.bmp"};
static void cover_clear(const char* name) {
    char p[MAX_PATH + 64];
    for (int i = 0; i < 3; ++i) { level_path(p, sizeof p, name, kCoverExt[i]); DeleteFileA(p); }
}
static int cover_write(const char* name, const Pic* s) {
    char p[MAX_PATH + 64];
    level_path(p, sizeof p, name, "PREVIEW.bmp");
    cover_clear(name);
    FILE* f = fopen(p, "wb");
    if (!f) return 0;
    const int row = (3 * s->w + 3) & ~3;
    uint8_t h[54] = {'B', 'M'};
    const uint32_t size = 54 + (uint32_t)(row * s->h), at = 54, inf = 40, img = (uint32_t)(row * s->h);
    const uint16_t one = 1, bits = 24;
    memcpy(h + 2, &size, 4); memcpy(h + 10, &at, 4); memcpy(h + 14, &inf, 4); memcpy(h + 18, &s->w, 4);
    memcpy(h + 22, &s->h, 4); memcpy(h + 26, &one, 2); memcpy(h + 28, &bits, 2); memcpy(h + 34, &img, 4);
    fwrite(h, 1, 54, f);
    uint8_t* b = (uint8_t*)calloc(1, (size_t)row);
    for (int y = s->h - 1; y >= 0; --y) {
        for (int x = 0; x < s->w; ++x)
            for (int c = 0; c < 3; ++c) b[3 * x + c] = s->rgb[3 * (y * s->w + x) + 2 - c];
        fwrite(b, 1, (size_t)row, f);
    }
    free(b);
    fclose(f);
    return 1;
}
static Pic pic_load(const char* path) {
    Pic p = {0};
    long n;
    uint8_t* d = read_all(path, &n);
    int c;
    if (d) p.rgb = stbi_load_from_memory(d, (int)n, &p.w, &p.h, &c, 3);
    free(d);
    return p;
}

/* ---- PAGE.txt ------------------------------------------------------------------------ */
typedef struct { char line[2][64]; int like; } Page;
static void page_read(const char* name, Page* pg) {
    char p[MAX_PATH + 64], ln[300];
    memset(pg, 0, sizeof *pg);
    pg->like = 1;
    snprintf(pg->line[0], sizeof pg->line[0], "%.16s", name);
    level_path(p, sizeof p, name, "PAGE.txt");
    FILE* f = fopen(p, "r");
    while (f && fgets(ln, sizeof ln, f)) {
        int k;
        ln[strcspn(ln, "\r\n")] = 0;
        if (sscanf(ln, " like %d", &k) == 1 && k >= 1 && k <= 15) pg->like = k;
        if (!strncmp(ln, "title ", 6)) {
            WCHAR w[300];
            char a[300];
            MultiByteToWideChar(CP_UTF8, 0, ln + 6, -1, w, 300);
            WideCharToMultiByte(1252, 0, w, -1, a, sizeof a, "?", NULL);
            char* bar = strchr(a, '|');
            if (bar) *bar++ = 0;
            snprintf(pg->line[0], sizeof pg->line[0], "%.63s", a);
            snprintf(pg->line[1], sizeof pg->line[1], "%.63s", bar ? bar : "");
        }
    }
    if (f) fclose(f);
}
static void page_write(const char* name, const Page* pg) {
    char p[MAX_PATH + 64], a[140], u[500];
    WCHAR w[300];
    level_path(p, sizeof p, name, "PAGE.txt");
    snprintf(a, sizeof a, "%s%s%s", pg->line[0], pg->line[1][0] ? "|" : "", pg->line[1]);
    MultiByteToWideChar(1252, 0, a, -1, w, 300);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof u, NULL, NULL);
    FILE* f = fopen(p, "w");
    if (!f) return;
    fprintf(f,
            "# the page of %s in the game's level book (saved by tjedit)\n"
            "# title ONE LINE|THE OTHER    its name\n"
            "# like N                      opponent and music of original level N (1-15)\n"
            "# PREVIEW.png, .jpg or .bmp in this folder is its picture\n"
            "title %s\nlike %d\n", name, u, pg->like);
    fclose(f);
}

/* ---- the page's window ------------------------------------------------------------------ */
static Pic s_cover;             /* what is shown */
static char s_cover_from[MAX_PATH];
static int s_cover_new;         /* 1 a picture from a file, 2 from the view */
static Pic s_cover_view;

static void cover_paint(HDC dc) {
    static uint32_t px[COVER_W * COVER_H];
    for (int i = 0; i < COVER_W * COVER_H; ++i) px[i] = 0x5070B0;
    if (s_cover.rgb) {          /* filled, the longer side cut: as the game does */
        const double kx = (double)s_cover.w / COVER_W, ky = (double)s_cover.h / COVER_H, k = kx < ky ? kx : ky;
        const double ox = (s_cover.w - COVER_W * k) / 2, oy = (s_cover.h - COVER_H * k) / 2;
        for (int y = 0; y < COVER_H; ++y)
            for (int x = 0; x < COVER_W; ++x) {
                int sx = (int)(ox + (x + .5) * k), sy = (int)(oy + (y + .5) * k);
                if (sx >= s_cover.w) sx = s_cover.w - 1;
                if (sy >= s_cover.h) sy = s_cover.h - 1;
                const uint8_t* q = s_cover.rgb + 3 * (sy * s_cover.w + sx);
                px[y * COVER_W + x] = (uint32_t)q[0] << 16 | (uint32_t)q[1] << 8 | q[2];
            }
    }
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = COVER_W;
    bi.bmiHeader.biHeight = -COVER_H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    StretchDIBits(dc, 12, 12, COVER_W, COVER_H, 0, 0, COVER_W, COVER_H, px, &bi, DIB_RGB_COLORS, SRCCOPY);
}
static void cover_show(Pic p, int kind) {
    stbi_image_free(s_cover.rgb);
    s_cover = p;
    s_cover_new = kind;
    const RECT r = {12, 12, 12 + COVER_W, 12 + COVER_H};
    InvalidateRect(g_dlg, &r, FALSE);
}
static void cover_cmd(int id, int code) {
    (void)code;
    if (id == 14) {
        char file[MAX_PATH] = "";
        OPENFILENAMEA of;
        memset(&of, 0, sizeof of);
        of.lStructSize = sizeof of;
        of.hwndOwner = g_dlg;
        of.lpstrFilter = "PNG, JPG, BMP\0*.png;*.jpg;*.jpeg;*.bmp\0";
        of.lpstrFile = file;
        of.nMaxFile = sizeof file;
        of.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
        if (!GetOpenFileNameA(&of)) return;
        const Pic p = pic_load(file);
        if (!p.rgb) { MessageBoxA(g_dlg, T("This picture cannot be read: use a PNG, JPG or BMP."), "tjedit", MB_ICONWARNING); return; }
        snprintf(s_cover_from, sizeof s_cover_from, "%s", file);
        cover_show(p, 1);
    } else if (id == 15 && s_cover_view.rgb) {
        Pic p = s_cover_view;
        const size_t n = (size_t)p.w * (size_t)p.h * 3;
        p.rgb = (uint8_t*)memcpy(malloc(n), s_cover_view.rgb, n);
        cover_show(p, 2);
    }
}
static void cover_dialog(const char* name) {
    Page pg;
    char p[MAX_PATH + 64], b[16];
    page_read(name, &pg);
    s_cover_view = view_shot();         /* before the window covers it */
    dlg_open("Page in the game's level book", 470, 250);
    dlg_item("STATIC", "Name, first line", 0, 250, 12, 210, 16, -1);
    dlg_item("EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, 250, 28, 208, 22, 11);
    dlg_item("STATIC", "Second line (may be empty)", 0, 250, 56, 210, 16, -1);
    dlg_item("EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, 250, 72, 208, 22, 12);
    dlg_item("STATIC", "Opponent and music as in level", 0, 250, 106, 158, 30, -1);
    dlg_item("COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 408, 104, 50, 300, 13);
    dlg_item("BUTTON", "Picture from a file...", WS_TABSTOP, 250, 142, 208, 26, 14);
    dlg_item("BUTTON", "Photo of the room as seen now", WS_TABSTOP, 250, 172, 208, 26, 15);
    dlg_item("BUTTON", "OK", BS_DEFPUSHBUTTON | WS_TABSTOP, 272, 212, 90, 26, IDOK);
    dlg_item("BUTTON", "Cancel", WS_TABSTOP, 368, 212, 90, 26, IDCANCEL);
    SetWindowTextA(DI(11), pg.line[0]);
    SetWindowTextA(DI(12), pg.line[1]);
    SendMessageA(DI(11), EM_LIMITTEXT, 16, 0);
    SendMessageA(DI(12), EM_LIMITTEXT, 16, 0);
    for (int i = 1; i <= 15; ++i) { snprintf(b, sizeof b, "%d", i); SendMessageA(DI(13), CB_ADDSTRING, 0, (LPARAM)b); }
    SendMessageA(DI(13), CB_SETCURSEL, (WPARAM)(pg.like - 1), 0);
    Pic now = {0};
    for (int i = 0; i < 3 && !now.rgb; ++i) { level_path(p, sizeof p, name, kCoverExt[i]); now = pic_load(p); }
    g_dlg_cmd = cover_cmd;
    g_dlg_paint = cover_paint;
    cover_show(now, 0);
    if (dlg_run(DI(11))) {
        for (int k = 0; k < 2; ++k) {
            GetWindowTextA(DI(11 + k), pg.line[k], sizeof pg.line[k]);
            for (char* c = pg.line[k]; *c; ++c) if (*c == '|') *c = ' ';
        }
        if (!pg.line[0][0]) snprintf(pg.line[0], sizeof pg.line[0], "%.16s", name);
        pg.like = (int)SendMessageA(DI(13), CB_GETCURSEL, 0, 0) + 1;
        page_write(name, &pg);
        int ok = 1;
        if (s_cover_new == 2) ok = cover_write(name, &s_cover);
        if (s_cover_new == 1) {
            const char* dot = strrchr(s_cover_from, '.');
            const int e = dot && !_stricmp(dot, ".png") ? 0 : dot && !_stricmp(dot, ".bmp") ? 2 : 1;
            char full[2][MAX_PATH];
            level_path(p, sizeof p, name, kCoverExt[e]);
            GetFullPathNameA(p, MAX_PATH, full[0], NULL);
            GetFullPathNameA(s_cover_from, MAX_PATH, full[1], NULL);
            if (_stricmp(full[0], full[1])) {   /* not the very same file */
                ok = CopyFileA(s_cover_from, p, FALSE);
                for (int i = 0; ok && i < 3; ++i)
                    if (i != e) { level_path(p, sizeof p, name, kCoverExt[i]); DeleteFileA(p); }
            }
        }
        if (ok) status("Page saved: the game shows it in the level book");
        else status("The picture could not be written in the level's folder");
    }
    dlg_close();
    stbi_image_free(s_cover.rgb);
    s_cover.rgb = NULL;
    free(s_cover_view.rgb);
    s_cover_view.rgb = NULL;
}
