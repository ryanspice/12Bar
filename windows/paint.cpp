#include "surface.hpp"
#include "features.hpp"
#include "details.hpp"

void Canvas::logo(float x,float y,float size) {
    // Pane colors from 12Bar's AnimatedStartButton, including the warm lower right.
    constexpr unsigned colors[4][2]={{0x21d4fd,0x005bff},{0xb721ff,0xff2d95},{0x00ff87,0xc8ff00},{0xffb800,0xff3b3b}};
    const float gap=size*.077f, side=(size-gap)/2;
    for (int i=0;i<4;++i) {
        auto r=rect(x-size/2+f(i%2)*(side+gap),y-size/2+f(i/2)*(side+gap),side,side);
        gradient(r,side*.15f,color(colors[i][0]),color(colors[i][1]),true);
    }
}
// The Start button's face is a preference. The 12Bar mark elsewhere is not.
void Canvas::startIcon(float x,float y,float size) {
    const int style=model.prefs[K_START_ICON];
    if (style==0) { logo(x,y,size); return; }
    if (style==4) {
        const float dot=size*.2f, step=(size-dot)/2;
        for (int i=0;i<9;++i) fill(rect(x-size/2+f(i%3)*step,y-size/2+f(i/3)*step,dot,dot),dot/2,text);
        return;
    }
    float side=size;
    if (style==3) {
        gradient(rect(x-size*.6f,y-size*.6f,size*1.2f,size*1.2f),size*.6f,color(0x4cc2ff),color(0x0067c0),true);
        side=size*.58f;
    }
    const float gap=side*.08f, pane=(side-gap)/2;
    for (int i=0;i<4;++i) {
        const auto r=rect(x-side/2+f(i%2)*(pane+gap),y-side/2+f(i/2)*(pane+gap),pane,pane);
        if (style==1) gradient(r,pane*.1f,color(0x5cd0ff),color(0x0078d4),true);
        else fill(r,pane*.1f,style==3?color(0xffffff):text);
    }
}
void Canvas::widgets(float x,float y) {
    gradient(rect(x-5,y-10,14,14),7,color(0xffdf66),color(0xff982b));
    auto cloud=color(dark?0xc9e5ff:0x6eacfa);
    fill(rect(x-11,y,19,9),4.5f,cloud);
    fill(rect(x-7,y-5,13,13),6.5f,cloud);
    gradient(rect(x-11,y+1,19,8),4,color(0xffffff,.18f),color(0x227dea,.44f));
}

static wstring soundIcon(const Audio& value) {
    if (value.level<0 || value.muted || value.level==0) return L"\uE74F";
    return value.level<34?L"\uE993":value.level<67?L"\uE994":L"\uE995";
}

float searchScroll(const Model& m,float width) {
    const auto caret=measureText(m,m.query.substr(0,static_cast<size_t>(m.selTo)),searchSize);
    return std::max(0.f,caret-(width-2*searchInset-2));
}

// Windows' own edit control holds the text. The rail is a layered window and
// cannot host one, so what it holds is painted here.
void Canvas::searchField(Rect r) {
    const auto well=inset(r,5);
    fill(well,(well.bottom-well.top)/2,color(dark?0x080d17:0xffffff,dark?.5f:.72f));
    stroke(inset(well,.5f),(well.bottom-well.top)/2-.5f,rule);
    const Rect box{r.left+searchInset,r.top,r.right-searchInset,r.bottom};
    if (box.right-box.left<4) return;
    const float y=midY(r), left=box.left-searchScroll(model,r.right-r.left);
    auto at=[&](int n){ return left+measureText(model,model.query.substr(0,static_cast<size_t>(n)),searchSize); };
    rt->PushAxisAlignedClip(box,D2D1_ANTIALIAS_MODE_ALIASED);
    if (model.query.empty()) word(L"Search apps, windows and files",box,searchSize,muted);
    if (model.selFrom!=model.selTo) fill({at(model.selFrom),y-10,at(model.selTo),y+10},3,color(accent.r>.4f?0x7fd5ff:0x0069bf,.35f));
    word(model.query,{left,r.top,left+8192,r.bottom},searchSize,text);
    if (model.caretOn && model.selFrom==model.selTo) { const float x=at(model.selTo); fill({x,y-9,x+1.5f,y+9},0,accent); }
    rt->PopAxisAlignedClip();
}

