// FNaF Sister Location Vita port - extensions used by the game
#include "run.hpp"
#include <ctime>

namespace gfx { void measureSized(int size, bool bold, const std::string& s, int maxW, int& w, int& h); }

// ------------------------------------------------------------ helpers
static std::string paramStr(Run* rh, Evt& e, int i) { return i < (int)e.p.size() ? rh->evalStr(e.p[i]) : std::string(); }
static int paramInt(Run* rh, Evt& e, int i) { return i < (int)e.p.size() ? rh->evalInt(e.p[i]) : 0; }
static double paramDbl(Run* rh, Evt& e, int i) { return i < (int)e.p.size() ? rh->evalDbl(e.p[i]) : 0.0; }
static Value paramVal(Run* rh, Evt& e, int i) { return i < (int)e.p.size() && e.p[i].hasExp ? rh->evalExpr(e.p[i].exp) : Value(0); }

// ------------------------------------------------------------ Ini (kcini)
struct IniData {
    std::string file;
    std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> groups;
    bool dirty = false;
    std::vector<std::pair<std::string, std::string>>* group(const std::string& g, bool create) {
        for (auto& kv : groups) if (lower(kv.first) == lower(g)) return &kv.second;
        if (!create) return nullptr;
        groups.push_back({g, {}});
        return &groups.back().second;
    }
    std::string* item(const std::string& g, const std::string& i, bool create) {
        auto* gr = group(g, create); if (!gr) return nullptr;
        for (auto& kv : *gr) if (lower(kv.first) == lower(i)) return &kv.second;
        if (!create) return nullptr;
        gr->push_back({i, ""});
        return &gr->back().second;
    }
    void load() {
        groups.clear();
        if (file.empty()) return;
        FILE* f = fopen(save_path(file.c_str()).c_str(), "rb");
        if (!f) {   // files embedded in the game (subtitles, blueprint texts)
            std::string base = file; size_t sl = base.find_last_of("/\\"); if (sl != std::string::npos) base = base.substr(sl + 1);
            f = fopen(data_path(("files/" + base).c_str()).c_str(), "rb");
            if (f) LOG("ini: embedded file %s\n", base.c_str());
        }
        if (!f) return;
        char line[4096]; std::string cur;
        while (fgets(line, sizeof line, f)) {
            std::string s = line;
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
            if (s.empty()) continue;
            if (s[0] == '[') { size_t e = s.find(']'); cur = s.substr(1, e == std::string::npos ? std::string::npos : e - 1); group(cur, true); continue; }
            size_t eq = s.find('=');
            if (eq == std::string::npos) continue;
            *item(cur, s.substr(0, eq), true) = s.substr(eq + 1);
        }
        fclose(f);
    }
    void save() {
        if (!dirty || file.empty()) return;
        dirty = false;
        FILE* f = fopen(save_path(file.c_str()).c_str(), "wb");
        if (!f) { LOG("ini save failed %s\n", file.c_str()); return; }
        for (auto& g : groups) {
            fprintf(f, "[%s]\n", g.first.c_str());
            for (auto& kv : g.second) fprintf(f, "%s=%s\n", kv.first.c_str(), kv.second.c_str());
        }
        fclose(f);
    }
};
static std::map<std::string, IniData*> gIniFiles;   // shared by file name (like the INI cache)
static IniData* iniFor(const std::string& name) {
    std::string k = lower(name);
    auto it = gIniFiles.find(k);
    if (it != gIniFiles.end()) return it->second;
    IniData* d = new IniData(); d->file = name; d->load();
    gIniFiles[k] = d;
    return d;
}

static std::string valToStr(const Value& v) {
    if (v.t == Value::STR) return v.s;
    if (v.t == Value::INT) return std::to_string(v.i);
    return fmt_double(v.d);
}

