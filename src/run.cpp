// FNaF Sister Location Vita port - runtime core: frames, objects, selection, expressions, animation
#include "run.hpp"
#include <cstdarg>

Run* gRun = nullptr;

// ------------------------------------------------------------ value helpers
std::string lower(const std::string& s) { std::string r = s; for (auto& c : r) c = (char)tolower((unsigned char)c); return r; }
std::string fmt_double(double d) {
    char b[64];
    if (d == (double)(long long)d && fabs(d) < 1e15) { snprintf(b, sizeof b, "%.1f", d); }
    else snprintf(b, sizeof b, "%.10g", d);
    return b;
}
bool compareValues(const Value& a, const Value& b, int cmp) {
    if (a.t == Value::STR || b.t == Value::STR) {
        int c = a.getString().compare(b.getString());
        return compareInts(c < 0 ? -1 : (c > 0 ? 1 : 0), 0, cmp);
    }
    if (a.t == Value::INT && b.t == Value::INT) return compareInts(a.i, b.i, cmp);
    double x = a.getDouble(), y = b.getDouble();
    switch (cmp) {
        case 0: return x == y; case 1: return x != y; case 2: return x <= y;
        case 3: return x < y; case 4: return x >= y; case 5: return x > y;
    }
    return false;
}
static Value vAdd(const Value& a, const Value& b) {
    if (a.t == Value::STR || b.t == Value::STR) return Value(a.getString() + b.getString());
    if (a.t == Value::INT && b.t == Value::INT) return Value(a.i + b.i);
    return Value(a.getDouble() + b.getDouble());
}
static Value vSub(const Value& a, const Value& b) {
    if (a.t == Value::INT && b.t == Value::INT) return Value(a.i - b.i);
    return Value(a.getDouble() - b.getDouble());
}
static Value vMul(const Value& a, const Value& b) {
    if (a.t == Value::INT && b.t == Value::INT) return Value(a.i * b.i);
    return Value(a.getDouble() * b.getDouble());
}
static Value vDiv(const Value& a, const Value& b) {
    if (a.t == Value::INT && b.t == Value::INT) return Value(b.i == 0 ? 0 : a.i / b.i);
    double d = b.getDouble();
    return Value(d == 0 ? 0.0 : a.getDouble() / d);
}
static Value vMod(const Value& a, const Value& b) {
    if (a.t == Value::INT && b.t == Value::INT) return Value(b.i == 0 ? 0 : a.i % b.i);
    double d = b.getDouble();
    return Value(d == 0 ? 0.0 : fmod(a.getDouble(), d));
}
static Value vPow(const Value& a, const Value& b) {
    if (a.t == Value::INT && b.t == Value::INT) return Value((int)pow((double)a.i, (double)b.i));
    return Value(pow(a.getDouble(), b.getDouble()));
}

Value vAddPub(const Value& a, const Value& b) { return vAdd(a, b); }
Value vSubPub(const Value& a, const Value& b) { return vSub(a, b); }

// ------------------------------------------------------------ objects
void Obj::setImage(int h) {
    img = h;
    const ImgInfo* ii = gfx::info(h);
    if (ii) { imgW = ii->w; imgH = ii->h; hotX = ii->hx; hotY = ii->hy; }
}

bool Run::init(App* a) {
    app = a;
    gvals = app->globalValuesInit;
    gstrs = app->globalStringsInit;
    gRun = this;
    rndSeed = (uint32_t)now_ms();
    return true;
}

int Run::random(int n) {
    rndSeed = rndSeed * 214013u + 2531011u;
    uint32_t r = (rndSeed >> 16) & 0x7FFF;
    if (n <= 0) return 0;
    return (int)((r * (uint32_t)n) / 32768u);
}

OIL* Run::getOil(short oi) {
    auto it = oils.find(oi);
    if (it != oils.end()) return it->second;
    OIDef* d = app->oi(oi);
    if (!d) return nullptr;
    OIL* l = new OIL(); l->oi = oi; l->def = d;
    oils[oi] = l; oilList.push_back(l);
    return l;
}

void Run::collectOils(short oi, std::vector<OIL*>& out) {
    out.clear();
    if (oi >= 0) { OIL* l = getOil(oi); if (l) out.push_back(l); return; }
    auto it = qualCache.find(oi);
    if (it != qualCache.end()) { out = it->second; return; }
    int q = oi & 0x7FFF;
    for (auto& kv : app->ois) {
        OIDef* d = kv.second;
        if (d->type < 2) continue;
        for (int i = 0; i < 8; i++) if (d->quals[i] == q) { OIL* l = getOil(d->handle); if (l) out.push_back(l); break; }
    }
    qualCache[oi] = out;
}

Obj* Run::createObject(short oi, int x, int y, int layer, short hfii) {
    OIDef* d = app->oi(oi);
    if (!d || d->type < 2) return nullptr;
    Obj* o = new Obj();
    o->number = nextNumber++;
    o->oi = oi; o->type = d->type; o->def = d;
    o->oil = getOil(oi);
    o->x = x; o->y = y;
    o->layer = std::max(0, std::min(layer, (int)fr->layers.size() - 1));
    o->z = ++zCounter;
    o->visible = (d->flags2 & 8) != 0;
    o->createdLoop = loopCount;
    o->ink = d->ink; o->inkParam = d->inkParam;
    int eff = d->ink & 0xFFFF;
    if ((d->ink & 0xFF) == 1 && !(d->ink & 0x1000)) o->blend = std::min(255, std::max(0, d->inkParam * 2));
    if (d->ink & 0x1000) o->blend = 255 - (((uint32_t)d->inkParam >> 24) & 0xFF);
    (void)eff;
    for (int v : d->values) o->values.push_back(Value(v));
    o->strings = d->strings;
    if (d->flags2 & 128) o->flags = (uint32_t)d->vflags;
    switch (d->type) {
        case 2:
            if (d->anims && d->anims->nAnim > 0) {
                o->hasAnim = true;
                o->rcAnim = 0; o->rcSpeed = 0;
                if (!d->moves.empty()) selectMovement(o, 0);
                updateAnim(o, false);
            }
            break;
        case 3: {
            if (!d->texts.empty()) {
                o->text = d->texts[0].text; o->textColor = d->texts[0].color; o->textFont = d->texts[0].font; o->textFlags = d->texts[0].flags;
            }
            o->boxW = d->tcx; o->boxH = d->tcy;
            break;
        }
        case 7: {
            o->cval = Value(d->ctInit); o->cmin = d->ctMin; o->cmax = d->ctMax;
            o->boxW = d->ccx; o->boxH = d->ccy; o->textFont = d->font; o->textColor = d->cColor1;
            break;
        }
        default: break;
    }
    if (d->flags & 4) {   // global object: restore values from previous frame
        auto it = globals.find(oi);
        if (it != globals.end()) {
            size_t& k = globalsUsed[oi];
            if (k < it->second.size()) {
                GlobSave& g = it->second[k++];
                o->values = g.values; o->strings = g.strings; o->flags = g.flags;
                if (d->type == 7) o->cval = g.cval;
                if (d->type == 3) o->text = g.text;
            }
        }
    }
    objects.push_back(o);
    o->oil->objs.push_back(o);
    if (d->type >= 32) {
        o->ext = create_extension(this, o);
        if (o->ext) { o->ext->ho = o; o->ext->create(this); }
    }
    return o;
}