void Canvas::rail(const Tile& e) {
    Rect r=place(e);
    const float round=(r.bottom-r.top)/2;
    const float x=midX(r),y=midY(r);
    const float alpha=f(model.prefs[K_OPACITY])*.01f;
    const bool hot=model.hover==e.id;
    const bool active=model.flow.panel==e.id;
    const bool down=model.pressed==e.id;
    const float zoom=down?.86f:hot?1.0f+.085f*model.phase:1.0f;
    if (e.id==K_BACK) {
        // All depth lives inside the painted capsule. Its transparent exterior
        // is also the native layered window's click-through mask.
        if (material(r,round,alpha)) gradient(r,round,color(0xffffff,dark?.07f:.5f),color(dark?0x000000:0xffffff,dark?.1f:.12f));
        else gradient(r,round,color(dark?0x313848:0xfafcff,alpha),color(dark?0x151c29:0xe3ebf6,alpha));
        stroke(inset(r,.55f),round-.55f,color(dark?0xc7d7f8:0x536684,dark?.25f:.28f));
        stroke(inset(r,1.6f),round-1.6f,color(0xffffff,dark?.05f:.6f));
        if (e.arg==K_MEDIA && model.prefs[K_PROGRESS] && model.media.progress>=0) {
            auto progress=r;
            progress.right=r.left+(r.right-r.left)*f(model.media.progress)/1000.f;
            rt->PushAxisAlignedClip(progress,D2D1_ANTIALIAS_MODE_ALIASED);
            fill(inset(r,1),round-1,selection);
            rt->PopAxisAlignedClip();
        }
        return;
    }
    if (e.id==K_MID) {
        gradient(r,round,color(dark?0x080d17:0x51647e,dark?.56f:.12f),color(dark?0x090c14:0x344664,dark?.65f:.22f));
        stroke(inset(r,.5f),round-.5f,rule);
        return;
    }
    if (e.id==K_PLATE) {
        gradient(r,round,color(dark?0x495466:0xffffff,alpha),color(dark?0x303949:0xf4f8ff,alpha));
        stroke(inset(r,.5f),round-.5f,color(0xffffff,dark?.12f:.8f));
        return;
    }
    if (e.id==K_DIVIDER) { fill(r,0,rule); return; }
    if (e.id==K_EDIT) { searchField(r); return; }
    if (hot || down || active) {
        auto h=inset(r,3);
        if (e.id==K_TITLE) h.left-=2;
        if (e.id==K_TRAY) { const float d=std::min(h.right-h.left,h.bottom-h.top); h=rect(x-d/2,y-d/2,d,d); }
        fill(h,std::min((h.right-h.left)/2,round-3),down||active?selection:hover);
    }
    if (e.id>=K_ICON) {
        if (const auto* icon=model.icon(e.id)) {
            if (icon->token==model.carried) { fill(inset(r,3),std::min((r.right-r.left)/2-3,round-3),selection); stroke(inset(r,3.5f),std::min((r.right-r.left)/2-3.5f,round-3.5f),accent); }
            trayIcon(*icon,x,y,18*zoom);
        }
        return;
    }
    if (e.id>=K_PIN) {
        const Target* t=model.target(e.id);
        picture(t,x,y-1,24*zoom);
        if (e.id>=K_APP && t) {
            float w=hot?13.f:5.f;
            fill(rect(x-w/2,r.bottom-6,w,2.5f),1.25f,hot?accent:t->minimized?rule:muted);
        }
        return;
    }
    switch (e.id) {
    case K_START:
        startIcon(x,y,20*zoom);
        break;
    case K_WIDGETS:
        widgets(r.left+22,y);
        word(L"Widgets",rect(r.left+39,y-15,57,30),12.5f,text,true);
        break;
    case K_SEARCH:
        symbol(glyph(e.id),r.left+22,y,17*zoom,active?accent:text);
        if (e.w>=88) word(L"Search",{r.left+41,r.top,r.right,r.bottom},14,muted);
        break;
    case K_ANCHOR: {
        if (e.arg<0) {
            symbol(L"\uE71D",r.right-22,y,17*zoom,active?accent:text);
            if (hot && !active) { const float w=std::clamp(f(model.flow.elapsed)*.001f,0.f,1.f)*20.f; fill(rect(r.right-22-w/2,r.bottom-5,w,2.4f),1.2f,accent); }
            break;
        }
        const auto target=model.target(e.id);
        gradient(inset(r,2.0f),round-2,color(dark?0x68768e:0xffffff),color(dark?0x30394d:0xdce6f4));
        stroke(inset(r,2.4f),round-2.4f,hot?accent:color(0xffffff,.33f));
        picture(target,x,y,26*zoom*std::min(1.f,(r.right-r.left)/(r.bottom-r.top)));  // grows with a button that is still opening
        if (model.flow.panel==K_WINDOWS || hot) {
            float w=hot?std::clamp(f(model.flow.elapsed)*.001f,0.f,1.f)*20.f:20.f;
            fill(rect(x-w/2,r.bottom-5,w,2.4f),1.2f,accent);
        }
        break;
    }
    case K_TITLE:
        word(model.caption(),{r.left+7,r.top,r.right-12,r.bottom},14,model.away?muted:model.preview<0?text:accent,true);
        break;
    case K_WINDOWS: case K_PINS:
        word(L"+"+std::to_wstring(e.arg),r,12.5f,text,true,true);
        break;
    case K_PLAY: {
        auto b=rect(x-16,y-16,32,32);
        gradient(b,16,color(dark?0x425878:0xffffff),color(dark?0x23334b:0xcddff7));
        stroke(inset(b,.5f),15.5f,rule);
        symbol(model.loading || model.finding?L"\uE895":model.media.playing?L"\uE769":L"\uE768",x+(model.media.playing?0:1),y,15*zoom,accent);
        break;
    }
    case K_MEDIA: {
        const auto name=model.finding?model.stationName():!model.media.title.empty()?model.media.title:model.media.available?wstring(L"Now playing"):model.stationName();
        word(name,{r.left+1,r.top,r.right-27,r.bottom},13,text,true);
        symbol(L"\uE70D",r.right-17,y+1,10,muted);
        break;
    }
    case K_TRAY: symbol(active?L"\uE70E":L"\uE70D",x,y,12,text); break;
    case K_DISPLAY:
        if (model.dimmer) trayIcon(*model.dimmer,x,y,18*zoom);
        else symbol(L"\uE706",x,y,17,text);
        break;
    case K_NETWORK: symbol(linkGlyph(model.link),x,y,17,model.link.kind==Link::None?muted:text); break;
    case K_SOUND: symbol(soundIcon(model.sound),x,y,17,text); break;
    case K_CLOCK:
        if (e.w>=120) {
            word(model.date,{r.left+4,r.top,r.left+61,r.bottom},12.5f,muted,false,true);
            word(model.time,{r.left+61,r.top,r.right-2,r.bottom},13,text,true,true);
        } else word(model.time,r,12.5f,text,true,true);
        break;
    case K_PROFILE: profile(x,y,31*zoom); break;
    case K_DISMISS: symbol(glyph(e.id),x-3,y,11*zoom,hot?text:muted); break;
    default: symbol(glyph(e.id),x,y,18*zoom,text);
    }
}

