    struct Meter {
        float level=0,held=0;
        double until=0;
    } meters[16];
    float grDB[15]{};
    double previousFrame=0;

    void readMeters() {
        double now=Time::getMillisecondCounterHiRes();
        float elapsed=float(now-previousFrame)*.001f;
        float decay=std::exp(-elapsed*4.f);
        for(int i=0;i<16;++i) {
            float peak=s.meter[i].exchange(0,std::memory_order_relaxed);
            if(!previousFrame) continue; // Discard hits from before the editor opened.
            auto& m=meters[i];
            m.level=std::max(peak,m.level*decay);
            if(peak>=m.held) {m.held=peak;m.until=now+800;}
            else if(now>=m.until) m.held=std::max(m.level,m.held*decay);
        }
        for(int i=0;i<15;++i) {
            float gain=1-s.gainReduction[i].exchange(0,std::memory_order_relaxed);
            if(previousFrame) grDB[i]=std::max(-Decibels::gainToDecibels(gain),grDB[i]-elapsed*40);
        }
        previousFrame=now;
    }
    void levelMeter(Graphics& g,Box b,int index,bool horizontal=false) {
        auto& m=meters[index];
        g.setColour(ink);g.fillRect(b);
        int length=horizontal?b.getWidth():b.getHeight();
        auto pixels=[length](float gain) {
            return roundToInt(length*jlimit(0.f,1.f,1+Decibels::gainToDecibels(gain)/60.f));
        };
        auto segment=[&](int from,int to,Colour colour) {
            if(to<=from) return;
            g.setColour(colour);
            if(horizontal) g.fillRect(b.getX()+from,b.getY(),to-from,b.getHeight());
            else g.fillRect(b.getX(),b.getBottom()-to,b.getWidth(),to-from);
        };
        int n=pixels(m.level),hot=roundToInt(.9f*length);
        segment(0,std::min(n,hot),mint);
        segment(hot,n,gold);
        int mark=pixels(m.held);
        segment(std::max(0,mark-2),mark,m.held>1.f?red:paper);
    }
    void masterMeter(Graphics& g) {
        label(g,{4,590,53,24},"MASTER",12,Justification::centred,cream);
        levelMeter(g,{61,595,94,5},14,true);
        levelMeter(g,{61,603,94,5},15,true);
        float peak=std::max(meters[14].held,meters[15].held);
        String value=peak<.001f?String::fromUTF8("−∞"):(peak>1.f?String("+"):String())+String(Decibels::gainToDecibels(peak),1);
        number(g,{158,590,52,24},value+" dB",12,peak>1.f?red:paper);
    }
    void compressorMeter(Graphics& g) {
        float gr=s.strip[channel][Comp]>.5f?grDB[channel]:0.f;
        label(g,{14,452,67,16},"GR "+String(gr,1)+" dB",11,Justification::centredLeft,cream);
        Box b(82,457,64,6);
        g.setColour(panel);g.fillRect(b);
        g.setColour(gold);g.fillRect(b.removeFromRight(roundToInt(64*std::min(1.f,gr/24))));
    }

    // Reuse the DSP's coefficient calculation on a private UI copy, never its live filter state.
    Effects curveFX;
    Path response;
    void eqCurve(Graphics& g,Box b) {
        auto rate=plugin.getSampleRate();
        if(rate<=0) rate=44100;
        auto previous=curveFX.c;
        bool changedRate=curveFX.configuredRate!=rate||curveFX.configuredMaster!=(channel==14);
        curveFX.configure(s.strip[channel],rate,channel==14);
        if(changedRate||previous!=curveFX.c||response.isEmpty()) {
            response.clear();
            constexpr int points=192;
            double hz[points],magnitude[points],band[points];
            for(int i=0;i<points;++i) {
                hz[i]=20*std::pow(1000.,double(i)/(points-1));
                hz[i]=std::min(hz[i],rate*.499);
                magnitude[i]=1;
            }
            auto apply=[&](const Filter& filter) {
                auto& c=filter.c;
                dsp::IIR::Coefficients<float> coeff(c[0],c[1],c[2],1.f,c[4],c[5]);
                coeff.getMagnitudeForFrequencyArray(hz,band,points,rate);
                for(int i=0;i<points;++i) magnitude[i]*=band[i];
            };
            if(curveFX.hp) apply(curveFX.filters[0]);
            if(curveFX.hp==2) apply(curveFX.secondHP);
            if(curveFX.eq) for(int i=1;i<=4;++i) apply(curveFX.filters[i]);
            for(int i=0;i<points;++i) {
                float x=b.getX()+1+(b.getWidth()-2)*float(i)/(points-1);
                float y=b.getCentreY()-jlimit(-18.f,18.f,Decibels::gainToDecibels(float(magnitude[i])))*(b.getHeight()-4)/36.f;
                if(i==0) response.startNewSubPath(x,y);else response.lineTo(x,y);
            }
        }
        g.setColour(ink);g.fillRect(b);
        g.setColour(cream.withAlpha(.22f));
        for(int i=1;i<=2;++i) g.fillRect(b.getX()+i*b.getWidth()/3,b.getY(),1,b.getHeight());
        g.fillRect(b.getX(),b.getCentreY(),b.getWidth(),1);
        g.setColour(curveFX.eq||curveFX.hp?pink:cream.withAlpha(.5f));
        g.strokePath(response,PathStrokeType(1.6f));
        for(int i=0;i<4;++i) {
            int x=jlimit(b.getX(),b.getRight()-24,b.getX()+i*b.getWidth()/3-12);
            label(g,{x,b.getBottom(),24,12},StringArray{"20","200","2k","20k"}[i],11,Justification::centred,cream);
        }
    }
