// FNaF Sister Location Vita port - runtime structures (Clickteam Fusion subset)
#pragma once
#include "ccn.hpp"
#include "plat.hpp"
#include <set>

struct Obj;
struct Run;
struct OIL;

// ------------------------------------------------------------ extensions
struct ExtBase {
    Obj* ho = nullptr;
    virtual ~ExtBase() {}
    virtual void create(Run* rh) {}
    virtual void handle(Run* rh) {}
    virtual void endLoop(Run* rh) {}
    virtual void destroy(Run* rh) {}
    virtual bool condition(Run* rh, int num, Evt& e) { return false; }
    virtual void action(Run* rh, int num, Evt& e) {}
    virtual Value expression(Run* rh, int num) { return Value(0); }
    virtual bool draws() { return false; }
    virtual void draw(Run* rh) {}
};
ExtBase* create_extension(Run* rh, Obj* o);

// ------------------------------------------------------------ objects
struct Obj {
    int number = 0;
    short oi = 0, type = 0;
    OIDef* def = nullptr;
    OIL* oil = nullptr;
    int x = 0, y = 0;
    int layer = 0;
    int z = 0;                  // draw order within layer
    bool visible = true;
    bool dead = false;
    bool shown = true;          // object-level "hidden" (ACT_EXTHIDE)
    // image
    int img = -1;
    int imgW = 0, imgH = 0, hotX = 0, hotY = 0;   // unscaled image info
    float scaleX = 1, scaleY = 1, angle = 0;
    int ink = 0, inkParam = 0;
    int blend = 0;              // 0 opaque .. 255 invisible ("alpha coefficient")
    int effect = 0;             // shader effect index (unused visually)
    // animation (CRAni port)
    bool hasAnim = false;
    int rcAnim = 0, rcSpeed = 0, rcDir = 0, rcMinSpeed = 0, rcMaxSpeed = 100;
    int raAnimOn = -1, raAnimDir = -1, raAnimFrame = 0, raAnimCounter = 0;
    int raAnimDelta = 0, raAnimDeltaSpeed = 0, raAnimSpeed = -1, raAnimMinSpeed = -1, raAnimMaxSpeed = -1;
    int raAnimNumberOfFrame = 0, raAnimRepeat = 0, raAnimRepeatLoop = 0;
    int raAnimForced = 0, raAnimDirForced = 0, raAnimSpeedForced = 0, raAnimFrameForced = 0, raAnimPreviousDir = -1;
    bool raAnimStopped = false;
    Anim* raAnimOffset = nullptr;
    AnimDir* raAnimDirOffset = nullptr;
    // alterable values
    std::vector<Value> values;
    std::vector<std::string> strings;
    uint32_t flags = 0;
    // counter
    Value cval;
    int cmin = 0, cmax = 0;
    // text / string
    int textCur = 0;
    std::string text;
    int textColor = 0xFFFFFF, textFont = 0, textFlags = 0;
    int boxW = 0, boxH = 0;
    // movement (path)
    int mvType = 0;  MoveDef* mv = nullptr; bool mvStopped = true; int mvSpeed = 0; int mvIndex = 0;
    bool bullet = false; double bulletSpeed = 0;
    int pathStep = 0; double pathPos = 0; int pathPause = 0; double fx = 0, fy = 0;
    int mtSpeed = 0, mtStopSpeed = 0, mtPause = 0, mtLen = 0, mtCos = 0, mtSin = 0, mtXO = 0, mtYO = 0, mtXD = 0, mtYD = 0, mtXS = 0, mtYS = 0; double mtCalc = 0;
    // extension
    ExtBase* ext = nullptr;
    // runtime
    int createdLoop = 0;
    int forEachIndex = 0;
    void setImage(int h);
};

struct OIL {
    short oi = 0;
    OIDef* def = nullptr;
    std::vector<Obj*> objs;      // live objects in creation order
    std::vector<Obj*> sel;       // current selection
    int selStamp = -1, createdStamp = -1;
    std::vector<Obj*> saved;     // child event save
};

struct Trigger {   // list of group indices whose first condition matches
    std::vector<int> groups;
};

struct TimerEvt { std::string name; int64_t at; int loops; int every; };

