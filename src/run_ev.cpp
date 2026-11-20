// FNaF Sister Location Vita port - event engine: conditions, actions, main loop, drawing
#include "run.hpp"

#define CODE(lo, hi) ((int)(((uint32_t)(uint16_t)(short)(hi) << 16) | (uint16_t)(short)(lo)))

// ------------------------------------------------------------ selection save/restore
struct SelSave {
    int evt; std::vector<std::pair<OIL*, std::vector<Obj*>>> v;
    bool actionOn; Obj* actObj; OIL* actOil; int loopIdx; Group* g; int gi;
};
static SelSave saveSel(Run* rh) {
    SelSave s; s.evt = rh->evtCount;
    for (OIL* l : rh->oilList) if (l->selStamp == rh->evtCount) s.v.push_back({l, l->sel});
    s.actionOn = rh->actionOn; s.actObj = rh->actObj; s.actOil = rh->actOil; s.loopIdx = rh->actionLoopIdx;
    s.g = rh->curGroup; s.gi = rh->curGroupIndex;
    return s;
}
static void restoreSel(Run* rh, SelSave& s) {
    rh->evtCount++;
    int stamp = rh->evtCount;
    for (auto& kv : s.v) { kv.first->sel = kv.second; kv.first->selStamp = stamp; }
    // OILs not saved: they were "untouched": leave stamp old => all objects
    rh->actionOn = s.actionOn; rh->actObj = s.actObj; rh->actOil = s.actOil; rh->actionLoopIdx = s.loopIdx;
    rh->curGroup = s.g; rh->curGroupIndex = s.gi;
}

// ------------------------------------------------------------ position param
static bool readPosition(Run* rh, Param& p, int& x, int& y, int& layer, int& dir) {
    x = p.posX; y = p.posY; layer = p.posLayer; dir = p.posDir;
    if (p.posParent != -1) {
        Obj* par = rh->exprObject(p.posParent);
        if (!par) return false;
        x += par->x; y += par->y;
        if (par->def->oeFlags & 2048) { x += rh->winX; y += rh->winY; }   // parent follows the screen: its x/y are screen coords
        if (layer == -1 || true) layer = par->layer;
        if (p.posFlags & 2) dir = par->rcDir;
    }
    if (layer < 0) layer = 0;
    return true;
}

// ------------------------------------------------------------ conditions
bool extCondition(Run* rh, Obj* o, int num, Evt& e);   // ext.cpp
Value sysExpression(Run* rh, const Tok& t, bool& handled) {
    short lo = (short)(t.code & 0xFFFF), hi = (short)(t.code >> 16);
    handled = true;
    switch (lo) {
        case -6:
            if (hi == 0) return Value(rh->mouseX);
            if (hi == 1) return Value(rh->mouseY);
            break;
        case -4:
            if (hi == 0) return Value((int)rh->timer);
            if (hi == 1) return Value((int)(rh->timer / 1000) % 60);
            break;
        case -3:
            if (hi == 2) return Value(rh->fr ? rh->winX : 0);
            if (hi == 3) return Value(rh->winX + rh->app->w);
            if (hi == 4) return Value(rh->winY);
            if (hi == 5) return Value(rh->winY + rh->app->h);
            if (hi == 8) return Value(rh->frameIndex + 1);
            if (hi == 0) return Value(rh->frameIndex + 1);
            break;
        case -2:
            if (hi == 7) { Value c = rh->nextParam(); return Value(snd::channelPos(c.getInt() - 1)); }
            if (hi == 2) { Value c = rh->nextParam(); return Value(snd::channelVolume(c.getInt() - 1)); }
            if (hi == 9) { Value c = rh->nextParam(); return Value(snd::channelDuration(c.getInt() - 1)); }
            if (hi == 5) { rh->nextParam(); return Value(0); }
            if (hi == 0) return Value(snd::mainVolume());
            if (hi == 12) {   // name of the sound playing on a channel
                Value c = rh->nextParam(); int s = snd::channelSound(c.getInt() - 1);
                if (s < 0 || s >= (int)rh->app->sounds.size()) return Value(std::string(""));
                return Value(rh->app->sounds[s].name);
            }
            if (hi == 6) {    // position of a sample, by name
                std::string n = lower(rh->nextParam().getString());
                for (size_t i = 0; i < rh->app->sounds.size(); i++) if (lower(rh->app->sounds[i].name) == n) return Value(snd::soundPos((int)i));
                return Value(0);
            }
            break;
        case -7:
            if (hi == 0) return Value(rh->score[0]);
            if (hi == 1) return Value(rh->lives[0]);
            break;
        default: break;
    }
    handled = false;
    return Value(0);
}

static int keyFromParam(Param& p) { return p.s1 & 0xFF; }

static bool evalMultiVar(Run* rh, Obj* o, Param& p, bool allowGlobal) {
    if (p.mvMasks != 0 && ((int)o->flags & p.mvMasks) != p.mvVals) return false;
    for (auto& m : p.mv) {
        Value v;
        if (m.global && allowGlobal) v = (m.index >= 0 && m.index < (int)rh->gvals.size()) ? rh->gvals[m.index] : Value(0);
        else { Value* pv = rh->objValue(o, m.index); if (!pv) return false; v = *pv; }
        Value w = m.dbl ? Value(m.dv) : Value(m.iv);
        if (!compareValues(v, w, m.op)) return false;
    }
    return true;
}

