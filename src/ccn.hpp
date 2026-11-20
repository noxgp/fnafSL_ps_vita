#pragma once
#include "common.hpp"

// ---------------------------------------------------------------- reader
struct Reader {
    const uint8_t* d = nullptr;
    size_t size = 0, p = 0;
    bool uni = true;
    Reader() {}
    Reader(const uint8_t* data, size_t sz, size_t pos = 0) : d(data), size(sz), p(pos) {}
    uint8_t u8() { return d[p++]; }
    int8_t s8() { return (int8_t)d[p++]; }
    uint16_t u16() { uint16_t v = d[p] | (d[p + 1] << 8); p += 2; return v; }
    int16_t s16() { return (int16_t)u16(); }
    int32_t s32() { int32_t v = (int32_t)(d[p] | (d[p + 1] << 8) | (d[p + 2] << 16) | ((uint32_t)d[p + 3] << 24)); p += 4; return v; }
    uint32_t u32() { return (uint32_t)s32(); }
    double fixed64() { uint32_t lo = u32(); int32_t hi = s32(); int64_t v = ((int64_t)hi << 32) | lo; return (double)v / 65536.0 / 65536.0; }
    float fixed32() { return (float)s32() / 65536.0f; }
    int color() { int r = d[p], g = d[p + 1], b = d[p + 2]; p += 4; return (r << 16) | (g << 8) | b; }
    void skip(int n) { p += n; }
    std::string str();
    std::string strn(int n);
};
std::string utf16_to_utf8(const uint16_t* s, size_t n);

// ---------------------------------------------------------------- events
struct Tok {
    int code = 0;
    short oi = -1, oil = -1, num = 0;
    int iv = 0;
    double dv = 0;
    std::string s;
    int extra = -1;   // runtime: loop index etc
};
struct Expr {
    short cmp = 0;
    std::vector<Tok> toks;
    bool constInt(int& v) const { if (toks.size() == 2 && toks[0].code == 0xFFFF) { v = toks[0].iv; return true; } return false; }
};
struct MVar { bool global; int index; int op; bool dbl; int iv; double dv; };
struct Param {
    short code = 0;
    short s1 = 0, s2 = 0;
    int i1 = 0, i2 = 0;
    short oiList = -1, oi = -1, type = 0;
    short posParent = -1, posFlags = 0, posX = 0, posY = 0, posSlope = 0, posAngle = 0;
    int posDir = 0;
    short posTypeParent = 0, posOiList = -1, posLayer = 0, cdpHFII = -1, cdpOi = -1, shtSpeed = 0;
    bool hasExp = false;
    Expr exp;
    std::string str;
    std::vector<short> ois;
    int childStart = -1;    // runtime: child event list
    int mvFlags = 0, mvMasks = 0, mvVals = 0;
    std::vector<MVar> mv;
    int color = 0;
    short x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    std::vector<uint8_t> ext;
};
struct Evt {
    int code = 0;
    short oi = 0, oiList = -1;
    uint8_t flags = 0, flags2 = 0;
    int8_t np = 0;
    uint8_t defType = 0;
    short ident = 0;
    std::vector<Param> p;
    short type() const { return (short)(code & 0xFFFF); }
    short num() const { return (short)(code >> 16); }
    bool neg() const { return (flags2 & 1) != 0; }
};
struct Group {
    uint16_t flags = 0;
    short line = 0;
    int inhibit = 0, inhibitCpt = 0;
    std::vector<Evt> c, a;
    // runtime
    bool isChild = false;
    std::vector<int> childList;     // for parents: indices of direct children (in order)
};
enum {
    EVG_ONCE = 1, EVG_NOTALWAYS = 2, EVG_REPEAT = 4, EVG_NOMORE = 8, EVG_SHUFFLE = 16,
    EVG_STOPCHILD = 128, EVG_HASCHILD = 64, EVG_ORINGROUP = 1024, EVG_ORLOGICAL = 4096,
    EVG_INACTIVE = 16384, EVG_CHILD = 0x8000
};