void Run::destroyObject(Obj* o) {
    if (o->dead) return;
    o->dead = true;
    destroyQueue.push_back(o);
}

void Run::flushDestroyed() {
    if (destroyQueue.empty()) return;
    for (Obj* o : destroyQueue) {
        if (o->ext) { o->ext->destroy(this); delete o->ext; o->ext = nullptr; }
        auto& v = o->oil->objs; v.erase(std::remove(v.begin(), v.end(), o), v.end());
        auto& s = o->oil->sel; s.erase(std::remove(s.begin(), s.end(), o), s.end());
        objects.erase(std::remove(objects.begin(), objects.end(), o), objects.end());
        for (auto& kv : forEachLists) { auto& f = kv.second; f.erase(std::remove(f.begin(), f.end(), o), f.end()); }
        for (auto& kv : forEachCur) if (kv.second == o) kv.second = nullptr;
        if (trigObj == o) trigObj = nullptr;
        if (trig2ndObj == o) trig2ndObj = nullptr;
        delete o;
    }
    destroyQueue.clear();
}

void Run::resortZ() {}

Value* Run::objValue(Obj* o, int idx) {
    if (idx < 0 || idx > 255) return nullptr;
    if ((int)o->values.size() <= idx) o->values.resize(idx + 1, Value(0));
    return &o->values[idx];
}
std::string* Run::objString(Obj* o, int idx) {
    if (idx < 0 || idx > 255) return nullptr;
    if ((int)o->strings.size() <= idx) o->strings.resize(idx + 1);
    return &o->strings[idx];
}
void Run::setCounter(Obj* o, const Value& v) {
    Value nv = v;
    if (o->cmin < o->cmax || o->cmin != 0 || o->cmax != 0) {
        double d = nv.getDouble();
        if (d < o->cmin) nv = Value(o->cmin);
        else if (d > o->cmax) nv = Value(o->cmax);
    }
    o->cval = nv;
}

// ------------------------------------------------------------ frames
bool isExtTrigger(int type, int num) {
    int k = gApp ? gApp->kindOf(type) : 0;
    if (k == EK_MT) return num == 0 || num == 1 || num == 2 || num == 3 || num == 4 || num == 6 || num == 8 || num == 10;
    if (k == EK_KYSO) return num == 0 || num == 1 || num == 2;
    return false;
}
static bool isTriggerCode(int code) {
    switch (code) {
        case (int)0xFFFAFFFC:   // ONEVENT (-6,-4)
            return true;
    }
    return false;
}

void Run::startFrame(int index) {
    LOG("== start frame %d\n", index);
    frameIndex = index;
    if (fr) { delete fr; fr = nullptr; }
    fr = new FrameDef();
    app->loadFrame(index, *fr);
    // reset state
    for (Obj* o : objects) { if (o->ext) { o->ext->destroy(this); delete o->ext; } delete o; }
    objects.clear(); destroyQueue.clear();
    for (OIL* l : oilList) delete l;
    oils.clear(); oilList.clear(); qualCache.clear();
    timer = 0; loopCount = 0; evtCount = 0; zCounter = 0; winX = 0; winY = 0;
    timerEvents.clear(); forEachLists.clear(); forEachCur.clear();
    loopIndex.clear(); loopStopped.clear();
    grp.clear(); topList.clear(); childLists.clear(); loopTriggers.clear();
    startTriggers.clear(); endTriggers.clear(); codeTriggers.clear();
    layerVisible.assign(fr->layers.size(), true);
    for (size_t i = 0; i < fr->layers.size(); i++) layerVisible[i] = (fr->layers[i].options & 16) != 0;
    trigObj = trig2ndObj = nullptr;
    if (fr->randomSeed >= 0) rndSeed = (uint32_t)fr->randomSeed;

    // ---- build group structure
    auto& G = fr->groups;
    int n = (int)G.size();
    groupOwner.assign(n, -1);
    std::vector<int> gstack;
    for (int i = 0; i < n; i++) {
        Group& g = G[i];
        if (g.c.empty()) continue;
        int c0 = g.c[0].code;
        if (c0 == (int)0xFFF6FFFF) {           // GROUP (-10,-1)
            int gid = g.c[0].p.empty() ? i : g.c[0].p[0].s2;
            GroupInfo gi; gi.start = i; gi.parent = gstack.empty() ? -1 : gstack.back();
            gi.active = g.c[0].p.empty() ? true : !(g.c[0].p[0].s1 & 1);
            grp[gid] = gi;
            groupOwner[i] = gi.parent;
            gstack.push_back(gid);
        } else if (c0 == (int)0xFFF5FFFF) {    // ENDGROUP (-11,-1)
            if (!gstack.empty()) { grp[gstack.back()].end = i; gstack.pop_back(); }
            groupOwner[i] = gstack.empty() ? -1 : gstack.back();
        } else {
            groupOwner[i] = gstack.empty() ? -1 : gstack.back();
        }
    }
    for (auto& kv : grp) if (kv.second.end < 0) kv.second.end = n - 1;
    for (auto& kv : grp) recomputeGroup(kv.first);
    // children: parse lists
    std::function<int(int, std::vector<int>&)> parseChildren = [&](int pos, std::vector<int>& out) -> int {
        while (pos < n) {
            Group& g = G[pos];
            bool term = !g.c.empty() && g.c[0].code == (int)0xFFD6FFFF && g.c.size() == 1;
            if (term && (g.flags & 0x8000)) return pos + 1;
            out.push_back(pos);
            int next = pos + 1;
            if (g.flags & 0x40) {
                std::vector<int> ch;
                next = parseChildren(pos + 1, ch);
                childLists[pos] = ch;
            }
            pos = next;
        }
        return pos;
    };
    for (int i = 0; i < n;) {
        Group& g = G[i];
        if (g.flags & 0x8000) { i++; continue; }   // stray child
        topList.push_back(i);
        if (g.flags & 0x40) {
            std::vector<int> ch;
            int next = parseChildren(i + 1, ch);
            childLists[i] = ch;
            i = next;
        } else i++;
    }
    // triggers from top list (and children are evaluated in place)
    std::vector<int> mainList;
    for (int gi : topList) {
        Group& g = G[gi];
        if (g.c.empty()) continue;
        int c0 = g.c[0].code;
        if (c0 == (int)0xFFF0FFFF) { int id = g.c[0].p.empty() ? 0 : g.c[0].p[0].s1; loopTriggers[id].push_back(gi); }
        else if (c0 == (int)0xFFFFFFFD) startTriggers.push_back(gi);
        else if (c0 == (int)0xFFFEFFFD) endTriggers.push_back(gi);
        else if (isTriggerCode(c0)) codeTriggers[c0].push_back(gi);
        else {
            short lo = (short)(c0 & 0xFFFF); short hi = (short)(c0 >> 16);
            // object triggers: anim end (-2), ext conditions of ext objects that are triggers (handled by ext)
            if (lo >= 2 && hi == -2) codeTriggers[(-2 << 16)].push_back(gi);
            else if (lo >= 2 && (hi == -20 || hi == -21)) codeTriggers[hi << 16].push_back(gi);
            else if (lo >= 2 && hi == -41) { /* foreach loop body */ }
            else if (lo >= 32 && hi <= -81 && isExtTrigger(lo, -hi - 81)) codeTriggers[c0].push_back(gi);
            else mainList.push_back(gi);
        }
    }
    topList = mainList;
    if (getenv("FNAF_GDUMP")) {
        for (int i = 0; i < n; i++) {
            bool inTop = std::find(topList.begin(), topList.end(), i) != topList.end();
            LOG("g#%d fl=%x c0=%08x own=%d top=%d nch=%d\n", i, G[i].flags, G[i].c.empty() ? 0 : G[i].c[0].code, groupOwner[i], inTop, childLists.count(i) ? (int)childLists[i].size() : -1);
        }
    }

    // ---- create frame objects
    // backdrops are drawn directly from LOs
    for (auto& lo : fr->los) {
        OIDef* d = app->oi(lo.oiHandle);
        if (!d || d->type < 2) continue;
        if (d->oeFlags & 131072) continue;   // don't create at start
        if (lo.parentType != 0) continue;
        createObject(lo.oiHandle, lo.x, lo.y, lo.layer, lo.handle);
    }
    {
        std::vector<int> imgs; collectFrameImages(imgs);
        gfx::preload(imgs);
    }
    backdrops.clear();
    for (auto& lo : fr->los) {
        OIDef* d = app->oi(lo.oiHandle);
        if (!d || d->type >= 2) continue;
        Bkd b; b.x = lo.x; b.y = lo.y; b.layer = lo.layer; b.obstacle = d->obstacle; b.type = d->type; b.oi = d->handle;
        b.img = -1; b.color = d->c1; b.w = d->bcx; b.h = d->bcy;
        if (d->type == 1 || (d->type == 0 && d->fill == 3)) {
            b.img = d->bimg;
            const ImgInfo* ii = gfx::info(b.img);
            if (ii && d->type == 1) { b.w = ii->w; b.h = ii->h; }   // quick backdrops keep their own size and tile the image
        }
        if (d->type == 0 && d->fill == 0 && b.img < 0) continue;
        backdrops.push_back(b);
    }
    nextFrame = -1;
}