void Canvas::slider(const Tile& e) {
    const float left=f(sliderStart(e)),right=f(sliderEnd(e));
    const bool audio=isVolume(e.id);
    const auto* app=audio && e.id!=K_VOLUME?&model.sounds.at(static_cast<size_t>(e.id-K_MIX)):nullptr;
    const float y=app?f(e.y+e.h)-16:midY(bounds(e));  // below the app's name
    const int level=app?app->level:model.sound.level;
    const bool quiet=audio && (app?app->muted:model.sound.muted);
    const int value=audio?std::max(0,level):model.prefs[e.id];
    const int lo=audio?0:tb_range(e.id,0), hi=audio?100:tb_range(e.id,1);
    const float pos=left+(right-left)*f(value-lo)/f(hi-lo);
    fill(rect(left,y-2,right-left,4),2,rule);
    fill(rect(left,y-2,pos-left,4),2,quiet?muted:accent);
    fill(rect(pos-9,y-9,18,18),9,color(dark?0x606977:0xfefeff));
    stroke(rect(pos-9,y-9,18,18),9,rule);
    const float radius=model.hover==e.id?6.f:5.f;
    fill(rect(pos-radius,y-radius,2*radius,2*radius),radius,quiet?muted:accent);
    const auto s=audio?(level<0?L"—":std::to_wstring(value)+L"%"):model.value(e.id);
    word(s,rect(right+6,y-16,f(e.x+e.w)-right-8,32),13,text,true,true);
}

