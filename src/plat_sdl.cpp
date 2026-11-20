// FNaF Sister Location Vita port - SDL2 platform: rendering, audio, input, main loop
#include "run.hpp"
#include <SDL2/SDL.h>
#include <cstdarg>
#include <list>
#include <unordered_set>
#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>
#include <psp2/io/stat.h>
#include <psp2/apputil.h>
#include <psp2/touch.h>
#endif

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include "lz4.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

// ------------------------------------------------------------ paths / log
#ifdef __vita__
extern "C" { int _newlib_heap_size_user = 112 * 1024 * 1024; }
static std::string DATA_DIR_S = "app0:data/";
#define DATA_DIR DATA_DIR_S.c_str()
static const char* FONT_DIR = "app0:data/";
static const char* SAVE_DIR = "ux0:data/fnafsl/";
#else
static std::string DATA_DIR_S = "fnafsl_data/game/";
static std::string SAVE_DIR_S = "save/";
static std::string FONT_DIR_S = "vpk/data/";
#define FONT_DIR FONT_DIR_S.c_str()
#define DATA_DIR DATA_DIR_S.c_str()
#define SAVE_DIR SAVE_DIR_S.c_str()
#endif
static FILE* gLog = nullptr;
void logf_(const char* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    char buf[2048]; vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (!gLog) gLog = fopen((std::string(SAVE_DIR) + "log.txt").c_str(), "w");
    if (gLog) { fputs(buf, gLog); fflush(gLog); }
#ifndef __vita__
    fputs(buf, stderr);
#endif
}
std::string data_path(const char* n) { return std::string(DATA_DIR) + n; }
std::string font_path(const char* n) { return std::string(FONT_DIR) + n; }
std::string save_path(const char* n) { return std::string(SAVE_DIR) + n; }
uint64_t now_ms() { return SDL_GetTicks64(); }

static std::vector<uint8_t> readFile(const std::string& p) {
    std::vector<uint8_t> v; FILE* f = fopen(p.c_str(), "rb"); if (!f) return v;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    v.resize(n); if (n && fread(v.data(), 1, n, f) != (size_t)n) v.clear(); fclose(f); return v;
}

// ------------------------------------------------------------ graphics
namespace gfx {
static SDL_Window* win = nullptr;
static SDL_Renderer* ren = nullptr;
static SDL_Surface* headSurf = nullptr;
static int AW = 1024, AH = 768, SW = 960, SH = 544;
static float scx = 1, scy = 1;
static FILE* pak = nullptr;
static bool pakLZ4 = false;
static std::vector<ImgInfo> infos;
struct Tex { SDL_Texture* t = nullptr; size_t bytes = 0; std::list<int>::iterator it; };
static std::unordered_map<int, Tex> texs;
static std::list<int> lru;
static size_t texBytes = 0;
#ifdef __vita__
static size_t TEX_BUDGET = 190u << 20;
#else
static size_t TEX_BUDGET = 400u << 20;
#endif
static std::unordered_map<int, std::vector<uint8_t>> masks;
static size_t maskBytes = 0;
static const std::map<int, FontDef>* fontDefs = nullptr;

void setFonts(const std::map<int, FontDef>* f) { fontDefs = f; }

bool init(int appW, int appH, int screenW, int screenH) {
    AW = appW; AH = appH; SW = screenW; SH = screenH;
    bool headless = getenv("FNAF_HEADLESS") != nullptr;
    if (headless) {
        headSurf = SDL_CreateRGBSurfaceWithFormat(0, SW, SH, 32, SDL_PIXELFORMAT_ABGR8888);
        ren = SDL_CreateSoftwareRenderer(headSurf);
    } else {
        win = SDL_CreateWindow("FNaF Sister Location", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SW, SH, SDL_WINDOW_SHOWN);
        if (!win) { LOG("window: %s\n", SDL_GetError()); return false; }
        ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
        if (!ren) ren = SDL_CreateRenderer(win, -1, 0);
    }
    if (!ren) { LOG("renderer: %s\n", SDL_GetError()); return false; }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    scx = (float)SW / AW; scy = (float)SH / AH;
    SDL_RenderSetScale(ren, scx, scy);
    pak = fopen(data_path("images.pak").c_str(), "rb");
    if (!pak) { LOG("no images.pak\n"); return true; }
    char hdr[8]; fread(hdr, 1, 8, pak);
    pakLZ4 = memcmp(hdr, "F3PZ", 4) == 0;
    uint32_t n; memcpy(&n, hdr + 4, 4);
    infos.resize(n);
    std::vector<uint8_t> tab(n * 28); fread(tab.data(), 1, tab.size(), pak);
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t* e = &tab[i * 28];
        ImgInfo& ii = infos[i];
        memcpy(&ii.off, e, 4); memcpy(&ii.sz, e + 4, 4);
        uint16_t u[5]; memcpy(u, e + 8, 10); int16_t s[4]; memcpy(s, e + 18, 8);
        ii.tf = u[0]; ii.tw = u[1]; ii.th = u[2]; ii.w = u[3]; ii.h = u[4]; ii.hx = s[0]; ii.hy = s[1]; ii.ax = s[2]; ii.ay = s[3];
    }
    LOG("pak images %u\n", n);
    return true;
}
void shutdown() { if (pak) fclose(pak); }
const ImgInfo* info(int h) { if (h < 0 || h >= (int)infos.size() || infos[h].sz == 0) return nullptr; return &infos[h]; }

static void evict() {
    while (texBytes > TEX_BUDGET && !lru.empty()) {
        int h = lru.back(); lru.pop_back();
        auto it = texs.find(h);
        if (it != texs.end()) { SDL_DestroyTexture(it->second.t); texBytes -= it->second.bytes; texs.erase(it); }
    }
}
void flushCache() { for (auto& kv : texs) SDL_DestroyTexture(kv.second.t); texs.clear(); lru.clear(); texBytes = 0; }

static size_t rawSize(const ImgInfo* ii) { return (size_t)((ii->tw + 7) & ~7) * ii->th * (ii->tf == 1 ? 4 : 2); }
// read one image from the pack (and unpack it if the pack is LZ4-compressed)
static std::vector<uint8_t> readBlob(FILE* f, const ImgInfo* ii) {
    std::vector<uint8_t> b(ii->sz);
    fseek(f, ii->off, SEEK_SET);
    if (fread(b.data(), 1, ii->sz, f) != ii->sz) return {};
    if (!pakLZ4) return b;
    std::vector<uint8_t> raw(rawSize(ii));
    int n = LZ4_decompress_safe((const char*)b.data(), (char*)raw.data(), (int)b.size(), (int)raw.size());
    if (n != (int)raw.size()) return {};
    return raw;
}
static std::vector<uint8_t> blobOf(int h) {
    const ImgInfo* ii = info(h); if (!ii) return {};
    return readBlob(pak, ii);
}

// ---- background prefetch: a thread reads texture data, the main loop uploads it
static SDL_Thread* pfThread = nullptr;
static SDL_mutex* pfMutex = nullptr;
static std::vector<int> pfList;
static std::vector<std::pair<int, std::vector<uint8_t>>> pfReady;
static size_t pfReadyBytes = 0;
static volatile bool pfStop = false, pfDone = true;
static SDL_Texture* makeTex(int h, std::vector<uint8_t>& b);
static int pfMain(void*) {
    FILE* f = fopen(data_path("images.pak").c_str(), "rb");
    if (!f) return 0;
    for (int h : pfList) {
        if (pfStop) break;
        const ImgInfo* ii = info(h); if (!ii) continue;
        while (!pfStop) { SDL_LockMutex(pfMutex); size_t rb = pfReadyBytes; SDL_UnlockMutex(pfMutex); if (rb < (24u << 20)) break; SDL_Delay(4); }
        std::vector<uint8_t> b = readBlob(f, ii);
        if (b.empty()) continue;
        SDL_LockMutex(pfMutex); pfReadyBytes += b.size(); pfReady.emplace_back(h, std::move(b)); SDL_UnlockMutex(pfMutex);
    }
    fclose(f);
    pfDone = true;
    return 0;
}
static void pfJoin() { if (pfThread) { SDL_WaitThread(pfThread, nullptr); pfThread = nullptr; } }
void pump(size_t maxBytes) {
    if (!pfMutex) return;
    size_t done = 0;
    while (done < maxBytes) {
        std::pair<int, std::vector<uint8_t>> e;
        SDL_LockMutex(pfMutex);
        if (pfReady.empty()) { SDL_UnlockMutex(pfMutex); break; }
        e = std::move(pfReady.front()); pfReady.erase(pfReady.begin()); pfReadyBytes -= e.second.size();
        SDL_UnlockMutex(pfMutex);
        if (!texs.count(e.first)) makeTex(e.first, e.second);
        done += e.second.size();
    }
}
void prefetchAsync(const std::vector<int>& imgs) {
    if (!pfMutex) pfMutex = SDL_CreateMutex();
    pfStop = true; while (pfThread && !pfDone) { pump((size_t)-1); SDL_Delay(1); } pfJoin(); pfStop = false;
    pump((size_t)-1);
    pfList.clear();
    size_t total = texBytes;
    for (int h : imgs) { const ImgInfo* ii = info(h); if (!ii || texs.count(h)) continue; if (total + rawSize(ii) > TEX_BUDGET) break; total += rawSize(ii); pfList.push_back(h); }
    LOG("prefetch %d images\n", (int)pfList.size());
    if (!pfList.empty()) { pfDone = false; pfThread = SDL_CreateThread(pfMain, "prefetch", nullptr); }
}