bool Run::evalCond(Evt& c, bool first) {
    int code = c.code;
    short lo = (short)(code & 0xFFFF), hi = (short)(code >> 16);
    bool neg = c.neg();
    auto R = [&](bool b) { return b != neg; };
    if (lo < 0) {
        switch (code) {
            case CODE(-1, -1): return R(true);
            case CODE(-1, -2): case CODE(-1, -42): return R(false);
            case CODE(-1, -3): {   // compare two general values
                Value a = evalExpr(c.p[0].exp), b = evalExpr(c.p[1].exp);
                return R(compareValues(a, b, c.p[1].exp.cmp));
            }
            case CODE(-1, -6): {  // once
                if (curGroup->flags & 1) return false;
                curGroup->flags |= 1; return true;
            }
            case CODE(-1, -7): {  // not always
                if (curGroup->flags & 2) return true;
                curGroup->inhibit = -2; curGroup->flags |= 2; return true;
            }
            case CODE(-1, -10): case CODE(-1, -11): return false;
            case CODE(-1, -16): return R(curLoopId == c.p[0].s1);
            case CODE(-1, -40): return R((c.p[0].hasExp ? evalInt(c.p[0]) : c.p[0].s1) == 3);
            case CODE(-1, -43): {  // start child event: restore selection
                if (!c.p.empty() && !c.p[0].ois.empty() && !childStack.empty()) {
                    auto& m = childStack.back();
                    for (auto& kv : m) { kv.first->sel = kv.second; kv.first->selStamp = evtCount; if (getenv("FNAF_CHDBG")) LOG("child restore oi=%d n=%d\n", kv.first->oi, (int)kv.second.size()); }
                }
                return R(true);
            }
            case CODE(-1, -28): case CODE(-1, -29): case CODE(-1, -30): case CODE(-1, -31): case CODE(-1, -32): case CODE(-1, -33):
            case CODE(-1, -34): case CODE(-1, -35): case CODE(-1, -36): case CODE(-1, -37): case CODE(-1, -38): case CODE(-1, -39): {
                int idx = c.p[0].s1;
                Value gv = idx >= 0 && idx < (int)gvals.size() ? gvals[idx] : Value(0);
                Value v = evalExpr(c.p[1].exp);
                int k = -hi - 28; int cmp = k % 6;   // EQ NE LE LT GE GT
                static const int map[6] = {0, 1, 2, 3, 4, 5};
                return R(compareValues(gv, v, map[cmp]));
            }
            case CODE(-1, -8): {  // compare global value (generic)
                int idx = c.p[0].s1;
                Value gv = idx >= 0 && idx < (int)gvals.size() ? gvals[idx] : Value(0);
                return R(compareValues(gv, evalExpr(c.p[1].exp), c.p[1].exp.cmp));
            }
            case CODE(-2, -8): return R(!snd::channelPlaying(evalInt(c.p[0]) - 1));
            case CODE(-2, -1): return R(!snd::soundPlaying(c.p[0].s1));             // sample not playing
            case CODE(-4, -2): {                                                      // timer less than
                int t = c.p[0].code == 22 ? evalInt(c.p[0]) : c.p[0].i1;
                return R(timer < t);
            }
            case CODE(-7, -2): return R(compareInts(score[0], evalInt(c.p[0]), c.p[0].exp.cmp));   // compare score
            case CODE(-7, -3): return R(compareInts(lives[0], evalInt(c.p[0]), c.p[0].exp.cmp));   // compare lives
            case CODE(-7, -4): case CODE(-7, -6): return R(false);                  // joystick: no joystick on Android
            case CODE(-2, -9): return R(snd::channelPaused(evalInt(c.p[0]) - 1));
            case CODE(-3, -1): return R(first ? curTrigger == 2 : loopCount <= 2);
            case CODE(-3, -2): return R(curTrigger == 1);
            case CODE(-4, -1): {
                int t = c.p[0].code == 22 ? evalInt(c.p[0]) : c.p[0].i1;
                return R(timer > t);
            }
            case CODE(-4, -7): {
                int t = c.p[0].code == 22 ? evalInt(c.p[0]) : c.p[0].i1;
                Param& st = c.p[1];
                if (timer < t) return false;
                if (st.i1 == loopCount) { st.i1 = loopCount + 1; return false; }
                if (st.i2 == 1) return false;
                st.i1 = loopCount + 1; st.i2 = 1;
                return true;
            }
            case CODE(-4, -8): {   // every
                Param& st = c.p[1];
                int every = c.p[0].code == 22 ? evalInt(c.p[0]) : c.p[0].i1;
                if (st.i2 == 0) { st.i1 = every; st.i2 = -1; return false; }
                st.i1 -= (int)timerDelta;
                if (st.i1 <= 0) { st.i1 += every; return true; }
                return false;
            }
            case CODE(-4, -6): {   // on event
                std::string n = evalStr(c.p[0]);
                return curTrigger == 3 && lower(n) == lower(trigString);
            }
            case CODE(-6, -1): return R(keysPressed[keyFromParam(c.p[0])]);
            case CODE(-6, -2): return R(keys[keyFromParam(c.p[0])]);
            case CODE(-6, -4): {   // mouse over object
                int mx = mouseX, my = mouseY;
                return filter(c.p[0].oi, neg, [&](Obj* o) { return o->visible && o->shown && pointIn(o, mx, my); });
            }
            case CODE(-6, -5): return R(clickCount > 0 && (c.p[0].s1 & 0xFF) == 0);
            case CODE(-6, -7): {   // click on object
                if (!(clickCount > 0 && (c.p[0].s1 & 0xFF) == 0)) return false;
                int mx = mouseX, my = mouseY;
                return filter(c.p[1].oi, false, [&](Obj* o) { return o->visible && o->shown && pointIn(o, mx, my); });
            }
            default: break;
        }
        LOG("unhandled condition %d/%d\n", lo, hi);
        return false;
    }
    // ---------------------------------------------------------------- object conditions
    short oi = c.oi;
    if (!c.p.empty() && c.p[0].code == 68 && hi != -34) {
        return filter(oi, false, [&](Obj* o) { return evalMultiVar(this, o, c.p[0], false); });
    }
    switch (hi) {
        case -1:   // compare animation frame
            return filter(oi, neg, [&](Obj* o) { return compareInts(o->raAnimFrame, evalInt(c.p[0]), c.p[0].exp.cmp); });
        case -2: { // animation finished
            int an = c.p[0].hasExp ? evalInt(c.p[0]) : c.p[0].s1;
            if (first && curTrigger == 4) {
                if (an != trigParam0 || !trigObj) return false;
                std::vector<OIL*> ls; collectOils(oi, ls);
                if (std::find(ls.begin(), ls.end(), trigObj->oil) == ls.end()) return false;
                setSelection(oi, {trigObj});
                return true;
            }
            return filter(oi, neg, [&](Obj* o) { return an == o->raAnimOn && o->raAnimNumberOfFrame == 0; });
        }
        case -3: {
            int an = c.p[0].hasExp ? evalInt(c.p[0]) : c.p[0].s1;
            return filter(oi, neg, [&](Obj* o) { return an == o->raAnimOn && o->raAnimNumberOfFrame != 0; });
        }
        case -4: { // overlapping
            short oi2 = c.p[0].oi;
            std::vector<OIL*> ls2; collectOils(oi2, ls2);
            std::vector<Obj*> others;
            for (OIL* l : ls2) { auto& s = selected(l); others.insert(others.end(), s.begin(), s.end()); }
            std::vector<OIL*> ls; collectOils(oi, ls);
            int before = 0, after = 0;
            std::vector<Obj*> hitOthers;
            for (OIL* l : ls) {
                auto& s = selected(l); before += (int)s.size();
                std::vector<Obj*> keep;
                for (Obj* o : s) {
                    bool hit = false;
                    for (Obj* b : others) if (collide(o, b)) { hit = true; if (!neg) hitOthers.push_back(b); }
                    if (hit != neg) keep.push_back(o);
                }
                s.swap(keep); after += (int)s.size();
            }
            if (neg) return after == before && before > 0;
            if (after == 0) return false;
            for (OIL* l : ls2) {
                auto& s = selected(l); std::vector<Obj*> keep;
                for (Obj* o : s) if (std::find(hitOthers.begin(), hitOthers.end(), o) != hitOthers.end()) keep.push_back(o);
                s.swap(keep);
            }
            return true;
        }
        case -7: return filter(oi, neg, [&](Obj* o) { return !o->mv || (o->mv->type == 5 ? o->mtSpeed == 0 : o->mvStopped); });
        case -8: {  // facing direction mask
            int mask = c.p[0].hasExp ? (1 << (evalInt(c.p[0]) & 31)) : c.p[0].i1;
            return filter(oi, neg, [&](Obj* o) { return (mask >> (o->rcDir & 31)) & 1; });
        }
        case -16: return filter(oi, neg, [&](Obj* o) { return compareInts(o->y, evalInt(c.p[0]), c.p[0].exp.cmp); });
        case -17: return filter(oi, neg, [&](Obj* o) { return compareInts(o->x, evalInt(c.p[0]), c.p[0].exp.cmp); });
        case -20: case -21: {
            if (first && curTrigger == 5 && trigObj && trigParam0 == hi) { setSelection(oi, {trigObj}); return trigObj->oi == oi; }
            if (hi == -21) return filter(oi, neg, [&](Obj* o) { return o->mv && o->mv->type == 5 && o->pathStep >= (int)o->mv->steps.size(); });
            return false;
        }
        case -22: {  // near borders
            int d = evalInt(c.p[0]);
            return filter(oi, neg, [&](Obj* o) {
                int x1, y1, x2, y2; bbox(o, x1, y1, x2, y2);
                return x1 <= winX + d || x2 >= winX + app->w - d || y1 <= winY + d || y2 >= winY + app->h - d;
            });
        }
        case -23: {  // overlapping a backdrop (obstacle)
            return filter(oi, neg, [&](Obj* o) {
                int x1, y1, x2, y2; bbox(o, x1, y1, x2, y2);
                for (auto& b : backdrops) {
                    if (!b.obstacle || b.layer != o->layer) continue;
                    if (x2 <= b.x || b.x + b.w <= x1 || y2 <= b.y || b.y + b.h <= y1) continue;
                    return true;
                }
                return false;
            });
        }
        case -24: return filter(oi, neg, [&](Obj* o) { int f = evalInt(c.p[0]); return !((o->flags >> (f & 31)) & 1); });
        case -25: return filter(oi, neg, [&](Obj* o) { int f = evalInt(c.p[0]); return (o->flags >> (f & 31)) & 1; });
        case -26: {  // compare fixed value
            int cmp = c.p[0].exp.cmp;
            return filter(oi, neg, [&](Obj* o) {
                int id = (o->number & 0xFFFF);
                return compareInts(id, evalInt(c.p[0]), cmp);
            });
        }
        case -9:   // inside the play area
            return filter(oi, neg, [&](Obj* o) { int x1, y1, x2, y2; bbox(o, x1, y1, x2, y2); return x2 > 0 && y2 > 0 && x1 < fr->w && y1 < fr->h; });
        case -15:  // compare speed
            return filter(oi, neg, [&](Obj* o) { int sp = o->bullet ? (int)o->bulletSpeed : (o->mv && o->mv->type == 5 ? o->mtSpeed : o->mvSpeed); return compareInts(sp, evalInt(c.p[0]), c.p[0].exp.cmp); });
        case -36: {  // compare alterable string
            int cmp = c.p[1].exp.cmp;
            return filter(oi, neg, [&](Obj* o) {
                int idx = c.p[0].hasExp ? evalInt(c.p[0]) : c.p[0].s1;
                std::string* s = objString(o, idx);
                return s && compareValues(Value(*s), Value(evalStr(c.p[1])), cmp);
            });
        }
        case -27: case -42: case -43: {
            if (c.p.size() < 2) break;
            int cmp = c.p[1].exp.cmp;
            return filter(oi, neg, [&](Obj* o) {
                int idx = c.p[0].hasExp ? evalInt(c.p[0]) : c.p[0].s1;
                Value* v = objValue(o, idx);
                Value w = evalExpr(c.p[1].exp);
                return v && compareValues(*v, w, cmp);
            });
        }
        case -28: return filter(oi, neg, [&](Obj* o) { return !o->visible || !o->shown; });
        case -29: return filter(oi, neg, [&](Obj* o) { return o->visible && o->shown; });
        case -32: {
            int n = selCount(oi);
            return R(compareInts(n, evalInt(c.p[0]), c.p[0].exp.cmp));
        }
        case -33: {
            std::vector<OIL*> ls; collectOils(oi, ls);
            int n = 0; for (OIL* l : ls) for (Obj* o : l->objs) if (!o->dead) n++;
            return R(n == 0);
        }
        case -34: {  // pick one at random
            std::vector<OIL*> ls; collectOils(oi, ls);
            std::vector<Obj*> all;
            for (OIL* l : ls) { auto& s = selected(l); all.insert(all.end(), s.begin(), s.end()); }
            if (all.empty()) return false;
            Obj* pick = all[random((int)all.size())];
            if (!c.p.empty() && c.p[0].code == 68 && !evalMultiVar(this, pick, c.p[0], true)) return false;
            setSelection(oi, {pick});
            return true;
        }
        case -41: {  // foreach loop
            int id = c.p[0].s1;
            auto it = forEachCur.find(id);
            if (it == forEachCur.end() || !it->second) return false;
            Obj* o = it->second;
            std::vector<OIL*> ls; collectOils(oi, ls);
            if (std::find(ls.begin(), ls.end(), o->oil) == ls.end()) return false;
            setSelection(oi, {o});
            return curLoopId == -1000 - id;
        }
        default: break;
    }
    if (lo == 7 && hi == -81) {
        return filter(oi, neg, [&](Obj* o) { return compareValues(o->cval, evalExpr(c.p[0].exp), c.p[0].exp.cmp); });
    }
    if (lo >= 32 && hi <= -81) {
        int num = -hi - 81;
        if (first && curTrigger == 6) {
            if (!trigObj || trigParam0 != code) return false;
            std::vector<OIL*> ls; collectOils(oi, ls);
            if (std::find(ls.begin(), ls.end(), trigObj->oil) == ls.end()) return false;
            setSelection(oi, {trigObj});
            bool r = extCondition(this, trigObj, num, c);
            return r != neg;
        }
        return filter(oi, neg, [&](Obj* o) { return o->ext && extCondition(this, o, num, c); });
    }
    LOG("unhandled object condition type %d num %d\n", lo, hi);
    return false;
}