void Canvas::accentButton(Rect r,bool on) {
    fill(r,9,on?accent:hover);
    if (!on) stroke(inset(r,.5f),8.5f,rule);
}

void Canvas::settings(const Tile& e) {
    auto r=bounds(e);
    const float x=midX(r),y=midY(r);
    const bool hot=e.id==model.hover;
    if (e.id==K_GROUP) { fill(r,0,color(dark?0x091424:0xdce6f6,.42f)); return; }
    if (e.id==K_HEADING) {
        logo(38,y,22);
        word(L"12Bar",rect(61,y-21,110,42),21,text,true);
        if (e.w>608) word(label(K_PAGE_STYLE+model.flow.section),rect(203,y-16,230,32),21,text,true);
        return;
    }
    if (e.id>=K_PAGE_STYLE && e.id<=K_PAGE_MEDIA) {
        fill(r,8,e.arg?selection:hot?hover:color(0,0));
        if (e.arg) fill(rect(r.left+1,y-9,3,18),1.5f,accent);
        if (e.w>=150) {
            symbol(glyph(e.id),r.left+24,y,16,text);
            word(label(e.id),{r.left+44,r.top,r.right,r.bottom},14,text,e.arg!=0);
        } else word(label(e.id),r,13,text,true,true);
    } else if (e.id==K_EXIT_PANEL || e.id==K_RESET) {
        accentButton(r,e.id==K_EXIT_PANEL);
        word(label(e.id),r,14,e.id==K_EXIT_PANEL?color(dark?0x102337:0xffffff):text,true,true);
    } else {
        fill(r,9,color(dark?0x384050:0xffffff,hot?.92f:.63f));
        stroke(inset(r,.5f),8.5f,rule);
        auto edge=isSlider(e.id)?f(sliderStart(e))-16:r.right-142;
        word(label(e.id),{r.left+16,r.top,edge,r.bottom},14,text,true);
        if (isSlider(e.id)) slider(e);
        else if (e.id==K_MONITOR || e.id==K_FONT || e.id==K_THEME || e.id==K_MATERIAL || e.id==K_IDLE_SEARCH || e.id==K_START_ICON) {
            fill(rect(r.right-144,y-15,128,30),7,hover);
            word(model.value(e.id),rect(r.right-140,y-15,99,30),13,text,true,true);
            symbol(L"\uE70D",r.right-31,y,10,muted);
        } else {
            bool enabled=model.prefs[e.id]!=0;
            fill(rect(r.right-66,y-11,46,22),11,enabled?accent:rule);
            fill(rect(r.right-(enabled?39:62),y-7,14,14),7,enabled?color(dark?0x122138:0xffffff):muted);
            word(model.value(e.id),rect(r.right-122,y-13,49,26),13,muted,false,true);
        }
    }
    if (e.id==model.pressed) fill(r,8,hover);
    if (e.id==model.focus) stroke(inset(r,1),8,accent,1.5f);
    (void)x;
}