static void addOiImages(App* app, short oi, std::set<int>& imgs) {
    OIDef* d = app->oi(oi); if (!d) return;
    if (d->anims) for (auto* a : d->anims->anims) if (a) for (auto* dir : a->dirs) if (dir) for (int f : dir->frames) imgs.insert(f);
    for (int f : d->cframes) if (f >= 0) imgs.insert(f);
    if (d->type <= 1 && d->bimg >= 0) imgs.insert(d->bimg);
    if (d->extKind == EK_KYSO && d->extData.size() > 20) {
        Reader r(d->extData.data(), d->extData.size(), 0);
        r.s16(); r.s16(); r.s32(); r.s32(); r.skip(4); r.s32();
        if (d->extVersion == 2) { r.s16(); r.s16(); }
        int n = r.s16();
        for (int i = 0; i < n && r.p + 2 <= d->extData.size(); i++) imgs.insert(r.s16());
    }
}
void Run::collectFrameImages(std::vector<int>& out) { collectFrameImagesOf(*fr, out); }
void Run::collectFrameImagesOf(FrameDef& fr_, std::vector<int>& out) {
    FrameDef* fr = &fr_;
    std::set<int> imgs;
    for (auto& lo : fr->los) addOiImages(app, lo.oiHandle, imgs);
    if (getenv("FNAF_IMGSTATS")) {
        std::set<short> seen;
        for (auto& lo : fr->los) {
            if (!seen.insert(lo.oiHandle).second) continue;
            std::set<int> one; addOiImages(app, lo.oiHandle, one);
            size_t b = 0; int t[4] = {0}; for (int h : one) { auto* ii = gfx::info(h); if (ii) { b += ii->sz; t[ii->tf & 3]++; } }
            if (b > 2000000) LOG("IMG %s n=%d %.1fMB tf1=%d tf2=%d tf3=%d\n", app->oi(lo.oiHandle)->name.c_str(), (int)one.size(), b / 1048576.0, t[1], t[2], t[3]);
        }
    }
    for (auto& g : fr->groups) for (auto& a : g.a) for (auto& p : a.p) if (p.code == 9) addOiImages(app, p.cdpOi, imgs);
    out.assign(imgs.begin(), imgs.end());
}

void Run::saveGlobals() {
    globalsUsed.clear();
    std::map<short, std::vector<GlobSave>> fresh;
    for (Obj* o : objects) {
        if (o->dead || !(o->def->flags & 4)) continue;
        GlobSave g; g.values = o->values; g.strings = o->strings; g.flags = o->flags; g.cval = o->cval; g.text = o->text;
        fresh[o->oi].push_back(g);
    }
    for (auto& kv : fresh) globals[kv.first] = kv.second;   // keep data of globals absent from this frame
}

void Run::endFrame() {
    saveGlobals();
    curTrigger = 1; runTrigger(endTriggers); curTrigger = 0;
    for (Obj* o : objects) if (o->ext) o->ext->endLoop(this);
}