struct ExtIni : ExtBase {
    IniData* ini = nullptr;
    IniData mem;
    std::string curGroup, curItem;
    IniData* d() { return ini ? ini : &mem; }
    void create(Run* rh) override {
        // flags + file name in ext data (unicode)
        auto& ed = ho->def->extData;
        std::string fn;
        if (ed.size() > 2) {
            for (size_t i = 2; i + 1 < ed.size(); i += 2) { uint16_t c = ed[i] | (ed[i + 1] << 8); if (!c) break; fn += (char)c; }
        }
        if (!fn.empty()) ini = iniFor(fn);
    }
    void endLoop(Run* rh) override { if (ini) ini->save(); }
    void destroy(Run* rh) override { if (ini) ini->save(); }
    void action(Run* rh, int num, Evt& e) override {
        switch (num) {
            case 0: curGroup = paramStr(rh, e, 0); break;
            case 1: curItem = paramStr(rh, e, 0); break;
            case 2: { auto* s = d()->item(curGroup, curItem, true); *s = valToStr(Value(paramInt(rh, e, 0))); d()->dirty = true; break; }
            case 5: { auto* s = d()->item(curGroup, curItem, true); *s = paramStr(rh, e, 0); d()->dirty = true; break; }
            case 6: { std::string fn = paramStr(rh, e, 0); if (ini) ini->save(); ini = fn.empty() ? nullptr : iniFor(fn); break; }
            case 7: { std::string it = paramStr(rh, e, 0); Value v = paramVal(rh, e, 1); *d()->item(curGroup, it, true) = valToStr(Value(v.getInt())); d()->dirty = true; break; }
            case 8: { std::string g = paramStr(rh, e, 0), it = paramStr(rh, e, 1); Value v = paramVal(rh, e, 2); *d()->item(g, it, true) = valToStr(Value(v.getInt())); d()->dirty = true; break; }
            case 9: { std::string it = paramStr(rh, e, 0), v = paramStr(rh, e, 1); *d()->item(curGroup, it, true) = v; d()->dirty = true; break; }
            case 10: { std::string g = paramStr(rh, e, 0), it = paramStr(rh, e, 1), v = paramStr(rh, e, 2); *d()->item(g, it, true) = v; d()->dirty = true; break; }
            case 11: case 12: {
                std::string g = num == 11 ? curGroup : paramStr(rh, e, 0), it = paramStr(rh, e, num == 11 ? 0 : 1);
                auto* gr = d()->group(g, false);
                if (gr) { for (size_t i = 0; i < gr->size(); i++) if (lower((*gr)[i].first) == lower(it)) { gr->erase(gr->begin() + i); break; } }
                d()->dirty = true; break;
            }
            case 13: {
                std::string g = paramStr(rh, e, 0);
                auto& G = d()->groups;
                for (size_t i = 0; i < G.size(); i++) if (lower(G[i].first) == lower(g)) { G.erase(G.begin() + i); break; }
                d()->dirty = true; break;
            }
            default: LOG("ini action %d\n", num); break;
        }
    }
    Value expression(Run* rh, int num) override {
        switch (num) {
            case 0: { auto* s = d()->item(curGroup, curItem, false); return Value(s ? atoi(s->c_str()) : 0); }
            case 1: { auto* s = d()->item(curGroup, curItem, false); return Value(s ? *s : std::string("")); }
            case 2: { std::string it = rh->nextParam().getString(); auto* s = d()->item(curGroup, it, false); return Value(s ? atoi(s->c_str()) : 0); }
            case 3: { std::string g = rh->nextParam().getString(); std::string it = rh->nextParam().getString(); auto* s = d()->item(g, it, false); return Value(s ? atoi(s->c_str()) : 0); }
            case 4: { std::string it = rh->nextParam().getString(); auto* s = d()->item(curGroup, it, false); return Value(s ? *s : std::string("")); }
            case 5: { std::string g = rh->nextParam().getString(); std::string it = rh->nextParam().getString(); auto* s = d()->item(g, it, false); return Value(s ? *s : std::string("")); }
        }
        return Value(0);
    }
};

// ------------------------------------------------------------ Multiple Touch
struct TouchSlot { bool active = false; int fid = -1; float x = 0, y = 0, sx = 0, sy = 0; };
static TouchSlot gTouch[10];
static int gLastNew = -1, gLastEnd = -1, gTouchCount = 0, gLastTouch = -1;
static int gNewLoop = -1, gEndLoop = -1;
static int gTouchFrameLoop = -1;