static SDL_Texture* tex(int h) {
    auto it = texs.find(h);
    if (it != texs.end()) { lru.erase(it->second.it); lru.push_front(h); it->second.it = lru.begin(); return it->second.t; }
    const ImgInfo* ii = info(h); if (!ii) return nullptr;
    std::vector<uint8_t> b = blobOf(h); if (b.empty()) return nullptr;
    return makeTex(h, b);
}
static SDL_Texture* makeTex(int h, std::vector<uint8_t>& b) {
    const ImgInfo* ii = info(h); if (!ii) return nullptr;
    int stride = (ii->tw + 7) & ~7;
    Uint32 fmt = ii->tf == 1 ? SDL_PIXELFORMAT_ABGR8888 : (ii->tf == 2 ? SDL_PIXELFORMAT_RGBA4444 : SDL_PIXELFORMAT_RGB565);
    int bpp = ii->tf == 1 ? 4 : 2;
    SDL_Texture* t = SDL_CreateTexture(ren, fmt, SDL_TEXTUREACCESS_STATIC, stride, ii->th);
    if (!t) { LOG("tex create fail %d: %s\n", h, SDL_GetError()); return nullptr; }
    SDL_UpdateTexture(t, nullptr, b.data(), stride * bpp);
    SDL_SetTextureBlendMode(t, ii->tf == 3 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
    Tex tx; tx.t = t; tx.bytes = (size_t)stride * ii->th * bpp;
    lru.push_front(h); tx.it = lru.begin();
    texs[h] = tx; texBytes += tx.bytes;
    evict();
    return t;
}

bool alphaAt(int h, int px, int py) {
    const ImgInfo* ii = info(h); if (!ii) return false;
    if (px < 0 || py < 0 || px >= ii->w || py >= ii->h) return false;
    if (ii->tf == 3) return true;
    auto it = masks.find(h);
    if (it == masks.end()) {
        if (maskBytes > (24u << 20)) { masks.clear(); maskBytes = 0; }
        maskBytes += (size_t)ii->tw * ii->th;
        std::vector<uint8_t> b = blobOf(h);
        if (getenv("FNAF_PROF")) LOG("mask build img %d %dx%d\n", h, ii->tw, ii->th);
        int stride = (ii->tw + 7) & ~7;
        std::vector<uint8_t> m((size_t)ii->tw * ii->th);
        for (int y = 0; y < ii->th; y++) for (int x = 0; x < ii->tw; x++) {
            uint8_t a;
            if (ii->tf == 1) a = b[((size_t)y * stride + x) * 4 + 3];
            else { uint16_t v = b[((size_t)y * stride + x) * 2] | (b[((size_t)y * stride + x) * 2 + 1] << 8); a = (v & 15) * 17; }
            m[(size_t)y * ii->tw + x] = a;
        }
        it = masks.emplace(h, std::move(m)).first;
    }
    int tx = px * ii->tw / ii->w, ty = py * ii->th / ii->h;
    return it->second[(size_t)ty * ii->tw + tx] > 8;
}

void preload(const std::vector<int>& imgs) {
    if (pfThread) { while (!pfDone) { pump((size_t)-1); SDL_Delay(1); } pfJoin(); pump((size_t)-1); }
    {   // free what the new frame doesn't use, so its own images fit in the budget
        std::unordered_set<int> need(imgs.begin(), imgs.end());
        for (auto it = texs.begin(); it != texs.end();) {
            if (need.count(it->first)) { ++it; continue; }
            SDL_DestroyTexture(it->second.t); texBytes -= it->second.bytes; lru.erase(it->second.it); it = texs.erase(it);
        }
        masks.clear(); maskBytes = 0;
    }
    size_t total = 0;
    for (int h : imgs) { const ImgInfo* ii = info(h); if (ii) total += rawSize(ii); }
    LOG("frame images %d, %.1f MB\n", (int)imgs.size(), total / 1048576.0);
    uint64_t t0 = SDL_GetTicks64();
    size_t loaded = 0;
    for (int h : imgs) {
        const ImgInfo* ii = info(h); if (!ii) continue;
        if (texs.count(h)) continue;
        if (texBytes + rawSize(ii) > TEX_BUDGET) break;
        tex(h); loaded += rawSize(ii);
    }
    LOG("preloaded %.1f MB in %d ms (cache %.1f MB)\n", loaded / 1048576.0, (int)(SDL_GetTicks64() - t0), texBytes / 1048576.0);
}

static SDL_Texture* rt[2] = {nullptr, nullptr};
static int rtCur = -1;
static bool rtFailed = false;
void begin(int bg) {
    rtCur = -1;
    SDL_SetRenderDrawColor(ren, (bg >> 16) & 255, (bg >> 8) & 255, bg & 255, 255);
    SDL_RenderClear(ren);
}
void end() {
    if (rtCur >= 0) {
        SDL_SetRenderTarget(ren, nullptr);
        SDL_RenderSetScale(ren, 1, 1);
        SDL_RenderCopy(ren, rt[rtCur], nullptr, nullptr);
        SDL_RenderSetScale(ren, scx, scy);
        rtCur = -1;
    }
    if (!headSurf) SDL_RenderPresent(ren);
}
// Start capturing the frame into an offscreen texture (call right after begin when a warp will follow)
void beginCapture(int bg) {
    if (rtFailed) return;
    for (int i = 0; i < 2; i++) if (!rt[i]) {
        rt[i] = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, SW, SH);
        if (!rt[i]) { rtFailed = true; LOG("render target failed: %s\n", SDL_GetError()); return; }
    }
    rtCur = 0;
    SDL_SetRenderTarget(ren, rt[0]);
    SDL_RenderSetScale(ren, scx, scy);
    SDL_SetRenderDrawColor(ren, (bg >> 16) & 255, (bg >> 8) & 255, bg & 255, 255);
    SDL_RenderClear(ren);
}
// panorama warp (port of panorama_ext_frag.fsh, horizontal direction)
void panorama(float fB) {
    if (rtCur < 0) return;
    int src = rtCur, dst = 1 - rtCur;
    SDL_SetRenderTarget(ren, rt[dst]);
    SDL_RenderSetScale(ren, 1, 1);
    SDL_SetTextureBlendMode(rt[src], SDL_BLENDMODE_NONE);
    const int strip = 4;
    for (int x = 0; x < SW; x += strip) {
        float sx = (x + strip * 0.5f) / SW;
        float fC = 1.0f + sinf(sx * 3.1415f) * fB - fB;
        SDL_Rect s = {x, (int)((1.0f - fC) * 0.5f * SH), strip, std::max(1, (int)(fC * SH))};
        SDL_Rect d = {x, 0, strip, SH};
        SDL_RenderCopy(ren, rt[src], &s, &d);
    }
    SDL_RenderSetScale(ren, scx, scy);
    rtCur = dst;
}