// Who the panel is about and exactly what the next question takes along.
void Canvas::chatHeading(Rect r) {
    const auto& c=model.chat;
    const float x=r.left+22, y=midY(r);
    const bool about=!c.subject.title.empty();
    if (c.asking) {
        // Two breathing rings while an answer is on its way.
        const float t=model.reduced?.5f:static_cast<float>(std::fmod((clockMs()-c.since)/1400.,1.));
        for (float lag:{0.f,.5f}) {
            const float s=.5f-.5f*std::cos(6.2832f*(t+lag)), d=19.f+3.f*s;
            stroke(rect(x-d,y-d,2*d,2*d),d,{accent.r,accent.g,accent.b,.25f+.6f*(1-s)},1.f+2.f*s);
        }
    }
    if (about) picture(&c.subject,x,y,c.asking?22.f:28.f); else logo(x,y,c.asking?19.f:23.f);
    word(about?c.subject.title:L"12Bar",{r.left+50,y-23,r.right,y+2},15,text,true);
    // Icons without a caption are named here while the pointer is on them.
    const int id=model.hover;
    wstring line;
    if ((id>=K_DO && id<K_DO+6) || id==K_COPY || id==K_CLEAR || (id>0 && id<K_PIN && !label(id).empty())) line=label(id);
    else if (!model.prefs.share) line=L"Sends only your question";
    else if (!about) line=L"Sends a screenshot of this screen";
    else line=c.selection.empty()?L"Sends a screenshot and the window name":L"Sends a screenshot, the window name and "+std::to_wstring(c.selection.size())+L" selected characters";
    word(line,{r.left+50,y+1,r.right,y+21},12,line==label(id)?accent:muted);
}

