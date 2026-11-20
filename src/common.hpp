// FNaF Sister Location Vita port - Clickteam Fusion runtime subset
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <algorithm>
#include <functional>

void logf_(const char* fmt, ...);
#define LOG(...) logf_(__VA_ARGS__)

std::string data_path(const char* name);   // read-only game data dir
std::string save_path(const char* name);   // writable save dir
uint64_t now_ms();

struct Value {
    enum T : uint8_t { INT = 0, DBL = 1, STR = 2 };
    T t = INT;
    int i = 0;
    double d = 0;
    std::string s;
    Value() {}
    Value(int v) : t(INT), i(v) {}
    Value(double v) : t(DBL), d(v) {}
    Value(const std::string& v) : t(STR), s(v) {}
    Value(const char* v) : t(STR), s(v) {}
    int getInt() const { return t == INT ? i : (t == DBL ? (int)d : 0); }
    double getDouble() const { return t == INT ? (double)i : (t == DBL ? d : 0.0); }
    const std::string& getString() const { static std::string e; return t == STR ? s : e; }
    bool isNum() const { return t != STR; }
    void setInt(int v) { t = INT; i = v; }
    void setDouble(double v) { t = DBL; d = v; }
    void setString(const std::string& v) { t = STR; s = v; }
};

// comparisons used by Clickteam (cmp codes): 0 =, 1 <>, 2 <=, 3 <, 4 >=, 5 >
bool compareValues(const Value& a, const Value& b, int cmp);
inline bool compareInts(int a, int b, int cmp) {
    switch (cmp) {
        case 0: return a == b; case 1: return a != b; case 2: return a <= b;
        case 3: return a < b; case 4: return a >= b; case 5: return a > b;
    }
    return false;
}

std::string lower(const std::string& s);
std::string fmt_double(double d);