// ------------------------------------------------------------ runtime
struct Run {
    App* app = nullptr;
    FrameDef* fr = nullptr;
    int frameIndex = 0, nextFrame = -1;
    bool quit = false;
    bool restartFrame = false;
    int64_t timer = 0;          // ms since frame start
    int64_t timerDelta = 16;
    int loopCount = 0;
    int totalLoops = 0;
    int evtCount = 0;           // event stamp for selections
    uint32_t rndSeed = 12345;
    std::vector<Value> gvals;
    std::vector<std::string> gstrs;
    std::vector<Obj*> objects;  // all live objects (creation order)
    std::map<short, OIL*> oils;
    std::unordered_map<short, std::vector<OIL*>> qualCache;   // qualifier -> object lists (per frame)
    std::vector<OIL*> oilList;
    int nextNumber = 1;
    // group handling
    struct GroupInfo { int start = -1, end = -1, parent = -1; bool active = true; };
    std::map<int, GroupInfo> grp;
    std::vector<int> topList;
    std::map<int, std::vector<int>> childLists;   // parent group index -> children
    std::vector<int> groupOwner;                  // group index -> gid containing it (-1)
    // triggers
    std::map<int, std::vector<int>> loopTriggers; // fastloop id -> groups
    std::vector<int> startTriggers, endTriggers;
    std::map<int, std::vector<int>> codeTriggers; // first cond code -> groups (top level)
    // event state
    Group* curGroup = nullptr;
    int curGroupIndex = -1;
    bool actionOn = false;
    int actionLoopIdx = 0;
    Obj* actObj = nullptr; OIL* actOil = nullptr;
    int curLoopId = -1; int curLoopIndex = 0; bool loopStop = false;
    std::map<int, int> loopIndex;
    std::map<int, bool> loopStopped;
    int trigParam0 = 0, trigParam1 = 0; std::string trigString;
    Obj* trigObj = nullptr; Obj* trig2ndObj = nullptr;
    int curTrigger = 0;          // code of trigger being processed (0 = main loop)
    bool childPending = false; Param* childParam = nullptr;
    std::vector<std::map<OIL*, std::vector<Obj*>>> childStack;
    std::vector<TimerEvt> timerEvents;
    std::vector<Obj*> destroyQueue;
    // expression evaluation
    const std::vector<Tok>* toks = nullptr;
    size_t tk = 0;
    // input
    int mouseX = 0, mouseY = 0;
    bool mouseDown = false;
    int clickBtn = -1, clickCount = 0;   // click this loop
    bool keys[256] = {0};
    bool keysPressed[256] = {0};
    // foreach
    std::map<int, std::vector<Obj*>> forEachLists;
    std::map<int, Obj*> forEachCur;
    // misc
    std::vector<bool> layerVisible;
    int displayW = 960, displayH = 544;
    int score[4] = {0, 0, 0, 0}, lives[4] = {3, 3, 3, 3};
    void selectMovement(Obj* o, int n);
    void shoot(Obj* o, Param& p);

    // --- api
    bool init(App* a);
    void startFrame(int index);
    void endFrame();
    bool step();                 // one game loop; returns false to quit
    void draw();
    // objects
    OIL* getOil(short oi);
    void collectOils(short oi, std::vector<OIL*>& out);
    Obj* createObject(short oi, int x, int y, int layer, short hfii);
    void destroyObject(Obj* o);
    void flushDestroyed();
    int  random(int n);
    // selection
    std::vector<Obj*>& selected(OIL* l);
    void selectAllOf(short oi);
    int  selCount(short oi);
    Obj* firstSelected(short oi);
    Obj* exprObject(short oi);
    void setSelection(short oi, const std::vector<Obj*>& v);
    void addCreated(short oi, Obj* o);
    template<class F> bool filter(short oi, bool neg, F pred);
    // events
    void runList(const std::vector<int>& list);
    bool evalGroup(int gi);
    void callActions(int gi);
    void execAction(Evt& a);
    bool evalCond(Evt& c, bool first);
    void runTrigger(const std::vector<int>& groups);
    void fireObjectTrigger(int code, Obj* o, int param0);
    void fireExtTrigger(Obj* o, int num);
    void startLoop(int id, int count);
    void activateGroup(int gid, bool on);
    void recomputeGroup(int gid);
    // expression
    Value evalExpr(const Expr& e);
    int evalInt(Param& p);
    double evalDbl(Param& p);
    std::string evalStr(Param& p);
    Value getExpression();
    Value evalToken();
    Value nextParam();          // for function-like tokens (ext expressions)
    // object helpers
    void updateAnim(Obj* o, bool advance);
    void animate(Obj* o);
    bool collide(Obj* a, Obj* b);
    bool pointIn(Obj* o, int px, int py);
    void layerAdjust(Obj* o, int& px, int& py);   // screen point in frame coords -> coords of the object's layer
    void bbox(Obj* o, int& x1, int& y1, int& x2, int& y2);
    void bboxRaw(Obj* o, int& x1, int& y1, int& x2, int& y2);
    int  objWidth(Obj* o);
    int  objHeight(Obj* o);
    void moveObjects();
    void pathGo(Obj* o, int i);
    void pathStop(Obj* o);
    void pathStart(Obj* o);
    // value helpers
    Value* objValue(Obj* o, int idx);
    std::string* objString(Obj* o, int idx);
    void setCounter(Obj* o, const Value& v);
    void resortZ();
    int zCounter = 0;
    int winX = 0, winY = 0;
    struct Bkd { int x, y, w, h, img, layer, obstacle, type; int color; short oi; };
    std::vector<Bkd> backdrops;
    std::vector<std::pair<int, std::vector<Obj*>>> forEachPending;
    void runForEach(int id, std::vector<Obj*>& list);
    struct GlobSave { std::vector<Value> values; std::vector<std::string> strings; uint32_t flags; Value cval; std::string text; };
    std::map<short, std::vector<GlobSave>> globals;
    std::map<short, size_t> globalsUsed;
    void saveGlobals();
    void collectFrameImages(std::vector<int>& out);
    void collectFrameImagesOf(FrameDef& f, std::vector<int>& out);
};
Value vAddPub(const Value& a, const Value& b);
Value vSubPub(const Value& a, const Value& b);
extern Run* gRun;

template<class F> bool Run::filter(short oi, bool neg, F pred) {
    std::vector<OIL*> ls; collectOils(oi, ls);
    int total = 0;
    for (OIL* l : ls) {
        auto& s = selected(l);
        std::vector<Obj*> keep;
        for (Obj* o : s) if ((bool)pred(o) != neg) keep.push_back(o);
        s.swap(keep);
        total += (int)s.size();
    }
    return total > 0;
}