void Canvas::control(const Tile& e,int kind) {
    auto r=bounds(e);
    float x=midX(r),y=midY(r);
    if (e.id==K_DIVIDER) { fill(r,0,rule); return; }
    if (e.id==K_CHAT) { chat(e); return; }
    if (e.id==K_HEADING && e.arg==K_ANCHOR) { chatHeading(r); return; }
    if (e.id==K_HEADING) {
        // Names the tray icon under the pointer.
        if (const auto* icon=e.arg==K_TRAY?model.icon(model.hover):nullptr; icon && !icon->tip.empty()) {
            auto name=icon->tip;
            for (auto& c:name) if (c==L'\r' || c==L'\n') c=L' ';
            word(name,{r.left+7,r.top,r.right-8,r.bottom},14,text,true);
            return;
        }
        word(label(e.arg),{r.left+7,r.top,r.right-8,r.bottom},19,text,true);
        if (e.arg==K_SOUND) word(model.output,rect(r.left+75,r.top,r.right-r.left-83,f(e.h)),13,muted,false,true);
        if (e.arg==K_NETWORK) word(model.link.online?L"Internet access":L"No internet",rect(r.right-157,r.top,150,f(e.h)),13,muted,false,true);
        if (e.arg==K_MEDIA) word(model.linkNote,rect(r.right-157,r.top,150,f(e.h)),13,muted,false,true);
        if (e.arg==K_TRAY) word(model.date,rect(r.right-79,r.top,75,f(e.h)),13,muted,false,true);
        return;
    }
    if (e.id==K_EMPTY) {
        if (kind==K_SOUND || kind==K_NETWORK) {
            const auto state=model.network.wifi;
            word(model.listed!=kind?L"One moment…":kind==K_SOUND?L"No app is using sound":e.arg==K_LINE?L"No Ethernet adapter in this PC":
                state==NetworkInfo::NoAdapter?L"No Wi-Fi adapter in this PC":state==NetworkInfo::Off?L"Wi-Fi is turned off":L"Looking for networks…",r,14,muted,false,true);
            return;
        }
        word(kind==K_PINS?L"No pinned apps":kind==K_WINDOWS?L"No open windows":kind==K_TRAY?L"Drag tray icons here to tuck them away":kind==K_MEDIA?L"Links you add appear here":L"No local matches",r,14,muted,false,true);
        return;
    }
    if (e.id==K_EDIT) {
        // Windows' edit control sits inside, in the same color.
        fill(r,9,color(dark?0x111927:0xffffff));
        stroke(inset(r,.5f),8.5f,rule);
        return;
    }
    const bool hot=e.id==model.hover;
    const bool selected=e.id==model.focus;
    const bool tile=kind==K_TRAY && e.arg==1;
    if (kind==K_ANCHOR) {
        const auto& c=model.chat;
        const bool step=e.id>=K_STEP && e.id<K_STEP+3, mode=e.id>=K_MODE && e.id<K_MODE+3;
        const bool off=mode && e.id>K_MODE && model.prefs.dot.empty();
        if (step) fill(r,10,selection);
        if (mode && c.mode==e.id-K_MODE) fill(r,(r.bottom-r.top)/2,selection);
        if (hot || selected || e.id==model.pressed) fill(r,mode?(r.bottom-r.top)/2:9,e.id==model.pressed?selection:hover);
        if (selected) stroke(inset(r,.75f),mode?(r.bottom-r.top)/2:9,accent,1.25f);
        if (step) {
            const auto i=static_cast<size_t>(e.id-K_STEP);
            if (i>=c.steps.size()) return;
            const auto kindOf=c.steps[i].kind;
            symbol(kindOf==Step::Switch?L"\uE8A7":kindOf==Step::Open?L"\uE8E5":kindOf==Step::Check?L"\uE9D5":kindOf==Step::Finish?L"\uE73E":glyph(K_DO+static_cast<int>(kindOf)-1),r.left+21,y,16,accent);
            const wstring shares=kindOf==Step::Check?(c.shot && model.prefs.share?L"sends texts and screenshot":L"sends the question and draft"):kindOf==Step::Finish?(c.shot && model.prefs.share?L"sends texts and screenshot":L"sends all three texts"):L"";
            word(stepLabel(c.steps[i],model),{r.left+42,r.top,r.right-(shares.empty()?8.f:182.f),r.bottom},13.5f,text,true);
            word(shares,{r.right-178,r.top,r.right-10,r.bottom},11.5f,muted,false,true);
        } else if (mode) word(label(e.id),r,13,off?muted:c.mode==e.id-K_MODE?accent:text,c.mode==e.id-K_MODE,true);
        else if (e.id==K_SHARE) symbol(model.prefs.share?L"\uE7B3":L"\uED1A",x,y,17,model.prefs.share?accent:muted);
        else if (e.id==K_SEND) symbol(c.asking?L"\uE71A":glyph(e.id),x,y,16,accent);
        else if (e.id==K_COPY) symbol(c.copied?L"\uE73E":glyph(e.id),x,y,15,muted);
        else if (e.id==K_START) logo(x,y,18);
        else symbol(glyph(e.id),x,y,e.id>=K_DO?15.f:17.f,e.id==K_CLEAR?muted:text);
        return;
    }
    if (e.id==K_PLAY || tile || e.id==K_ACCOUNT) fill(r,12,e.id==K_START?selection:color(dark?0x526079:0xffffff,dark?.30f:.65f));
    const bool still=isVolume(e.id) || (e.id>=K_LINE && e.id<K_WIFI);
    if ((hot && !still) || selected || (e.id==model.pressed && !still)) fill(r,9,(selected || e.id==model.pressed)?selection:hover);
    if (selected) stroke(inset(r,.75f),9,accent,1.25f);
    if (const auto* icon=model.icon(e.id)) {
        if (icon->token==model.carried) { fill(r,9,selection); stroke(inset(r,.75f),9,accent,1.25f); }
        trayIcon(*icon,x,y,20);
        return;
    }
    if (tile) {
        symbol(glyph(e.id),x,y-10,21,hot?accent:text);
        word(label(e.id),rect(r.left,y+3,f(e.w),25),e.w<88?11.f:12.5f,text,true,true);
        return;
    }
    if (auto t=model.target(e.id); t && e.id>=K_RESULT) {
        picture(t,r.left+24,y,25);
        auto source=t->source==Source::Window?(t->minimized?L"Minimized":L"Open"):
            t->source==Source::Recent?L"Recent":t->source==Source::Pinned?L"Pinned":L"App";
        word(t->title,{r.left+49,r.top,r.right-79,r.bottom},14,text,true);
        word(source,rect(r.right-80,r.top,77,f(e.h)),11.5f,muted,false,true);
    } else if (e.id==K_PLAY) {
        fill(rect(r.left+12,y-20,40,40),20,selection);
        symbol(model.finding?L"\uE895":model.media.playing?L"\uE769":L"\uE768",r.left+32,y,19,accent);
        const auto title=model.finding?model.stationName():!model.media.title.empty()?model.media.title:model.media.available?wstring(L"Now playing"):model.stationName();
        word(title,{r.left+65,y-25,r.right-12,y},14,text,true);
        auto artist=model.finding?wstring(L"Finding the sound…"):model.media.available?(model.media.artist.empty()?L"Windows media":model.media.artist):model.prefs.stations.empty()?L"Nothing playing":L"Selected link";
        word(artist,{r.left+65,y,r.right-12,y+23},12.5f,muted);
    } else if (e.id>=K_STATION && e.id<K_REMOVE) {
        const auto index=static_cast<size_t>(e.id-K_STATION);
        if (index>=model.prefs.stations.size()) return;
        const auto& s=model.prefs.stations[index];
        const bool chosen=index==model.prefs.station;
        if (chosen) fill(rect(r.left+1,y-9,3,18),1.5f,accent);
        symbol(glyph(K_MEDIA),r.left+23,y,17,chosen?accent:text);
        word(stationTitle(s),{r.left+46,y-20,r.right-5,y+3},13.5f,text,chosen);
        word(linkHost(s.url),{r.left+46,y+1,r.right-5,y+19},11.5f,muted);
    } else if (e.id==K_ADD) symbol(glyph(e.id),x,y,16,accent);
    else if (e.id>=K_REMOVE && e.id<K_REMOVE+100) symbol(L"\uE8BB",x,y,11,hot?text:muted);
    else if (e.id==K_ACCOUNT) {
        profile(r.left+34,y,44);
        word(model.user,{r.left+70,y-25,r.right-8,y+1},16,text,true);
        word(label(e.id),{r.left+70,y+1,r.right-8,y+23},12.5f,muted);
    } else if (e.id==K_MUTE) symbol(soundIcon(model.sound),x,y,19,text);
    else if (e.id==K_VOLUME) slider(e);
    else if (e.id>=K_SPEAKER && e.id<K_LINE) {
        const auto index=static_cast<size_t>((e.id-K_SPEAKER)%100);
        if (index>=model.sounds.size()) return;
        const auto& app=model.sounds[index];
        if (e.id>=K_MIX) {
            word(app.face.title,{r.left+1,r.top+3,r.right-8,r.top+25},13.5f,app.muted?muted:text,app.active);
            slider(e);
            return;
        }
        if (app.face.path.empty()) symbol(L"\uE770",x,y,20,text);
        else picture(&app.face,x,y,26);
        if (app.muted) {
            fill(rect(x+3,y+3,18,18),9,color(dark?0x1a2230:0xf4f8ff));
            symbol(glyph(K_MUTE),x+12,y+12,11,text);
        }
    } else if (e.id==K_FOLD || e.id==K_FOLD+1) {
        const bool wired=e.id==K_FOLD;
        const auto& net=model.network;
        const auto joined=std::find_if(net.networks.begin(),net.networks.end(),[](const WifiNet& n){return n.connected;});
        const bool on=wired?std::any_of(net.wired.begin(),net.wired.end(),[](const WiredPort& p){return p.up;}):joined!=net.networks.end();
        const wstring state=model.listed!=kind?L"":on?(wired?wstring(L"Connected"):joined->name):!wired && net.wifi==NetworkInfo::NoAdapter?L"No adapter":
            !wired && net.wifi==NetworkInfo::Off?L"Off":L"Not connected";
        fill(r,9,color(dark?0x526079:0xffffff,dark?.24f:.55f));
        symbol(glyph(e.id),r.left+23,y,17,on?accent:text);
        word(label(e.id),{r.left+46,r.top,r.left+130,r.bottom},14.5f,text,true);
        word(state,{r.left+134,r.top,r.right-38,r.bottom},13,muted);
        symbol(e.arg?L"\uE70E":L"\uE70D",r.right-20,y,11,muted);
    } else if (e.id>=K_LINE && e.id<K_WIFI) {
        const auto index=static_cast<size_t>(e.id-K_LINE);
        if (index>=model.network.wired.size()) return;
        const auto& port=model.network.wired[index];
        if (hot) fill(r,9,hover);
        fill(rect(r.left+19,y-4,8,8),4,port.up?color(dark?0x5fd38a:0x1f9d55):muted);
        word(port.name,{r.left+46,y-21,r.right-6,y+2},13.5f,text,port.up);
        word(port.detail,{r.left+46,y+1,r.right-6,y+20},12,muted);
    } else if (e.id>=K_WIFI && e.id<K_FOLD) {
        const auto index=static_cast<size_t>(e.id-K_WIFI);
        if (index>=model.network.networks.size()) return;
        const auto& net=model.network.networks[index];
        symbol(linkGlyph({Link::Wifi,true,net.bars,{}}),r.left+23,y,17,net.connected?accent:text);
        word(net.name,{r.left+46,r.top,r.right-112,r.bottom},13.5f,text,net.connected);
        word(net.connected?L"Connected":net.name==model.joining?L"Connecting…":!net.profile.empty()?L"Saved":net.secured?L"":L"Open",
            {r.right-108,r.top,r.right-32,r.bottom},12,muted,false,true);
        if (net.secured) symbol(L"\uE72E",r.right-18,y,11,muted);
    }
    else if (e.id==K_PREVIOUS || e.id==K_MORE) symbol(glyph(e.id),x,y,15,text);
    else {
        if (e.id==K_SETTINGS) logo(r.left+23,y,17);
        else symbol(glyph(e.id),r.left+23,y,17,e.id==K_QUIT?color(dark?0xff9c9c:0xab1f34):text);
        word(e.id==K_SIGNIN?model.describe(e.id):label(e.id),{r.left+46,r.top,r.right-5,r.bottom},13.5f,text);
    }
}

