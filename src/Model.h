#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <map>
#include <set>
#include <regex>
#include <vector>
#include <memory>
#include <cmath>

namespace cbdrums {
using namespace juce;
using std::array;
using std::vector;
enum Piece { Kick, Snare, Rack1, Rack2, Floor1, Floor2, Hats, Ride, Crash1, Crash2, Crash3, Splash, China, Pieces };
constexpr const char* names[] = {"Kick","Snare Drum","Rack Tom 1","Rack Tom 2","Floor Tom 1","Floor Tom 2",
    "Hi-Hats","Ride","Crash 1","Crash 2","Crash 3","Splash","China"};
constexpr const char* channels[] = {"Kick In","Kick Out","Kick Sub","Snr Top","Snr Bot","Rack Tom 1","Rack Tom 2",
    "Floor Tom 1","Floor Tom 2","Hats","Ride","Overheads","Near Room","Far Room","Master"};
constexpr int mainMic[] = {0,3,5,6,7,8,9,10,11,11,11,11,11};
struct Art { int piece, note; const char* name; };
constexpr Art arts[] = {
    {Kick,36,"Head"},{Snare,38,"Head"},{Snare,40,"Rimshot"},{Snare,37,"Sidestick"},{Snare,39,"Rim Click"},
    {Rack1,48,"Head"},{Rack2,47,"Head"},{Floor1,43,"Head"},{Floor2,41,"Head"},
    {Crash1,71,"Crash"},{Crash1,69,"Tip Bow"},{Crash1,68,"Choke"},{Crash1,67,"Mute"},
    {Crash2,76,"Crash"},{Crash2,74,"Tip Bow"},{Crash2,73,"Choke"},{Crash2,72,"Mute"},
    {Crash3,83,"Crash"},{Crash3,81,"Tip Bow"},{Crash3,80,"Choke"},{Crash3,79,"Mute"},
    {Ride,62,"Crash"},{Ride,65,"Tip Bow"},{Ride,63,"Bell"},{Ride,61,"Choke"},{Ride,60,"Mute"},
    {Hats,59,"Shoulder Open"},{Hats,58,"Shoulder Semi Open"},{Hats,57,"Shoulder Semi Closed"},{Hats,56,"Shoulder Closed"},
    {Hats,55,"Tip Open"},{Hats,54,"Tip Semi Open"},{Hats,53,"Tip Semi Closed"},{Hats,52,"Tip Closed"},
    {Hats,50,"Pedal Closed"},{Hats,51,"Pedal Open"},
    {Splash,87,"Crash"},{Splash,86,"Choke"},{Splash,85,"Mute"},
    {China,91,"Crash"},{China,90,"Choke"},{China,89,"Mute"}
};
constexpr int N = int(std::size(arts));
inline int firstArt(int p) { for(int i=0;i<N;++i) if(arts[i].piece==p) return i; return 0; }
inline bool closeMic(int p,int m) { return m<11 && (p==Kick ? m<=2 : p==Snare ? m==3||m==4 : m==mainMic[p]); }
inline int group(int p) { return p<2?p:p<Hats?2:3; }
enum Drum { Close, Room, Bleed, Pitch, Dynamics, Gain, VelocitySpread, PitchSpread, VelocityUp, DrumCount };
enum Strip { Pan, PanR, Level, Solo, Mute, Invert, Route,
    EQ, HP, Freq, F2,F3,F4, Boost,B2,B3,B4, Q,Q2,Q3,Q4, BellLo,BellHi,
    Comp, Input, Attack, Release, Output, Mix, Ratio,
    Sat, Drive, Trim, Verb, Send, Turbo, Tail, Threshold, TurboSolo,
    Leak,L2,L3,L4, Aux,A2,A3,A4, Order,Tape,Heat,Warmth,Size,Damp,Width,Delay,
    HPMode,PreSend,Parallel,ParallelSend,IRSize,IRAuto,IRHigh,IRLow,
    FactoryDSP,BusTrim,TapeInput,SourceDB,SnareDB,TomDB,CymbalDB,StripCount };
enum Global { Full, RandomPitch, RandomVelocity, Pedal, Low, Mid, High, Sticking, SpeedThreshold, LeadRight, HandImbalance, ToneVariation, VolumeComp, Fatigue, DynamicSticking, GlobalCount };
struct Param {
    std::atomic<float> value{0};
    float initial=0, lo=0, hi=1;
    void init(float v,float a=0,float b=1) { initial=v; lo=a; hi=b; set(v); }
    void set(float v) { value.store(std::isfinite(v)?jlimit(lo,hi,v):initial); }
    void reset() { set(initial); }
    operator float() const { return value.load(std::memory_order_relaxed); }
};
enum class PresetScope { Full, Kit, Mix, FX };
struct Settings {
    Param drum[Pieces][DrumCount], strip[16][StripCount], global[GlobalCount], note[N], saved[N];
    std::atomic<int> model[Pieces]{}; // 0 auto, -1 none, otherwise stable model ID
    std::atomic<int> learn{-1}, cc{-1}, audition{-1};
    // Audio writes block maxima, the editor consumes them at its refresh rate.
    std::atomic<float> meter[16]{},gainReduction[15]{};
    Settings() {
        for(int i=0;i<N;++i) { note[i].init(arts[i].note,0,127); saved[i].init(arts[i].note,0,127); }
        global[DynamicSticking].init(0); global[Sticking].init(0); global[SpeedThreshold].init(180,80,250);
        global[LeadRight].init(1); global[HandImbalance].init(9,0,32);
        global[ToneVariation].init(45,0,100); global[VolumeComp].init(75,0,100);
        global[Fatigue].init(6,0,24);
        global[Full].init(1); global[Pedal].init(1);
        for(int i=0;i<3;++i) global[Low+i].init(50+i*25,1,126);
        for(int p=0;p<Pieces;++p) {
            auto& d=drum[p];
            d[VelocitySpread].init(p>=Hats?20.f:4.f,0,64);
            d[VelocityUp].init(d[VelocitySpread].initial,0,64);
            d[PitchSpread].init(12,0,100);
            for(int i=0;i<3;++i) d[i].init(1);
            d[Pitch].init(0,-12,12); d[Dynamics].init(1); d[Gain].init(0,-64,64);
        }
        for(int n=0;n<16;++n) {
            auto& c=strip[n];
            c[Pan].init(n>=11&&n<14?-1:0,-1,1); c[PanR].init(1,-1,1);
            c[Level].init(n>=11?-15:-12,-60,12); c[Route].init(0,0,14); c[HP].init(20,15,1000);
            for(int i=0;i<4;++i) {
                c[Freq+i].init(80.f*std::pow(5.f,i),20,20000); c[Boost+i].init(0,-18,18);
                c[Q+i].init(.8f,.2f,6); c[Leak+i].init(n>=11?1.f:.35f);
            }
            c[Input].init(0,-24,36); c[Attack].init(10,.1f,100); c[Release].init(100,10,1000);
            c[Output].init(0,-24,24); c[Mix].init(1); c[Ratio].init(4,1,20);
            c[Trim].init(0,-24,12); c[Tail].init(1); c[Threshold].init(75,1,127);
            c[Size].init(.55f); c[Damp].init(.4f); c[Width].init(1); c[Delay].init(10,0,200);
            c[HPMode].init(0,0,3); // follow EQ, bypass, 12 or 24 dB/oct
            c[ParallelSend].init(.2f);c[IRSize].init(100,25,200);
            c[IRHigh].init(0,0,1000);c[IRLow].init(20000,1000,20000);
            c[IRAuto].init(1);
            c[BusTrim].init(0,-24,24);c[TapeInput].init(0,0,48);
            for(int i=0;i<4;++i) c[SourceDB+i].init(0,-60,12);
            if(n==15) {c[Comp].init(1);c[Input].init(12);c[Output].init(-6);}
            c[Send].init(n==14?.4f:.2f); c[Verb].init(n==14?1:0);
        }
    }
    void state(XmlElement& xml,bool read,PresetScope scope=PresetScope::Full) {
        bool full=scope==PresetScope::Full;
        auto row=[&](String id,auto& values) {
            auto* el=read?xml.getChildByName(id):xml.createNewChildElement(id);
            if(!el) return;
            int k=0;
            for(auto& v:values) {
                int index=k++;
                if(!full && id.startsWith("strip")) {
                    bool mix=index<EQ || (index>=Leak && index<=A4);
                    if(mix!=(scope==PresetScope::Mix)) continue;
                }
                if(!full && id=="global" && index>=Pedal && index<=High) continue;
                auto key="v"+String(index);
                if(read) v.set(float(el->getDoubleAttribute(key,v.initial)));
                else el->setAttribute(key,double(v));
            }
        };
        if(full||scope==PresetScope::Kit) {
            row("global",global);
            if(full) {row("map",note);row("user",saved);}
            for(int i=0;i<Pieces;++i) {
                auto id="drum"+String(i);
                row(id,drum[i]);
                if(read) {
                    auto* el=xml.getChildByName(id);
                    if(!el||!el->hasAttribute("v"+String(VelocityUp)))
                        drum[i][VelocityUp].set(drum[i][VelocitySpread]);
                }
                auto key="model"+String(i);
                if(read) model[i]=xml.getIntAttribute(key); else xml.setAttribute(key,model[i].load());
            }
            if(!full) return;
        }
        if(read&&full) for(auto& v:strip[15]) v.reset();
        for(int i=0;i<16;++i) row("strip"+String(i),strip[i]);
    }
};
}
