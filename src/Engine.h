#pragma once
#include "Library.h"
#include "Mixer.h"
#include "Sticking.h"
#include "Voice.h"
namespace cbdrums {
struct TriggerInfo {
    int art=-1,model=0,input=0,centre=0,low=0,high=0,velocity=0,layer=0,take=0,mask=0,files=0;
};
class HitMonitor {
    std::atomic<unsigned> sequence{0};
    std::atomic<int> fields[11]{};
public:
    void post(TriggerInfo h) {
        ++sequence;
        int data[]={h.art,h.model,h.input,h.centre,h.low,h.high,h.velocity,h.layer,h.take,h.mask,h.files};
        for(int i=0;i<11;++i) fields[i]=data[i];
        ++sequence;
    }
    TriggerInfo read() const {
        auto n=sequence.load();
        if(!n||(n&1)) return {};
        TriggerInfo h{fields[0],fields[1],fields[2],fields[3],fields[4],fields[5],
                      fields[6],fields[7],fields[8],fields[9],fields[10]};
        return n==sequence.load()?h:TriggerInfo{};
    }
};
class Engine {
    Bank* bank=nullptr; // borrowed only within render()
    unsigned generation=0;
    // Spare slots let stolen hits finish their release.
    Voice voices[160],waveVoice;
    Voice* active[160]{};
    Mixer::Frame frames[Voice::span];
    int playing=0;
    bool rebuild=false;
    CriticalSection previewLock;
    struct Request {unsigned source;int art,zone,take,slot;};
    Request request{};
    void auditionWave() {
        ScopedTryLock guard(previewLock);
        if(!guard.isLocked()||!request.source) return;
        auto q=request;request={};
        if(!bank||bank->generation!=q.source||!isPositiveAndBelow(q.art,N)) return;
        auto& layers=bank->sound[q.art];
        if(!isPositiveAndBelow(q.zone,int(layers.size()))) return;
        auto& l=layers[q.zone];
        if(!isPositiveAndBelow(q.take,int(l.hits.size()))) return;
        auto& edit=policy(q.art);
        waveVoice.play(l.hits[q.take],edit,l.number,q.art,q.slot<0?edit.mask(isolated):1<<q.slot,
                       127,s,mixer.rate,std::exp2(s.drum[arts[q.art].piece][Pitch]/12.),0,q.slot>=0);
    }
    std::shared_ptr<const Edits> edits;
    bool isolated=false;
    const SoundEdit& policy(int a) const {return edits->lookup(bank->key(a));}
    void release(Voice& v) {
        v.releasing=true;
        v.fadeStep=std::max(v.fadeStep,float(1000/(edits->lookup({v.art,v.model}).fadeMs*mixer.rate)));
    }
    uint64_t serial=0;
    unsigned snareHand=0,rr[N]{};
    Random random,strokeRandom;
    StickingState strokes;
    Mixer mixer;
    void choke(int piece,bool openOnly=false) {
        for(auto& v:voices) if(v.count&&v.piece==piece&&(!openOnly||v.openHat)) release(v);
    }
    void trigger(int a,int velocity,bool preview=false) {
        if(a<0||a>=N||!bank) return;
        int p=arts[a].piece;
        if(p==Hats) {
            if(!preview&&a>=26&&a<=33&&s.global[Pedal]>.5f&&s.cc>=0) {
                int x=s.cc;
                a=(a<30?26:30)+(x<=s.global[Low]?3:x<=s.global[Mid]?2:x<=s.global[High]?1:0);
            }
            // Only a closing stroke cuts the open hats short.
            if(a==29||a==33||a==34) choke(p,true);
        }
        if(a==11||a==12||a==15||a==16||a==19||a==20||a==24||a==25||a==37||a==38||a==40||a==41) choke(p);
        auto& layers=bank->sound[a];
        if(layers.empty()) return;
        auto& d=s.drum[p];
        auto& edit=policy(a);
        int input=velocity;
        VelocityRange range(s,p,input);
        velocity=range.low==range.high?range.low:range.low+random.nextInt(range.high-range.low+1);
        Zones zones(layers,edit);
        int zone=zones.index(velocity);
        float gain=1;
        bool rapid=false;
        if(!preview && p>=Snare && p<=Floor2 && s.global[Sticking]>.5f) {
            int first=layers[zone].paired?int(snareHand%2):int(s.global[LeadRight]>.5f);
            rapid=strokes.apply(s,strokeRandom,mixer.rate,a,input,zones,first,velocity,zone,gain);
        }
        auto& layer=layers[zone];
        bool shuffle=edit.mode==2||(!edit.mode&&(p==Snare||p>=Hats||rapid));
        int hand=0;
        if(shuffle && layer.paired) {
            hand=rapid?strokes.hand:int(snareHand%2);
            snareHand=unsigned(1-hand);
        }
        auto& hit=shuffle?layer.choose(random,hand):layer.hits[rr[a]++%layer.hits.size()];
        Voice attack;
        double pitch=d[Pitch];
        float cents=d[PitchSpread];
        if(s.global[RandomPitch]>.5f&&cents>0)
            pitch+=(random.nextDouble()*2-1)*cents/100.0;
        attack.play(hit,edit,layer.number,a,edit.mask(isolated),velocity,s,mixer.rate,std::exp2(pitch/12),++serial,false,gain);
        attack.model=bank->chosen[p];
        attack.openHat=p==Hats&&a!=29&&a!=33&&a!=34;
        if(!attack.count) return;
        TriggerInfo info{a,bank->chosen[p],input,range.centre,range.low,range.high,velocity,
                         layer.number,int(&hit-layer.hits.data()),attack.mask,attack.count};
        monitor.post(info);
        byArt[a].post(info);
        // Keep the new attack intact. On fast runs let older tails recede
        // together across all microphones, without extending an explicit choke.
        if(p==Snare||p>=Hats) {
            double interval=mixer.rate*.21;
            for(auto& v:voices) if(v.count&&v.piece==p)
                interval=std::min(interval,double(v.elapsed));
            if(interval<mixer.rate*.21) {
                double strength=1-interval/(mixer.rate*.21);
                double seconds=p==Snare?.19:p==Hats?.32:.65;
                float step=float(strength/(seconds*mixer.rate));
                for(auto& v:voices) if(v.count&&v.piece==p)
                    v.fadeStep=std::max(v.fadeStep,step);
            }
        }
        int total=0,same=0;
        Voice *freeSlot=nullptr,*oldest=nullptr,*tail=nullptr;
        for(auto& v:voices) {
            if(!v.count) {freeSlot=&v;continue;}
            if(v.releasing) {if(!tail||v.age<tail->age) tail=&v;continue;}
            ++total;
            if(v.art==a) ++same;
            if(!oldest||v.age<oldest->age) oldest=&v;
        }
        while(same>=edit.limit) {
            Voice* victim=nullptr;
            for(auto& v:voices) if(v.count&&!v.releasing&&v.art==a&&(!victim||v.age<victim->age)) victim=&v;
            release(*victim);
            --same;--total;
        }
        if(total>=128) release(*oldest);
        *(freeSlot?freeSlot:tail)=std::move(attack);
        rebuild=true;
    }
    void midi(const MidiMessage& msg) {
        if(msg.isAllSoundOff()||msg.isAllNotesOff()) {silence();return;}
        if(msg.isController()&&msg.getControllerNumber()==4) {
            int value=msg.getControllerValue();
            if(s.global[Pedal]>.5f&&s.cc>s.global[Low]&&value<=s.global[Low]) choke(Hats);
            s.cc=value;
        }
        if(!msg.isNoteOn()) return;
        int learned=s.learn.exchange(-1);
        if(learned>=0) {s.note[learned].set(float(msg.getNoteNumber()));return;}
        for(int a=0;a<N;++a) if(int(s.note[a])==msg.getNoteNumber()) trigger(a,msg.getVelocity());
    }
public:
    Impulse& impulse() {return mixer.impulse;}
    GroupSettings groups;
    HitMonitor monitor,byArt[N];
    std::atomic<int> previewNote{-1};
    Settings s;
    Loader loader{s};
    Engine() {edits=groups.snapshot();}
    void previewWave(const Bank* source,int art,int zone,int take,int slot) {
        ScopedLock guard(previewLock);request={source->generation,art,zone,take,slot};
    }
    void silence() {strokes={};waveVoice.stop();for(auto& v:voices) v.stop();playing=0;}
    void prepare(double rate) {silence();mixer.prepare(rate);}
    void render(Mixer::Outputs outputs,int samples,MidiBuffer& input) {
        bank=loader.beginBlock();
        unsigned next=bank?bank->generation:0;
        auto* before=edits.get();
        groups.update(edits);
        if(generation!=next||s.global[Sticking]<=.5f) strokes={};
        if(generation!=next) {
            generation=next;
            isolated=bank&&bank->isolated(*edits);
            monitor.post({});
            for(auto& m:byArt) m.post({});
        }
        else if(bank&&before!=edits.get()) {
            isolated=bank->isolated(*edits);
            for(auto& v:voices) if(v.count&&bank->chosen[v.piece]==v.model) {
                int enabled=policy(v.art).mask(isolated);
                for(int i=v.count-1;i>=0;--i)
                    if(!(v.readers[i].bit&enabled)) v.remove(i);
            }
        }
        auto it=input.begin();
        mixer.begin(s);
        auditionWave();
        int preview=previewNote.exchange(-1);
        if(preview>=0) trigger(preview/128,preview%128,true);
        trigger(s.audition.exchange(-1),110,true);
        for(int i=0;i<samples;) {
            while(it!=input.end()&&(*it).samplePosition<=i) {
                auto event=*it;
                if(event.numBytes<=3) midi(event.getMessage());
                ++it;
            }
            int end=std::min(samples,i+Voice::span);
            if(it!=input.end()) end=std::min(end,(*it).samplePosition);
            int length=end-i;
            std::fill_n(frames,length,Mixer::Frame{});
            if(waveVoice.count) waveVoice.render(frames,length);
            if(rebuild) {
                playing=0;
                for(auto& voice:voices) if(voice.count) active[playing++]=&voice;
                rebuild=false;
            }
            // Stable order keeps the microphone sums identical.
            int live=0;
            for(int j=0;j<playing;++j) {
                auto* voice=active[j];
                if(voice->count) voice->render(frames,length);
                if(voice->count) active[live++]=voice;
            }
            playing=live;
            for(int k=0;k<length;++k) mixer.process(s,frames[k],outputs,i+k);
            strokes.elapsed+=length;
            i=end;
        }
        mixer.finish(s,outputs,samples);
        auto publish=[](std::atomic<float>& meter,float value) {
            if(value>meter.load(std::memory_order_relaxed)) meter.store(value,std::memory_order_relaxed);
        };
        for(int i=0;i<16;++i) publish(s.meter[i],mixer.peak[i]);
        for(int i=0;i<15;++i) publish(s.gainReduction[i],1-mixer.fx[i].minGain);
        bank=nullptr;
        loader.endBlock();
        input.clear();
    }
};
}
