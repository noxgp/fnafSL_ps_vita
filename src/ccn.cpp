#include "ccn.hpp"

App* gApp = nullptr;

std::string utf16_to_utf8(const uint16_t* s, size_t n) {
    std::string o;
    for (size_t i = 0; i < n; i++) {
        uint32_t c = s[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n) { uint32_t c2 = s[i + 1]; c = 0x10000 + ((c - 0xD800) << 10) + (c2 - 0xDC00); i++; }
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) { o += (char)(0xC0 | (c >> 6)); o += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += (char)(0xE0 | (c >> 12)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
        else { o += (char)(0xF0 | (c >> 18)); o += (char)(0x80 | ((c >> 12) & 63)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
    }
    return o;
}

std::string Reader::str() {
    if (uni) {
        std::vector<uint16_t> b;
        while (true) { uint16_t c = u16(); if (!c) break; b.push_back(c); }
        return utf16_to_utf8(b.data(), b.size());
    }
    std::string s;
    while (true) { char c = (char)u8(); if (!c) break; s += c; }
    return s;
}
std::string Reader::strn(int n) {
    if (uni) {
        std::vector<uint16_t> b;
        for (int i = 0; i < n; i++) b.push_back(u16());
        size_t L = 0; while (L < b.size() && b[L]) L++;
        return utf16_to_utf8(b.data(), L);
    }
    std::string s((const char*)d + p, n); p += n;
    size_t z = s.find('\0'); if (z != std::string::npos) s.resize(z);
    return s;
}

// ------------------------------------------------------------------ events
static void readExpr(Reader& r, Expr& e) {
    while (true) {
        size_t start = r.p;
        Tok t;
        t.code = r.s32();
        if (t.code == 0) { e.toks.push_back(t); break; }
        short sz = r.s16();
        short lo = (short)(t.code & 0xFFFF);
        if (t.code == 0xFFFF) t.iv = r.s32();                      // long
        else if (t.code == 0x3FFFF) t.s = r.str();                 // string
        else if (t.code == 0x17FFFF) t.dv = r.fixed64();            // double  (1572863)
        else if (t.code == 0x18FFFF || t.code == 0x32FFFF) { r.skip(4); t.num = r.s16(); }  // global val/str named
        else if (lo >= 2 || lo == -7) {
            t.oi = r.s16(); t.oil = r.s16();
            int hi = t.code & 0xFFFF0000;
            if (hi == 0x100000 || hi == 0x130000) t.num = r.s16();
        }
        r.p = start + sz;
        e.toks.push_back(t);
    }
}

static void readParam(Reader& r, Param& p) {
    size_t start = r.p;
    short sz = r.s16();
    p.code = r.s16();
    switch (p.code) {
        case 1: p.oiList = r.s16(); p.oi = r.s16(); p.type = r.s16(); break;
        case 2: p.i1 = r.s32(); p.i2 = r.s32(); break;
        case 3: case 4: case 10: case 11: case 12: case 17: case 26: case 31: case 32: case 37: case 43:
        case 49: case 50: case 57: case 58: case 60: case 61: case 67: case 70:
            p.s1 = r.s16(); break;
        case 5: case 25: case 29: case 34: case 48: case 56: p.i1 = r.s32(); p.i2 = 0; break;
        case 6: case 7: case 35: case 36: p.s1 = r.s16(); p.s2 = r.s16(); break;
        case 9: case 21: case 16: case 18:
            p.posParent = r.s16(); p.posFlags = r.s16(); p.posX = r.s16(); p.posY = r.s16();
            p.posSlope = r.s16(); p.posAngle = r.s16(); p.posDir = r.s32();
            p.posTypeParent = r.s16(); p.posOiList = r.s16(); p.posLayer = r.s16();
            if (p.code != 16) { p.cdpHFII = r.s16(); p.cdpOi = r.s16(); }
            if (p.code == 18 && r.p + 2 <= start + sz) { r.s16(); r.s16(); p.shtSpeed = r.s16(); }
            break;
        case 13: p.i1 = r.s32(); p.i2 = r.s32(); break;
        case 14: case 44: p.s1 = r.s16(); break;
        case 15: case 22: case 23: case 27: case 28: case 45: case 46: case 52: case 53: case 54: case 59: case 62:
            p.exp.cmp = r.s16(); readExpr(r, p.exp); p.hasExp = true; break;
        case 19: case 72: p.x1 = r.s16(); p.y1 = r.s16(); p.x2 = r.s16(); p.y2 = r.s16(); break;
        case 24: p.color = r.color(); break;
        case 38: p.s1 = r.s16(); p.s2 = r.s16(); break;
        case 39: r.skip(4); p.s2 = r.s16(); break;
        case 40: case 41: case 63: case 64: p.str = r.str(); break;
        case 42: p.i1 = r.s32(); p.i2 = r.s32(); p.s1 = r.s16(); break;
        case 47: case 51: p.s1 = r.s16(); p.s2 = r.s16(); break;
        case 55: { short n = r.s16(); r.skip(4); if (n > 6) { p.ext.assign(r.d + r.p, r.d + r.p + n - 6); } break; }
        case 68: {
            p.mvFlags = r.s32(); p.mvMasks = r.s32(); p.mvVals = r.s32();
            int i2 = 1, n = 0;
            while (n < 4 && (p.mvFlags & i2)) { i2 <<= 4; n++; }
            for (int k = 0; k < n; k++) {
                MVar m; m.global = (p.mvFlags & (2 << (4 * k))) != 0; m.dbl = (p.mvFlags & (4 << (4 * k))) != 0;
                m.index = r.s32(); m.op = r.s32();
                if (m.dbl) { m.dv = r.fixed64(); m.iv = (int)m.dv; } else { m.iv = r.s32(); r.skip(4); m.dv = m.iv; }
                p.mv.push_back(m);
            }
            break;
        }
        case 69: { int n = r.s32(); for (int k = 0; k < n * 2; k++) p.ois.push_back(r.s16()); r.skip(4); break; }
        default: break;
    }
    r.p = start + sz;
}

static void readEvt(Reader& r, Evt& e, bool cond) {
    size_t start = r.p;
    short sz = r.s16();
    e.code = r.s32();
    e.oi = r.s16(); e.oiList = r.s16();
    e.flags = r.u8(); e.flags2 = r.u8(); e.np = r.s8(); e.defType = r.u8();
    if (cond) e.ident = r.s16();
    e.p.resize(e.np > 0 ? e.np : 0);
    for (int i = 0; i < e.np; i++) readParam(r, e.p[i]);
    r.p = start + sz;
}

static void readEvents(Reader& r, size_t end, FrameDef& f) {
    while (r.p < end) {
        char tag[5] = {0}; memcpy(tag, r.d + r.p, 4); r.p += 4;
        if (!strcmp(tag, "ER>>")) {
            f.maxObjects = r.s16(); f.maxOi = r.s16(); r.s16();
            for (int i = 0; i < 17; i++) r.s16();
            int nq = r.s16();
            for (int i = 0; i < nq; i++) { short a = r.s16(), b = r.s16(); f.quals.push_back({a, b}); }
        } else if (!strcmp(tag, "ERop")) {
            f.opFlags = r.s16(); f.nFastLoops = r.s16();
        } else if (!strcmp(tag, "ERes")) {
            r.s32(); r.s32();
        } else if (!strcmp(tag, "ERev")) {
            r.s32(); int n = r.s32();
            f.groups.resize(n);
            for (int i = 0; i < n; i++) {
                size_t gs = r.p;
                short gsz = r.s16();
                Group& g = f.groups[i];
                int nc = r.u8(), na = r.u8();
                g.flags = r.u16(); g.line = r.s16(); g.inhibit = r.s32(); g.inhibitCpt = r.s32();
                g.c.resize(nc); g.a.resize(na);
                for (int k = 0; k < nc; k++) readEvt(r, g.c[k], true);
                for (int k = 0; k < na; k++) readEvt(r, g.a[k], false);
                r.p = gs - gsz;
            }
        } else if (!strcmp(tag, "<<ER")) {
            break;
        } else {
            LOG("bad event tag %s\n", tag);
            break;
        }
    }
}

// ------------------------------------------------------------------ objects
static void readAnims(App* app, size_t base, AnimHeader* ah) {
    Reader r(app->file.data(), app->file.size(), base);
    r.skip(2);
    int n = r.s16();
    std::vector<int> offs(n);
    for (int i = 0; i < n; i++) offs[i] = r.u16();
    ah->nAnim = n;
    ah->anims.assign(n, nullptr);
    ah->exists.assign(n, 0);
    for (int i = 0; i < n; i++) {
        if (!offs[i]) continue;
        Anim* a = new Anim();
        Reader ra(app->file.data(), app->file.size(), base + offs[i]);
        short doff[32];
        for (int j = 0; j < 32; j++) doff[j] = ra.s16();
        for (int j = 0; j < 32; j++) {
            if (!doff[j]) continue;
            Reader rd(app->file.data(), app->file.size(), base + offs[i] + doff[j]);
            AnimDir* d = new AnimDir();
            d->minSpeed = (uint8_t)rd.s8(); d->maxSpeed = (uint8_t)rd.s8();
            d->repeat = rd.s16(); d->repeatFrame = rd.s16();
            int nf = rd.s16();
            for (int k = 0; k < nf; k++) { int h = rd.u16(); d->frames.push_back(h == 0xFFFF ? -1 : h); }
            a->dirs[j] = d;
        }
        ah->anims[i] = a;
        ah->exists[i] = 1;
    }
    static const short tableApprox[16][4] = {{3,1,2,0},{2,0,0,0},{1,0,0,0},{0,1,2,0},{0,0,0,0},{0,1,2,0},{0,1,2,0},{1,2,0,0},{0,1,2,0},{1,2,0,0},{0,1,2,0},{0,1,2,0},{0,0,0,0},{0,0,0,0},{0,0,0,0},{0,0,0,0}};
    for (int i = 0; i < n; i++) {
        if (!ah->exists[i]) {
            bool found = false;
            if (i < 12) {
                for (int k = 0; k < 4; k++) {
                    int s = tableApprox[i][k];
                    if (s < n && ah->exists[s]) { ah->anims[i] = ah->anims[s]; found = true; break; }
                }
            }
            if (!found) {
                for (int k = 0; k < n; k++) if (ah->exists[k]) { ah->anims[i] = ah->anims[k]; break; }
            }
        } else {
            // approximate directions
            Anim* a = ah->anims[i];
            for (int d = 0; d < 32; d++) {
                if (a->dirs[d]) continue;
                int i3 = d + 1, i4 = 0;
                for (; i4 < 32; i4++, i3++) { i3 &= 31; if (a->dirs[i3]) { a->trigo[d] = (uint8_t)i3; break; } }
                int i5 = d - 1, i6 = 0;
                for (; i6 < 32; i6++, i5--) { i5 &= 31; if (a->dirs[i5]) { a->antiTrigo[d] = (uint8_t)i5; break; } }
                if (i3 == i5 || i4 < i6) a->trigo[d] |= 0x40;
                else if (i6 < i4) a->antiTrigo[d] |= 0x40;
            }
        }
    }
}

static void readMoves(App* app, size_t base, std::vector<MoveDef>& out) {
    Reader r(app->file.data(), app->file.size(), base);
    int n = r.s32();
    for (int i = 0; i < n; i++) {
        r.p = base + 4 + i * 16;
        r.s32(); r.s32(); int dataoff = r.s32(); r.s32();
        Reader m(app->file.data(), app->file.size(), base + dataoff);
        MoveDef md;
        md.control = m.s16(); md.type = m.s16(); md.moveAtStart = m.s8(); md.opt = m.s8(); m.skip(2); md.dirAtStart = m.s32();
        switch (md.type) {
            case 2: md.speed = m.s16(); md.accel = m.s16(); md.decel = m.s16(); md.rotSpeed = m.s16(); md.bounce = m.s16(); md.dirs = m.s16(); break;
            case 3: md.speed = m.s16(); md.accel = m.s16(); md.decel = m.s16(); md.bounce = m.s16(); md.dirAtStart = md.dirAtStart; m.s32(); break;
            case 4: md.mbSpeed = m.s16(); md.mbBounce = m.s16(); md.mbAngles = m.s16(); md.mbSecurity = m.s16(); md.mbDecelerate = m.s16(); break;
            case 5: {
                int ns = m.s16(); md.mtMinSpeed = m.s16(); md.mtMaxSpeed = m.s16();
                md.mtLoop = m.s8(); md.mtRepos = m.s8(); md.mtReverse = m.s8(); m.skip(1);
                for (int k = 0; k < ns; k++) {
                    size_t sp = m.p; m.u8(); int len = m.u8();
                    PathStep ps;
                    ps.speed = (uint8_t)m.s8(); ps.dir = (uint8_t)m.s8(); ps.dx = m.s16(); ps.dy = m.s16();
                    ps.cosinus = m.s16(); ps.sinus = m.s16(); ps.length = m.s16(); ps.pause = m.s16();
                    ps.name = m.str();
                    md.steps.push_back(ps);
                    m.p = sp + len;
                }
                break;
            }
            default: break;
        }
        out.push_back(md);
    }
}

static void readOC(App* app, OIDef* o, size_t off) {
    Reader r(app->file.data(), app->file.size(), off);
    for (int i = 0; i < 8; i++) o->quals[i] = -1;
    if (o->type == 0) {
        r.skip(4); o->obstacle = r.s16(); o->colMode = r.s16(); o->bcx = r.s32(); o->bcy = r.s32();
        o->border = r.s16(); o->bcolor = r.color(); o->shape = r.s16(); o->fill = r.s16();
        if (o->shape == 1) o->lineFlags = r.s16();
        else if (o->fill == 1) { o->c1 = o->c2 = r.color(); }
        else if (o->fill == 2) { o->c1 = r.color(); o->c2 = r.color(); o->gflags = r.s32(); }
        else if (o->fill == 3) { int h = r.u16(); o->bimg = h == 0xFFFF ? -1 : h; }
        return;
    }
    if (o->type == 1) {
        r.skip(4); o->obstacle = r.s16(); o->colMode = r.s16(); o->bcx = r.s32(); o->bcy = r.s32();
        int h = r.u16(); o->bimg = h == 0xFFFF ? -1 : h;
        return;
    }
    size_t base = off;
    r.skip(4);
    int mov = r.u16(), val = r.u16(); r.skip(2);
    int cnt = r.u16(), dat = r.u16(), ext = r.u16();
    o->oeFlags = r.s32();
    for (int i = 0; i < 8; i++) o->quals[i] = r.s16();
    int anim = r.u16(); r.skip(2);
    int strs = r.u16();
    o->flags2 = r.s16(); o->prefs = r.s16(); o->identifier = r.s32(); o->backColor = r.color();
    int fin = r.s32(), fout = r.s32();
    o->oeFlags &= ~4096;
    if (mov) readMoves(app, base + mov, o->moves);
    if (val) {
        Reader v(app->file.data(), app->file.size(), base + val);
        int n = v.s16();
        for (int i = 0; i < n; i++) o->values.push_back(v.s32());
        if (o->flags2 & 128) o->vflags = v.s32();
    }
    if (strs) {
        Reader v(app->file.data(), app->file.size(), base + strs);
        int n = v.s16();
        for (int i = 0; i < n; i++) o->strings.push_back(v.str());
    }
    if (anim) { o->anims = new AnimHeader(); readAnims(app, base + anim, o->anims); }
    if (cnt) {
        Reader v(app->file.data(), app->file.size(), base + cnt);
        v.skip(2); o->hasCounter = true; o->ctInit = v.s32(); o->ctMin = v.s32(); o->ctMax = v.s32();
    }
    if (ext) {
        Reader v(app->file.data(), app->file.size(), base + ext);
        int sz = v.s32(); v.skip(4); o->extVersion = v.s32(); o->extId = v.s32(); o->extPrivate = v.s32();
        if (sz > 20) o->extData.assign(v.d + v.p, v.d + v.p + sz - 20);
    }
    o->hasFadeIn = fin != 0; o->hasFadeOut = fout != 0;
    if (dat) {
        Reader v(app->file.data(), app->file.size(), base + dat);
        if (o->type == 3 || o->type == 4) {
            size_t p0 = v.p; v.skip(4);
            o->tcx = v.s32(); o->tcy = v.s32();
            int n = v.s32();
            std::vector<int> offs(n);
            for (int i = 0; i < n; i++) offs[i] = v.s32();
            for (int i = 0; i < n; i++) {
                Reader t(app->file.data(), app->file.size(), p0 + offs[i]);
                TextDef td; td.font = t.s16(); td.flags = t.s16(); td.color = t.color(); td.text = t.str();
                o->texts.push_back(td);
            }
        } else if (o->type >= 5 && o->type <= 7) {
            v.skip(4); o->ccx = v.s32(); o->ccy = v.s32(); v.s16();
            o->dtype = v.s16(); o->dflags = v.s16(); o->font = v.s16();
            if (o->dtype == 1 || o->dtype == 4) {
                int n = v.s16();
                for (int i = 0; i < n; i++) { int h = v.u16(); o->cframes.push_back(h == 0xFFFF ? -1 : h); }
            } else if (o->dtype == 2 || o->dtype == 3 || o->dtype == 5) {
                o->border = v.s16(); o->bcolor = v.color(); o->shape = v.s16(); o->fill = v.s16();
                if (o->shape == 1) o->lineFlags = v.s16();
                else if (o->fill == 1) o->cColor1 = v.color();
                else if (o->fill == 2) { o->cColor1 = v.color(); o->cColor2 = v.color(); o->gflags = v.s32(); }
            }
        }
    }
}

static void loadOIList(App* app, size_t pos) {
    Reader r(app->file.data(), app->file.size(), pos);
    int n = r.s32();
    for (int i = 0; i < n; i++) {
        OIDef* o = new OIDef();
        size_t ocoff = 0;
        while (true) {
            short id = r.s16(); r.s16(); int sz = r.s32();
            size_t next = r.p + sz;
            if (sz) {
                Reader c(app->file.data(), app->file.size(), r.p);
                if (id == 0x4444) {
                    o->handle = c.s16() ^ 29; o->type = c.s16(); o->flags = c.s16(); c.skip(2);
                    o->ink = c.s32(); o->inkParam = c.s32();
                    if (o->type != 2) o->flags &= ~1;
                } else if (id == 0x4445) o->name = c.str();
                else if (id == 0x4446) ocoff = r.p;
            }
            r.p = next;
            if (id == 0x7F7F) break;
        }
        if (ocoff) readOC(app, o, ocoff);
        else for (int k = 0; k < 8; k++) o->quals[k] = -1;
        app->ois[o->handle] = o;
    }
}

bool App::load(const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { LOG("cannot open %s\n", path.c_str()); return false; }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    file.resize(sz);
    if (fread(file.data(), 1, sz, f) != (size_t)sz) { fclose(f); return false; }
    fclose(f);
    if (memcmp(file.data(), "PAMU", 4)) { LOG("bad header\n"); return false; }
    Reader r(file.data(), file.size(), 16);
    while (r.p + 8 <= file.size()) {
        short id = r.s16(); r.s16(); int csz = r.s32();
        size_t start = r.p, next = r.p + csz;
        Reader c(file.data(), file.size(), start);
        switch ((uint16_t)id) {
            case 0x2223: {
                c.skip(4); gaFlags = c.u16(); gaNewFlags = c.u16(); gaMode = c.u16(); gaOtherFlags = c.u16();
                w = c.s16(); h = c.s16(); c.s32(); c.s32();
                c.skip(8 + 64); borderColor = c.color(); nFrames = c.s32(); frameRate = c.s32();
                break;
            }
            case 0x2224: name = c.str(); break;
            case 0x2245: hdr2Options = c.s32(); c.skip(10); c.s16(); c.s16(); hdr2Options2 = c.s16(); break;
            case 0x222B: { int n = csz / 2; for (int i = 0; i < n; i++) frameHandleToIndex.push_back(c.s16()); break; }
            case 0x2229: loadOIList(this, start); break;
            case 0x2232: {
                int n = c.s16(); std::vector<int> v(n);
                for (int i = 0; i < n; i++) v[i] = c.s32();
                for (int i = 0; i < n; i++) globalValuesInit.push_back(Value(v[i]));
                break;
            }
            case 0x2233: { int n = (short)c.s32(); for (int i = 0; i < n; i++) globalStringsInit.push_back(c.str()); break; }
            case 0x3333: frameOffsets.push_back(start); break;
            case 0x6667: {
                int n = c.s32();
                for (int i = 0; i < n; i++) {
                    int hnd = c.s32(); c.skip(12); size_t fp = c.p;
                    FontDef fd; int ht = c.s32(); fd.height = ht < 0 ? -ht : ht; c.s32(); c.s32(); c.s32();
                    fd.weight = c.s32(); fd.italic = c.u8() != 0; c.skip(7); fd.face = c.str();
                    c.p = fp + 92;
                    fonts[hnd] = fd;
                }
                break;
            }
            case 0x6668: {
                int nh = c.s16(); int n = c.s16();
                sounds.resize(nh);
                for (int i = 0; i < n; i++) {
                    int hnd = c.s16(); SoundDef sd; sd.flags = c.s16(); sd.length = c.s32(); sd.freq = c.s32();
                    if (sd.flags & 256) { int k = c.s16(); sd.name = c.strn(k); }
                    sd.exists = true;
                    if (hnd >= 0 && hnd < nh) sounds[hnd] = sd;
                }
                break;
            }
            default: break;
        }
        r.p = next;
        if ((uint16_t)id == 0x7F7F) break;
    }
    // extension objects: the Android .ccn has no extension name table, so identify them by object name
    for (auto& kv : ois) {
        OIDef* o = kv.second;
        if (o->type < 32) continue;
        std::string n = o->name; for (auto& ch : n) ch = (char)tolower((unsigned char)ch);
        int k = 0;
        if (n.find("kyso") != std::string::npos) k = EK_KYSO;
        else if (n.find("multiple touch") != std::string::npos) k = EK_MT;
        else if (n.find("perspective") != std::string::npos) k = EK_PERSP;
        else if (n.find("calculate text") != std::string::npos) k = EK_CALCRECT;
        else if (n.find("date") != std::string::npos) k = EK_CLOCK;
        else if (n.find("layer") != std::string::npos) k = EK_LAYER;
        else if (n.find("androidplus") != std::string::npos) k = EK_ANDROIDPLUS;
        else if (n.find("android") != std::string::npos) k = EK_ANDROID;
        else if (n.find("ini") != std::string::npos) k = EK_INI;
        if (k && !extKinds.count(o->type)) extKinds[o->type] = k;
    }
    for (auto& kv : ois) kv.second->extKind = kindOf(kv.second->type);
    for (auto& kv : extKinds) LOG("ext type %d = kind %d\n", kv.first, kv.second);
    LOG("app %s %dx%d frames=%d ois=%d fps=%d\n", name.c_str(), w, h, (int)frameOffsets.size(), (int)ois.size(), frameRate);
    return true;
}

bool App::loadFrame(int index, FrameDef& f) {
    if (index < 0 || index >= (int)frameOffsets.size()) return false;
    f = FrameDef();
    Reader r(file.data(), file.size(), frameOffsets[index]);
    while (true) {
        short id = r.s16(); r.s16(); int csz = r.s32();
        size_t start = r.p, next = r.p + csz;
        Reader c(file.data(), file.size(), start);
        if (csz) switch ((uint16_t)id) {
            case 0x3334: f.w = c.s32(); f.h = c.s32(); f.bg = c.color(); f.flags = c.s32(); break;
            case 0x3335: f.name = c.str(); break;
            case 0x3338: {
                int n = c.s32();
                for (int i = 0; i < n; i++) {
                    LO lo; lo.handle = c.s16(); lo.oiHandle = c.s16() ^ 50; lo.x = c.s32(); lo.y = c.s32();
                    lo.parentType = c.s16(); lo.value = c.s16(); lo.layer = c.s16(); c.skip(2);
                    OIDef* o = oi(lo.oiHandle); lo.type = o ? o->type : 0;
                    f.los.push_back(lo);
                }
                break;
            }
            case 0x333D: readEvents(c, next, f); break;
            case 0x3341: {
                int n = c.s32();
                for (int i = 0; i < n; i++) {
                    LayerDef l; l.options = c.s32(); l.xCoef = c.fixed32(); l.yCoef = c.fixed32();
                    l.nBkd = c.s32(); l.firstLO = c.s32(); l.name = c.str();
                    f.layers.push_back(l);
                }
                break;
            }
            case 0x3342: f.vx1 = c.s32(); f.vy1 = c.s32(); f.vx2 = c.s32(); f.vy2 = c.s32(); break;
            case 0x3344: f.randomSeed = c.s16(); break;
            case 0x3347: f.mvtTimerBase = c.s32(); break;
            case 0x3336: f.fadeIn = true; break;
            case 0x3337: f.fadeOut = true; break;
            default: break;
        }
        r.p = next;
        if ((uint16_t)id == 0x7F7F) break;
    }
    if (f.layers.empty()) { LayerDef l; l.options = 0x13; l.name = "Layer 1"; f.layers.push_back(l); }
    return true;
}