void Run::recomputeGroup(int gid) {
    auto it = grp.find(gid);
    if (it == grp.end()) return;
    auto& G = fr->groups;
    for (int i = it->second.start; i <= it->second.end && i < (int)G.size(); i++) {
        // active only if all owning groups active
        int own = (i == it->second.start) ? it->second.parent : groupOwner[i];
        bool act = true;
        if (i != it->second.start) {
            for (int g2 = own; g2 >= 0; g2 = grp[g2].parent) if (!grp[g2].active) { act = false; break; }
        } else {
            for (int g2 = own; g2 >= 0; g2 = grp[g2].parent) if (!grp[g2].active) { act = false; break; }
        }
        bool was = !(G[i].flags & 0x4000);
        if (act) G[i].flags &= ~0x4000; else G[i].flags |= 0x4000;
        if (act && !was) { G[i].flags &= ~(1 | 2); G[i].inhibit = 0; }   // reset once / notalways
    }
}

void Run::activateGroup(int gid, bool on) {
    auto it = grp.find(gid);
    if (it == grp.end()) return;
    if (it->second.active == on) return;
    it->second.active = on;
    recomputeGroup(gid);
    if (on) {
        // reset "once" flags inside
        auto& G = fr->groups;
        for (int i = it->second.start; i <= it->second.end; i++) {
            G[i].flags &= ~1;
            for (auto& c : G[i].c) if (c.code == (int)0xFFF8FFFC || c.code == (int)0xFFF8FFFD) for (auto& p : c.p) if (p.code == 25) { p.i2 = 0; }
        }
    }
}

// ------------------------------------------------------------ selection
std::vector<Obj*>& Run::selected(OIL* l) {
    if (l->selStamp != evtCount) {
        l->selStamp = evtCount;
        l->sel.clear();
        for (Obj* o : l->objs) if (!o->dead) l->sel.push_back(o);
    }
    return l->sel;
}
void Run::selectAllOf(short oi) {
    std::vector<OIL*> ls; collectOils(oi, ls);
    for (OIL* l : ls) { l->selStamp = -1; selected(l); }
}
int Run::selCount(short oi) {
    std::vector<OIL*> ls; collectOils(oi, ls);
    int n = 0; for (OIL* l : ls) n += (int)selected(l).size();
    return n;
}
Obj* Run::firstSelected(short oi) {
    std::vector<OIL*> ls; collectOils(oi, ls);
    for (OIL* l : ls) { auto& s = selected(l); if (!s.empty()) return s[0]; }
    return nullptr;
}
void Run::setSelection(short oi, const std::vector<Obj*>& v) {
    std::vector<OIL*> ls; collectOils(oi, ls);
    for (OIL* l : ls) {
        l->selStamp = evtCount; l->sel.clear();
        for (Obj* o : v) if (o->oil == l) l->sel.push_back(o);
    }
}
// a created object joins the objects already created by the same event (Fusion: evt_AddCurrentObject)
void Run::addCreated(short oi, Obj* o) {
    OIL* l = o->oil;
    if (l->selStamp == evtCount && l->createdStamp == evtCount) { l->sel.push_back(o); return; }
    l->createdStamp = evtCount;
    setSelection(oi, {o});
}
Obj* Run::exprObject(short oi) {
    if (actionOn) {
        if (actObj && (actObj->oi == oi || (oi < 0 && actOil && [&]{ std::vector<OIL*> ls; collectOils(oi, ls); return std::find(ls.begin(), ls.end(), actOil) != ls.end(); }())))
            return actObj;
        std::vector<OIL*> ls; collectOils(oi, ls);
        std::vector<Obj*> all;
        for (OIL* l : ls) { auto& s = selected(l); all.insert(all.end(), s.begin(), s.end()); }
        if (all.empty()) {
            for (OIL* l : ls) for (Obj* o : l->objs) if (!o->dead) return o;
            return nullptr;
        }
        return all[actionLoopIdx % all.size()];
    }
    std::vector<OIL*> ls; collectOils(oi, ls);
    for (OIL* l : ls) {
        if (l->selStamp == evtCount) { if (!l->sel.empty()) return l->sel[0]; }
    }
    for (OIL* l : ls) for (Obj* o : l->objs) if (!o->dead) return o;
    return nullptr;
}

// ------------------------------------------------------------ expressions
Value Run::evalExpr(const Expr& e) {
    auto* saveT = toks; size_t saveK = tk;
    toks = &e.toks; tk = 0;
    Value v = getExpression();
    toks = saveT; tk = saveK;
    return v;
}
int Run::evalInt(Param& p) {
    if (!p.hasExp) return p.code == 10 || p.code == 11 || p.code == 3 || p.code == 50 ? p.s1 : p.i1;
    return evalExpr(p.exp).getInt();
}
double Run::evalDbl(Param& p) { if (!p.hasExp) return p.s1; return evalExpr(p.exp).getDouble(); }
std::string Run::evalStr(Param& p) {
    if (!p.hasExp) return p.str;
    Value v = evalExpr(p.exp);
    if (v.t == Value::STR) return v.s;
    if (v.t == Value::INT) return std::to_string(v.i);
    return fmt_double(v.d);
}

static inline bool isOperator(int code) { return code > 0 && code < 0x140000; }
static inline bool isOpToken(int code) { return code > 0 && (code & 0xFFFF) == 0; }   // binary operator (low word 0)

Value Run::getExpression() {
    // operator-precedence evaluation identical to the Fusion runtime
    std::vector<Value> vals; std::vector<int> ops;
    vals.push_back(evalToken());
    tk++;
    auto apply = [&]() {
        int op = ops.back(); ops.pop_back();
        Value b = vals.back(); vals.pop_back();
        Value& a = vals.back();
        switch (op >> 16) {
            case 2: a = vAdd(a, b); break;
            case 4: a = vSub(a, b); break;
            case 6: a = vMul(a, b); break;
            case 8: a = vDiv(a, b); break;
            case 10: a = vMod(a, b); break;
            case 12: a = vPow(a, b); break;
            case 14: a = Value(a.getInt() & b.getInt()); break;
            case 16: a = Value(a.getInt() | b.getInt()); break;
            case 18: a = Value(a.getInt() ^ b.getInt()); break;
        }
    };
    while (true) {
        int code = (*toks)[tk].code;
        if (!isOperator(code)) {
            while (!ops.empty()) apply();
            return vals.back();
        }
        while (!ops.empty() && code <= ops.back()) apply();
        ops.push_back(code);
        tk++;
        vals.push_back(evalToken());
        tk++;
    }
}

Value Run::nextParam() {
    tk++;
    return getExpression();
}

Value extExpression(Run* rh, Obj* o, int num);   // ext.cpp
Value sysExpression(Run* rh, const Tok& t, bool& handled);

