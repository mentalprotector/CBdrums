#pragma once
#include "Model.h"

namespace cbdrums {
using SoundKey=std::pair<int,int>; // articulation, stable model ID
inline int micSlot(int mic,bool turbo) {return mic+(turbo?14:0);}
struct WaveEdit {
    double start=0,end=0,attack=0,release=0; // milliseconds, zero end means full length
    bool original() const {return !start&&!end&&!attack&&!release;}
};
using WaveKey=std::tuple<int,String,int>; // layer, take, mic slot (-1 = entire hit)
struct SoundEdit {
    std::map<WaveKey,WaveEdit> waves;
    WaveEdit wave(int layer,const String& take,int slot) const {
        if(waves.empty()) return {};
        auto it=waves.find({layer,take,slot});
        if(it==waves.end()) it=waves.find({layer,take,-1});
        return it==waves.end()?WaveEdit{}:it->second;
    }
    int disabled=0,solo=0,mode=0,limit=128,fadeMs=16;
    vector<int> numbers,ends;
    int mask(bool isolated) const {return (isolated?solo:-1)&~disabled;}
    bool empty() const {return !disabled&&!solo&&!mode&&limit==128&&fadeMs==16&&ends.empty()&&waves.empty();}
};
struct Edits : std::map<SoundKey,SoundEdit> {
    const SoundEdit& lookup(SoundKey key) const {
        auto i=find(key);
        return i==end()?defaults:i->second;
    }
private:
    SoundEdit defaults;
};
// Writers publish immutable snapshots. Keep replaced copies off the audio
// thread until it has released its last reference.
class GroupSettings {
    CriticalSection lock;
    std::shared_ptr<const Edits> current=std::make_shared<Edits>();
    vector<std::shared_ptr<const Edits>> retired;
    void publish(std::shared_ptr<Edits> next) {
        std::erase_if(*next,[](auto& row){return row.second.empty();});
        std::erase_if(retired,[](auto& e){return e.use_count()==1;});
        retired.push_back(current);
        current=std::move(next);
    }
public:
    auto snapshot() {ScopedLock guard(lock);return current;}
    template<class F> void change(F f) {
        ScopedLock guard(lock);
        auto next=std::make_shared<Edits>(*current);
        f(*next);
        publish(std::move(next));
    }
    void update(std::shared_ptr<const Edits>& audio) {
        ScopedTryLock guard(lock);
        if(guard.isLocked()) audio=current;
    }
    void save(XmlElement& xml) {
        auto data=snapshot();
        for(auto& [key,v]:*data) {
            auto* e=xml.createNewChildElement("Sound");
            e->setAttribute("art",key.first);e->setAttribute("model",key.second);
            e->setAttribute("off",v.disabled);e->setAttribute("solo",v.solo);
            e->setAttribute("mode",v.mode);e->setAttribute("limit",v.limit);e->setAttribute("fade",v.fadeMs);
            for(auto& [id,w]:v.waves) {
                auto* x=e->createNewChildElement("Wave");
                auto& [layer,take,slot]=id;
                x->setAttribute("layer",layer);x->setAttribute("take",take);x->setAttribute("mic",slot);
                x->setAttribute("start",w.start);x->setAttribute("end",w.end);
                x->setAttribute("attack",w.attack);x->setAttribute("release",w.release);
            }
            for(size_t i=0;i<v.ends.size();++i) {
                auto* zone=e->createNewChildElement("Zone");
                zone->setAttribute("layer",v.numbers[i]);zone->setAttribute("end",v.ends[i]);
            }
        }
    }
    void restore(const XmlElement& xml) {
        auto next=std::make_shared<Edits>();
        for(auto* e:xml.getChildWithTagNameIterator("Sound")) {
            int a=e->getIntAttribute("art",-1),model=e->getIntAttribute("model");
            if(a<0||a>=N||model<=0) continue;
            SoundEdit v;
            v.disabled=e->getIntAttribute("off")&0xfffffff;
            v.solo=e->getIntAttribute("solo")&0xfffffff;
            v.mode=jlimit(0,2,e->getIntAttribute("mode"));
            v.limit=jlimit(1,128,e->getIntAttribute("limit",128));
            v.fadeMs=jlimit(1,500,e->getIntAttribute("fade",16));
            for(auto* z:e->getChildWithTagNameIterator("Zone")) {
                v.numbers.push_back(z->getIntAttribute("layer"));
                v.ends.push_back(z->getIntAttribute("end"));
            }
            for(auto* x:e->getChildWithTagNameIterator("Wave")) {
                int slot=x->getIntAttribute("mic");
                auto ms=[&](const char* name){
                    double n=x->getDoubleAttribute(name);
                    return std::isfinite(n)?jlimit(0.,3600000.,n):0.;
                };
                WaveEdit w{ms("start"),ms("end"),ms("attack"),ms("release")};
                if(slot>=-1&&slot<28&&(!w.end||w.end>w.start))
                    v.waves[{x->getIntAttribute("layer"),x->getStringAttribute("take"),slot}]=w;
            }
            (*next)[{a,model}]=std::move(v);
        }
        ScopedLock guard(lock);
        publish(std::move(next));
    }
};
struct VelocityRange {
    int centre,low,high;
    VelocityRange(const Settings& s,int p,int input,int spread=-1) {
        auto& d=s.drum[p];
        centre=jlimit(1,127,roundToInt(127+(input-127)*d[Dynamics]+d[Gain]));
        if(spread<0 && s.global[RandomVelocity]<=.5f) spread=0;
        int down=spread<0?roundToInt(float(d[VelocitySpread])):spread;
        int up=spread<0?roundToInt(float(d[VelocityUp])):spread;
        low=std::max(1,centre-down);high=std::min(127,centre+up);
    }
};
}