static int gTouchEvent = 0;   // 1 = new, 2 = end (this call)
void touchUpdate(Run* rh) {
    gTouchEvent = 0;
    if (gTouchFrameLoop == rh->totalLoops) return;
    gTouchFrameLoop = rh->totalLoops;
    // process at most one begin and one end per loop
    auto& ts = plat::touches();
    auto& nt = plat::newTouches();
    auto& et = plat::endedTouches();
    // update positions
    for (auto& t : ts) for (auto& s : gTouch) if (s.active && s.fid == t.id) { s.x = t.x + rh->winX; s.y = t.y + rh->winY; }
    if (!et.empty()) {
        int fid = et.front(); et.erase(et.begin());
        for (int i = 0; i < 10; i++) if (gTouch[i].active && gTouch[i].fid == fid) { gTouch[i].active = false; gLastEnd = i; gEndLoop = rh->loopCount; gTouchCount--; gTouchEvent = 2; if (getenv("FNAF_TOUCHLOG")) LOG("touch end slot %d loop %d\n", i, rh->loopCount); break; }
    } else if (!nt.empty()) {
        int fid = nt.front();
        bool still = false; float x = 0, y = 0;
        auto lp = plat::lastPos.find(fid); if (lp != plat::lastPos.end()) { x = lp->second.first; y = lp->second.second; }
        for (auto& t : ts) if (t.id == fid) { still = true; x = t.x; y = t.y; }
        nt.erase(nt.begin());
        for (int i = 0; i < 10; i++) if (!gTouch[i].active) {
            gTouch[i].active = true; gTouch[i].fid = fid; gTouch[i].x = gTouch[i].sx = x + rh->winX; gTouch[i].y = gTouch[i].sy = y + rh->winY;
            gLastNew = i; gLastTouch = i; gNewLoop = rh->loopCount; gTouchCount++; gTouchEvent = 1;
            if (!still) et.push_back(fid);   // quick tap: end next loop
            if (getenv("FNAF_TOUCHLOG")) LOG("touch new slot %d fid %d at %.0f,%.0f loop %d\n", i, fid, x, y, rh->loopCount);
            break;
        }
    }
}
void touchReset() { for (auto& s : gTouch) s = TouchSlot(); gLastNew = gLastEnd = gLastTouch = -1; gTouchCount = 0; gNewLoop = gEndLoop = -1; }

struct ExtMT : ExtBase {
    void handle(Run* rh) override {
        touchUpdate(rh);
        int ev = gTouchEvent;
        if (ev == 0) { if (gNewLoop == rh->loopCount) ev = 1; else if (gEndLoop == rh->loopCount) ev = 2; }
        if (ev == 1) { rh->fireExtTrigger(ho, 0); rh->fireExtTrigger(ho, 2); rh->fireExtTrigger(ho, 6); }
        else if (ev == 2) { rh->fireExtTrigger(ho, 1); rh->fireExtTrigger(ho, 3); }
    }
    bool under(Run* rh, Obj* o, int slot) {
        if (slot < 0 || slot >= 10 || !gTouch[slot].active) return false;
        return rh->pointIn(o, (int)gTouch[slot].x, (int)gTouch[slot].y);
    }
    bool selectUnder(Run* rh, short oi, int slot) {
        if (slot < 0 || slot >= 10 || !gTouch[slot].active) return false;
        return rh->filter(oi, false, [&](Obj* o) { int x1, y1, x2, y2; rh->bbox(o, x1, y1, x2, y2); int tx = (int)gTouch[slot].x, ty = (int)gTouch[slot].y; rh->layerAdjust(o, tx, ty); return tx >= x1 && tx < x2 && ty >= y1 && ty < y2; });
    }
    bool condition(Run* rh, int num, Evt& e) override {
        switch (num) {
            case 0: { int id = paramInt(rh, e, 0); return (id < 0 || gLastNew == id) && gNewLoop == rh->loopCount; }
            case 1: { int id = paramInt(rh, e, 0); return (id < 0 || gLastEnd == id) && gEndLoop == rh->loopCount; }
            case 2: return gNewLoop == rh->loopCount;
            case 3: return gEndLoop == rh->loopCount;
            case 5: { int id = paramInt(rh, e, 0); return id >= 0 && id < 10 && gTouch[id].active; }
            case 6: { if (gNewLoop != rh->loopCount) return false; return selectUnder(rh, e.p[0].oi, gLastNew); }
            case 7: { int id = paramInt(rh, e, 0); return selectUnder(rh, e.p[1].oi, id); }
            case 9: return false;
        }
        return false;
    }
    Value expression(Run* rh, int num) override {
        switch (num) {
            case 0: return Value(gTouchCount);
            case 1: return Value(gLastTouch);
            case 2: case 3: case 6: case 7: case 8: case 9: {
                int id = rh->nextParam().getInt();
                if (id < 0 || id >= 10) return Value(-1);
                TouchSlot& s = gTouch[id];
                if (num == 2) return Value((int)lroundf(s.x));
                if (num == 3) return Value((int)lroundf(s.y));
                if (num == 6) return Value((int)lroundf(s.sx));
                if (num == 7) return Value((int)lroundf(s.sy));
                if (num == 8) return Value((int)lroundf(s.x - s.sx));
                return Value((int)lroundf(s.y - s.sy));
            }
            case 4: return Value(gLastNew);
            case 5: return Value(gLastEnd);
        }
        return Value(0);
    }
};

