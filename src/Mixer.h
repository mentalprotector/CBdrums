#pragma once
#include "Impulse.h"
namespace cbdrums {
using Stereo=array<float,2>;
inline float db(float x) {return Decibels::decibelsToGain(x,-60.f);}
struct Filter {
    array<float,6> c{};
    Stereo z1{},z2{};
    void set(array<float,6> a) {c=a; for(auto& x:c) x/=a[3];}
    void process(Stereo& s) {
        for(int i=0;i<2;++i) {
            float y=c[0]*s[i]+z1[i];
            z1[i]=c[1]*s[i]-c[4]*y+z2[i]; z2[i]=c[2]*s[i]-c[5]*y; s[i]=y;
        }
    }
};
struct Effects {
    Filter filters[5],secondHP;
    int hp=0;
    float env=0,attack=0,release=0,in=1,out=1,slope=0,satGain=1,drive=1,mix=1;
    bool eq=false,comp=false,reverse=false,sat=false;
    bool factory=false,busComp=false;
    float detector=0,hold=0,reduction=1,threshold=1,shape=0,follow=0,satEnv=0;
    Filter dc,band;
    void configure(Param* c,double rate,bool master) {
        factory=c[FactoryDSP]>.5f;busComp=factory&&master;
        eq=c[EQ]>.5f; comp=c[Comp]>.5f; reverse=master&&c[Order]>.5f; sat=c[Sat]>.5f;
        using Coeff=dsp::IIR::ArrayCoefficients<float>;
        int mode=roundToInt(float(c[HPMode]));
        hp=mode?mode-1:int(eq);
        if(hp) filters[0].set(Coeff::makeHighPass(rate,c[HP],hp==2?(factory?.5f:.541196f):.707107f));
        if(hp==2) secondHP.set(Coeff::makeHighPass(rate,c[HP],factory?.5f:1.306563f));
        if(eq) {
            for(int i=0;i<4;++i) {
                float f=std::min(float(c[Freq+i]),float(rate*.47)),q=c[Q+i],g=db(c[Boost+i]);
                bool shelf=(!master||factory)&&((i==0&&c[BellLo]<.5f)||(i==3&&c[BellHi]<.5f));
                if(factory) {
                    // Effective biquad parameters fitted to isolated SGEQ bands at 48 kHz.
                    float boost=c[Boost+i];
                    if(shelf) {
                        float depth=jlimit(0.f,1.f,(std::abs(boost)-2)/5.8f);
                        f*=i==3?.35f+.10f*depth:1.78f;
                        q*=.76f+.12f*depth;boost*=i==3?.45f+.33f*depth:.73f;
                    } else if(i==0) {
                        f*=1.093f;boost*=.37f+.031f*std::abs(boost);
                    } else if(i==1) {
                        float depth=jlimit(0.f,1.f,(std::abs(boost)-2)/6);
                        f*=1.24f-.18f*depth;q*=.127f+.02f*depth;boost*=.4f+.30f*depth;
                    } else if(i==2) {
                        f*=1.28f;q=(master?.71f:.266f)*std::pow(1.6f/q,1.8f);boost*=.5f;
                    } else {
                        f*=1.52f;q*=.21f;boost*=.61f;
                    }
                    g=db(boost);f=jlimit(15.f,float(rate*.47),f);q=jlimit(.08f,6.f,q);
                }
                filters[1+i].set(shelf&&i==0?Coeff::makeLowShelf(rate,f,q,g):
                                 shelf?Coeff::makeHighShelf(rate,f,q,g):
                                 Coeff::makePeakFilter(rate,f,q,g));
            }
        }
        if(comp) {
            attack=float(std::exp(-1000/(rate*c[Attack]))); release=float(std::exp(-1000/(rate*c[Release])));
            in=db(c[Input]); out=db(c[Output]); slope=1.f/c[Ratio]-1; mix=c[Mix];
        }
        if(factory&&comp) {
            if(master) {
                threshold=db(c[Input]-25.f);in=1;
                attack=float(std::exp(-1000/(rate*c[Attack]*3)));
            } else {
                threshold=1.346f;
                hold=float(std::exp(-1000/(rate*52)));
                attack=float(std::exp(-1000/(rate*c[Attack]*.0594)));
                release=float(std::exp(-1000/(rate*c[Release]*1.695)));
                float h=std::tan(float(juce::MathConstants<double>::pi*10/rate));
                float l=std::tan(float(juce::MathConstants<double>::pi*std::min(19700.,rate*.44)/rate));
                dc.set({1,-1,0,1+h,h-1,0});band.set({l,l,0,1+l,l-1,0});
            }
        }
        if(factory&&sat) {
            shape=c[Drive];satGain=db(c[Trim])*std::exp(shape*(1.86f+1.01f*shape));
            follow=float(std::exp(-1000/(rate*2.5)));
        } else if(sat) {drive=1+9*c[Drive];satGain=db(c[Trim])/std::tanh(drive);}
    }
    void compress(Stereo& s) {
        auto wetSignal=s;
        if(factory&&!busComp) {dc.process(wetSignal);band.process(wetSignal);}
        float peak=std::max(std::abs(s[0]),std::abs(s[1]))*in;
        if(factory&&!busComp) {
            // Fit to linked level bursts through the Feedback Compressor.
            detector=std::max(peak,detector*hold);
            float target=detector>threshold?std::pow(detector/threshold,slope):1;
            reduction+=(target-reduction)*(1-(target<reduction?attack:release));
            for(int i=0;i<2;++i) s[i]+=(wetSignal[i]*in*out*reduction-s[i])*mix;
            return;
        }
        float a=peak>env?attack:release;
        env=a*env+(1-a)*peak;
        if(busComp) {
            float gain=out*(env>threshold?std::pow(env/threshold,slope):1);
            for(auto& x:s) x*=1+mix*(gain-1);
            return;
        }
        float scale=(1-mix)+mix*in*out*(env>.125f?std::pow(env*8,slope):1.f);
        for(auto& x:s) x*=scale;
    }
    void process(Stereo& s) {
        if(comp&&reverse) compress(s);
        if(hp) filters[0].process(s);
        if(hp==2) secondHP.process(s);
        if(eq) for(int i=1;i<=4;++i) filters[i].process(s);
        if(comp&&!reverse) compress(s);
        if(factory&&sat) {
            float peak=std::max(std::abs(s[0]),std::abs(s[1]));
            satEnv=follow*satEnv+(1-follow)*peak;
            float gain=satGain/(1+shape*shape*20*satEnv);
            for(auto& x:s) x=shape>.0001f?std::tanh(x*gain*shape*2)/(shape*2):x*gain;
        } else if(sat) for(auto& x:s) x=std::tanh(x*drive)*satGain;
    }
};
struct Mixer {
    Effects fx[16];
    Impulse impulse;
    dsp::Convolution* convolution=nullptr;
    Filter highPass,lowPass;
    AudioBuffer<float> returns{2,128};
    Stereo dry[128]{};
    int used=0;
    bool high=false,lowCut=false,parallel=false;
    Reverb reverb;
    vector<Stereo> delay;
    int pos=0,offset=0;
    Stereo low{};
    Filter tapeHP,tapeLP,tapeDC,tapePhase;
    array<Stereo,20> tapeDelay{};
    size_t tapePos=0;
    float tapeGain=1,mainTrim=1,busTrim[14]{};
    double rate=44100;
    float peak[14]{},gain[14]{};
    bool wet=false,muted[14]{};
    struct Routing {
        bool invert,pre,verb,parallel;
        float left,right,send,parallelSend,aux[4];
        int output;
    } routing[14]{};
    float parallelGain=1;
    void prepare(double sr) {
        impulse.prepare(sr);highPass={};lowPass={};
        rate=sr; delay.assign(size_t(rate*.21)+1,Stereo{}); pos=0;
        reverb.setSampleRate(sr); reverb.reset(); low={};
        tapeDelay={};tapePos=0;tapeHP={};tapeLP={};tapeDC={};tapePhase={};
        using Coeff=dsp::IIR::ArrayCoefficients<float>;
        float h=std::tan(float(juce::MathConstants<double>::pi*12/rate));
        tapeDC.set({1,-1,0,1+h,h-1,0});
        tapeHP.set(Coeff::makeHighPass(rate,25.f,.75f));
        tapePhase.set({.21f,1,0,1,.21f,0});
        tapeLP.set(Coeff::makeLowPass(rate,std::min(20000.f,float(rate*.44)),.707107f));
        for(auto& e:fx) e=Effects{};
    }
    void begin(Settings& s) {
        bool solo=false;
        for(int m=0;m<14;++m) solo|=s.strip[m][Solo]>.5f;
        for(int m=0;m<15;++m) {
            auto* c=s.strip[m];
            fx[m].configure(c,rate,m==14);
            if(m==14) break;
            auto& r=routing[m];
            r.invert=c[Invert]>.5f;
            r.left=m>=11?(c[Pan]+1)*.5f:std::min(1.f,1-c[Pan]);
            r.right=m>=11?(c[PanR]+1)*.5f:std::min(1.f,1+c[Pan]);
            r.pre=c[PreSend]>.5f;
            r.verb=c[Verb]>.5f;r.send=c[Send];
            r.parallel=c[Parallel]>.5f;r.parallelSend=c[ParallelSend];
            for(int a=0;a<4;++a) r.aux[a]=c[Aux+a];
            r.output=int(c[Route]);
            busTrim[m]=db(c[BusTrim]);peak[m]=0;
            muted[m]=c[Mute]>.5f||(solo&&c[Solo]<.5f);
            gain[m]=muted[m]?0:db(c[Level]);
        }
        auto* master=s.strip[14];
        mainTrim=db(master[BusTrim]);
        tapeGain=db(master[TapeInput]-.7f);
        convolution=impulse.begin();
        parallel=master[Parallel]>.5f;
        parallelGain=db(s.strip[15][Level]);
        fx[15].configure(s.strip[15],rate,false);
        using Coeff=dsp::IIR::ArrayCoefficients<float>;
        high=master[IRHigh]>0;lowCut=master[IRLow]<20000;
        if(high) highPass.set(Coeff::makeHighPass(rate,master[IRHigh]));
        if(lowCut) lowPass.set(Coeff::makeLowPass(rate,std::min(float(rate*.47),float(master[IRLow]))));
        wet=master[Verb]>.5f;
        Reverb::Parameters r;
        r.wetLevel=master[Send];r.dryLevel=0;r.roomSize=master[Size];r.damping=master[Damp];r.width=master[Width];
        reverb.setParameters(r); offset=int(master[Delay]*rate*.001);
    }
    using Frame=array<Stereo,14>;
    using Outputs=array<array<float*,2>,19>;
    void process(Settings& s,Frame& frame,Outputs& outputs,int index) {
        Stereo sum{},send{},bus{};
        auto route=[&](int bus,Stereo sig,float level) {
            if(bus&&!outputs[bus][0]) return;
            for(int i=0;i<2;++i) {
                if(bus) outputs[bus][i][index]+=sig[i]*level;
                else sum[i]+=sig[i]*level;
            }
        };
        for(int m=0;m<14;++m) {
            const auto& r=routing[m]; auto sig=frame[m];
            if(!fx[m].factory) fx[m].process(sig);
            if(r.invert) for(auto& x:sig) x=-x;
            if(m>=11) {
                auto left=r.left,right=r.right;
                sig={sig[0]*(1-left)+sig[1]*(1-right),sig[0]*left+sig[1]*right};
            } else {
                sig[0]*=r.left; sig[1]*=r.right;
            }
            if(fx[m].factory) fx[m].process(sig);
            if(muted[m]) continue;
            for(int a=0;a<4;++a) if(r.aux[a]>0) route(15+a,sig,r.aux[a]);
            for(int i=0;i<2;++i) {
                float tap=sig[i]*(r.pre?1.f:gain[m]);
                if(r.verb) send[i]+=tap*r.send;
                if(parallel&&r.parallel) bus[i]+=tap*r.parallelSend;
                sig[i]*=gain[m];
                peak[m]=std::max(peak[m],std::abs(sig[i]));
            }
            route(r.output,sig,busTrim[m]);
        }
        delay[size_t(pos)]=send;
        auto echo=delay[(pos+int(delay.size())-offset)%int(delay.size())];
        pos=(pos+1)%int(delay.size());
        if(parallel) {
            fx[15].process(bus);
            for(int i=0;i<2;++i) sum[i]+=bus[i]*parallelGain;
        }
        dry[used]=sum;
        for(int i=0;i<2;++i) returns.setSample(i,used,echo[i]);
        if(++used==128) finish(s,outputs,index+1);
    }
    void finish(Settings& s,Outputs& outputs,int end) {
        if(!used) return;
        auto* master=s.strip[14];
        if(wet) {
            if(convolution) {
                auto block=dsp::AudioBlock<float>(returns).getSubBlock(0,size_t(used));
                dsp::ProcessContextReplacing<float> context(block);
                convolution->process(context);
            } else reverb.processStereo(returns.getWritePointer(0),returns.getWritePointer(1),used);
        }
        for(int j=0;j<used;++j) {
            auto sum=dry[j];
            Stereo echo{};
            if(wet) {
                echo={returns.getSample(0,j),returns.getSample(1,j)};
                if(convolution) {
                    if(high) highPass.process(echo);
                    if(lowCut) lowPass.process(echo);
                    float mono=(echo[0]+echo[1])*.5f;
                    for(auto& x:echo) x=(mono+(x-mono)*master[Width])*master[Send];
                }
                if(!fx[14].factory) for(int i=0;i<2;++i) sum[i]+=echo[i];
            }
            int index=end-used+j;
            fx[14].process(sum);
            bool tape=master[Tape]>.5f;
            if(tape&&fx[14].factory) {
                tapeDC.process(sum);tapeHP.process(sum);
                for(int i=0;i<2;++i) {
                    low[i]+=.3f*(sum[i]-low[i]);
                    float x=sum[i]+master[Warmth]*(low[i]-sum[i])*.7f;
                    sum[i]=std::tanh(x*tapeGain*.32f)/.32f;
                }
                tapeLP.process(sum);tapePhase.process(sum);
                std::swap(sum,tapeDelay[tapePos]);
                tapePos=(tapePos+1)%tapeDelay.size();
            }
            for(int i=0;i<2;++i) {
                if(tape&&!fx[14].factory) {
                    low[i]+=.3f*(sum[i]-low[i]);
                    float hot=1+5*master[Heat];
                    sum[i]=std::tanh((sum[i]+master[Warmth]*(low[i]-sum[i])*.7f)*hot)/std::sqrt(hot);
                }
                // The send return bypasses instrument inserts including Tape.
                if(fx[14].factory) sum[i]+=echo[i];
                if(outputs[0][i]) outputs[0][i][index]=sum[i]*mainTrim;
            }
        }
        used=0;
    }
};
}
