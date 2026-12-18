#pragma once
// Dynamic UTF-8 text drawing for a GFX-compatible monochrome surface.
// Generated glyph data is const and memory mapped in flash on ESP32-S3.
#include "TikDoLatoData.hpp"
#include "TikDoLatoSmallData.hpp"
#include <cstdint>
#include <algorithm>
#include <initializer_list>

namespace tikdo::text {
using lato::Font;
using lato::Glyph;

// Invalid UTF-8 consumes one byte, producing a visible replacement '?'.
inline uint32_t next(const char*& p) {
    const auto* s = reinterpret_cast<const unsigned char*>(p);
    if (!*s) return 0;
    unsigned n=0; uint32_t cp=0;
    if (*s<128) { ++p; return *s; }
    if (*s>=0xC2 && *s<=0xDF) {n=2; cp=*s&31;}
    else if (*s>=0xE0 && *s<=0xEF) {n=3; cp=*s&15;}
    else if (*s>=0xF0 && *s<=0xF4) {n=4; cp=*s&7;}
    else {++p; return '?';}
    for (unsigned i=1;i<n;++i) {
        if (!s[i] || (s[i]&0xC0)!=0x80) {++p; return '?';}
        cp=(cp<<6)|(s[i]&63);
    }
    if ((n==3 && cp<0x800)||(n==4 && cp<0x10000)||
        (cp>=0xD800 && cp<=0xDFFF)||cp>0x10FFFF) {++p; return '?';}
    p+=n; return cp;
}
inline const Glyph& lookup(const Font& f,uint32_t cp) {
    size_t lo=0, hi=f.count;
    while(lo<hi) {size_t m=lo+(hi-lo)/2; if(f.glyphs[m].code<cp) lo=m+1; else hi=m;}
    if(lo<f.count && f.glyphs[lo].code==cp) return f.glyphs[lo];
    // Generated tables always include ASCII '?'.
    return lookup(f,'?');
}
struct Extents {
    int advance64=0, left=0, right=0;
    int width() const {return std::max(right,(advance64+63)/64)-left;}
};
inline int pen(const Extents& e) {return (e.advance64+32)/64;}
inline void add(Extents& e,const Glyph& g) {
    if(g.w) {e.left=std::min(e.left,pen(e)+g.x); e.right=std::max(e.right,pen(e)+g.x+g.w);}
    e.advance64+=g.advance64;
}
inline Extents measure(const Font& f,const char* s) {
    Extents e;
    while(*s) add(e,lookup(f,next(s)));
    return e;
}
struct Layout {const Font* font; const char* end; Extents extents; bool truncated; bool ellipsis;};
inline Layout layoutWithFonts(const char* s,int maxWidth,std::initializer_list<const Font*> fonts) {
    for(const Font* f : fonts) {
        Extents e=measure(*f,s);
        if(e.width()<=maxWidth) {const char* end=s; while(*end) ++end; return {f,end,e,false,false};}
    }
    const Font& f=**(fonts.end()-1);
    const Glyph& dots=lookup(f,0x2026);
    Extents e, withDots; add(withDots,dots);
    if(withDots.width()>maxWidth) return {&f,s,{},true,false};
    const char* end=s; const char* p=s;
    while(*p) {
        auto cp=next(p); Extents candidate=e; add(candidate,lookup(f,cp));
        Extents candidateDots=candidate; add(candidateDots,dots);
        if(candidateDots.width()>maxWidth) break;
        e=candidate; withDots=candidateDots; end=p;
    }
    return {&f,end,withDots,true,true};
}
inline Layout layout(const char* s,int maxWidth) {
    return layoutWithFonts(s,maxWidth,{&lato::font38,&lato::font32});
}
inline Layout layoutSecondary(const char* s,int maxWidth) {
    return layoutWithFonts(s,maxWidth,{&lato::font20});
}
// x is the left edge of the allowed ink area; centerY is the row center.
// Returns true if the displayed text had to be shortened.
template<class Display>
bool drawLayout(Display& d,const char* s,const Layout& l,int x,int centerY,uint16_t color) {
    const auto& f=*l.font;
    const int origin=x-l.extents.left;
    const int baseline=centerY-(static_cast<int>(f.top)+f.bottom)/2;
    Extents e;
    auto draw=[&](const Glyph& g) {
        if(g.w && g.h) d.drawBitmap(origin+pen(e)+g.x,baseline+g.y,f.bits+g.offset,g.w,g.h,color);
        add(e,g);
    };
    while(s<l.end) draw(lookup(f,next(s)));
    if(l.ellipsis) draw(lookup(f,0x2026));
    return l.truncated;
}
template<class Display>
bool drawTask(Display& d,const char* s,int x,int centerY,int maxWidth,uint16_t color) {
    return drawLayout(d,s,layout(s,maxWidth),x,centerY,color);
}
template<class Display>
bool drawSecondary(Display& d,const char* s,int x,int centerY,int maxWidth,uint16_t color,bool right=false) {
    const auto l=layoutSecondary(s,maxWidth);
    if(right) x+=maxWidth-l.extents.width();
    return drawLayout(d,s,l,x,centerY,color);
}
} // namespace tikdo::text