void image(int h, float x, float y, float sx, float sy, float angle, int opacity, uint32_t rgb, bool additive) {
    if (opacity <= 0 || sx == 0 || sy == 0) return;
    const ImgInfo* ii = info(h); if (!ii) return;
    SDL_Texture* t = tex(h); if (!t) return;
    float asx = fabsf(sx), asy = fabsf(sy);
    SDL_FRect d; d.w = ii->w * asx; d.h = ii->h * asy;
    float hx = ii->hx * asx, hy = ii->hy * asy;
    int flip = 0;
    if (sx < 0) { flip |= SDL_FLIP_HORIZONTAL; hx = d.w - hx; }
    if (sy < 0) { flip |= SDL_FLIP_VERTICAL; hy = d.h - hy; }
    d.x = x - hx; d.y = y - hy;
    if (angle == 0 && (d.x > AW || d.y > AH || d.x + d.w < 0 || d.y + d.h < 0)) return;
    SDL_Rect s = {0, 0, ii->tw, ii->th};
    SDL_SetTextureAlphaMod(t, (Uint8)std::min(255, opacity));
    SDL_SetTextureColorMod(t, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
    if (additive) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_ADD);
    else SDL_SetTextureBlendMode(t, (ii->tf == 3 && opacity >= 255) ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
    if (angle != 0 || flip) {
        SDL_FPoint c = {hx, hy};
        SDL_RenderCopyExF(ren, t, &s, &d, -angle, &c, (SDL_RendererFlip)flip);
    } else SDL_RenderCopyF(ren, t, &s, &d);
}

// draw the top-left w x h part of an image (no hotspot), for tiled backdrops
void imagePart(int h, float x, float y, int w, int hh) {
    const ImgInfo* ii = info(h); if (!ii) return;
    SDL_Texture* t = tex(h); if (!t) return;
    SDL_Rect s = {0, 0, std::max(1, w * ii->tw / std::max(1, ii->w)), std::max(1, hh * ii->th / std::max(1, ii->h))};
    SDL_FRect d = {x, y, (float)w, (float)hh};
    SDL_SetTextureAlphaMod(t, 255); SDL_SetTextureColorMod(t, 255, 255, 255);
    SDL_SetTextureBlendMode(t, ii->tf == 3 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
    SDL_RenderCopyF(ren, t, &s, &d);
}
void rect(int x, int y, int w, int h, uint32_t rgb, int opacity) {
    SDL_SetRenderDrawBlendMode(ren, opacity < 255 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(ren, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, (Uint8)opacity);
    SDL_FRect r = {(float)x, (float)y, (float)w, (float)h};
    SDL_RenderFillRectF(ren, &r);
}

// ---- fonts
struct TTF { std::vector<uint8_t> data; stbtt_fontinfo info; bool ok = false; };
static TTF ttfs[4];   // 0 sans, 1 sans bold, 2 mono, 3 mono bold
static TTF& ttf(int k) {
    static const char* files[4] = {"fonts/DejaVuSans.ttf", "fonts/DejaVuSans-Bold.ttf", "fonts/DejaVuSansMono.ttf", "fonts/DejaVuSansMono-Bold.ttf"};
    TTF& t = ttfs[k];
    if (!t.ok && t.data.empty()) {
        t.data = readFile(font_path(files[k]));
        if (!t.data.empty() && stbtt_InitFont(&t.info, t.data.data(), 0)) t.ok = true;
        else LOG("font load fail %s\n", files[k]);
    }
    return t;
}
static void fontFor(int font, int& k, float& px) {
    k = 0; px = font == -1 ? 34.f : 16.f;
    if (fontDefs) {
        auto it = fontDefs->find(font);
        if (it != fontDefs->end()) {
            px = (float)it->second.height;
            bool bold = it->second.weight >= 600;
            std::string f = lower(it->second.face);
            bool mono = f.find("consolas") != std::string::npos || f.find("computers") != std::string::npos || f.find("courier") != std::string::npos;
            k = (mono ? 2 : 0) + (bold ? 1 : 0);
        }
    }
}
static std::vector<uint32_t> utf8cps(const std::string& s) {
    std::vector<uint32_t> v;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        uint32_t cp; int n;
        if (c < 0x80) { cp = c; n = 1; } else if ((c >> 5) == 6) { cp = c & 31; n = 2; } else if ((c >> 4) == 14) { cp = c & 15; n = 3; } else { cp = c & 7; n = 4; }
        for (int k = 1; k < n && i + k < s.size(); k++) cp = (cp << 6) | (s[i + k] & 63);
        v.push_back(cp); i += n;
    }
    return v;
}
struct Line { std::vector<uint32_t> cps; float w; };
static float advance(TTF& t, float scale, uint32_t cp, uint32_t next) {
    int adv, lsb; stbtt_GetCodepointHMetrics(&t.info, cp, &adv, &lsb);
    float a = adv * scale;
    if (next) a += stbtt_GetCodepointKernAdvance(&t.info, cp, next) * scale;
    return a;
}
static std::vector<Line> layout(TTF& t, float scale, const std::string& s, int maxW) {
    std::vector<Line> lines;
    auto cps = utf8cps(s);
    Line cur; cur.w = 0;
    size_t lastSpace = (size_t)-1; float wAtSpace = 0;
    for (size_t i = 0; i < cps.size(); i++) {
        uint32_t cp = cps[i];
        if (cp == '\r') continue;
        if (cp == '\n') { lines.push_back(cur); cur = Line(); cur.w = 0; lastSpace = (size_t)-1; continue; }
        float a = advance(t, scale, cp, i + 1 < cps.size() ? cps[i + 1] : 0);
        if (maxW > 0 && cur.w + a > maxW && !cur.cps.empty()) {
            if (lastSpace != (size_t)-1 && lastSpace < cur.cps.size()) {
                Line nl; nl.cps.assign(cur.cps.begin() + lastSpace + 1, cur.cps.end());
                nl.w = cur.w - wAtSpace;
                cur.cps.resize(lastSpace); cur.w = wAtSpace - advance(t, scale, ' ', 0);
                lines.push_back(cur); cur = nl;
            } else { lines.push_back(cur); cur = Line(); cur.w = 0; }
            lastSpace = (size_t)-1;
        }
        if (cp == ' ') { lastSpace = cur.cps.size(); wAtSpace = cur.w + a; }
        cur.cps.push_back(cp); cur.w += a;
    }
    lines.push_back(cur);
    return lines;
}
struct TextTex { SDL_Texture* t; int w, h; uint64_t used; };
static std::unordered_map<std::string, TextTex> textCache;
static uint64_t textClock = 0;

static void renderLines(TTF& t, float px, std::vector<Line>& lines, std::vector<uint8_t>& buf, int W, int H, int flags, int lineH, float asc) {
    float scale = stbtt_ScaleForMappingEmToPixels(&t.info, px);
    int totalH = (int)lines.size() * lineH;
    int y0 = 0;
    if (flags & 4) y0 = (H - totalH) / 2; else if (flags & 8) y0 = H - totalH;
    for (size_t li = 0; li < lines.size(); li++) {
        Line& L = lines[li];
        float x = 0;
        if (flags & 1) x = (W - L.w) / 2; else if (flags & 2) x = W - L.w;
        int base = y0 + (int)(li * lineH + asc);
        for (size_t i = 0; i < L.cps.size(); i++) {
            uint32_t cp = L.cps[i];
            int x0, yy0, x1, yy1;
            stbtt_GetCodepointBitmapBox(&t.info, cp, scale, scale, &x0, &yy0, &x1, &yy1);
            int gw = x1 - x0, gh = yy1 - yy0;
            if (gw > 0 && gh > 0) {
                std::vector<uint8_t> g((size_t)gw * gh);
                stbtt_MakeCodepointBitmap(&t.info, g.data(), gw, gh, gw, scale, scale, cp);
                int ox = (int)lroundf(x) + x0, oy = base + yy0;
                for (int yy = 0; yy < gh; yy++) for (int xx = 0; xx < gw; xx++) {
                    int X = ox + xx, Y = oy + yy;
                    if (X < 0 || Y < 0 || X >= W || Y >= H) continue;
                    uint8_t& d = buf[(size_t)Y * W + X];
                    d = std::max(d, g[(size_t)yy * gw + xx]);
                }
            }
            x += advance(t, scale, cp, i + 1 < L.cps.size() ? L.cps[i + 1] : 0);
        }
    }
}

void measureSized(int size, bool bold, const std::string& s, int maxW, int& w, int& h) {
    TTF& t = ttf(bold ? 1 : 0); w = h = 0; if (!t.ok) return;
    float scale = stbtt_ScaleForMappingEmToPixels(&t.info, (float)size);
    auto lines = layout(t, scale, s, maxW);
    int asc, desc, gap; stbtt_GetFontVMetrics(&t.info, &asc, &desc, &gap);
    int lineH = (int)ceilf((asc - desc + gap) * scale);
    float mw = 0; for (auto& l : lines) mw = std::max(mw, l.w);
    w = (int)ceilf(mw); h = lineH * (int)lines.size();
}
void measure(int font, const std::string& s, int& w, int& h) {
    int k; float px; fontFor(font, k, px);
    measureSized((int)px, k & 1, s, 0, w, h);
}

void text(int font, const std::string& s, int x, int y, int w, int h, uint32_t rgb, int flags, int opacity) {
    if (s.empty() || opacity <= 0) return;
    int k; float px; fontFor(font, k, px);
    TTF& t = ttf(k); if (!t.ok) return;
    if (w <= 0) w = 2048; if (h <= 0) h = (int)px * 2;
    char keyb[64]; snprintf(keyb, sizeof keyb, "%d|%d|%d|%d|", font, w, h, flags);
    std::string key = keyb + s;
    auto it = textCache.find(key);
    if (it == textCache.end()) {
        if (textCache.size() > 96) {
            auto oldest = textCache.begin();
            for (auto i2 = textCache.begin(); i2 != textCache.end(); ++i2) if (i2->second.used < oldest->second.used) oldest = i2;
            SDL_DestroyTexture(oldest->second.t); textCache.erase(oldest);
        }
        float scale = stbtt_ScaleForMappingEmToPixels(&t.info, px);
        int asc, desc, gap; stbtt_GetFontVMetrics(&t.info, &asc, &desc, &gap);
        int lineH = (int)ceilf((asc - desc + gap) * scale);
        auto lines = layout(t, scale, s, w);
        std::vector<uint8_t> a((size_t)w * h, 0);
        renderLines(t, px, lines, a, w, h, flags, lineH, asc * scale);
        std::vector<uint32_t> rgba((size_t)w * h);
        for (size_t i = 0; i < a.size(); i++) rgba[i] = 0x00FFFFFFu | ((uint32_t)a[i] << 24);
        SDL_Texture* tt = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
        if (!tt) return;
        SDL_UpdateTexture(tt, nullptr, rgba.data(), w * 4);
        SDL_SetTextureBlendMode(tt, SDL_BLENDMODE_BLEND);
        it = textCache.emplace(key, TextTex{tt, w, h, 0}).first;
    }
    it->second.used = ++textClock;
    SDL_SetTextureColorMod(it->second.t, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
    SDL_SetTextureAlphaMod(it->second.t, (Uint8)opacity);
    SDL_FRect d = {(float)x, (float)y, (float)it->second.w, (float)it->second.h};
    SDL_RenderCopyF(ren, it->second.t, nullptr, &d);
}

void screenshot(const char* path) {
    int w = SW, h = SH;
    std::vector<uint8_t> px((size_t)w * h * 4);
    SDL_RenderSetScale(ren, 1, 1);
    SDL_RenderReadPixels(ren, nullptr, SDL_PIXELFORMAT_ABGR8888, px.data(), w * 4);
    SDL_RenderSetScale(ren, scx, scy);
    stbi_write_png(path, w, h, 4, px.data(), w * 4);
}
void setPerspective(bool, float) {}
// Perspective object warps (ports of panorama_ext_frag.fsh / perspective_ext_frag.fsh), over the whole screen
void warp(int effect, int dir, float a, float b) {
    if (rtCur < 0) return;
    int src = rtCur, dst = 1 - rtCur;
    SDL_SetRenderTarget(ren, rt[dst]);
    SDL_RenderSetScale(ren, 1, 1);
    SDL_SetTextureBlendMode(rt[src], SDL_BLENDMODE_NONE);
    const int strip = 4;
    auto f = [&](float t) { return effect == 0 ? 1.0f + sinf(t * 3.1415f) * b - b : (dir == 0 ? a - (a - b) * t : a - (a - b) * (1.0f - t)); };
    if (dir == 0) {
        for (int x = 0; x < SW; x += strip) {
            float fC = f((x + strip * 0.5f) / SW);
            SDL_Rect s = {x, (int)((1.0f - fC) * 0.5f * SH), strip, std::max(1, (int)(fC * SH))};
            SDL_Rect d = {x, 0, strip, SH};
            SDL_RenderCopy(ren, rt[src], &s, &d);
        }
    } else {
        for (int y = 0; y < SH; y += strip) {
            float fC = f((y + strip * 0.5f) / SH);
            SDL_Rect s = {(int)((1.0f - fC) * 0.5f * SW), y, std::max(1, (int)(fC * SW)), strip};
            SDL_Rect d = {0, y, SW, strip};
            SDL_RenderCopy(ren, rt[src], &s, &d);
        }
    }
    SDL_RenderSetScale(ren, scx, scy);
    rtCur = dst;
}
}  // namespace gfx

// ------------------------------------------------------------ audio
namespace snd {
static SDL_AudioDeviceID dev = 0;
static const int NCH = 48;
static const int OUT_RATE = 44100;
struct Sample { std::vector<uint8_t> ogg; int rate = 0, channels = 0, lengthMs = 0; bool ok = false, probed = false; uint64_t used = 0; };
static size_t sampleBytes = 0, SAMPLE_BUDGET = 32u << 20;   // decoded on the fly; keep the compressed files cached
static uint64_t sampleClock = 0;
static std::vector<Sample> samples;
struct Chan {
    int sound = -1; stb_vorbis* v = nullptr; int loops = 1; int vol = 100; bool paused = false;
    int rate = 44100, nch = 1; short buf[4096]; int bufN = 0, bufPos = 0; uint32_t frac = 0; int64_t played = 0; int pan = 0;
    bool active() const { return v != nullptr; }
};
static Chan ch[NCH];
static int mainVol = 100;
static std::vector<int> pendingStops;

static void closeChan(Chan& c) { if (c.v) { stb_vorbis_close(c.v); c.v = nullptr; } c.sound = -1; c.bufN = c.bufPos = 0; }

static bool refill(Chan& c) {
    int n = stb_vorbis_get_samples_short_interleaved(c.v, c.nch, c.buf, 4096);
    if (n <= 0) {
        if (c.loops == 0 || c.loops > 1) {
            if (c.loops > 1) c.loops--;
            stb_vorbis_seek_start(c.v);
            n = stb_vorbis_get_samples_short_interleaved(c.v, c.nch, c.buf, 4096);
            if (n <= 0) return false;
            c.played = 0;
        } else return false;
    }
    c.bufN = n; c.bufPos = 0;
    return true;
}

static void mix(void*, Uint8* stream, int len) {
    int frames = len / 4;
    static std::vector<int> acc; acc.assign(frames * 2, 0);
    for (int i = 0; i < NCH; i++) {
        Chan& c = ch[i];
        if (!c.v || c.paused) continue;
        int vol = c.vol * mainVol / 100;
        uint32_t step = (uint32_t)(((uint64_t)c.rate << 16) / OUT_RATE);
        bool alive = true;
        for (int f = 0; f < frames; f++) {
            if (c.bufPos >= c.bufN) { if (!refill(c)) { alive = false; break; } }
            int l, r;
            if (c.nch >= 2) { l = c.buf[c.bufPos * 2]; r = c.buf[c.bufPos * 2 + 1]; }
            else { l = r = c.buf[c.bufPos]; }
            int vl = vol, vr = vol;
            if (c.pan < 0) vr = vol * (100 + c.pan) / 100; else if (c.pan > 0) vl = vol * (100 - c.pan) / 100;
            acc[f * 2] += l * vl / 100; acc[f * 2 + 1] += r * vr / 100;
            c.frac += step;
            int adv = c.frac >> 16; c.frac &= 0xFFFF;
            c.bufPos += adv; c.played += adv;
        }
        if (!alive) closeChan(c);
    }
    int16_t* out = (int16_t*)stream;
    for (int i = 0; i < frames * 2; i++) { int v = acc[i]; out[i] = (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v)); }
}

static void loadSamples();
bool init() {
    SDL_AudioSpec want = {}, have = {};
    want.freq = OUT_RATE; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024; want.callback = mix;
    dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!dev) { LOG("audio open failed: %s\n", SDL_GetError()); }
    loadSamples();
    if (dev) SDL_PauseAudioDevice(dev, 0);
    return true;
}
void initSilent() { loadSamples(); }
void advance(int ms) {
    int frames = OUT_RATE * ms / 1000;
    std::vector<uint8_t> tmp(frames * 4);
    mix(nullptr, tmp.data(), (int)tmp.size());
}
static void loadSamples() { samples.resize(gApp ? std::max<size_t>(gApp->sounds.size(), 1) : 1024); }
static bool inUse(int s) { for (auto& c : ch) if (c.sound == s && c.v) return true; return false; }
// load a sound file on first use; drop the least recently used ones over the budget (never one that is playing)
static bool ensureSample(int i) {
    if (i < 0) return false;
    if (i >= (int)samples.size()) samples.resize(i + 1);
    Sample& S = samples[i];
    S.used = ++sampleClock;
    if (!S.ogg.empty()) return S.ok;
    if (S.probed && !S.ok) return false;
    char n[64]; snprintf(n, sizeof n, "snd/s%04d.ogg", i);
    std::vector<uint8_t> data = readFile(data_path(n));
    S.probed = true;
    if (data.empty()) return false;
    int err; stb_vorbis* v = stb_vorbis_open_memory(data.data(), (int)data.size(), &err, nullptr);
    if (!v) return false;
    stb_vorbis_info inf = stb_vorbis_get_info(v);
    S.rate = inf.sample_rate; S.channels = inf.channels; S.ok = true;
    S.lengthMs = (int)((int64_t)stb_vorbis_stream_length_in_samples(v) * 1000 / std::max(1, S.rate));
    stb_vorbis_close(v);
    sampleBytes += data.size();
    while (sampleBytes > SAMPLE_BUDGET) {
        int best = -1; uint64_t bu = UINT64_MAX;
        for (size_t k = 0; k < samples.size(); k++)
            if ((int)k != i && !samples[k].ogg.empty() && samples[k].used < bu && !inUse((int)k)) { bu = samples[k].used; best = (int)k; }
        if (best < 0) break;
        sampleBytes -= samples[best].ogg.size(); std::vector<uint8_t>().swap(samples[best].ogg);
    }
    S.ogg = std::move(data);
    return true;
}
void shutdown() { if (dev) SDL_CloseAudioDevice(dev); }

void play(int sound, int channel, int loops, int volume) {
    if (!ensureSample(sound)) { LOG("missing sound %d\n", sound); return; }   // file read outside the audio lock
    SDL_LockAudioDevice(dev);
    if (channel < 0 || channel >= 32) {
        channel = -1;
        for (int i = 32; i < NCH; i++) if (!ch[i].v) { channel = i; break; }
        if (channel < 0) channel = 32;
        ch[channel].vol = 100;
    }
    Chan& c = ch[channel];
    closeChan(c);
    int err;
    c.v = stb_vorbis_open_memory(samples[sound].ogg.data(), (int)samples[sound].ogg.size(), &err, nullptr);
    if (c.v) {
        c.sound = sound; c.loops = loops; c.paused = false; c.rate = samples[sound].rate; c.nch = samples[sound].channels;
        c.frac = 0; c.played = 0; c.bufN = c.bufPos = 0; c.pan = 0;
        if (volume >= 0) c.vol = volume;
    }
    SDL_UnlockAudioDevice(dev);
}
void stopSound(int sound) { SDL_LockAudioDevice(dev); for (auto& c : ch) if (c.sound == sound) closeChan(c); SDL_UnlockAudioDevice(dev); }
void stopChannel(int i) { if (i < 0 || i >= NCH) return; SDL_LockAudioDevice(dev); closeChan(ch[i]); SDL_UnlockAudioDevice(dev); }
void stopAll() { SDL_LockAudioDevice(dev); for (auto& c : ch) closeChan(c); SDL_UnlockAudioDevice(dev); }
void setChannelVolume(int i, int v) { if (i < 0 || i >= NCH) return; ch[i].vol = std::max(0, std::min(100, v)); }
void setMainVolume(int v) { mainVol = std::max(0, std::min(100, v)); }
bool channelPlaying(int i) { if (i < 0 || i >= NCH) return false; return ch[i].v != nullptr && !ch[i].paused; }
bool channelPaused(int i) { if (i < 0 || i >= NCH) return false; return ch[i].v != nullptr && ch[i].paused; }
void pauseChannel(int i, bool p) { if (i < 0 || i >= NCH) return; ch[i].paused = p; }
void pauseAll(bool p) { for (auto& c : ch) c.paused = p; }
int channelPos(int i) { if (i < 0 || i >= NCH || !ch[i].v) return 0; return (int)(ch[i].played * 1000 / std::max(1, ch[i].rate)); }
int channelSound(int i) { if (i < 0 || i >= NCH) return -1; return ch[i].sound; }
bool soundPlaying(int s) { for (auto& c : ch) if (c.sound == s && c.v) return true; return false; }
int soundPos(int s) { for (auto& c : ch) if (c.sound == s && c.v) return (int)(c.played * 1000 / std::max(1, c.rate)); return 0; }
int channelVolume(int i) { if (i < 0 || i >= NCH) return 0; return ch[i].vol; }
int channelDuration(int i) { if (i < 0 || i >= NCH || ch[i].sound < 0 || ch[i].sound >= (int)samples.size()) return 0; return samples[ch[i].sound].lengthMs; }
int mainVolume() { return mainVol; }
void setChannelPan(int i, int p) { if (i < 0 || i >= NCH) return; ch[i].pan = std::max(-100, std::min(100, p)); }
}  // namespace snd