Value Run::evalToken() {
    const Tok& t = (*toks)[tk];
    int code = t.code;
    short lo = (short)(code & 0xFFFF), hi = (short)(code >> 16);
    if (code == 0) return Value(0);
    if (code == 0x00040000) { // MINUS unary (op code 4 as operand)
        tk++; Value v = evalToken();
        if (v.t == Value::INT) v.i = -v.i; else if (v.t == Value::DBL) v.d = -v.d;
        return v;
    }
    if (lo == -1) {
        switch (hi) {
            case 0: return Value(t.iv);                 // LONG
            case 3: return Value(t.s);                  // STRING
            case 23: return Value(t.dv);                // DOUBLE
            case 24: return t.num >= 0 && t.num < (int)gvals.size() ? gvals[t.num] : Value(0);   // global value
            case 50: return t.num >= 0 && t.num < (int)gstrs.size() ? Value(gstrs[t.num]) : Value("");
            case -1: { tk++; Value v = getExpression(); return v; }   // ( ... )
            case 1: { Value v = nextParam(); return Value(random(v.getInt())); }
            case 4: {   // STR$
                Value v = nextParam();
                if (v.t == Value::INT) return Value(std::to_string(v.i));
                if (v.t == Value::DBL) return Value(fmt_double(v.d));
                return Value("");
            }
            case 5: {   // VAL
                Value v = nextParam(); std::string s = v.getString();
                if (s.find('.') != std::string::npos) return Value(atof(s.c_str()));
                return Value(atoi(s.c_str()));
            }
            case 22: { Value v = nextParam(); return Value((int)v.getString().size()); }
            case 10: { Value v = nextParam(); return Value(sin(v.getDouble() * M_PI / 180.0)); }
            case 11: { Value v = nextParam(); return Value(cos(v.getDouble() * M_PI / 180.0)); }
            case 29: { Value v = nextParam(); if (v.t == Value::INT) return Value(abs(v.i)); return Value(fabs(v.getDouble())); }
            case 42: { int r = nextParam().getInt(), g = nextParam().getInt(), b = nextParam().getInt(); return Value((r & 255) | ((g & 255) << 8) | ((b & 255) << 16)); }
            case 48: { Value v = nextParam(); if (v.t == Value::INT) return v; return Value((int)lround(v.getDouble())); }
            case 40: case 41: {  // MIN / MAX
                Value a = nextParam(); Value b = nextParam();
                bool mx = hi == 41;
                if (a.t == Value::DBL || b.t == Value::DBL) { double x = a.getDouble(), y = b.getDouble(); return Value(mx ? std::max(x, y) : std::min(x, y)); }
                return Value(mx ? std::max(a.getInt(), b.getInt()) : std::min(a.getInt(), b.getInt()));
            }
            case 46: { // loop index: the loop's id is the argument (optimized LoopIndex("name"))
                int id = t.num;
                if (tk + 1 < toks->size() && (*toks)[tk + 1].code != 0 && !isOpToken((*toks)[tk + 1].code) && (*toks)[tk + 1].code != (int)0xFFFEFFFF && (*toks)[tk + 1].code != (int)0xFFFDFFFF)
                    id = nextParam().getInt();
                return Value(loopIndex.count(id) ? loopIndex[id] : 0);
            }
            case 47: return Value(std::string("\r\n"));
            case 59: { Value a = nextParam(); Value b = nextParam(); return Value(atan2(a.getDouble(), b.getDouble()) * 180.0 / M_PI); }
            case 60: return Value(0);
            case 61: return Value(std::string(""));
            case 62: {
                Value a = nextParam(), b = nextParam(), c = nextParam(), d = nextParam();
                double dx = c.getDouble() - a.getDouble(), dy = d.getDouble() - b.getDouble();
                return Value(sqrt(dx * dx + dy * dy));
            }
            default: break;
        }
    }
    bool handled = false;
    Value v = sysExpression(this, t, handled);
    if (handled) return v;
    if (lo >= 2 || lo == -7) {
        Obj* o = exprObject(t.oi);
        // common object expressions
        if (lo < 32 || hi < 80) {
            switch (hi) {
                case 1: return Value(o ? o->y : 0);
                case 2: return Value(o ? o->raAnimFrame : 0);
                case 6: return Value(o ? o->rcDir : 0);
                case 3: return Value(o ? (o->bullet ? (int)o->bulletSpeed : (o->mv && o->mv->type == 5 ? o->mtSpeed : o->mvSpeed)) : 0);
                case 15: { std::vector<OIL*> ls; collectOils(t.oi, ls); int n = 0; for (OIL* l : ls) for (Obj* x : l->objs) if (!x->dead) n++; return Value(n); }
                case 18: return Value(o ? o->mvIndex : 0);
                case 23: return Value(o ? o->layer + 1 : 0);
                case 25: case 26: {
                    if (!o) return Value(0);
                    const ImgInfo* ii = o->img >= 0 ? gfx::info(o->img) : nullptr;
                    if (!ii) return Value(hi == 25 ? o->x : o->y);
                    return Value(hi == 25 ? o->x + (int)lroundf((ii->ax - ii->hx) * o->scaleX) : o->y + (int)lroundf((ii->ay - ii->hy) * o->scaleY));
                }
                case 7: { if (!o) return Value(0); int a, b, c, d; bbox(o, a, b, c, d); return Value(a); }
                case 8: { if (!o) return Value(0); int a, b, c, d; bbox(o, a, b, c, d); return Value(c); }
                case 9: { if (!o) return Value(0); int a, b, c, d; bbox(o, a, b, c, d); return Value(b); }
                case 10: { if (!o) return Value(0); int a, b, c, d; bbox(o, a, b, c, d); return Value(d); }
                case 11: return Value(o ? o->x : 0);
                case 12: return Value(o ? o->number : 0);
                case 14: return Value(o ? o->raAnimOn : 0);
                case 16: { if (!o) return Value(0); Value* p = objValue(o, t.num); return p ? *p : Value(0); }
                case 19: { if (!o) return Value(""); std::string* s = objString(o, t.num); return Value(s ? *s : std::string("")); }
                case 20: return Value(std::string("Arial"));
                case 21: return Value(o ? 12 : 0);
                case 27: return Value(o ? o->blend : 0);
                case 30: { Value i = nextParam(); if (!o) return Value(0); Value* p = objValue(o, i.getInt()); return p ? *p : Value(0); }
                case 31: { Value i = nextParam(); if (!o) return Value(""); std::string* s = objString(o, i.getInt()); return Value(s ? *s : std::string("")); }
                case 40: return Value(o ? objWidth(o) : 0);
                case 41: return Value(o ? objHeight(o) : 0);
                default: break;
            }
        }
        if (lo == 2 && hi == 81) return Value((double)(o ? o->scaleX : 1));
        if (lo == 2 && hi == 82) return Value((double)(o ? o->scaleY : 1));
        if (lo == 2 && hi == 83) return Value((double)(o ? o->angle : 0));
        if (lo == 3) {   // string object
            if (hi == 81) return Value(o ? o->text : std::string(""));
            if (hi == 82) {
                Value i = nextParam(); if (!o) return Value("");
                int k = i.getInt(); auto& T = o->def->texts;
                if (k < 0) return Value(o->text);
                if (T.empty()) return Value("");
                if (k >= (int)T.size()) k = (int)T.size() - 1;
                return Value(T[k].text);
            }
            if (hi == 80) return Value(o ? o->textCur : 0);
        }
        if (lo == 7) {   // counter
            if (hi == 80) return o ? o->cval : Value(0);
            if (hi == 81) return Value(o ? o->cmin : 0);
            if (hi == 82) return Value(o ? o->cmax : 0);
        }
        if (lo >= 32) {
            Value r = o ? extExpression(this, o, hi - 80) : Value(0);
            // arguments the extension did not read (unknown expression, or no object): skip them.
            // After a value only an operator, ')', ',' or the end can follow, so anything else starts an argument list.
            auto starts = [&](int c) { return !(c == 0 || isOpToken(c) || c == (int)0xFFFEFFFF || c == (int)0xFFFDFFFF); };
            if (tk + 1 < toks->size() && starts((*toks)[tk + 1].code)) {
                do { nextParam(); } while (tk < toks->size() && (*toks)[tk].code == (int)0xFFFDFFFF);
            }
            return r;
        }
    }
    LOG("unknown expression token %d/%d\n", lo, hi);
    if (getenv("FNAF_EXPDBG")) { std::string d; for (auto& t2 : *toks) { char b[48]; snprintf(b, sizeof b, "(%d,%d) ", (short)(t2.code & 0xFFFF), (short)(t2.code >> 16)); d += b; } LOG("  expr: %s at %d\n", d.c_str(), (int)tk); }
    return Value(0);
}

