    int takeIndex=0;
    bool linkedWave=false;
    Param waveParams[4];
    std::weak_ptr<Sample> plotted;
    std::vector<std::pair<float,float>> peaks;
    void writeWave(int field) {
        if(!bank||!isPositiveAndBelow(zone,int(bank->sound[mapArt].size()))) return;
        auto& layer=bank->sound[mapArt][zone];
        if(!isPositiveAndBelow(takeIndex,int(layer.hits.size()))) return;
        auto& take=layer.hits[takeIndex].take;
        int slot=focusRow.second;
        engine.groups.change([&](Edits& data){
            auto& edit=data[bank->key(mapArt)];
            auto w=edit.wave(layer.number,take,slot);
            if(field<0) w={};
            if(field==0) w.start=std::max(0.,std::min(double(waveParams[0]),double(waveParams[1])-.1));
            if(field==1) w.end=waveParams[1]>=waveParams[1].hi?0:std::max(double(waveParams[1]),w.start+.1);
            if(field==2) w.attack=waveParams[2];
            if(field==3) w.release=waveParams[3];
            if(linkedWave) {
                std::erase_if(edit.waves,[&](auto& row){
                    return std::get<0>(row.first)==layer.number&&std::get<1>(row.first)==take;
                });
                slot=-1;
            }
            WaveKey id{layer.number,take,slot};
            if(w.original()&&!edit.waves.count({layer.number,take,-1})) edit.waves.erase(id);
            else edit.waves[id]=w;
        });
    }
    void waveEditor(Graphics& g,const Edits& edits) {
        auto key=bank->key(mapArt);
        auto& layers=bank->sound[mapArt];
        button(g,{10,108,124,27},"< Groups",[this]{tab=4;});
        button(g,{141,108,124,27},"< Mapping",[this]{tab=5;});
        if(layers.empty()||(!selected.empty()&&key!=focusRow.first)) {
            label(g,{12,242,612,38},"Load the selected model in Mapping Editor",16);return;
        }
        int slot=selected.empty()?mainMic[arts[mapArt].piece]:focusRow.second;
        if(!selected.empty()&&!inventory.at(focusRow).loaded) {
            label(g,{12,242,612,38},"This mic is not loaded. Check bleed and model in Groups.",15);return;
        }
        if(!isPositiveAndBelow(zone,int(layers.size()))) {
            zone=0;takeIndex=0;
            for(int i=0;i<int(layers.size());++i) if(layerMask(layers[i])&(1<<slot)) {zone=i;break;}
            auto& hits=layers[zone].hits;
            for(int i=0;i<int(hits.size());++i)
                if(std::any_of(hits[i].tracks.begin(),hits[i].tracks.end(),[slot](const Track& t){
                    return micSlot(t.mic,t.turbo)==slot;
                })) {takeIndex=i;break;}
        }
        auto& layer=layers[zone];
        StringArray zones,takes,mics;
        vector<int> slots;
        Zones bounds(layers,edits.lookup(key));
        for(int i=0;i<int(layers.size());++i)
            zones.add("V"+String(layers[i].number)+"    "+String(bounds.end(i-1)+1)+" - "+String(bounds.end(i)));
        for(auto& hit:layer.hits) takes.add("Take "+takeName(hit.take));
        takeIndex=jlimit(0,takes.size()-1,takeIndex);
        auto& hit=layer.hits[takeIndex];
        for(auto& t:hit.tracks) {
            int id=micSlot(t.mic,t.turbo);
            if(std::find(slots.begin(),slots.end(),id)==slots.end()) {slots.push_back(id);mics.add(micName(id));}
        }
        if(slots.empty()) return;
        bool available=std::find(slots.begin(),slots.end(),slot)!=slots.end();
        if(selected.empty()) {
            if(!available) slot=slots.front();
            focusRow={key,slot};selected={focusRow};available=true;
        }
        auto& edit=edits.lookup(key);
        label(g,{273,108,350,27},inventory.at(focusRow).model+"   /   "+arts[mapArt].name,15,Justification::centredRight);
        button(g,{10,146,153,26},zones[zone]+"   v",[this,zones]{menu(zones,zone,[this](int n){zone=n;takeIndex=0;});});
        button(g,{170,146,127,26},takes[takeIndex]+"   v",[this,takes]{menu(takes,takeIndex,[this](int n){takeIndex=n;});});
        button(g,{304,146,132,26},micName(slot)+"   v",[this,slots,mics,slot,key]{
            menu(mics,mics.indexOf(micName(slot)),[this,slots,key](int n){linkGroups(key,1<<slots[n]);});
        });
        if(!available) {
            label(g,{12,242,612,38},micName(slot)+" is unavailable for this take. Select another take or mic.",15);
            return;
        }
        button(g,{443,146,182,26},String(channels[slot%14])+"    > Bus FX",[this,slot]{channel=slot%14;fxPage=0;tab=7;});
        vector<std::shared_ptr<Sample>> sources;
        for(auto& t:hit.tracks) if(micSlot(t.mic,t.turbo)==slot) sources.push_back(t.sample);
        auto& a=*sources.front();
        float duration=float(1000.*(a.pcm.size()/a.width)/a.rate);
        if(duration<.1f) return;
        if(plotted.lock()!=sources.front()) {
            plotted=sources.front();peaks.assign(604,{0,0});
            for(auto& sample:sources) {
                size_t frames=sample->pcm.size()/sample->width;
                for(size_t i=0;i<frames;++i) {
                    auto& peak=peaks[i*604/frames];
                    for(unsigned c=0;c<sample->width;++c) {
                        float v=sample->pcm[i*sample->width+c];
                        peak.first=std::min(peak.first,v);peak.second=std::max(peak.second,v);
                    }
                }
            }
        }
        auto w=edit.wave(layer.number,hit.take,slot);
        double end=w.end?std::min(double(duration),w.end):duration;
        auto x=[&](double ms){return 16+jlimit(0,604,roundToInt(ms*604/duration));};
        int left=x(w.start),right=x(end);
        g.setColour(ink);g.fillRect(16,190,604,170);
        g.setColour(panel);g.fillRect(left,190,std::max(0,right-left),170);
        g.setColour(cream.withAlpha(.25f));g.fillRect(16,275,604,1);
        for(int j=0;j<=4;++j) {
            int at=16+j*151;
            g.setColour(cream.withAlpha(.3f));g.drawVerticalLine(at,190,360);
            label(g,{jlimit(10,546,at-40),361,80,22},String(duration*j/4,1)+" ms",11);
        }
        for(int j=0;j<604;++j) {
            int at=16+j;
            auto [lo,hi]=peaks[j];
            g.setColour(at>=left&&at<right?pink:cream.withAlpha(.45f));
            g.drawVerticalLine(at,275-82*hi,276-82*lo);
            if(at>=left&&at<right) {
                double ms=j*duration/604.;
                double amp=(w.attack?jlimit(0.,1.,(ms-w.start)/w.attack):1.)*(w.release?jlimit(0.,1.,(end-ms)/w.release):1.);
                g.setColour(gold);g.fillRect(at,273-roundToInt(80*amp),1,2);
            }
        }
        g.setColour(gold);g.fillRect(left,190,1,170);g.fillRect(right,190,1,170);
        for(int i=0;i<4;++i) {
            int at=12+154*i;
            auto name=StringArray{"Start","End","Fade in","Fade out"}[i];
            auto& v=waveParams[i];
            v.init(i==1?duration:0,0,duration);
            v.set(float(array<double,4>{w.start,end,w.attack,w.release}[i]));
            label(g,{at,388,148,19},name,13);
            plate(g,{at,409,148,28},ink);
            number(g,{at,409,148,28},String(float(v),2)+" ms");
            param({at,409,148,28},v,name+" ms",604);
        }
        button(g,{12,450,180,29},linkedWave?"Edit all mics in take":"Edit selected mic",[this]{linkedWave=!linkedWave;},linkedWave);
        button(g,{200,450,99,29},"Reset",[this]{writeWave(-1);});
        button(g,{314,450,145,29},"Play mic",[this,slot]{engine.previewWave(bank.get(),mapArt,zone,takeIndex,slot);});
        button(g,{467,450,158,29},"Play take",[this]{engine.previewWave(bank.get(),mapArt,zone,takeIndex,-1);});
        label(g,{12,489,612,28},String(a.rate)+" Hz    /    "+String(int(sources.size())*int(a.width))+
            " ch     Drag values to edit. Shift for fine adjustment.",12,Justification::centredLeft,cream);
    }