// ------------------------------------------------------------ actions
void extAction(Run* rh, Obj* o, int num, Evt& e);   // ext.cpp

static void setAnimForced(Run* rh, Obj* o, int a) { o->raAnimForced = a + 1; rh->updateAnim(o, false); }

void Run::execAction(Evt& a) {
    int code = a.code;
    short lo = (short)(code & 0xFFFF), hi = (short)(code >> 16);
    if (lo < 0) {
        switch (code) {
            case CODE(-1, 0): case CODE(-1, 44): return;
            case CODE(-1, 3): case CODE(-1, 27): case CODE(-1, 29): case CODE(-1, 28): case CODE(-1, 30): {
                int idx = a.p[0].s1;
                if (idx < 0) return;
                if (idx >= (int)gvals.size()) gvals.resize(idx + 1, Value(0));
                Value v = evalExpr(a.p[1].exp);
                if (hi == 27) v = Value(v.getInt()); else if (hi == 29) v = Value(v.getDouble());
                gvals[idx] = v; return;
            }
            case CODE(-1, 4): case CODE(-1, 31): case CODE(-1, 33): case CODE(-1, 35): case CODE(-1, 36): case CODE(-1, 37): case CODE(-1, 38): case CODE(-1, 32): case CODE(-1, 34): {
                int idx = a.p[0].s1;
                if (idx < 0) return;
                if (idx >= (int)gvals.size()) gvals.resize(idx + 1, Value(0));
                Value v = evalExpr(a.p[1].exp);
                bool add = (hi == 31 || hi == 33 || hi == 32 || hi == 34);
                gvals[idx] = add ? vAddPub(gvals[idx], v) : vSubPub(gvals[idx], v);
                return;
            }
            case CODE(-1, 6): activateGroup(a.p[0].s2, true); return;
            case CODE(-1, 7): activateGroup(a.p[0].s2, false); return;
            case CODE(-1, 14): { int id = a.p[0].s1; int n = evalInt(a.p[1]); startLoop(id, n); return; }
            case CODE(-1, 15): { int id = a.p[0].s1; loopStopped[id] = true; return; }
            case CODE(-1, 43): childPending = true; childParam = &a.p[0]; return;
            case CODE(-2, 0): { snd::play(a.p[0].s1, -1, 1, 100); return; }
            case CODE(-2, 1): snd::stopAll(); return;
            case CODE(-2, 11): { int ch = evalInt(a.p[1]) - 1; snd::play(a.p[0].s1, ch, 1, -1); return; }
            case CODE(-2, 12): { int ch = evalInt(a.p[1]) - 1; int loops = evalInt(a.p[2]); snd::play(a.p[0].s1, ch, loops, -1); return; }
            case CODE(-2, 13): snd::pauseChannel(evalInt(a.p[0]) - 1, true); return;
            case CODE(-2, 14): snd::pauseChannel(evalInt(a.p[0]) - 1, false); return;
            case CODE(-2, 15): snd::stopChannel(evalInt(a.p[0]) - 1); return;
            case CODE(-2, 6): snd::stopSound(a.p[0].s1); return;
            case CODE(-2, 18): snd::setChannelPan(evalInt(a.p[0]) - 1, evalInt(a.p[1])); return;
            case CODE(-2, 20): snd::setMainVolume(evalInt(a.p[0])); return;
            case CODE(-2, 22): return;
            case CODE(-3, 16): return;   // set frame rate
            case CODE(-3, 23): {         // set frame background colour (COLORREF)
                int v = evalInt(a.p[0]);
                fr->bg = ((v & 255) << 16) | (v & 0xFF00) | ((v >> 16) & 255);
                return;
            }
            case CODE(-7, 0): score[0] = evalInt(a.p[0]); return;
            case CODE(-7, 1): lives[0] = evalInt(a.p[0]); return;
            case CODE(-7, 2): case CODE(-7, 3): return;   // ignore / restore input
            case CODE(-5, 2): {   // create object at x, y, layer (expressions)
                short oi = a.p[0].oi;
                int x = evalInt(a.p[1]), y = evalInt(a.p[2]), l = a.p.size() > 3 ? evalInt(a.p[3]) : 0;
                Obj* o = createObject(oi, x, y, std::max(0, l - 1), -1);
                if (o) addCreated(oi, o);
                return;
            }
            case CODE(-2, 17): snd::setChannelVolume(evalInt(a.p[0]) - 1, evalInt(a.p[1])); return;
            case CODE(-3, 0): nextFrame = frameIndex + 1; return;
            case CODE(-3, 1): nextFrame = std::max(0, frameIndex - 1); return;
            case CODE(-3, 2): {
                int f;
                if (a.p[0].code == 26) { int h = a.p[0].s1; f = (h >= 0 && h < (int)app->frameHandleToIndex.size()) ? app->frameHandleToIndex[h] : h; }
                else f = evalInt(a.p[0]) - 1;
                nextFrame = std::max(0, f);
                return;
            }
            case CODE(-3, 4): quit = true; return;
            case CODE(-3, 5): nextFrame = 0; return;
            case CODE(-3, 6): nextFrame = frameIndex; return;
            case CODE(-3, 7): {  // center display
                int x, y, l, d;
                if (readPosition(this, a.p[0], x, y, l, d)) {
                    winX = x - app->w / 2; winY = y - app->h / 2;
                    winX = std::max(0, std::min(winX, fr->w - app->w));
                    winY = std::max(0, std::min(winY, fr->h - app->h));
                }
                return;
            }
            case CODE(-3, 8): winX = std::max(0, std::min(evalInt(a.p[0]) - app->w / 2, fr->w - app->w)); return;
            case CODE(-3, 9): winY = std::max(0, std::min(evalInt(a.p[0]) - app->h / 2, fr->h - app->h)); return;
            case CODE(-4, 1): {
                TimerEvt t; t.name = evalStr(a.p[1]); t.at = timer + a.p[0].i1; t.loops = 1; t.every = 0;
                timerEvents.push_back(t); return;
            }
            case CODE(-5, 0): {  // create object
                Param& p = a.p[0];
                int x, y, l, d;
                if (!readPosition(this, p, x, y, l, d)) return;
                if (p.posParent != -1) { OIDef* cd = app->oi(p.cdpOi); if (cd && (cd->oeFlags & 2048)) { x -= winX; y -= winY; } }
                Obj* o = createObject(p.cdpOi, x, y, l, p.cdpHFII);
                if (!o) return;
                if (o->hasAnim && (p.posFlags & 8) == 0) { o->rcDir = d & 31; }
                addCreated(p.cdpOi, o);
                return;
            }
            default: break;
        }
        LOG("unhandled action %d/%d\n", lo, hi);
        return;
    }
    // ---------------------------------------------------------------- object actions
    Obj* o = actObj;
    if (!o) return;
    switch (hi) {
        case 0: return;
        case 1: { int x, y, l, d; if (readPosition(this, a.p[0], x, y, l, d)) { if (a.p[0].posParent != -1 && (o->def->oeFlags & 2048)) { x -= winX; y -= winY; } o->x = x; o->y = y; } return; }
        case 2: o->x = evalInt(a.p[0]); return;
        case 3: o->y = evalInt(a.p[0]); return;
        case 4: if (o->mv && o->mv->type == 5) pathStop(o); o->mvStopped = true; o->rcSpeed = 0; return;
        case 5: if (o->mv && o->mv->type == 5) { o->mvStopped = false; pathStart(o); } else if (o->bullet || (o->mv && o->mv->type == 4)) o->mvStopped = false; return;
        case 6: { int v = std::max(0, std::min(250, evalInt(a.p[0]))); o->mvSpeed = v; if (o->mv && o->mv->type == 5) { o->mtSpeed = v; o->rcSpeed = v; o->mvStopped = false; } return; }
        case 11: selectMovement(o, o->mvIndex + 1); return;
        case 13: selectMovement(o, a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1); return;
        case 29: shoot(o, a.p[0]); return;
        case 14: { int x, y, l, d; if (readPosition(this, a.p[0], x, y, l, d)) { double ang = atan2(-(double)(y - o->y), (double)(x - o->x)); int dd = (int)lround(ang * 16.0 / M_PI); o->rcDir = ((dd % 32) + 32) % 32; updateAnim(o, false); } return; }
        case 15: o->raAnimStopped = true; return;
        case 16: o->raAnimStopped = false; return;
        case 17: { int an = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1; if (o->hasAnim) setAnimForced(this, o, an); return; }
        case 18: if (o->hasAnim) { o->raAnimForced = 0; updateAnim(o, false); } return;
        case 19: { int sp = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1; sp = std::max(0, std::min(100, sp)); o->raAnimSpeedForced = sp + 1; updateAnim(o, false); return; }
        case 20: if (o->hasAnim) { o->raAnimSpeedForced = 0; updateAnim(o, false); } return;
        case 23: {
            int d;
            if (a.p[0].hasExp) d = evalInt(a.p[0]);
            else {
                int mask = a.p[0].i1; std::vector<int> ds;
                for (int k = 0; k < 32; k++) if ((mask >> k) & 1) ds.push_back(k);
                d = ds.empty() ? 0 : ds[random((int)ds.size())];
            }
            o->rcDir = ((d % 32) + 32) % 32; updateAnim(o, false); return;
        }
        case 24: destroyObject(o); return;
        case 26: o->shown = false; return;
        case 27: o->shown = true; o->visible = true; return;
        case 31: case 32: case 33: {
            int idx = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1;
            Value* v = objValue(o, idx); if (!v) return;
            Value w = evalExpr(a.p[1].exp);
            if (hi == 31) *v = w; else if (hi == 32) *v = vAddPub(*v, w); else *v = vSubPub(*v, w);
            return;
        }
        case 34: {
            int idx = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1;
            Param& st = a.p[2];
            if (actionLoopIdx == 0) st.i1 = evalInt(a.p[1]); else st.i1++;
            Value* v = objValue(o, idx); if (v) *v = Value(st.i1);
            return;
        }
        case 35: o->flags |= 1u << (evalInt(a.p[0]) & 31); return;
        case 36: o->flags &= ~(1u << (evalInt(a.p[0]) & 31)); return;
        case 37: o->flags ^= 1u << (evalInt(a.p[0]) & 31); return;
        case 40: {
            int f = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1;
            if (!o->hasAnim) return;
            int nf = o->raAnimDirOffset ? (int)o->raAnimDirOffset->frames.size() : 0; if (f >= nf) f = nf - 1; if (f < 0) f = 0;
            o->raAnimFrameForced = f + 1; updateAnim(o, false); return;
        }
        case 41: if (o->hasAnim) { o->raAnimFrameForced = 0; updateAnim(o, false); } return;
        case 49: { int idx = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1; std::string* s = objString(o, idx); if (s) *s = evalStr(a.p[1]); return; }
        case 57: o->z = ++zCounter; return;
        case 58: { int mn = 0; for (Obj* x : objects) mn = std::min(mn, x->z); o->z = mn - 1; return; }
        case 59: case 60: {
            Obj* other = nullptr;
            std::vector<OIL*> ls; collectOils(a.p[0].oi, ls);
            for (OIL* l : ls) { auto& s = selected(l); if (!s.empty()) { other = s[0]; break; } }
            if (!other || other == o) return;
            if (hi == 59) { if (o->z > other->z) { for (Obj* x : objects) if (x->z >= other->z && x != o) x->z++; o->z = other->z - 1; } }
            else { if (o->z < other->z) { for (Obj* x : objects) if (x->z <= other->z && x != o) x->z--; o->z = other->z + 1; } }
            return;
        }
        case 61: { int l = evalInt(a.p[0]) - 1; if (l >= 0 && l < (int)fr->layers.size()) { o->layer = l; o->z = ++zCounter; } return; }
        case 63: { int v = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1; o->effect = v; o->ink = (o->ink & ~0xFF) | (v & 0xFF); return; }
        case 65: { int v = evalInt(a.p[0]); o->blend = std::max(0, std::min(255, v)); return; }
        case 76: {  // for each
            int id = a.p[0].s1;
            for (auto& fe : forEachPending) if (fe.first == id) { fe.second.push_back(o); return; }
            forEachPending.push_back({id, {o}});
            return;
        }
        default: break;
    }
    if (lo == 2 || lo >= 32) {
        if (hi == 85 && lo == 2) { float s = (float)evalDbl(a.p[0]); o->scaleX = o->scaleY = s; return; }
        if (hi == 86 && lo == 2) { o->scaleX = (float)evalDbl(a.p[0]); return; }
        if (hi == 87 && lo == 2) { o->scaleY = (float)evalDbl(a.p[0]); return; }
        if (hi == 88 && lo == 2) { o->angle = (float)evalDbl(a.p[0]); return; }
    }
    if (lo == 7) {
        if (hi == 80) { setCounter(o, evalExpr(a.p[0].exp)); return; }
        if (hi == 81) { setCounter(o, vAddPub(o->cval, evalExpr(a.p[0].exp))); return; }
        if (hi == 82) { setCounter(o, vSubPub(o->cval, evalExpr(a.p[0].exp))); return; }
        if (hi == 83) { o->cmin = evalInt(a.p[0]); return; }
        if (hi == 84) { o->cmax = evalInt(a.p[0]); return; }
    }
    if (lo == 3) {
        if (hi == 88 || hi == 89) { o->text = evalStr(a.p[0]); return; }
        if (hi == 84) {  // set paragraph
            int k = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1;
            auto& T = o->def->texts; if (k >= 0 && k < (int)T.size()) { o->textCur = k; o->text = T[k].text; }
            return;
        }
        if (hi == 85 || hi == 86) { auto& T = o->def->texts; if (T.empty()) return; int k = o->textCur + (hi == 85 ? -1 : 1); k = std::max(0, std::min(k, (int)T.size() - 1)); o->textCur = k; o->text = T[k].text; return; }
    }
    if (lo >= 32 && hi >= 80) { if (o->ext) extAction(this, o, hi - 80, a); return; }
    LOG("unhandled object action type %d num %d\n", lo, hi);
}