// ------------------------------------------------------------ geometry
int Run::objWidth(Obj* o) {
    if (o->type == 2 || o->type >= 32) { if (o->img >= 0) return (int)(o->imgW * fabsf(o->scaleX)); return o->boxW; }
    return o->boxW;
}
int Run::objHeight(Obj* o) {
    if (o->type == 2 || o->type >= 32) { if (o->img >= 0) return (int)(o->imgH * fabsf(o->scaleY)); return o->boxH; }
    return o->boxH;
}
void Run::bbox(Obj* o, int& x1, int& y1, int& x2, int& y2) {
    bboxRaw(o, x1, y1, x2, y2);
    if (o->def->oeFlags & 2048) { x1 += winX; x2 += winX; y1 += winY; y2 += winY; }
}
void Run::bboxRaw(Obj* o, int& x1, int& y1, int& x2, int& y2) {
    if ((o->type == 2 || o->type >= 32) && o->img >= 0) {
        float sx = o->scaleX, sy = o->scaleY;
        float l = o->x - o->hotX * sx, r = l + o->imgW * sx;
        float t = o->y - o->hotY * sy, b = t + o->imgH * sy;
        if (l > r) std::swap(l, r);
        if (t > b) std::swap(t, b);
        if (o->angle != 0) {
            // rotate corners around hotspot
            float a = -o->angle * (float)M_PI / 180.f, c = cosf(a), s = sinf(a);
            float xs[4] = {l, r, r, l}, ys[4] = {t, t, b, b};
            float mnx = 1e9f, mny = 1e9f, mxx = -1e9f, mxy = -1e9f;
            for (int i = 0; i < 4; i++) {
                float dx = xs[i] - o->x, dy = ys[i] - o->y;
                float nx = o->x + dx * c - dy * s, ny = o->y + dx * s + dy * c;
                mnx = std::min(mnx, nx); mxx = std::max(mxx, nx); mny = std::min(mny, ny); mxy = std::max(mxy, ny);
            }
            l = mnx; r = mxx; t = mny; b = mxy;
        }
        x1 = (int)floorf(l); y1 = (int)floorf(t); x2 = (int)floorf(r); y2 = (int)floorf(b);
        return;
    }
    if (o->type == 3) {
        int w = o->boxW, h = o->boxH;
        x1 = o->x; y1 = o->y; x2 = o->x + w; y2 = o->y + h; return;
    }
    x1 = o->x; y1 = o->y; x2 = o->x + o->boxW; y2 = o->y + o->boxH;
}
bool Run::collide(Obj* a, Obj* b) {
    if (a == b || a->dead || b->dead) return false;
    if (a->layer != b->layer) return false;
    int ax1, ay1, ax2, ay2, bx1, by1, bx2, by2;
    bbox(a, ax1, ay1, ax2, ay2); bbox(b, bx1, by1, bx2, by2);
    if (ax2 <= bx1 || bx2 <= ax1 || ay2 <= by1 || by2 <= ay1) return false;
    // fine (mask) collision, like Fusion's default for actives
    auto fine = [](Obj* o) { return (o->type == 2 || o->def->extKind == EK_KYSO) && o->img >= 0 && o->angle == 0 && o->scaleX != 0 && o->scaleY != 0 && !(o->def->flags2 & 4); };
    bool fa = fine(a), fb = fine(b);
    if (!fa && !fb) return true;
    int x1 = std::max(ax1, bx1), x2 = std::min(ax2, bx2), y1 = std::max(ay1, by1), y2 = std::min(ay2, by2);
    int aox = a->x + ((a->def->oeFlags & 2048) ? winX : 0), aoy = a->y + ((a->def->oeFlags & 2048) ? winY : 0);
    int box_ = b->x + ((b->def->oeFlags & 2048) ? winX : 0), boy = b->y + ((b->def->oeFlags & 2048) ? winY : 0);
    int step = ((x2 - x1) * (y2 - y1) > 40000) ? 2 : 1;
    for (int y = y1; y < y2; y += step) for (int x = x1; x < x2; x += step) {
        if (fa) { int lx = (int)floorf((x - aox) / a->scaleX + a->hotX), ly = (int)floorf((y - aoy) / a->scaleY + a->hotY); if (!gfx::alphaAt(a->img, lx, ly)) continue; }
        if (fb) { int lx = (int)floorf((x - box_) / b->scaleX + b->hotX), ly = (int)floorf((y - boy) / b->scaleY + b->hotY); if (!gfx::alphaAt(b->img, lx, ly)) continue; }
        return true;
    }
    return false;
}
void Run::layerAdjust(Obj* o, int& px, int& py) {
    if (o->def->oeFlags & 2048) return;
    if (o->layer < 0 || o->layer >= (int)fr->layers.size()) return;
    LayerDef& ld = fr->layers[o->layer];
    if (ld.options & 1) px -= (int)lroundf(winX * (1.0f - ld.xCoef));
    if (ld.options & 2) py -= (int)lroundf(winY * (1.0f - ld.yCoef));
}
bool Run::pointIn(Obj* o, int px, int py) {
    layerAdjust(o, px, py);
    int x1, y1, x2, y2; bbox(o, x1, y1, x2, y2);
    if (px < x1 || px >= x2 || py < y1 || py >= y2) return false;
    if ((o->type == 2) && o->img >= 0 && o->angle == 0 && o->scaleX != 0 && o->scaleY != 0) {
        int ox = o->x + ((o->def->oeFlags & 2048) ? winX : 0), oy = o->y + ((o->def->oeFlags & 2048) ? winY : 0);
        int lx = (int)((px - ox) / o->scaleX + o->hotX), ly = (int)((py - oy) / o->scaleY + o->hotY);
        return gfx::alphaAt(o->img, lx, ly);
    }
    return true;
}

