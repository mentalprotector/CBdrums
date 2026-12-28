#pragma once
#include "Library.h"

namespace cbdrums {
struct StickingState {
    uint64_t elapsed=0;
    int count=0,hand=0,previousInput=0;
    float strain=0;
    struct History {int art=-1,zone=-1;} last[2];

    // Called only for snare and tom MIDI hits. The first hit keeps the normal
    // take and velocity. Concurrent notes don't advance the alternating run.
    bool apply(Settings& s,Random& rng,double rate,int art,int input,const Zones& zones,
               int initialHand,int& velocity,int& zone,float& gain) {
        auto& g=s.global;
        double ms=elapsed*1000./rate;
        float limit=g[SpeedThreshold];
        if(count && ms<12) return false;
        elapsed=0;
        if(!count || ms>=limit) {
            count=1;
            hand=initialHand;
            previousInput=input;
            strain=0;
            last[0]=last[1]={};
            last[hand]={art,zone};
            return false;
        }
        hand^=1;
        float speed=jlimit(0.f,1.f,float((limit-ms)/(.65*limit)));
        speed*=speed*(3-2*speed);
        float depth=speed*std::min(1.f,count/3.f);
        if(count<4) ++count;
        // A written accent takes precedence over weakening and tone changes.
        depth*=1.f-jlimit(0.f,1.f,(input-previousInput-4)/12.f);
        previousInput=input;
        strain+=(speed-strain)*float(1-std::exp(-ms/1500.));
        float imbalance=g[HandImbalance],fatigue=g[Fatigue],comp=g[VolumeComp];
        if(g[DynamicSticking]>.5f) {
            // The controls set the centre of the curve. Use the actual gap,
            // equivalent to sixteenths at 140, 180 and 220 BPM.
            float bpm=jlimit(140.f,220.f,float(15000./ms));
            float slow=std::max(0.f,(180.f-bpm)/40.f);
            float fast=std::max(0.f,(bpm-180.f)/40.f);
            imbalance=std::min(32.f,imbalance*(1.f+.1f*slow-.35f*fast));
            fatigue=std::min(24.f,fatigue*(1.f+(4.f*slow-5.f*fast)/14.f));
            comp=std::min(100.f,comp*(1.f+(35.f*fast-10.f*slow)/60.f));
        }
        bool weak=hand!=int(g[LeadRight]>.5f);
        float bias=weak?imbalance*(.15f+1.7f*rng.nextFloat()):0.f;
        float loss=depth*(bias+strain*fatigue);
        int strength=std::max(1,velocity-roundToInt(loss*velocity/127.f));
        zone=zones.index(strength);
        velocity=strength;

        // Prefer a different neighbouring layer when this hand repeats itself.
        // Respect edited Mapping boundaries and never skip over a layer.
        auto& h=last[hand];
        bool repeat=h.art==art && h.zone==zone;
        float chance=depth*g[ToneVariation]*.01f*(repeat?1.f:.35f);
        int n=int(zones.layers.size());
        if(n>1 && chance>0 && rng.nextFloat()<chance) {
            int dir=zone==0?1:zone==n-1?-1:rng.nextFloat()<(weak?.75f:.5f)?-1:1;
            int adjacent=zone+dir;
            int edge=dir<0?zones.end(adjacent):zones.end(zone)+1;
            // Keep very soft notes and widely separated custom zones intact.
            if(std::abs(edge-strength)<=std::min(24,strength/2)) {
                zone=adjacent;
                // Compensate the velocity gain law, without normalising the samples.
                gain=std::pow(float(edge)/strength,.005f*(100.f-comp));
            }
        }
        h={art,zone};
        return true;
    }
};
}