// ------------------------------------------------------------ input
namespace plat {
static std::vector<Touch> tch;
static std::vector<int> newT, endT;
static int mx = 0, my = 0; static bool mdown = false, mclick = false, quitReq = false;
static bool vk[256];
static SDL_GameController* pad = nullptr;
struct PadState; extern float curX, curY; extern bool cursorMode;
struct PadState { bool up = 0, down = 0, left = 0, right = 0, cross = 0, circle = 0, square = 0, triangle = 0, l1 = 0, r1 = 0, start = 0, select = 0; float lx = 0, ly = 0; };
PadState pad_, prevPad;
float curX = 512, curY = 384; bool cursorMode = false;
static int AW = 1024, AH = 768;
const std::vector<Touch>& touches() { return tch; }
std::vector<int>& newTouches() { return newT; }
std::vector<int>& endedTouches() { return endT; }
int mouseX() { return mx; }
int mouseY() { return my; }
bool mouseDown() { return mdown; }
bool mouseClicked() { bool c = mclick; return c; }
bool keyDown(int k) { return k >= 0 && k < 256 && vk[k]; }
bool keyPressed(int k) { return false; }
bool quitRequested() { return quitReq; }
void vibrate(int) {}

std::map<int, std::pair<float, float>> lastPos;
static void touchDown(int id, float x, float y) {
    for (auto& t : tch) if (t.id == id) return;
    lastPos[id] = {x, y};
    tch.push_back({id, x, y, true}); newT.push_back(id);
    if (tch.size() == 1) { mx = (int)x; my = (int)y; mdown = true; mclick = true; }
}
static void touchMove(int id, float x, float y) {
    lastPos[id] = {x, y};
    for (size_t i = 0; i < tch.size(); i++) if (tch[i].id == id) { tch[i].x = x; tch[i].y = y; if (i == 0) { mx = (int)x; my = (int)y; } }
}
static void touchUp(int id) {
    for (size_t i = 0; i < tch.size(); i++) if (tch[i].id == id) {
        tch.erase(tch.begin() + i); endT.push_back(id);
        if (i == 0) mdown = !tch.empty();
        break;
    }
}

// scripted input for headless testing: lines "ms tap x y" / "ms down x y" / "ms up" / "ms key vk 0/1" / "ms shot file"
struct ScriptEv { int t; std::string cmd; int a, b; std::string s; };
static std::vector<ScriptEv> script; static size_t scriptPos = 0;
void loadScript(const char* p) {
    FILE* f = fopen(p, "r"); if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        ScriptEv e{}; char cmd[32] = {0}, s[256] = {0};
        int n = sscanf(line, "%d %31s %255s", &e.t, cmd, s);
        if (n < 2) continue;
        e.cmd = cmd; e.s = s;
        sscanf(line, "%*d %*s %d %d", &e.a, &e.b);
        script.push_back(e);
    }
    fclose(f);
}
bool scriptStep(int64_t tms, bool& wantShot, std::string& shotName) {
    while (scriptPos < script.size() && script[scriptPos].t <= tms) {
        ScriptEv& e = script[scriptPos++];
        if (e.cmd == "tap") { touchDown(9000 + (int)scriptPos, (float)e.a, (float)e.b); touchUp(9000 + (int)scriptPos); }
        else if (e.cmd == "down") touchDown(1, (float)e.a, (float)e.b);
        else if (e.cmd == "move") touchMove(1, (float)e.a, (float)e.b);
        else if (e.cmd == "up") touchUp(1);
        else if (e.cmd == "key") { if (e.a >= 0 && e.a < 256) vk[e.a] = e.b != 0; }
        else if (e.cmd == "shot") { wantShot = true; shotName = e.s; }
        else if (e.cmd == "dump") { wantShot = true; shotName = "DUMP"; }
        else if (e.cmd == "quit") quitReq = true;
        else if (e.cmd == "stick") { pad_.lx = e.a / 100.f; pad_.ly = e.b / 100.f; }
        else if (e.cmd == "pad") {
            bool* f[] = {&pad_.up, &pad_.down, &pad_.left, &pad_.right, &pad_.cross, &pad_.circle, &pad_.square, &pad_.triangle};
            if (e.a >= 0 && e.a < 8) *f[e.a] = e.b != 0;
        }
    }
    return scriptPos >= script.size();
}