// ------------------------------------------------------------ animation (port of CRAni.animIn)
void Run::updateAnim(Obj* o, bool advance) {
    if (!o->hasAnim) return;
    AnimHeader* ah = o->def->anims;
    int speed = o->rcSpeed;
    int anim = o->rcAnim;
    if (o->raAnimSpeedForced) speed = o->raAnimSpeedForced - 1;
    if (anim == 1) { if (speed == 0) anim = 0; if (speed >= 75) anim = 2; }
    if (o->raAnimForced) anim = o->raAnimForced - 1;
    if (anim != o->raAnimOn) {
        o->raAnimOn = anim;
        int a = anim;
        if (a >= ah->nAnim) a = ah->nAnim - 1;
        // pick existing anim (Fusion fills missing ones at load time)
        Anim* an = (a >= 0 && a < (int)ah->anims.size()) ? ah->anims[a] : nullptr;
        if (!an) { for (auto* x : ah->anims) if (x) { an = x; break; } }
        if (an != o->raAnimOffset) {
            o->raAnimOffset = an; o->raAnimDir = -1; o->raAnimFrame = 0;
            if (!(o->def->oeFlags & 1048576)) o->raAnimCounter = 0;
        }
    }
    if (!o->raAnimOffset) return;
    int dir = o->rcDir % 32; if (dir < 0) dir += 32;
    if (o->raAnimDirForced) dir = o->raAnimDirForced - 1;
    if (o->raAnimDir != dir) {
        o->raAnimDir = dir;
        AnimDir* ad = o->raAnimOffset->dirs[dir];
        if (!ad) {
            // nearest existing direction
            int best = -1, bd = 99;
            for (int k = 0; k < 32; k++) if (o->raAnimOffset->dirs[k]) {
                int d = abs(k - dir); d = std::min(d, 32 - d);
                if (d < bd) { bd = d; best = k; }
            }
            ad = best >= 0 ? o->raAnimOffset->dirs[best] : nullptr;
        } else o->raAnimPreviousDir = dir;
        if (!ad) return;
        if (o->raAnimDirOffset != ad) {
            o->raAnimDirOffset = ad;
            o->raAnimRepeat = ad->repeat; o->raAnimRepeatLoop = ad->repeatFrame;
            if (ad->minSpeed != o->raAnimMinSpeed || ad->maxSpeed != o->raAnimMaxSpeed) {
                o->raAnimMinSpeed = ad->minSpeed; o->raAnimMaxSpeed = ad->maxSpeed;
                o->raAnimDeltaSpeed = ad->maxSpeed - ad->minSpeed; o->raAnimDelta = ad->minSpeed; o->raAnimSpeed = -1;
            }
            int nf = (int)ad->frames.size();
            o->raAnimNumberOfFrame = nf;
            if (o->raAnimFrameForced && o->raAnimFrameForced - 1 >= nf) o->raAnimFrameForced = 0;
            if (o->raAnimFrame >= nf) o->raAnimFrame = 0;
            if (!o->raAnimStopped && nf > 0) o->setImage(ad->frames[o->raAnimFrame]);
            if (o->raAnimNumberOfFrame == 1) {
                if (o->raAnimMinSpeed == 0) o->raAnimNumberOfFrame = 0;
                return;
            }
        }
    }
    if (!advance && o->raAnimFrameForced == 0) return;
    if (o->raAnimNumberOfFrame == 0 && o->raAnimFrameForced == 0) return;   // a forced frame applies even to a stopped animation
    AnimDir* ad = o->raAnimDirOffset;
    if (!ad || ad->frames.empty()) return;
    int dspeed = o->raAnimDeltaSpeed;
    if (speed != o->raAnimSpeed) {
        o->raAnimSpeed = speed;
        if (dspeed == 0) {
            o->raAnimDelta = o->raAnimMinSpeed;
            if (o->raAnimSpeedForced) o->raAnimDelta = o->raAnimSpeedForced - 1;
        } else {
            int r = o->rcMaxSpeed - o->rcMinSpeed;
            if (r != 0) o->raAnimDelta = std::min(dspeed * speed / r + o->raAnimMinSpeed, o->raAnimMaxSpeed);
            else if (o->raAnimSpeedForced) o->raAnimDelta = std::min(dspeed * speed / 100 + o->raAnimMinSpeed, o->raAnimMaxSpeed);
            else o->raAnimDelta = dspeed / 2 + o->raAnimMinSpeed;
        }
    }
    int frame;
    if (o->raAnimFrameForced == 0) {
        int delta = o->raAnimDelta;
        if (delta == 0 || o->raAnimStopped) return;
        int counter = o->raAnimCounter + delta;
        frame = o->raAnimFrame;
        while (counter > 100) {
            counter -= 100;
            frame++;
            if (frame >= o->raAnimNumberOfFrame) {
                frame = o->raAnimRepeatLoop;
                if (o->raAnimRepeat != 0) {
                    o->raAnimRepeat--;
                    if (o->raAnimRepeat == 0) {
                        o->raAnimFrame = std::max(0, o->raAnimNumberOfFrame - 1);
                        o->raAnimNumberOfFrame = 0;
                        if (o->raAnimForced) { o->raAnimForced = 0; o->raAnimDirForced = 0; o->raAnimSpeedForced = 0; }
                        if (o->raAnimFrame < (int)ad->frames.size()) o->setImage(ad->frames[o->raAnimFrame]);
                        o->raAnimCounter = counter;
                        fireObjectTrigger((-2 << 16) | (o->type & 0xFFFF), o, o->raAnimOn);
                        return;
                    }
                }
            }
        }
        o->raAnimCounter = counter;
    } else frame = o->raAnimFrameForced - 1;
    if (frame >= (int)ad->frames.size()) frame = (int)ad->frames.size() - 1;
    if (frame < 0) frame = 0;
    o->raAnimFrame = frame;
    o->setImage(ad->frames[frame]);
}