// ------------------------------------------------------------ KYSO image sequence player
struct ExtKyso : ExtBase {
    std::vector<int> imgs;
    int mode = 0, flags = 0, speed = 0, backTo = 0;
    int counter = 0, inFrame = 0, frame = 0, repeat = 1;
    bool play = false, loop = false, endedNow = false;
    int endLoop_ = -1;
    void create(Run* rh) override {
        auto& d = ho->def->extData;
        Reader r(d.data(), d.size(), 0);
        if (d.size() < 20) return;
        int w = r.s16(), h = r.s16(); (void)w; (void)h;
        mode = r.s32(); flags = r.s32(); r.skip(4); speed = r.s32();
        if (ho->def->extVersion == 2) { backTo = r.s16(); r.s16(); }
        int n = r.s16();
        for (int i = 0; i < n && r.p + 2 <= d.size(); i++) imgs.push_back(r.s16());
        loop = (flags & 2) != 0; play = (flags & 1) != 0;
        if (!imgs.empty()) ho->setImage(imgs[0]);
        ho->rcSpeed = speed;
    }
    bool animStep(Run* rh) {
        int c = counter + speed;
        int f = inFrame;
        while (c > 100) {
            c -= 100; f++;
            if (f >= (int)imgs.size()) {
                f = backTo > 0 ? backTo - 1 : 0;
                if (repeat != 0) {
                    repeat--;
                    if (repeat == 0) {
                        frame = (int)imgs.size() - 1;
                        ho->setImage(imgs[frame]);
                        counter = c;
                        endLoop_ = rh->loopCount;
                        if (!loop) inFrame = f;
                        rh->fireExtTrigger(ho, 2);
                        return true;
                    }
                }
            }
        }
        if (f < 0) f = 0;
        counter = c;
        if (f < (int)imgs.size()) ho->setImage(imgs[f]);
        inFrame = f; frame = f;
        return false;
    }
    void handle(Run* rh) override {
        if (imgs.empty()) return;
        if (loop) repeat = 2;
        if (play && repeat > 0) {
            if (animStep(rh) && repeat == 0 && !loop) play = false;
        }
    }
    void action(Run* rh, int num, Evt& e) override {
        switch (num) {
            case 0: mode = paramInt(rh, e, 0); break;
            case 1: repeat = 1; counter = 0; inFrame = 0; play = true; break;
            case 2: repeat = 1; counter = 0; inFrame = 0; play = true; loop = true; break;
            case 3: repeat = 0; counter = 0; inFrame = 0; frame = 0; if (!imgs.empty()) ho->setImage(imgs[0]); play = false; loop = false; break;
            case 4: speed = std::max(0, std::min(100, paramInt(rh, e, 0))); break;
            case 5: break;   // preload custom: textures stream on demand
            case 6: { float s = (float)paramDbl(rh, e, 0); ho->scaleX = ho->scaleY = s; break; }
            case 7: ho->scaleX = (float)paramDbl(rh, e, 0); break;
            case 8: ho->scaleY = (float)paramDbl(rh, e, 0); break;
            case 9: ho->angle = (float)paramDbl(rh, e, 0); break;
            case 10: backTo = paramInt(rh, e, 0); break;
        }
    }
    bool condition(Run* rh, int num, Evt& e) override {
        switch (num) {
            case 1: return true;   // all loaded
            case 2: return endLoop_ == rh->loopCount;
            case 3: return play;
            case 4: return play;
        }
        return false;
    }
    Value expression(Run* rh, int num) override {
        switch (num) {
            case 1: return Value((int)imgs.size());
            case 2: return Value(frame);
            case 3: return Value((double)ho->scaleX);
            case 4: return Value((double)ho->scaleY);
            case 5: return Value((double)ho->angle);
        }
        return Value(0);
    }
};

