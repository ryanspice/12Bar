#pragma once
#include "host.hpp"

using Color = D2D1_COLOR_F;
using Rect = D2D1_RECT_F;
inline Color color(unsigned hex,float a=1.f) { return D2D1::ColorF(hex,a); }
inline Rect rect(float x,float y,float w,float h) { return D2D1::RectF(x,y,x+w,y+h); }
inline float f(int value) { return static_cast<float>(value); }
inline Rect bounds(const Tile& e) { return rect(f(e.x),f(e.y),f(e.w),f(e.h)); }
inline Rect inset(Rect r,float pad) { return {r.left+pad,r.top+pad,r.right-pad,r.bottom-pad}; }
inline float midX(Rect r) { return (r.left+r.right)*.5f; }
inline float midY(Rect r) { return (r.top+r.bottom)*.5f; }

class Canvas {
public:
    Surface& surface;
    ID2D1RenderTarget* rt;
    const Model& model;
    ComPtr<ID2D1SolidColorBrush> brush;
    Color text,muted,accent,rule,hover,selection;
    bool dark;
    Canvas(Surface& s,const Model& m);
    const Scene* shown{};
    Rect place(const Tile& e) const;  // where a rail tile is painted right now
    bool material(Rect r,float radius,float alpha);
    void startIcon(float x,float y,float size);
    void fill(Rect r,float radius,Color c);
    void stroke(Rect r,float radius,Color c,float thickness=1.f);
    void line(float x1,float y1,float x2,float y2,Color c,float thickness=1.f);
    void gradient(Rect r,float radius,Color a,Color b,bool diagonal=false);
    void word(const wstring& value,Rect r,float size,Color c,bool bold=false,bool center=false,bool icon=false);
    void symbol(const wstring& text,float x,float y,float size,Color c);
    void logo(float x,float y,float size);
    void widgets(float x,float y);
    void picture(const Target* target,float x,float y,float size);
    void trayIcon(const TrayIcon& icon,float x,float y,float size);
    void searchField(Rect r);
    void profile(float x,float y,float size);
    void rail(const Tile& e);
    void panel(const Scene& scene,int kind);
    void control(const Tile& e,int kind);
    void settings(const Tile& e);
    void slider(const Tile& e);
    void chat(const Tile& e);
    void chatHeading(Rect r);
    void accentButton(Rect r,bool on);
};
