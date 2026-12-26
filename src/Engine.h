#pragma once
#include "Library.h"
#include "Mixer.h"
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
struct Voice {
    struct Reader {
        std::shared_ptr<Sample> sample;
        int mic,side,bit;
        double step,pos,first,end,attack,release;
        float gain,decay;
    };
    Reader readers[28]{};
    int count=0,piece=0,art=0,mask=0;
    bool releasing=false;
    float fade=1,fadeStep=0;
    uint64_t age=0;
    int elapsed=0;
    bool openHat=false;
    void remove(int i) {
        --count;
        if(i!=count) readers[i]=std::move(readers[count]);
        readers[count].sample.reset();
    }
    void stop() {while(count) remove(count-1);}
    int model=0;
    void play(const Hit& hit,const SoundEdit& edit,int layer,int a,int enabled,int velocity,Settings& s,double sr,double ratio,uint64_t serial,bool soloPreview=false) {
        int p=arts[a].piece; art=a; releasing=false; mask=0;
        stop(); piece=p; fade=1; fadeStep=0; age=serial; elapsed=0;
        auto& d=s.drum[p];
        for(auto& t:hit.tracks) {
            int bit=1<<micSlot(t.mic,t.turbo);
            if(!(bit&enabled)||count>=int(std::size(readers))) continue;
            auto* c=s.strip[t.mic];
            bool direct=closeMic(p,t.mic), room=t.mic>=11;
            // The published hit already contains the loaded bleed selection.
            if(!soloPreview&&(t.turbo?velocity<c[Threshold]:c[TurboSolo]>.5f)) continue;
            float amplitude=std::sqrt(velocity/127.f);
            if(soloPreview) amplitude=1;
            else if(t.turbo) amplitude*=c[Turbo];
            else if(!direct) amplitude*=c[Leak+group(p)];
            if(room&&!soloPreview&&c[FactoryDSP]>.5f) amplitude*=db(c[SourceDB+group(p)]);
            if(amplitude<=0) continue;
            float sustain=t.turbo?float(c[Tail]):p>=Hats?1.f:float(d[direct?Close:room?Room:Bleed]);
            float decay=sustain>=.999f?1.f:float(std::exp(-85*std::pow(1-sustain,2)/sr));
            auto w=edit.wave(layer,hit.take,micSlot(t.mic,t.turbo));
            double scale=t.sample->rate*.001,first=std::round(w.start*scale);
            double end=double(t.sample->pcm.size()/t.sample->width);
            if(w.end) end=std::min(end,std::round(w.end*scale));
            if(first>=end) continue;
            mask|=bit;
            readers[count++]={t.sample,t.mic,t.side,bit,t.sample->rate*ratio/sr,first,first,end,w.attack*scale,w.release*scale,amplitude,decay};
        }
    }
    static constexpr int span=64;
    void render(Mixer::Frame* frames,int length) {
        // Keep each microphone's PCM pages hot. Split at reader endings so
        // removal and summation order stay the same as single-frame playback.
        while(length&&count) {
            int n=length;
            for(int k=0;k<count;++k) {
                auto& r=readers[k];
                if(r.pos+r.step*n>=r.end)
                    n=jlimit(1,n,int((r.end-r.pos)/r.step));
                if(r.gain<.00001f||(r.decay<1.f&&r.gain*(1.f-n*(1.f-r.decay))<=.000011f)) {
                    float gain=r.gain;
                    int steps=0;
                    while(steps<n&&gain>=.00001f) {gain*=r.decay;++steps;}
                    n=std::max(1,steps);
                }
                if(n==1) break;
            }
            float fades[span];
            for(int i=0;i<n;++i) {
                fades[i]=fade;
                fade-=fadeStep;
                if(fade<=0) {n=i+1;break;}
            }
            for(int k=count-1;k>=0;--k) {
                auto& r=readers[k];
                if(r.pos>=r.end||r.gain<.00001f) {remove(k);continue;}
                const auto& a=*r.sample;
                if(a.width==1&&r.attack==0&&r.release==0) {
                    double limit=r.pos+n*r.step+1;
                    auto window=a.pcm.window(size_t(r.pos),limit);
                    if(window.start&&limit<r.end) {
                        double position=r.pos;
                        float gain=r.gain;
                        for(int i=0;i<n;++i) {
                            int64_t pos=int64_t(position);
                            float frac=float(position-pos);
                            float x=window.interpolate(size_t(pos),frac)*gain*fades[i];
                            auto& out=frames[i][r.mic];
                            if(r.side!=1) out[0]+=x;
                            if(r.side!=0) out[1]+=x;
                            position+=r.step;gain*=r.decay;
                        }
                        r.pos=position;r.gain=gain;
                        continue;
                    }
                }
                auto mix=[&]<bool stereo,bool shaped>() {
                    for(int i=0;i<n;++i) {
                        auto pos=size_t(r.pos);
                        auto at=pos*a.width;
                        auto next=r.pos+1<r.end?at+a.width:at;
                        float frac=float(r.pos-double(pos));
                        float envelope=fades[i];
                        if constexpr(shaped) {
                            if(r.attack>0) envelope*=float(std::min(1.,(r.pos-r.first)/r.attack));
                            if(r.release>0) envelope*=float(jlimit(0.,1.,(r.end-1-r.pos)/r.release));
                        }
                        auto interpolate=[&](unsigned ch) {
                            float x=a.pcm[at+ch];
                            return (x+frac*(a.pcm[next+ch]-x))*r.gain*envelope;
                        };
                        auto& out=frames[i][r.mic];
                        if constexpr(stereo) {
                            if(r.side<0) {out[0]+=interpolate(0);out[1]+=interpolate(1);}
                            else out[r.side]+=interpolate(unsigned(r.side));
                        } else {
                            float x=interpolate(0);
                            if(r.side!=1) out[0]+=x;
                            if(r.side!=0) out[1]+=x;
                        }
                        r.pos+=r.step;r.gain*=r.decay;
                    }
                };
                if(a.width==2) mix.template operator()<true,true>();
                else if(r.attack>0||r.release>0) mix.template operator()<false,true>();
                else mix.template operator()<false,false>();
            }
            elapsed+=n;
            if(fade<=0) stop();
            frames+=n;length-=n;
        }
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
    Random random;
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
        auto& layer=layers[Zones(layers,edit).index(velocity)];
        bool shuffle=edit.mode==2||(!edit.mode&&(p==Snare||p>=Hats));
        auto& hit=shuffle?layer.choose(random,layer.paired?int(snareHand++%2):0)
                         :layer.hits[rr[a]++%layer.hits.size()];
        Voice attack;
        double pitch=d[Pitch];
        float cents=d[PitchSpread];
        if(s.global[RandomPitch]>.5f&&cents>0)
            pitch+=(random.nextDouble()*2-1)*cents/100.0;
        attack.play(hit,edit,layer.number,a,edit.mask(isolated),velocity,s,mixer.rate,std::exp2(pitch/12),++serial);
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
    void silence() {waveVoice.stop();for(auto& v:voices) v.stop();playing=0;}
    void prepare(double rate) {silence();mixer.prepare(rate);}
    void render(Mixer::Outputs outputs,int samples,MidiBuffer& input) {
        bank=loader.beginBlock();
        unsigned next=bank?bank->generation:0;
        auto* before=edits.get();
        groups.update(edits);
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
            i=end;
        }
        mixer.finish(s,outputs,samples);
        for(int i=0;i<14;++i) s.meter[i]=std::max(mixer.peak[i],s.meter[i].load()*float(std::exp(-samples/(mixer.rate*.25))));
        bank=nullptr;
        loader.endBlock();
        input.clear();
    }
};
}