void Run::animate(Obj* o) { updateAnim(o, true); }

// ------------------------------------------------------------ path movement (port of CMovePath)
void Run::pathGo(Obj* o, int i) {
    MoveDef* m = o->mv;
    if (i >= (int)m->steps.size()) { pathStop(o); return; }
    PathStep& st = m->steps[i];
    o->pathStep = i;
    o->mtPause = st.pause;
    o->mtCos = st.cosinus; o->mtSin = st.sinus;
    o->mtXO = o->x; o->mtYO = o->y; o->mtXD = o->x + st.dx; o->mtYD = o->y + st.dy;
    o->rcDir = st.dir;
    o->mtLen = st.length;
    int sp = st.speed;
    if (o->mtPause) { o->mtPause *= 20; sp |= 32768; o->mtStopSpeed = sp; }
    if (o->mtStopSpeed) sp = 0;
    o->mtSpeed = sp & 255;
    o->mtCalc = 0;
}
void Run::pathStop(Obj* o) { if (!o->mtStopSpeed) o->mtStopSpeed = o->mtSpeed | 32768; o->mtSpeed = 0; }
void Run::pathStart(Obj* o) { if (o->mtStopSpeed & 32768) { o->mtSpeed = o->mtStopSpeed & 32767; o->mtPause = 0; o->mtStopSpeed = 0; } }

static int dirFromMask(Run* rh, int mask) {
    if (mask == 0) return 0;
    int ds[32], n = 0;
    for (int k = 0; k < 32; k++) if ((mask >> k) & 1) ds[n++] = k;
    return n == 1 ? ds[0] : ds[rh->random(n)];
}
void Run::selectMovement(Obj* o, int n) {
    OIDef* d = o->def;
    if (d->moves.empty() || n < 0 || n >= (int)d->moves.size()) return;
    o->mvIndex = n; o->mv = &d->moves[n]; o->mvType = o->mv->type; o->bullet = false;
    o->rcDir = dirFromMask(this, o->mv->dirAtStart);
    o->mtSpeed = o->mtStopSpeed = o->mtPause = 0;
    if (o->mv->type == 5 && !o->mv->steps.empty()) {
        o->mtXS = o->x; o->mtYS = o->y; o->mvStopped = false;
        pathGo(o, 0);
        if (!o->mv->moveAtStart) pathStop(o);
    } else if (o->mv->type == 4) {
        o->mvSpeed = o->mv->mbSpeed; o->mvStopped = !o->mv->moveAtStart; o->fx = o->x; o->fy = o->y;
    } else { o->mvStopped = true; o->mvSpeed = 0; }
    if (o->hasAnim) updateAnim(o, false);
}
void Run::shoot(Obj* o, Param& p) {
    int x, y, l, d;
    x = p.posX; y = p.posY; d = p.posDir;
    if (p.posParent != -1) {
        x += o->x; y += o->y;
        if (o->def->oeFlags & 2048) { x += winX; y += winY; }
        OIDef* cd = app->oi(p.cdpOi); if (cd && (cd->oeFlags & 2048)) { x -= winX; y -= winY; }
    }
    Obj* b = createObject(p.cdpOi, x, y, o->layer, p.cdpHFII);
    if (!b) return;
    b->rcDir = (p.posFlags & 2) ? o->rcDir : dirFromMask(this, d);
    b->bullet = true; b->bulletSpeed = p.shtSpeed; b->fx = b->x; b->fy = b->y; b->mvStopped = false;
    if (b->hasAnim) updateAnim(b, false);
    addCreated(p.cdpOi, b);
}

void Run::moveObjects() {
    double tf = timerDelta / (1000.0 / 60.0);
    for (size_t k = 0; k < objects.size(); k++) {
        Obj* o = objects[k];
        if (o->dead) continue;
        if (o->bullet || (o->mv && o->mv->type == 4)) {   // bullet / ball: straight line along rcDir
            double sp = o->bullet ? o->bulletSpeed : o->mvSpeed;
            if (o->mvStopped || sp <= 0) { o->rcSpeed = 0; continue; }
            if ((int)o->fx != o->x || (int)o->fy != o->y) { o->fx = o->x; o->fy = o->y; }
            double a = (o->rcDir & 31) * M_PI / 16.0;
            o->fx += cos(a) * sp / 8.0 * tf; o->fy -= sin(a) * sp / 8.0 * tf;
            o->x = (int)floor(o->fx); o->y = (int)floor(o->fy);
            o->rcSpeed = std::min(100, (int)sp);
            if (!o->bullet && o->mv->mbDecelerate > 0) {
                o->mvSpeed = std::max(0, (int)(o->mvSpeed - o->mv->mbDecelerate * tf / 25.0));
            }
            if (o->bullet && (o->x < -200 || o->y < -200 || o->x > fr->w + 200 || o->y > fr->h + 200)) destroyObject(o);
            continue;
        }
        if (o->dead || !o->mv || o->mv->type != 5 || o->mv->steps.empty()) continue;
        if (o->mtSpeed == 0) {
            if (o->mtPause == 0) { o->rcSpeed = 0; continue; }
            o->mtPause -= (int)timerDelta;
            if (o->mtPause > 0) { o->rcSpeed = 0; continue; }
            o->mtPause = 0; o->mtSpeed = o->mtStopSpeed & 255; o->mtStopSpeed = 0;
        }
        o->rcSpeed = o->mtSpeed;
        double step = o->mtSpeed * 8192.0 * (timerDelta / (1000.0 / 60.0));
        o->mtCalc += step;
        int d = (int)(o->mtCalc / 65536.0);
        if (d < o->mtLen) {
            o->x = o->mtCos * d / 16384 + o->mtXO;
            o->y = d * o->mtSin / 16384 + o->mtYO;
            continue;
        }
        o->x = o->mtXD; o->y = o->mtYD;
        int next = o->pathStep + 1;
        MoveDef* m = o->mv;
        if (next < (int)m->steps.size()) { pathGo(o, next); fireObjectTrigger((-20 << 16) | (o->type & 0xFFFF), o, 0); continue; }
        if (m->mtRepos) { o->x = o->mtXS; o->y = o->mtYS; }
        if (m->mtLoop) { pathGo(o, 0); fireObjectTrigger((-20 << 16) | (o->type & 0xFFFF), o, 0); continue; }
        o->mtSpeed = 0; o->mtStopSpeed = 0; o->pathStep = next; o->mvStopped = true;
        fireObjectTrigger((-21 << 16) | (o->type & 0xFFFF), o, 0);
    }
}
