#pragma once
#include "Library.h"
#include "Mixer.h"
namespace cbdrums {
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
    void play(const Hit& hit,const SoundEdit& edit,int layer,int a,int enabled,int velocity,Settings& s,double sr,double ratio,uint64_t serial,bool soloPreview=false,float gain=1.f) {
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
            float amplitude=gain*std::sqrt(velocity/127.f);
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
}