// ------------------------------------------------------------ group evaluation
static int gTraceFrom = -2, gTraceTo = 0;
void Run::callActions(int gi) {
    Group& g = fr->groups[gi];
    if (gTraceFrom == -2) { gTraceFrom = getenv("FNAF_TRACE") ? atoi(getenv("FNAF_TRACE")) : -1; gTraceTo = getenv("FNAF_TRACE_TO") ? atoi(getenv("FNAF_TRACE_TO")) : 0x7fffffff; }
    if (gTraceFrom >= 0 && timer >= gTraceFrom && timer <= gTraceTo && (!getenv("FNAF_TRACE_FRAME") || atoi(getenv("FNAF_TRACE_FRAME")) == frameIndex)) LOG("t=%d L%d fire #%d line %d\n", (int)timer, loopCount, gi, g.line);
    if (g.flags & 2) {   // not always
        int prev = g.inhibit; g.inhibit = loopCount;
        if (loopCount == prev || loopCount - 1 == prev) return;
    }
    childPending = false; childParam = nullptr;
    actionOn = true;
    std::vector<bool> isObjAct(g.a.size());
    for (size_t i = 0; i < g.a.size(); i++) { short lo = (short)(g.a[i].code & 0xFFFF); isObjAct[i] = lo >= 0; }
    for (int k = 0; ; k++) {
        bool any = false;
        for (size_t i = 0; i < g.a.size(); i++) {
            Evt& a = g.a[i];
            if (fr == nullptr) return;
            if (!isObjAct[i]) {
                if (k == 0) { actObj = nullptr; actOil = nullptr; actionLoopIdx = 0; execAction(a); }
                continue;
            }
            std::vector<OIL*> ls; collectOils(a.oi, ls);
            std::vector<Obj*> list;
            for (OIL* l : ls) { auto& s = selected(l); list.insert(list.end(), s.begin(), s.end()); }
            if (k < (int)list.size()) {
                Obj* o = list[k];
                if (o->dead && a.code != CODE(2, 24)) { any = true; continue; }
                actObj = o; actOil = o->oil; actionLoopIdx = k;
                execAction(a);
                any = true;
            }
        }
        if (!any || k > 4096) break;
        if (nextFrame >= 0 && false) break;
    }
    actionOn = false; actObj = nullptr; actOil = nullptr;
    // pending foreach loops
    if (!forEachPending.empty()) {
        auto pend = forEachPending; forEachPending.clear();
        for (auto& fe : pend) runForEach(fe.first, fe.second);
    }
    if (childPending && childParam && childLists.count(gi)) {
        if ((g.flags & 128) && (g.flags & 0x8000) && false) return;
        childPending = false;
        Param* cp = childParam; childParam = nullptr;
        std::map<OIL*, std::vector<Obj*>> m;
        for (size_t i = 0; i + 1 < cp->ois.size(); i += 2) {
            short oi = cp->ois[i];
            std::vector<OIL*> ls; collectOils(oi, ls);
            for (OIL* l : ls) m[l] = selected(l);
        }
        // also inherit outer saved selections
        if (!childStack.empty()) for (auto& kv : childStack.back()) if (!m.count(kv.first)) m[kv.first] = kv.second;
        childStack.push_back(m);
        SelSave s = saveSel(this);
        runList(childLists[gi]);
        restoreSel(this, s);
        childStack.pop_back();
    }
}

