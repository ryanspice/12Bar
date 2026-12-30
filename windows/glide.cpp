#include "features.hpp"

// How the rail gets from one layout to the next. Tiles that keep their order
// slide together and so never cross. One that is new, or that changes sides,
// would pass over the others, so it waits until its own place is free.

static D2D1_RECT_F area(const Tile& e) {
    return {static_cast<float>(e.x),static_cast<float>(e.y),static_cast<float>(e.x+e.w),static_cast<float>(e.y+e.h)};
}

D2D1_RECT_F Scene::glide(const Scene& before) {
    D2D1_RECT_F box{1e6f,0,-1e6f,0};
    // With no app in front, search sits in the middle and the center button to
    // its right. Otherwise search is left of the pins and the button in the middle.
    const auto* was=before.find(K_ANCHOR);
    const auto* is=find(K_ANCHOR);
    const bool swapped=was && is && (was->arg<0)!=(is->arg<0);
    auto placeOf=[&](size_t j) { return before.moving?before.shown[j]:area(before.tiles[j]); };
    // An app in front that keeps its place among the pins has that place in the
    // button's arg. The rail then slides as one row: the button starts where
    // the app's pin was, and the pin of the previous app where the button was.
    auto placed=[](const Tile* t){ return t && t->arg>1?t->arg-1:0; };
    const int left=placed(was), next=placed(is);
    auto usable=[&](const Tile* t){ return t && !(before.moving && before.waiting[static_cast<size_t>(t-before.tiles.data())]); };
    auto spot=[&](const Tile* t){ return placeOf(static_cast<size_t>(t-before.tiles.data())); };
    const auto* source=next?before.find(K_PIN+next-1):nullptr;
    const bool slides=was && is && !swapped && left!=next && usable(was) && (!next || usable(source));
    D2D1_RECT_F start{};
    if (slides && next) start=spot(source);
    else if (slides) {
        // An app without a pin comes in between the pins and the open apps.
        start=spot(was);
        for (size_t j=0;j<before.count;++j) if (const int id=before.tiles[j].id; id==K_TITLE || id==K_PINS || (id>=K_PIN && id<K_APP))
            start.right=std::max(start.right,placeOf(j).right);
        start.left=start.right;
    }
    for (size_t i=0;i<count;++i) {
        const auto& e=tiles[i];
        const auto end=area(e);
        from[i]=end; fresh[i]=e.id>0;
        if (slides && (e.id==K_ANCHOR || e.id==K_PLATE || e.id==K_TITLE)) {
            from[i]={e.id==K_TITLE?start.right:start.left,end.top,start.right,end.bottom};
            fresh[i]=false;
            continue;
        }
        if (slides && left && e.id==K_PIN+left-1) { from[i]=spot(was); from[i].top=end.top; from[i].bottom=end.bottom; fresh[i]=false; continue; }
        for (size_t j=0;j<before.count;++j) {
            const auto& old=before.tiles[j];
            // The plate behind the title grows out of the one behind search.
            const bool plate=swapped && e.id==K_PLATE && old.id==K_MID;
            // Rails share one id and are told apart by what they hold.
            if (!plate && (old.id!=e.id || ((e.id==K_BACK || e.id==K_DIVIDER) && old.arg!=e.arg))) continue;
            if (e.id==K_DIVIDER && std::abs(old.x-e.x)>200) continue;
            if (swapped && (e.id==K_SEARCH || e.id==K_ANCHOR)) break;
            if (before.moving && before.waiting[j]) break;
            from[i]=placeOf(j); fresh[i]=false;
            break;
        }
        // The search field unfolds from its icon.
        if ((e.id==K_EDIT || e.id==K_DISMISS) && !before.find(e.id)) if (const auto* old=before.find(K_SEARCH)) {
            from[i]={static_cast<float>(old->x),end.top,static_cast<float>(old->x+old->w),end.bottom};
            fresh[i]=false;
        }
    }
    // Whatever would still have to pass over another control waits instead. The
    // pins and apps give way to the fixed controls.
    for (size_t i=0;i<count;++i) for (size_t j=i+1;j<count && !fresh[i];++j) {
        if (tiles[i].id<=0 || tiles[j].id<=0 || fresh[j]) continue;
        if ((from[i].left-from[j].left)*static_cast<float>(tiles[i].x-tiles[j].x)>=0) continue;
        const size_t k=tiles[j].id>=K_PIN || tiles[i].id<K_PIN?j:i;
        from[k]=area(tiles[k]); fresh[k]=true;
    }
    for (size_t i=0;i<count;++i) {
        const auto end=area(tiles[i]);
        const auto& a=from[i];
        if (std::abs(a.left-end.left)+std::abs(a.right-end.right)+std::abs(a.bottom-end.bottom)<.5f) continue;
        box.left=std::min({box.left,a.left,end.left});
        box.right=std::max({box.right,a.right,end.right});
    }
    moving=box.right>=box.left;
    if (!moving) return box;
    for (size_t i=0;i<count;++i) if (fresh[i]) {
        const auto end=area(tiles[i]);
        box.left=std::min(box.left,end.left);
        box.right=std::max(box.right,end.right);
    }
    mix(0);
    return box;
}

void Scene::mix(float t) {
    auto between=[t](float a,float b){ return a+(b-a)*t; };
    for (size_t i=0;i<count;++i) {
        const auto end=area(tiles[i]);
        const auto& a=from[i];
        shown[i]={between(a.left,end.left),between(a.top,end.top),between(a.right,end.right),between(a.bottom,end.bottom)};
        waiting[i]=false;
    }
    if (t>=1.f) return;
    // Icons keep at least this much room inside their tiles.
    constexpr float slack=6;
    for (size_t i=0;i<count;++i) {
        if (!fresh[i]) continue;
        const auto& own=shown[i];
        bool inside=false, clear=true;
        for (size_t j=0;j<count;++j) {
            const auto& other=shown[j];
            if (tiles[j].id==K_BACK) inside|=own.left>=other.left-1 && own.right<=other.right+1;
            else if (tiles[j].id>0 && !fresh[j] && own.left+slack<other.right && other.left+slack<own.right) clear=false;
        }
        waiting[i]=!inside || !clear;
    }
}
