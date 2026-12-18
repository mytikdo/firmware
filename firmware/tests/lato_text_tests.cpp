#include "TikDoText.hpp"
#include "TikDoRefreshPlan.hpp"
#include <cassert>
#include <iostream>
struct Surface {
    int left=24,right=400,top=90,bottom=190,n=0;
    void drawBitmap(int x,int y,const uint8_t* data,int w,int h,uint16_t) {
        assert(x>=left && x+w<=right); assert(y>=top && y+h<=bottom);
        assert(data && w>0 && h>0); ++n;
    }
};
int main() {
    using namespace tikdo;
    using namespace tikdo::text;
    const char* examples[]={"Hasen füttern","Trinkflasche füllen","Ranzen packen","Lesen","Zimmer aufräumen","Pflanzen gießen","Ä Ö Ü ä ö ü ß ẞ","Tür öffnen – Café €","", "  ","Das ist ein sehr langer Aufgabentext mit vielen Umlauten: äöü", "🙂", "\xc3", "\xed\xa0\x80"};
    for(auto s:examples) {
        Surface d; auto l=layout(s,376); assert(l.extents.width()<=376);
        assert(drawTask(d,s,24,140,376,0)==l.truncated);
        if(*s && *s!=' ') assert(d.n>0);
        std::cout << s << " | " << (l.font==&lato::font38?38:32) << " px | " << l.extents.width() << " px | " << (l.truncated?"truncated":"fits") << '\n';
    }
    assert(!layout("Trinkflasche füllen",376).truncated);
    auto smaller=layout("Trinkflasche füllen und",376);
    assert(smaller.font==&lato::font32 && !smaller.truncated);
    assert(layout(examples[10],376).truncated);
    const char* p="äÖß🙂"; assert(next(p)==0xE4);assert(next(p)==0xD6);assert(next(p)==0xDF);assert(next(p)==0x1F642);assert(next(p)==0);
    assert(lookup(lato::font38,0x1F642).code=='?');
    for(const auto* f:{&lato::font38,&lato::font32})
        for(uint32_t cp:{0xC4u,0xD6u,0xDCu,0xE4u,0xF6u,0xFCu,0xDFu})
            assert(lookup(*f,cp).code==cp);
    Surface narrow; narrow.right=25; assert(drawTask(narrow,"abc",24,140,1,0)); assert(narrow.n==0);
    static_assert(lato::atlasBytes+lato::secondaryAtlasBytes<=32768);
    const char* details[]={"Ab 16:00 Uhr","Ab 09.12. 06:00 Uhr","Nächster Start: 11.12. 06:00","Datum/Uhrzeit einstellen","Di., 8. Dezember","So., 1. März","Setup: 192.168.4.1","Speicher prüfen","ÄÖÜäöüß"};
    for(auto s:details) {
        Surface d; d.top=128; d.bottom=152;
        auto l=layoutSecondary(s,376);
        assert(l.font==&lato::font20 && !l.truncated);
        assert(!drawSecondary(d,s,24,140,376,0));
        assert(!drawSecondary(d,s,24,140,376,0,true));
        assert(d.n>0);
    }
    // R4.6.1 footer: fixed battery/brand/date columns, shifted as a unit.
    for(auto s:{"0 %","62 %","100 %","-- %"}) {
        Surface d; d.left=layoutLeft+45; d.right=refreshBatteryRight; d.top=736; d.bottom=784;
        assert(!drawSecondary(d,s,d.left,footerCenterY,d.right-d.left,0));
    }
    for(auto s:{"Mo, 30.11.","Di, 15.12.","Mi, 31.12.","Do, 01.01.","Fr, 09.10.","Sa, 08.08.","So, 06.09."}) {
        Surface d; d.left=footerDateLeft; d.right=layoutRight; d.top=736; d.bottom=784;
        assert(!drawSecondary(d,s,d.left,footerCenterY,d.right-d.left,0,true));
    }
    for(auto s:{"Datum/Uhrzeit einstellen","Nicht gespeichert","Speicher prüfen","Aufgaben einrichten","Akku laden"}) {
        Surface d; d.left=refreshBatteryRight+8; d.right=layoutRight; d.top=736; d.bottom=784;
        assert(!drawSecondary(d,s,d.left,footerCenterY,d.right-d.left,0));
    }
    for(auto s:{"Feed the rabbits","Fill water bottle","Pack school bag","Read for 20 min","Tidy your room","Water the plants"}) {
        Surface d; d.left=layoutLeft; d.right=layoutLeft+376;
        assert(!drawTask(d,s,layoutLeft,140,376,0));
    }
    {
        Surface d; d.left=refreshBatteryRight; d.right=footerDateLeft; d.top=736; d.bottom=784;
        const auto l=layoutSecondary("TikDo",120);
        assert(!l.truncated);
        assert(!drawLayout(d,"TikDo",l,layoutCenter-l.extents.width()/2,footerCenterY,0));
    }
    for(auto s:{"192.168.4.1  PW: WWWWWWWWWWWW","Tastentest  PW: WWWWWWWWWWWW"}) {
        Surface d; d.left=layoutLeft; d.right=layoutRight; d.top=772; d.bottom=800;
        const auto l=layoutSecondary(s,432);
        assert(!l.truncated);
        assert(!drawLayout(d,s,l,layoutCenter-l.extents.width()/2,786,0));
    }
    Surface shortLine; shortLine.right=74;
    assert(drawSecondary(shortLine,"Nächster Start: 11.12. 06:00",24,140,50,0));
    std::cout<<"PASS: glyph lookup, UTF-8, bounds, size fallback, ellipsis, unsupported characters\n";
}