// ------------------------------------------------------------ Calculate text rect
struct ExtCalcRect : ExtBase {
    int size = 12; bool bold = false; std::string text; int maxW = 10000; int w = 0, h = 0;
    void action(Run* rh, int num, Evt& e) override {
        switch (num) {
            case 0: paramStr(rh, e, 0); size = paramInt(rh, e, 1); bold = paramInt(rh, e, 2) != 0; break;
            case 1: text = paramStr(rh, e, 0); break;
            case 2: maxW = paramInt(rh, e, 0); break;
            case 3: gfx::measureSized(size, bold, text, maxW, w, h); break;
        }
    }
    Value expression(Run* rh, int num) override { return Value(num == 0 ? w : h); }
};

// ------------------------------------------------------------ Date & Time
struct ExtClock : ExtBase {
    Value expression(Run* rh, int num) override {
        time_t t = time(nullptr); struct tm* lt = localtime(&t);
        switch (num) {
            case 0: return Value(lt->tm_sec);
            case 1: return Value(lt->tm_min);
            case 2: return Value(lt->tm_hour);
            case 3: return Value(lt->tm_wday);
            case 5: return Value(lt->tm_mday);
            case 6: return Value(lt->tm_mon + 1);
            case 7: return Value(lt->tm_year + 1900);
        }
        return Value(0);
    }
};

// ------------------------------------------------------------ Layer object
struct ExtLayer : ExtBase {
    void action(Run* rh, int num, Evt& e) override {
        if (num == 31 || num == 32) {
            int l = paramInt(rh, e, 0) - 1;
            if (l >= 0 && l < (int)rh->layerVisible.size()) rh->layerVisible[l] = (num == 31);
        }
    }
};

// ------------------------------------------------------------ AndroidPlus / Android / misc
struct ExtAndroidPlus : ExtBase {
    Value expression(Run* rh, int num) override {
        switch (num) {
            case 4: case 37: return Value(rh->displayW);
            case 5: case 38: return Value(rh->displayH);
        }
        return Value(0);
    }
    bool condition(Run* rh, int num, Evt& e) override { return false; }
};
struct ExtAndroid : ExtBase {
    void action(Run* rh, int num, Evt& e) override {
        if (num == 6) plat::vibrate(paramInt(rh, e, 0));
    }
};
// Perspective object: warps what is drawn under it (panorama / perspective) and maps object positions through the warp
struct PerspSlot { Obj* obj = nullptr; bool useObj = false; int x = 0, y = 0, l = 0, t = 0, r = 0, b = 0; double sx = 1, sy = 1;
                   int mode = 0, px = 0, py = 0, pl = 0, pt = 0, pr = 0, pb = 0; double psx = 1, psy = 1; bool done = false; };