bool Run::evalGroup(int gi) {
    Group& g = fr->groups[gi];
    if (g.flags & 0x4000) return false;
    if (g.c.empty()) return false;
    curGroup = &g; curGroupIndex = gi;
    evtCount++;
    // OR handling
    bool hasOr = false;
    for (auto& c : g.c) if (c.code == CODE(-1, -25) || c.code == CODE(-1, -24)) { hasOr = true; break; }
    if (!hasOr) {
        static int dbgG = getenv("FNAF_CDEBUG") ? atoi(getenv("FNAF_CDEBUG")) : -1;
        for (size_t i = 0; i < g.c.size(); i++) {
            if (!evalCond(g.c[i], i == 0)) { if (gi == dbgG) LOG("L%d #%d fails at cond %d\n", loopCount, gi, (int)i); return false; }
            if (fr == nullptr) return false;
        }
        callActions(gi);
        return true;
    }
    // OR blocks: union of selections from true blocks
    std::map<OIL*, std::vector<Obj*>> uni;
    bool anyTrue = false;
    size_t i = 0;
    bool firstBlock = true;
    while (i < g.c.size()) {
        size_t j = i;
        while (j < g.c.size() && g.c[j].code != CODE(-1, -25) && g.c[j].code != CODE(-1, -24)) j++;
        evtCount++;
        int stamp = evtCount;
        bool ok = true;
        for (size_t k = i; k < j; k++) if (!evalCond(g.c[k], firstBlock && k == i)) { ok = false; break; }
        if (ok) {
            anyTrue = true;
            for (OIL* l : oilList) if (l->selStamp == stamp) {
                auto& u = uni[l];
                for (Obj* o : l->sel) if (std::find(u.begin(), u.end(), o) == u.end()) u.push_back(o);
            }
        }
        firstBlock = false;
        i = j + 1;
    }
    if (!anyTrue) return false;
    evtCount++;
    for (auto& kv : uni) { kv.first->sel = kv.second; kv.first->selStamp = evtCount; }
    callActions(gi);
    return true;
}

