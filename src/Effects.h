#pragma once
#include "Model.h"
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
    float minGain=1; // Wet compressor gain before makeup, per audio block.
    Filter dc,band;
    // Keep the exact inputs used for the last coefficient calculation.
    // Filter history and compressor envelopes remain live across changes.
    array<float,StripCount> c{};
    double configuredRate=0;
    bool configuredMaster=false;
    void configure(const Param* strip,double rate,bool master) {
        bool changed=configuredRate!=rate || configuredMaster!=master;
        auto read=[&](int index) {
            float value=strip[index];
            changed |= c[index]!=value;
            c[index]=value;
        };
        for(int i=EQ;i<=Trim;++i) read(i);
        read(Order);
        read(HPMode);
        read(FactoryDSP);
        if(!changed) return;
        configuredRate=rate;
        configuredMaster=master;
        updateCoefficients(rate,master);
    }
    void updateCoefficients(double rate,bool master) {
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
            minGain=std::min(minGain,reduction);
            for(int i=0;i<2;++i) s[i]+=(wetSignal[i]*in*out*reduction-s[i])*mix;
            return;
        }
        float a=peak>env?attack:release;
        env=a*env+(1-a)*peak;
        if(busComp) {
            float gr=env>threshold?std::pow(env/threshold,slope):1;
            minGain=std::min(minGain,gr);
            float gain=out*gr;
            for(auto& x:s) x*=1+mix*(gain-1);
            return;
        }
        float gr=env>.125f?std::pow(env*8,slope):1.f;
        minGain=std::min(minGain,gr);
        float scale=(1-mix)+mix*in*out*gr;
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
}