struct ExtPerspective : ExtBase {
    int effect = 0, dir = 0, zoom = 150, offset = 0, waves = 4, perspDir = 0, w = 0, h = 0;
    bool paused = false;
    std::map<int, PerspSlot> slots;
    void create(Run* rh) override {
        auto& d = ho->def->extData;
        Reader r(d.data(), d.size(), 0);
        if (d.size() >= 26) {
            r.skip(4); w = r.s16(); h = r.s16(); effect = r.u8(); dir = r.u8(); r.skip(2);
            zoom = r.s32(); offset = r.s32(); waves = r.s32(); perspDir = r.u8();
        } else if (d.size() >= 16) { int z; memcpy(&z, d.data() + 12, 4); zoom = z; }
        if (w <= 0) w = rh->app->w; if (h <= 0) h = rh->app->h;
        ho->boxW = w; ho->boxH = h;
    }
    // shader parameters, as the Android runtime sets them
    void params(float& a, float& b) const {
        if (effect == 0) { a = 0; b = dir == 0 ? (float)zoom / h : (float)zoom / w; return; }
        double s = dir == 0 ? (double)h / (h + zoom) : (double)w / (w + zoom);
        if (perspDir == 0) { a = (float)s; b = 1.f; } else { a = 1.f; b = (float)s; }
    }
    // how much the warp magnifies at normalized position (u, v) inside the object's rectangle
    double factor(double u, double v) const {
        float a, b; params(a, b);
        if (effect == 0) { double t = dir == 0 ? u : v; return 1.0 + sin(t * 3.1415) * b - b; }
        if (dir == 0) return a - (a - b) * u;
        return a - (a - b) * (1.0 - v);
    }
    bool screenRect(Run* rh, int& sx, int& sy) {
        bool indep = (ho->def->oeFlags & 2048) != 0;
        sx = ho->x - (indep ? 0 : rh->winX); sy = ho->y - (indep ? 0 : rh->winY);
        return true;
    }
    // frame position -> where it shows up after the warp
    void mapPoint(Run* rh, double fx, double fy, double& ox, double& oy, double& scx, double& scy) {
        int rx, ry; screenRect(rh, rx, ry);
        double x = fx - rh->winX - rx, y = fy - rh->winY - ry;
        double u = x / w, v = y / h;
        scx = scy = 1;
        if (effect != 0 && effect != 1) { ox = fx; oy = fy; return; }
        double f = factor(std::max(0.0, std::min(1.0, u)), std::max(0.0, std::min(1.0, v)));
        if (f < 0.02) f = 0.02;
        bool vertWarp = (effect == 0 && dir == 0) || (effect == 1 && dir == 0);   // rows squeezed per column
        if (vertWarp) { y = h / 2.0 + (y - h / 2.0) / f; scy = 1.0 / f; }
        else { x = w / 2.0 + (x - w / 2.0) / f; scx = 1.0 / f; }
        ox = x + rx + rh->winX; oy = y + ry + rh->winY;
    }
    void calc(Run* rh, PerspSlot& s, Obj* apply) {
        int x = s.x, y = s.y, l = s.l, t = s.t, r = s.r, b = s.b; double sx = s.sx, sy = s.sy;
        if (s.useObj && s.obj && !s.obj->dead) {
            x = s.obj->x; y = s.obj->y; rh->bboxRaw(s.obj, l, t, r, b); sx = s.obj->scaleX; sy = s.obj->scaleY;
        }
        double ox, oy, k1, k2, l2, t2, d1, d2, r2, b2;
        mapPoint(rh, x, y, ox, oy, k1, k2);
        mapPoint(rh, l, t, l2, t2, d1, d2);
        mapPoint(rh, r, b, r2, b2, d1, d2);
        s.px = (int)lround(ox); s.py = (int)lround(oy);
        s.pl = (int)lround(l2); s.pt = (int)lround(t2); s.pr = (int)lround(r2); s.pb = (int)lround(b2);
        s.psx = k1 * sx; s.psy = k2 * sy; s.done = true;
        if (apply && !apply->dead) {
            if (s.mode == 0 || s.mode == 2) { apply->x = s.px; apply->y = s.py; }
            if (s.mode == 1 || s.mode == 2) { apply->scaleX = (float)s.psx; apply->scaleY = (float)s.psy; }
        }
    }
    void action(Run* rh, int num, Evt& e) override {
        switch (num) {
            case 0: zoom = paramInt(rh, e, 0); break;
            case 1: effect = 0; break;
            case 2: effect = 1; break;
            case 3: effect = 2; break;
            case 4: effect = 3; break;
            case 5: waves = paramInt(rh, e, 0); break;
            case 6: offset = paramInt(rh, e, 0); break;
            case 7: dir = 0; break;
            case 8: dir = 1; break;
            case 9: perspDir = 0; break;
            case 10: perspDir = 1; break;
            case 12: w = paramInt(rh, e, 0); ho->boxW = w; break;
            case 13: h = paramInt(rh, e, 0); ho->boxH = h; break;
            case 18: paused = true; break;
            case 19: paused = false; break;
            case 21: {   // add object to a slot
                int sl = paramInt(rh, e, 0); PerspSlot s; s.useObj = true;
                s.obj = e.p.size() > 1 ? rh->firstSelected(e.p[1].oi) : nullptr;
                slots[sl] = s; break;
            }
            case 22: {   // add coordinates to a slot
                int sl = paramInt(rh, e, 0); PerspSlot s;
                s.x = paramInt(rh, e, 1); s.y = paramInt(rh, e, 2); s.l = paramInt(rh, e, 3); s.t = paramInt(rh, e, 4);
                s.r = paramInt(rh, e, 5); s.b = paramInt(rh, e, 6); s.sx = paramDbl(rh, e, 7); s.sy = paramDbl(rh, e, 8);
                slots[sl] = s; break;
            }
            case 23: slots.erase(paramInt(rh, e, 0)); break;
            case 24: { auto it = slots.find(paramInt(rh, e, 0)); if (it != slots.end()) it->second.done = false; break; }
            case 25: { auto it = slots.find(paramInt(rh, e, 0)); if (it != slots.end()) { it->second.mode = paramInt(rh, e, 1); calc(rh, it->second, nullptr); } break; }
            case 26: {
                int sl = paramInt(rh, e, 0); Obj* o = e.p.size() > 1 ? rh->firstSelected(e.p[1].oi) : nullptr;
                auto it = slots.find(sl); if (it != slots.end()) { it->second.mode = paramInt(rh, e, 2); calc(rh, it->second, o); }
                break;
            }
            default: break;
        }
    }
    bool condition(Run* rh, int num, Evt& e) override {
        if (num == 0) { auto it = slots.find(paramInt(rh, e, 0)); return it != slots.end() && it->second.done; }
        return false;
    }
    Value expression(Run* rh, int num) override {
        switch (num) {
            case 0: return Value(zoom);
            case 1: return Value(offset);
            case 2: return Value(waves);
            case 3: rh->nextParam(); return Value(0);
            case 4: return Value(w);
            case 5: return Value(h);
        }
        int sl = rh->nextParam().getInt();
        auto it = slots.find(sl);
        if (it == slots.end()) return (num == 10 || num == 11) ? Value(1.0) : Value(0);
        PerspSlot& s = it->second;
        switch (num) {
            case 6: return Value(s.px);
            case 7: return Value(s.py);
            case 8: return Value(s.pr - s.pl);
            case 9: return Value(s.pb - s.pt);
            case 10: return Value(s.psx);
            case 11: return Value(s.psy);
            case 12: return Value(s.pl);
            case 13: return Value(s.pt);
            case 14: return Value(s.pr);
            case 15: return Value(s.pb);
        }
        return Value(0);
    }
};
struct ExtNull : ExtBase {};
struct PerspInfo { int effect, dir; float a, b; };
// warp parameters of a visible Perspective object that covers the screen
bool perspInfo(Run* rh, Obj* o, PerspInfo& pi) {
    ExtPerspective* p = dynamic_cast<ExtPerspective*>(o->ext);
    if (!p || p->paused || (p->effect != 0 && p->effect != 1)) return false;
    int sx, sy; p->screenRect(rh, sx, sy);
    if (abs(sx) > 4 || abs(sy) > 4 || p->w < rh->app->w - 8 || p->h < rh->app->h - 8) return false;
    pi.effect = p->effect; pi.dir = p->dir; p->params(pi.a, pi.b);
    return true;
}