void Run::runList(const std::vector<int>& list) {
    for (int gi : list) {
        if (fr == nullptr) return;
        Group& g = fr->groups[gi];
        bool fired = evalGroup(gi);
        if (fired && (g.flags & 128) && (g.flags & 0x8000)) return;   // else-if chain break
    }
}

void Run::runTrigger(const std::vector<int>& groups) {
    SelSave s = saveSel(this);
    for (int gi : groups) { evalGroup(gi); }
    restoreSel(this, s);
}

void Run::fireObjectTrigger(int code, Obj* o, int param0) {
    short hi = (short)(code >> 16);
    int saveT = curTrigger; Obj* saveO = trigObj; int saveP = trigParam0;
    trigObj = o; trigParam0 = param0;
    if (hi == -2) {
        curTrigger = 4;
        auto it = codeTriggers.find(-2 << 16);
        if (it != codeTriggers.end()) {
            std::vector<int> mine;
            for (int gi : it->second) {
                Evt& c = fr->groups[gi].c[0];
                std::vector<OIL*> ls; collectOils(c.oi, ls);
                if (std::find(ls.begin(), ls.end(), o->oil) != ls.end()) mine.push_back(gi);
            }
            if (!mine.empty()) runTrigger(mine);
        }
    } else if (hi == -20 || hi == -21) {
        curTrigger = 5; trigParam0 = hi;
        auto it = codeTriggers.find(hi << 16);
        if (it != codeTriggers.end()) runTrigger(it->second);
    }
    curTrigger = saveT; trigObj = saveO; trigParam0 = saveP;
}

