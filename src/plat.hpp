// FNaF Sister Location Vita port - platform layer (SDL2 on Vita and on desktop)
#pragma once
#include "common.hpp"

struct ImgInfo { uint32_t off = 0, sz = 0; int tf = 0, tw = 0, th = 0, w = 0, h = 0, hx = 0, hy = 0, ax = 0, ay = 0; };

namespace gfx {
bool init(int appW, int appH, int screenW, int screenH);
void shutdown();
const ImgInfo* info(int handle);
void begin(int bgColor);
void end();
// draw image with hotspot at (x,y) frame coordinates
void image(int handle, float x, float y, float sx, float sy, float angle, int opacity, uint32_t rgb, bool additive);
void rect(int x, int y, int w, int h, uint32_t rgb, int opacity);
void imagePart(int h, float x, float y, int w, int hh);
void text(int font, const std::string& s, int x, int y, int w, int h, uint32_t rgb, int flags, int opacity);
void measure(int font, const std::string& s, int& w, int& h);
void setFonts(const std::map<int, struct FontDef>* fonts);
bool alphaAt(int handle, int px, int py);   // pixel opacity test (local image coords)
void screenshot(const char* path);
void setPerspective(bool on, float amount);
void flushCache();
void preload(const std::vector<int>& imgs);
void prefetchAsync(const std::vector<int>& imgs);
void pump(size_t maxBytes);
}

namespace snd {
bool init();
void shutdown();
void play(int sound, int channel, int loops, int volume);   // channel -1 = any, loops 0 = infinite
void stopSound(int sound);
void stopChannel(int ch);
void stopAll();
void setChannelVolume(int ch, int vol);
void setMainVolume(int vol);
bool channelPlaying(int ch);
bool channelPaused(int ch);
void pauseChannel(int ch, bool p);
void pauseAll(bool p);
int  channelPos(int ch);
int  channelSound(int ch);
bool soundPlaying(int sound);
int  soundPos(int sound);
int  channelVolume(int ch);
int  channelDuration(int ch);
int  mainVolume();
void setChannelPan(int ch, int pan);
}

namespace plat {
struct Touch { int id; float x, y; bool down; };
void pollInput();
bool quitRequested();
int mouseX();        // frame coordinates
int mouseY();
bool mouseDown();
bool mouseClicked();  // went down this poll
bool keyDown(int vk);
bool keyPressed(int vk);
const std::vector<Touch>& touches();
std::vector<int>& newTouches();
std::vector<int>& endedTouches();
extern std::map<int, std::pair<float, float>> lastPos;
void vibrate(int ms);
}