ExtBase* create_extension(Run* rh, Obj* o) {
    switch (o->def->extKind) {
        case EK_INI: return new ExtIni();
        case EK_MT: return new ExtMT();
        case EK_KYSO: return new ExtKyso();
        case EK_CALCRECT: return new ExtCalcRect();
        case EK_CLOCK: return new ExtClock();
        case EK_LAYER: return new ExtLayer();
        case EK_ANDROIDPLUS: return new ExtAndroidPlus();
        case EK_ANDROID: return new ExtAndroid();
        case EK_PERSP: return new ExtPerspective();
        default: return new ExtNull();
    }
}

static std::set<std::string> gSeen;
static void noteExt(Obj* o, const char* k, int num) {
    if (!getenv("FNAF_EXTLOG")) return;
    char b[128]; snprintf(b, sizeof b, "%s type=%d %s %d", o->def->name.c_str(), o->type, k, num);
    if (gSeen.insert(b).second) LOG("EXTUSE %s\n", b);
}
bool extCondition(Run* rh, Obj* o, int num, Evt& e) { noteExt(o, "cond", num); return o->ext->condition(rh, num, e); }
void extAction(Run* rh, Obj* o, int num, Evt& e) { noteExt(o, "act", num); o->ext->action(rh, num, e); }
Value extExpression(Run* rh, Obj* o, int num) { if (!o->ext) return Value(0); noteExt(o, "exp", num); return o->ext->expression(rh, num); }