void pollInput() {
    mclick = false;
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
            case SDL_QUIT: quitReq = true; break;
            case SDL_FINGERDOWN:
#ifdef __vita__
                if (ev.tfinger.touchId != 1) break;   // front panel only
#endif
                touchDown((int)ev.tfinger.fingerId, ev.tfinger.x * AW, ev.tfinger.y * AH); cursorMode = false; break;
            case SDL_FINGERMOTION:
#ifdef __vita__
                if (ev.tfinger.touchId != 1) break;
#endif
                touchMove((int)ev.tfinger.fingerId, ev.tfinger.x * AW, ev.tfinger.y * AH); break;
            case SDL_FINGERUP:
#ifdef __vita__
                if (ev.tfinger.touchId != 1) break;
#endif
                touchUp((int)ev.tfinger.fingerId); break;
#ifndef __vita__
            case SDL_MOUSEBUTTONDOWN: if (ev.button.which != SDL_TOUCH_MOUSEID) touchDown(-1, ev.button.x * (float)AW / 960, ev.button.y * (float)AH / 544); break;
            case SDL_MOUSEMOTION: if (ev.motion.which != SDL_TOUCH_MOUSEID) touchMove(-1, ev.motion.x * (float)AW / 960, ev.motion.y * (float)AH / 544); break;
            case SDL_MOUSEBUTTONUP: if (ev.button.which != SDL_TOUCH_MOUSEID) touchUp(-1); break;
            case SDL_KEYDOWN: case SDL_KEYUP: {
                bool d = ev.type == SDL_KEYDOWN; SDL_Keycode k = ev.key.keysym.sym;
                int v = -1;
                if (k >= 'a' && k <= 'z') v = k - 32; else if (k == SDLK_RETURN) v = 13; else if (k == SDLK_ESCAPE) v = 27;
                else if (k == SDLK_UP) v = 38; else if (k == SDLK_DOWN) v = 40; else if (k == SDLK_LEFT) v = 37; else if (k == SDLK_RIGHT) v = 39; else if (k == SDLK_DELETE) v = 46;
                if (v >= 0) vk[v] = d;
                break;
            }
#endif
            case SDL_CONTROLLERDEVICEADDED: if (!pad) pad = SDL_GameControllerOpen(ev.cdevice.which); break;
            default: break;
        }
    }
    if (pad) {
        auto B = [&](SDL_GameControllerButton b) { return SDL_GameControllerGetButton(pad, b) != 0; };
        int lx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX), ly = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
        int rx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX), ry = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY);
        PadState n;
        n.up = B(SDL_CONTROLLER_BUTTON_DPAD_UP) || ly < -12000; n.down = B(SDL_CONTROLLER_BUTTON_DPAD_DOWN) || ly > 12000;
        n.left = B(SDL_CONTROLLER_BUTTON_DPAD_LEFT) || lx < -12000; n.right = B(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || lx > 12000;
        n.cross = B(SDL_CONTROLLER_BUTTON_A); n.circle = B(SDL_CONTROLLER_BUTTON_B);
        n.square = B(SDL_CONTROLLER_BUTTON_X); n.triangle = B(SDL_CONTROLLER_BUTTON_Y);
        n.l1 = B(SDL_CONTROLLER_BUTTON_LEFTSHOULDER); n.r1 = B(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
        n.start = B(SDL_CONTROLLER_BUTTON_START); n.select = B(SDL_CONTROLLER_BUTTON_BACK);
        n.lx = lx / 32768.f; n.ly = ly / 32768.f;
        prevPad = pad_; pad_ = n;
        vk['W'] = n.up; vk['S'] = n.down; vk['A'] = n.left; vk['D'] = n.right;
        vk[38] = n.up; vk[40] = n.down; vk[37] = n.left; vk[39] = n.right;
        vk[13] = n.cross;
        vk[27] = n.start;
        // right stick moves a virtual cursor; R1 taps at it
        if (abs(rx) > 8000 || abs(ry) > 8000) {
            cursorMode = true;
            curX += rx / 32768.f * 14.f; curY += ry / 32768.f * 14.f;
            curX = std::max(0.f, std::min((float)AW - 1, curX)); curY = std::max(0.f, std::min((float)AH - 1, curY));
            touchMove(-7, curX, curY);
            if (tch.empty() || tch[0].id == -7) { mx = (int)curX; my = (int)curY; }
        }
        if (n.r1 && !prevPad.r1) { cursorMode = true; touchDown(-7, curX, curY); }
        if (!n.r1 && prevPad.r1) touchUp(-7);
    }
}
void tapAt(int id, float x, float y) { touchDown(id, x, y); touchUp(id); }
void holdAt(int id, float x, float y, bool on) {
    bool has = false; for (auto& t : tch) if (t.id == id) has = true;
    if (on && !has) touchDown(id, x, y);
    else if (on) touchMove(id, x, y);
    else if (!on && has) touchUp(id);
}
bool cursorVisible() { return cursorMode; }
int cursorX() { return (int)curX; }
int cursorY() { return (int)curY; }
}  // namespace plat
namespace snd { void initSilent(); void advance(int ms); }
namespace plat { void loadScript(const char*); bool scriptStep(int64_t, bool&, std::string&); bool cursorVisible(); int cursorX(); int cursorY(); }