void Canvas::panel(const Scene& scene,int kind) {
    if (!scene.count) return;
    Rect base=bounds(scene.tiles[0]);
    float radius=kind==K_SETTINGS?0.f:14.f;
    float a=kind==K_SETTINGS?(model.framed?.16f:1.f):.98f;
    if (kind!=K_SETTINGS && material(base,radius,1.f)) fill(base,radius,color(dark?0x1a2230:0xffffff,dark?.25f:.3f));
    else gradient(base,radius,color(dark?0x202a3c:0xeef5ff,a),color(dark?0x151b27:0xe4ebf4,a),true);
    if (radius>0) stroke(inset(base,.6f),radius-.6f,color(dark?0x7a91b0:0x8a9bb0,.51f));
    for (size_t i=1;i<scene.count;++i) {
        if (kind==K_SETTINGS) settings(scene.tiles[i]);
        else control(scene.tiles[i],kind);
    }
}

void paint(Surface& target,const Scene& scene,const Model& m,int kind) {
    Canvas c(target,m);
    c.shown=kind?nullptr:&scene;
    if (kind) c.panel(scene,kind);
    else for (size_t i=0;i<scene.count;++i) if (!(scene.moving && scene.waiting[i]) && target.touches(scene.tiles[i])) c.rail(scene.tiles[i]);
    target.finish();
}

void paintFixture(Surface& target,const Scene& bar,const Scene* popup,const Model& m,int width,int height,double factor) {
    target.begin(px(width,factor),px(height,factor),factor);
    Canvas c(target,m);
    c.gradient(rect(0,0,f(width),f(height)),0,color(m.dark?0x18235c:0xafd5ff),color(m.dark?0x32539d:0xe4ceff),true);
    for (size_t i=0;i<bar.count;++i) c.rail(bar.tiles[i]);
    if (popup && popup->count) {
        target.rt->SetTransform(D2D1::Matrix3x2F::Translation(f(popup->tiles[0].arg),62));
        c.panel(*popup,m.flow.panel);
        target.rt->SetTransform(D2D1::Matrix3x2F::Identity());
    }
    target.finish();
}