void Run::fireExtTrigger(Obj* o, int num) {
    int code = CODE(o->type, -(81 + num));
    auto it = codeTriggers.find(code);
    if (it == codeTriggers.end()) return;
    int saveT = curTrigger; Obj* saveO = trigObj; int saveP = trigParam0;
    curTrigger = 6; trigObj = o; trigParam0 = code;
    runTrigger(it->second);
    curTrigger = saveT; trigObj = saveO; trigParam0 = saveP;
}

void Run::startLoop(int id, int count) {
    auto it = loopTriggers.find(id);
    SelSave s = saveSel(this);
    int saveId = curLoopId; int saveTrig = curTrigger;
    loopStopped[id] = false;
    for (int i = 0; count < 0 || i < count; i++) {
        loopIndex[id] = i;
        curLoopId = id; curTrigger = 0;
        if (it != loopTriggers.end()) for (int gi : it->second) { evalGroup(gi); if (fr == nullptr) break; }
        if (loopStopped[id] || fr == nullptr) break;
        if (i > 1000000) break;
    }
    curLoopId = saveId; curTrigger = saveTrig;
    restoreSel(this, s);
}

void Run::runForEach(int id, std::vector<Obj*>& list) {
    // groups with EXTONLOOP id as first condition (anywhere in top list)
    std::vector<int> groups;
    for (size_t gi = 0; gi < fr->groups.size(); gi++) {
        auto& g = fr->groups[gi];
        if (!g.c.empty() && (short)(g.c[0].code >> 16) == -41 && (short)(g.c[0].code & 0xFFFF) >= 2 && !g.c[0].p.empty() && g.c[0].p[0].s1 == id) groups.push_back((int)gi);
    }
    SelSave s = saveSel(this);
    int saveId = curLoopId;
    for (Obj* o : list) {
        if (o->dead) continue;
        forEachCur[id] = o;
        curLoopId = -1000 - id;
        for (int gi : groups) evalGroup(gi);
        if (fr == nullptr) break;
    }
    forEachCur.erase(id);
    curLoopId = saveId;
    restoreSel(this, s);
}