// ------------------------------------------------------------ button shortcuts
static Obj* findObj(Run* rh, const char* name, bool needVisible);
static int pendTap = 0; static float pendX = 0, pendY = 0;
static void panelCursorAfterStep(Run*) {}
static Obj* findObj(Run* rh, const char* name, bool needVisible) {
    for (Obj* o : rh->objects) if (!o->dead && o->def->name == name && (!needVisible || (o->visible && o->shown && o->blend < 250))) return o;
    return nullptr;
}
static bool objScreenCenter(Run* rh, Obj* o, float& x, float& y) {
    int x1, y1, x2, y2; rh->bbox(o, x1, y1, x2, y2);
    x = (x1 + x2) / 2.f - rh->winX; y = (y1 + y2) / 2.f - rh->winY;
    return x >= 0 && x < rh->app->w && y >= 0 && y < rh->app->h;
}
static bool tapObj(Run* rh, Obj* o) { float x, y; if (!o || !objScreenCenter(rh, o, x, y)) return false; plat::tapAt(-12, x, y); return true; }

static void controlButtons(Run* rh) {
    using namespace plat;
    auto pressed = [&](bool PadState::*b) { return pad_.*b && !(prevPad.*b); };
    (void)pressed;
    if (pendTap > 0 && --pendTap == 0) tapAt(-16, pendX, pendY);
    // ---- on-screen joystick (vents, 8-bit minigames): D-pad / left stick push it, X / O hold the fire buttons
    Obj* dpad = findObj(rh, "vjoy_dpad.Active", true);
    if (dpad) {
        int dx = (pad_.right ? 1 : 0) - (pad_.left ? 1 : 0), dy = (pad_.down ? 1 : 0) - (pad_.up ? 1 : 0);
        float cx, cy; objScreenCenter(rh, dpad, cx, cy);
        float r = std::max(40.f, rh->objWidth(dpad) * 0.35f);
        holdAt(-13, cx + dx * r, cy + dy * r, dx || dy);
        Obj* f1 = findObj(rh, "vjoy_fire1.Active", true); Obj* f2 = findObj(rh, "vjoy_fire2.Active", true);
        float fx, fy;
        if (f1 && objScreenCenter(rh, f1, fx, fy)) holdAt(-14, fx, fy, pad_.cross); else holdAt(-14, 0, 0, false);
        if (f2 && objScreenCenter(rh, f2, fx, fy)) holdAt(-15, fx, fy, pad_.circle); else holdAt(-15, 0, 0, false);
        return;
    }
    holdAt(-13, 0, 0, false); holdAt(-14, 0, 0, false); holdAt(-15, 0, 0, false);
    // ---- look around: the left stick (or D-pad) drags a virtual finger, like swiping on the screen
    static bool dragOn = false; static int dragGap = 0; static float dragX = 0, dragY = 0, ancX = 0, ancY = 0;
    float sx = pad_.lx, sy = pad_.ly;
    if (fabsf(sx) < 0.2f) sx = 0; if (fabsf(sy) < 0.2f) sy = 0;
    if (sx == 0 && sy == 0) { if (pad_.left) sx = -1; if (pad_.right) sx = 1; if (pad_.up) sy = -1; if (pad_.down) sy = 1; }
    if (dragGap > 0) { dragGap--; return; }
    if (sx == 0 && sy == 0) { if (dragOn) { holdAt(-20, dragX, dragY, false); dragOn = false; } return; }
    if (!dragOn) {
        ancX = rh->app->w * 0.5f; ancY = rh->app->h * 0.5f;
        Obj* look = findObj(rh, "olivier_HUDLook.Active", true);
        float lx2, ly2; if (look && objScreenCenter(rh, look, lx2, ly2)) { ancX = lx2; ancY = ly2; }
        dragX = ancX; dragY = ancY; dragOn = true;
        holdAt(-20, dragX, dragY, true);
        return;
    }
    const float speed = 14.f;   // app pixels per frame at full tilt
    dragX += sx * speed; dragY += sy * speed;
    if (fabsf(dragX - ancX) > 260 || fabsf(dragY - ancY) > 160) {   // finger ran out of room: lift it and start again
        holdAt(-20, dragX, dragY, false); dragOn = false; dragGap = 1; return;
    }
    holdAt(-20, dragX, dragY, true);
}

