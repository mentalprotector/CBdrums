#pragma once
#include "Impulse.h"
#include "Effects.h"
namespace cbdrums {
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
    float peak[16]{},gain[14]{}; // 14 mic strips followed by master L/R.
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
        std::fill_n(peak,16,0.f);
        bool solo=false;
        for(int m=0;m<14;++m) solo|=s.strip[m][Solo]>.5f;
        for(int m=0;m<15;++m) {
            auto* c=s.strip[m];
            fx[m].configure(c,rate,m==14);
            fx[m].minGain=1;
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
            busTrim[m]=db(c[BusTrim]);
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
                if(outputs[0][i]) {
                    float sample=sum[i]*mainTrim;
                    outputs[0][i][index]=sample;
                    peak[14+i]=std::max(peak[14+i],std::abs(sample));
                }
            }
        }
        used=0;
    }
};
}