// ------------------------------------------------------------ main loop
void extHandleAll(Run* rh);

bool Run::step() {
    loopCount++; totalLoops++;
    flushDestroyed();
    // input
    mouseX = plat::mouseX() + winX; mouseY = plat::mouseY() + winY;
    clickCount = plat::mouseClicked() ? 1 : 0;
    for (int k = 0; k < 256; k++) { bool d = plat::keyDown(k); keysPressed[k] = d && !keys[k]; keys[k] = d; }
    // extensions & animations
    for (size_t i = 0; i < objects.size(); i++) { Obj* o = objects[i]; if (!o->dead && o->ext) o->ext->handle(this); }
    moveObjects();
    for (size_t i = 0; i < objects.size(); i++) { Obj* o = objects[i]; if (!o->dead && o->hasAnim) animate(o); }
    if (nextFrame >= 0) return true;
    // start-of-frame events
    if (loopCount == 1) { curTrigger = 2; runTrigger(startTriggers); curTrigger = 0; }
    // timer events
    for (size_t i = 0; i < timerEvents.size();) {
        if (timer >= timerEvents[i].at) {
            trigString = timerEvents[i].name;
            timerEvents.erase(timerEvents.begin() + i);
            curTrigger = 3;
            auto it = codeTriggers.find(CODE(-4, -6));
            if (it != codeTriggers.end()) runTrigger(it->second);
            curTrigger = 0;
        } else i++;
    }
    if (nextFrame >= 0) return true;
    // main events
    curTrigger = 0;
    runList(topList);
    for (Obj* o : objects) if (!o->dead && o->ext) o->ext->endLoop(this);
    flushDestroyed();
    return !quit;
}