// ---------------------------------------------------------------- objects
struct AnimDir {
    int minSpeed = 0, maxSpeed = 0, repeat = 0, repeatFrame = 0;
    std::vector<int> frames;
};
struct Anim {
    AnimDir* dirs[32] = {0};
    uint8_t trigo[32] = {0}, antiTrigo[32] = {0};
};
struct AnimHeader {
    int nAnim = 0;
    std::vector<Anim*> anims;
    std::vector<uint8_t> exists;
};
struct PathStep { int speed, dir, dx, dy, cosinus, sinus, length, pause; std::string name; };
struct MoveDef {
    short type = 0, control = 0;
    int8_t moveAtStart = 0, opt = 0;
    int dirAtStart = 0;
    // generic/race
    short speed = 0, accel = 0, decel = 0, rotSpeed = 0, bounce = 0, dirs = 0;
    // ball
    short mbSpeed = 0, mbBounce = 0, mbAngles = 0, mbSecurity = 0, mbDecelerate = 0;
    // path
    short mtMinSpeed = 0, mtMaxSpeed = 0;
    int8_t mtLoop = 0, mtRepos = 0, mtReverse = 0;
    std::vector<PathStep> steps;
};
struct TextDef { short font = 0, flags = 0; int color = 0; std::string text; };

enum ExtKind { EK_NONE = 0, EK_INI, EK_MT, EK_KYSO, EK_CALCRECT, EK_CLOCK, EK_LAYER, EK_ANDROIDPLUS, EK_ANDROID, EK_PERSP };
struct OIDef {
    short handle = 0, type = 0, flags = 0;
    int ink = 0, inkParam = 0;
    std::string name;
    int oeFlags = 0;
    short quals[8];
    short flags2 = 0, prefs = 0;
    int identifier = 0, backColor = 0;
    std::vector<int> values;
    int vflags = 0;
    std::vector<std::string> strings;
    AnimHeader* anims = nullptr;
    std::vector<MoveDef> moves;
    bool hasCounter = false;
    int ctInit = 0, ctMin = 0, ctMax = 0;
    // counters display
    int ccx = 0, ccy = 0, dtype = 0, dflags = 0, font = 0;
    std::vector<int> cframes;
    int cColor1 = 0, cColor2 = 0;
    // texts
    int tcx = 0, tcy = 0;
    std::vector<TextDef> texts;
    // extension
    int extVersion = 0, extId = 0, extPrivate = 0, extKind = 0;
    std::vector<uint8_t> extData;
    // backdrop / quick backdrop
    short obstacle = 0, colMode = 0;
    int bcx = 0, bcy = 0, bimg = -1;
    short shape = 0, fill = 0, border = 0, lineFlags = 0;
    int bcolor = 0, c1 = 0, c2 = 0, gflags = 0;
    bool hasFadeIn = false, hasFadeOut = false;
};

struct ShootDummy {};
struct LO { short handle = 0, oiHandle = 0; int x = 0, y = 0; short parentType = 0, value = 0, layer = 0, type = 0; };
struct LayerDef { int options = 0; float xCoef = 1, yCoef = 1; int nBkd = 0, firstLO = 0; std::string name; };

struct FrameDef {
    std::string name;
    int w = 0, h = 0, bg = 0, flags = 0;
    int vx1 = 0, vy1 = 0, vx2 = 0, vy2 = 0;
    std::vector<LO> los;
    std::vector<LayerDef> layers;
    std::vector<Group> groups;
    int maxObjects = 0, maxOi = 0;
    std::vector<std::pair<short, short>> quals;   // (oi, type)
    short opFlags = 0;
    int nFastLoops = 0;
    int randomSeed = -1;
    int mvtTimerBase = 60;
    bool fadeIn = false, fadeOut = false;
};

struct SoundDef { short flags = 0; int length = 0, freq = 0; std::string name; bool exists = false; };
struct FontDef { int height = 12, weight = 400; bool italic = false; std::string face; };

struct App {
    std::vector<uint8_t> file;
    int w = 1024, h = 768;
    int gaFlags = 0, gaNewFlags = 0, gaMode = 0, gaOtherFlags = 0;
    int nFrames = 0, frameRate = 60;
    int borderColor = 0;
    int hdr2Options = 0, hdr2Options2 = 0;
    std::vector<size_t> frameOffsets;
    std::vector<short> frameHandleToIndex;
    std::map<short, OIDef*> ois;
    std::map<int, int> extKinds;   // object type (>= 32) -> ExtKind
    int kindOf(int type) const { auto it = extKinds.find(type); return it == extKinds.end() ? 0 : it->second; }
    std::vector<Value> globalValuesInit;
    std::vector<std::string> globalStringsInit;
    std::vector<SoundDef> sounds;
    std::map<int, FontDef> fonts;
    std::string name;

    bool load(const std::string& path);
    OIDef* oi(short h) { auto it = ois.find(h); return it == ois.end() ? nullptr : it->second; }
    bool loadFrame(int index, FrameDef& f);
};
extern App* gApp;