// ------------------------------------------------------------ drawing
namespace gfx { void beginCapture(int bg); void panorama(float fB); void warp(int effect, int dir, float a, float b); }
struct PerspInfo { int effect, dir; float a, b; };
bool perspInfo(Run* rh, Obj* o, PerspInfo& pi);   // ext.cpp
void Run::draw() {
    gfx::begin(fr ? fr->bg : 0);
    if (!fr) return;
    bool anyPersp = false;
    PerspInfo pi;
    if (!getenv("FNAF_NOPERSP"))
        for (Obj* o : objects) if (o->def->extKind == EK_PERSP && !o->dead && o->visible && o->shown && o->layer < (int)layerVisible.size() && layerVisible[o->layer] && perspInfo(this, o, pi)) { anyPersp = true; break; }
    if (anyPersp) gfx::beginCapture(fr->bg);
    std::vector<Obj*> sorted(objects.begin(), objects.end());
    std::stable_sort(sorted.begin(), sorted.end(), [](Obj* a, Obj* b) { return a->z < b->z; });
    for (size_t L = 0; L < fr->layers.size(); L++) {
        if (L < layerVisible.size() && !layerVisible[L]) continue;
        LayerDef& ld = fr->layers[L];
        float ox = (ld.options & 1) ? winX * ld.xCoef : (float)winX;
        float oy = (ld.options & 2) ? winY * ld.yCoef : (float)winY;
        for (auto& b : backdrops) {
            if (b.layer != (int)L) continue;
            const ImgInfo* bi = b.img >= 0 ? gfx::info(b.img) : nullptr;
            if (bi && b.type == 0 && (b.w > bi->w || b.h > bi->h)) {   // quick backdrop with a motif: tile it, clipped to its size
                for (int ty = 0; ty < b.h; ty += bi->h) for (int tx = 0; tx < b.w; tx += bi->w) {
                    float px = b.x - ox + tx, py = b.y - oy + ty;
                    if (px > app->w || py > app->h || px + bi->w < 0 || py + bi->h < 0) continue;
                    gfx::imagePart(b.img, px, py, std::min(bi->w, b.w - tx), std::min(bi->h, b.h - ty));
                }
            } else if (bi) gfx::image(b.img, b.x - ox + bi->hx, b.y - oy + bi->hy, 1, 1, 0, 255, 0xFFFFFF, false);
            else gfx::rect(b.x - (int)ox, b.y - (int)oy, b.w, b.h, b.color, 255);
        }
        for (Obj* o : sorted) {
            if (o->layer != (int)L || o->dead || !o->visible || !o->shown) continue;
            if (o->def->extKind == EK_PERSP) {
                if (anyPersp && perspInfo(this, o, pi)) gfx::warp(pi.effect, pi.dir, pi.a, pi.b);
                continue;
            }
            int op = 255 - o->blend;
            if (op <= 0) continue;
            bool indep = (o->def->oeFlags & 2048) != 0;
            float x = o->x - (indep ? 0 : ox), y = o->y - (indep ? 0 : oy);
            bool add = (o->ink & 0xFF) == 9;
            uint32_t rgb = 0xFFFFFF;
            if (o->ink & 0x1000) { uint32_t p = (uint32_t)o->inkParam; rgb = ((p & 0xFF) << 16) | (p & 0xFF00) | ((p >> 16) & 0xFF); }
            switch (o->type) {
                case 2:
                    if (o->img >= 0) gfx::image(o->img, x, y, o->scaleX, o->scaleY, o->angle, op, rgb, add);
                    break;
                case 3:
                    gfx::text(o->textFont, o->text, (int)x, (int)y, o->boxW, o->boxH, o->textColor, o->textFlags & 0xF, op);
                    if (o->def->name == "copyright.String")
                        gfx::text(o->textFont, "Ported to PS Vita by Nox", (int)x, (int)y - 64, o->boxW, o->boxH, o->textColor, o->textFlags & 0xF, op);
                    break;
                case 7: {
                    OIDef* d = o->def;
                    std::string s;
                    if (o->cval.t == Value::DBL) s = fmt_double(o->cval.d); else s = std::to_string(o->cval.getInt());
                    if (d->dtype == 1 && !d->cframes.empty()) {
                        int tw = 0, th = 0;
                        std::vector<int> imgs;
                        for (char ch : s) {
                            int idx = -1;
                            if (ch >= '0' && ch <= '9') idx = ch - '0'; else if (ch == '-') idx = 10; else if (ch == '+') idx = 11; else if (ch == '.') idx = 12; else if (ch == 'e') idx = 13;
                            if (idx >= 0 && idx < (int)d->cframes.size() && d->cframes[idx] >= 0) { imgs.push_back(d->cframes[idx]); auto* ii = gfx::info(d->cframes[idx]); if (ii) { tw += ii->w; th = std::max(th, ii->h); } }
                        }
                        float cx = x - tw;
                        for (int h : imgs) { auto* ii = gfx::info(h); if (!ii) continue; gfx::image(h, cx + ii->hx, y - th + ii->hy, 1, 1, 0, op, 0xFFFFFF, false); cx += ii->w; }
                    } else if (d->dtype == 4 && !d->cframes.empty()) {
                        int n = (int)d->cframes.size();
                        double v = o->cval.getDouble(), mn = o->cmin, mx = o->cmax;
                        int idx = mx > mn ? (int)((v - mn) * (n - 1) / (mx - mn) + 0.5) : 0;
                        idx = std::max(0, std::min(n - 1, idx));
                        if (d->cframes[idx] >= 0) gfx::image(d->cframes[idx], x, y, 1, 1, 0, op, 0xFFFFFF, false);
                    } else if (d->dtype == 2 || d->dtype == 3) {
                        double v = o->cval.getDouble(), mn = o->cmin, mx = o->cmax;
                        double f = mx > mn ? std::max(0.0, std::min(1.0, (v - mn) / (mx - mn))) : 0;
                        int w = o->boxW, h = o->boxH;
                        if (d->dtype == 3) gfx::rect((int)x - w, (int)y - h, (int)(w * f), h, d->cColor1, op);
                        else { int hh = (int)(h * f); gfx::rect((int)x - w, (int)y - hh, w, hh, d->cColor1, op); }
                    } else if (d->dtype == 5) {
                        gfx::text(d->font, s, (int)x - o->boxW, (int)y - o->boxH, o->boxW, o->boxH, d->cColor1, 2, op);
                    }
                    break;
                }
                default:
                    if (o->def->extKind == EK_KYSO) { if (o->img >= 0) gfx::image(o->img, x, y, o->scaleX, o->scaleY, o->angle, op, rgb, add); break; }
                    if (o->ext && o->ext->draws()) o->ext->draw(this);
                    break;
            }
        }
    }
    if (plat::cursorVisible()) {
        gfx::rect(plat::cursorX() - 6, plat::cursorY() - 1, 13, 3, 0xFFFFFF, 220);
        gfx::rect(plat::cursorX() - 1, plat::cursorY() - 6, 3, 13, 0xFFFFFF, 220);
    }
}

// ------------------------------------------------------------ main
void touchReset();

int main(int argc, char** argv) {
#ifdef __vita__
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);
    sceIoMkdir("ux0:data/fnafsl", 0777);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
    {   // game data: ux0:data/fnafsl/game/ (copied by the user), else inside the VPK
        FILE* t = fopen("ux0:data/fnafsl/game/game.ccn", "rb");
        if (t) { fclose(t); DATA_DIR_S = "ux0:data/fnafsl/game/"; }
    }
#else
    if (getenv("FNAF_DATA")) DATA_DIR_S = getenv("FNAF_DATA");
    if (getenv("FNAF_SAVE")) SAVE_DIR_S = getenv("FNAF_SAVE");
    if (getenv("FNAF_FONTS")) FONT_DIR_S = getenv("FNAF_FONTS");
#endif
    if (getenv("FNAF_HEADLESS")) { SDL_setenv("SDL_VIDEODRIVER", "dummy", 1); SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) < 0) { LOG("SDL init: %s\n", SDL_GetError()); return 1; }
    for (int i = 0; i < SDL_NumJoysticks(); i++) if (SDL_IsGameController(i)) { plat::pad = SDL_GameControllerOpen(i); break; }
    App* app = new App();
    if (!app->load(data_path("game.ccn"))) {
        LOG("load failed\n");
        gfx::init(1024, 768, 960, 544);
        for (int i = 0; i < 60 * 60 && !plat::quitRequested(); i++) {
            plat::pollInput();
            if (plat::pad_.start) break;
            gfx::begin(0);
            gfx::rect(0, 0, 1024, 768, 0, 255);
            namespace G = gfx;
            G::text(-1, "Game data not found.", 0, 300, 1024, 60, 0xFFFFFF, 1, 255);
            G::text(-1, "Copy the game folder to ux0:data/fnafsl/game/", 0, 370, 1024, 60, 0xCCCCCC, 1, 255);
            G::text(-1, "(see README). Press START to exit.", 0, 420, 1024, 60, 0x999999, 1, 255);
            G::end();
        }
        SDL_Quit();
#ifdef __vita__
        sceKernelExitProcess(0);
#endif
        return 1;
    }
    gApp = app;
    if (!gfx::init(app->w, app->h, 960, 544)) return 1;
    plat::AW = app->w; plat::AH = app->h;
    gfx::setFonts(&app->fonts);
    bool headless = getenv("FNAF_HEADLESS") != nullptr;
    if (!headless || getenv("FNAF_AUDIO")) snd::init(); else snd::initSilent();
    const char* scr = getenv("FNAF_SCRIPT");
    if (scr) plat::loadScript(scr);
    int startFrame = getenv("FNAF_FRAME") ? atoi(getenv("FNAF_FRAME")) : 0;
    Run* rh = new Run();
    rh->init(app);
    rh->startFrame(startFrame);
    uint64_t last = SDL_GetTicks64();
    int64_t simTime = 0;
    int frameMs = 1000 / std::max(1, app->frameRate);
    int maxMs = getenv("FNAF_RUNMS") ? atoi(getenv("FNAF_RUNMS")) : -1;
    while (!rh->quit) {
        plat::pollInput();
        if (plat::quitRequested()) break;
        int64_t dt;
        if (headless) dt = frameMs;
        else { uint64_t now = SDL_GetTicks64(); dt = (int64_t)(now - last); last = now; if (dt > 100) dt = 100; if (dt < 1) dt = 1; }
        simTime += dt;
        bool shot = false; std::string shotName;
        if (scr) { plat::prevPad = plat::pad_; plat::scriptStep(simTime, shot, shotName); }
        controlButtons(rh);
        rh->timerDelta = dt; rh->timer += dt;
        if (headless && !getenv("FNAF_AUDIO")) snd::advance((int)dt);
        uint64_t tp0 = SDL_GetPerformanceCounter();
        rh->step();
        uint64_t tp1 = SDL_GetPerformanceCounter();
        if (getenv("FNAF_PROF")) { static double acc = 0; static int n = 0; acc += (tp1 - tp0) * 1e6 / SDL_GetPerformanceFrequency(); if (++n == 30) { LOG("step avg %.0f us at t=%d winX=%d winY=%d\n", acc / n, (int)simTime, rh->winX, rh->winY); acc = 0; n = 0; } }
        panelCursorAfterStep(rh);
        if (rh->nextFrame >= 0 && !rh->quit) {
            int nf = rh->nextFrame;
            rh->endFrame();
            touchReset();
            if (nf >= (int)app->frameOffsets.size()) break;
            rh->startFrame(nf);
        }
        gfx::pump(12u << 20);
        rh->draw();
        if (shot && shotName == "DUMP") {
            for (Obj* o : rh->objects) { int a, b, c, d; rh->bbox(o, a, b, c, d); LOG("obj%s %s oi=%d t=%d pos=%d,%d box=%d,%d-%d,%d L%d vis=%d shown=%d img=%d anim=%d fr=%d blend=%d z=%d v0=%g v1=%g c=%g fl=%x\n", (o->mv && o->mv->type == 5) ? "[path]" : "", o->def->name.c_str(), o->oi, o->type, o->x, o->y, a, b, c, d, o->layer, o->visible, o->shown, o->img, o->raAnimOn, o->raAnimFrame, o->blend, o->z, o->values.size() > 0 ? o->values[0].getDouble() : 0.0, o->values.size() > 1 ? o->values[1].getDouble() : 0.0, o->cval.getDouble(), o->flags); }
            for (size_t i = 0; i < rh->gvals.size(); i++) if (rh->gvals[i].getDouble() != 0) LOG("g%d=%g ", (int)i, rh->gvals[i].getDouble());
            for (auto& kv : rh->grp) LOG("grp%d=%d ", kv.first, kv.second.active);
            LOG("\n");
            for (Obj* o : rh->objects) if (o->type == 7 && o->def->name == "play counter") LOG("pc dtype=%d n=%d min=%d max=%d box=%d,%d\n", o->def->dtype, (int)o->def->cframes.size(), o->cmin, o->cmax, o->boxW, o->boxH);
        } else if (shot) gfx::screenshot(shotName.c_str());
        gfx::end();
        if (maxMs >= 0 && simTime >= maxMs) break;
    }
    snd::shutdown();
    gfx::shutdown();
    SDL_Quit();
#ifdef __vita__
    sceKernelExitProcess(0);
#endif
    return 0;
}
