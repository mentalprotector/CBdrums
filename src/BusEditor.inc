    void factoryFX(int index) {
        auto& kit=kits[index];
        auto& preset=factoryMixes[index];
        for(int i=0;i<15;++i) {
            auto* c=s.strip[i];
            auto& v=preset.strips[i];
            c[HPMode].set(v.hp?3:1);c[HP].set(v.cutoff);
            c[EQ].set(v.eq);c[BellLo].set(v.bell[0]);c[BellHi].set(v.bell[1]);
            for(int j=0;j<4;++j) {
                c[Freq+j].set(v.hz[j]);c[Boost+j].set(v.gain[j]);
                c[Q+j].set(j==0||j==3?.68f:v.q[j-1]);
            }
            c[Comp].set(v.comp);c[Input].set(v.input);c[Attack].set(v.attack);
            c[Release].set(v.release);c[Output].set(v.makeup);c[Mix].set(v.mix*.01f);c[Ratio].set(v.ratio);
            c[Sat].set(v.sat);c[Drive].set(v.shape);c[Trim].set(0);
            c[Parallel].set(0);c[BusTrim].set(v.busGain);
            if(i<14) {
                c[Pan].set(v.left*.01f);c[PanR].set(v.right*.01f);c[Invert].set(0);
                // The second Gainer is modulated by the mixer. Its base value
                // is not an extra trim on top of the displayed fader.
                c[Level].set(kit.levels[i]);c[PreSend].set(0);
                c[Send].set(db(v.send));c[Verb].set(v.send>-100);
                for(int j=0;j<4;++j) {
                    c[Aux+j].set(0);
                    if(i>=11) c[SourceDB+j].set(roomDB[index][i-11][j]);
                }
            } else {
                c[Order].set(1);c[Tape].set(preset.tape);c[TapeInput].set(preset.tapeDB);c[Warmth].set(0);
            }
            c[FactoryDSP].set(1);
        }
        auto file=Impulse::factoryResponse(engine.loader.path(),plugin.getSampleRate(),preset.response);
        auto current=engine.impulse().filename();
        if(!file.existsAsFile()&&File::isAbsolutePath(current))
            file=Impulse::captureFor(File(current).getParentDirectory(),plugin.getSampleRate(),preset.response);
        auto* master=s.strip[14];
        master[Size].reset();master[Damp].reset();
        loadIR(file);
    }
    void factoryMenu(Graphics& g) {
        button(g,{12,546,175,29},"Factory mix + FX    v",[this]{
            StringArray list;
            for(auto& kit:kits) list.add(kit.name);
            menu(list,-1,[this](int n){factoryFX(n);});
        },false,13);
        auto& ir=engine.impulse();
        bool missing=ir.requested()&&ir.status==3;
        label(g,{196,546,427,29},missing?"Missing IR   /   Algorithmic reverb":"Replaces faders, pans, inserts, sends and returns",12);
    }
    void refreshIR() {
        auto& ir=engine.impulse();
        ir.select(ir.filename(),ir.requested(),s.strip[14]);
    }
    void loadIR(const File& file) {
        auto* master=s.strip[14];
        auto path=file.getFullPathName();
        if(Impulse::isCapture(path)) {
            // Both the pre-delay and the Early/Late processing are in the recorded response.
            master[Delay].set(0);master[IRSize].set(100);master[IRAuto].set(0);
            master[IRHigh].set(0);master[IRLow].set(20000);
            master[Width].set(1);master[Send].set(1);master[Verb].set(1);
        }
        engine.impulse().select(path,true,master);
    }
    void studioReverb(File file) {
        if(!file.existsAsFile()) {
            auto path=engine.impulse().filename();
            if(Impulse::profileOf(path)!="Studio"||!File(path).existsAsFile()) {pickIR(true);return;}
            file=File(path);
        }
        for(int i=0;i<14;++i) {
            auto* c=s.strip[i];
            float send=factoryMixes[0].strips[i].send;
            c[PreSend].set(0);c[Send].set(db(send));c[Verb].set(send>-100);
        }
        loadIR(file);
    }
    void pickIR(bool studio=false) {
        auto folder=engine.loader.path();
        for(auto& path:Impulse::folders(folder))
            if(path.isDirectory()) {folder=path;break;}
        picker=std::make_unique<FileChooser>(studio?"Select CB_IR1 - Studio - 44100 or 48000.wav":"Select impulse response",folder,"*.wav");
        picker->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,
            [safe=Component::SafePointer<Editor>(this),studio](const FileChooser& f){
                if(safe&&f.getResult().existsAsFile()) {
                    if(studio) {
                        if(Impulse::profileOf(f.getResult().getFullPathName())!="Studio") return;
                        safe->studioReverb(f.getResult());
                    }
                    else safe->loadIR(f.getResult());
                    safe->changed();
                }
            });
    }
    int fxPage=0;
    bool showSources=false;
    void busEditor(Graphics& g) {
        auto& ir=engine.impulse();
        auto* master=s.strip[14];
        int bus=fxPage==1?15:fxPage==2?14:channel;
        auto* c=s.strip[bus];
        bool mic=bus<14;
        auto output=[](int n){return n?String(channels[n-1])+" out":String("Master");};
        button(g,{12,109,151,28},String(channels[channel])+"    v",[this]{
            StringArray list;for(auto name:channels) list.add(name);
            menu(list,channel,[this](int n){channel=n;fxPage=0;});
        },fxPage==0,13);
        button(g,{172,109,148,28},"Parallel return",[this]{fxPage=1;},fxPage==1,13);
        button(g,{329,109,145,28},"Reverb return",[this]{fxPage=2;},fxPage==2,13);
        button(g,{483,109,140,28},"Master inserts",[this]{channel=14;fxPage=0;},fxPage==0&&channel==14,13);
        auto field=[&](int x,int y,int width,String name,Param& v,bool log=false){
            label(g,{x,y,width,18},name,12,Justification::centred,cream);
            Box box{x,y+19,width,24};
            plate(g,box,ink);
            number(g,box,valueText(v));
            param(box,v,name,log?-200:200);
        };
        factoryMenu(g);
        bool modelled=c[FactoryDSP]>.5f;
        if(fxPage==2) {
            toggle(g,{12,158,116,27},"Return on",master[Verb]);
            String mode=ir.active?"Convolution":"Algorithmic";
            if(master[Verb]<.5f) mode+="  (bypassed)";
            label(g,{138,158,240,27},mode,15,Justification::centredLeft,pink);
            button(g,{386,158,236,27},"Load impulse WAV...",[this]{pickIR();});
            button(g,{12,201,146,26},"Algorithmic",[this]{engine.impulse().select(engine.impulse().filename(),false,s.strip[14]);},!ir.requested());
            button(g,{167,201,146,26},"Convolution",[this]{
                auto file=engine.impulse().filename();
                if(file.isEmpty()) pickIR();else engine.impulse().select(file,true,s.strip[14]);
            },ir.requested());
            auto file=ir.filename();
            String state=ir.status==3?"Unreadable or missing WAV (max 30 s)":ir.status==1?"Loading impulse...":file.fromLastOccurrenceOf("/",false,false).fromLastOccurrenceOf("\\",false,false);
            label(g,{323,201,301,26},state,12,Justification::centred,ir.status==3?gold:paper);
            field(12,252,192,"Pre-delay ms",master[Delay]);
            field(221,252,192,"Width",master[Width]);
            field(430,252,192,"Return level",master[Send]);
            if(ir.requested()) {
                field(12,323,145,"IR size %",master[IRSize]);
                field(167,323,145,"HP Hz (0 off)",master[IRHigh]);
                field(322,323,145,"LP Hz (20k off)",master[IRLow],true);
                toggle(g,{477,342,145,24},"Auto gain",master[IRAuto],[this]{refreshIR();});
                if(Impulse::isCapture(file)) {
                    label(g,{12,397,610,28},Impulse::profileOf(file)+" WAV includes pre-delay, Early and Late processing.",13);
                } else {
                    button(g,{12,397,255,28},"Apply factory settings",[this,master]{
                        master[Delay].set(12.9f);master[IRSize].set(66.1f);master[IRHigh].set(74);
                        master[IRLow].set(15600);master[IRAuto].set(1);refreshIR();
                    });
                    label(g,{278,397,344,28},String::fromUTF8("12.9 ms   /   66.1%   /   74 Hz – 15.6 kHz   /   Auto"),12);
                }
            } else {
                field(12,323,192,"Room size",master[Size]);field(221,323,192,"Damping",master[Damp]);
            }
            button(g,{12,443,255,30},"Studio IR + 14 sends",[this]{studioReverb(Impulse::factoryResponse(engine.loader.path(),plugin.getSampleRate()));},false,13);
            label(g,{278,443,344,30},"Replaces send levels, taps and reverb return",12);
            label(g,{12,486,610,33},"Reverb sends   >   Pre-delay   >   "+mode+(modelled?"   >   Master out":"   >   Master inserts"),14);
            return;
        }
        String order=bus==14&&c[Order]>.5f?"Comp   >   HP + EQ":"HP + EQ   >   Comp";
        order+="   >   Saturation";
        if(mic&&modelled) order="Pan   >   "+order;
        if(mic) order+=String(modelled?String::fromUTF8("   >   Aux 1–4   >   "):String::fromUTF8("   >   Pan   >   Aux 1–4   >   "))+String(c[PreSend]>.5f?"Sends   >   Fader":"Fader   >   Sends")+"   >   "+output(int(c[Route]));
        else order+=bus==14?"   >   Tape   >   Master out":"   >   Return   >   Master inserts";
        label(g,{12,145,610,27},order,13,Justification::centred,pink);
        int mode=roundToInt(float(c[HPMode]));
        StringArray modes{"HP with EQ","HP bypass","HP 12 dB/oct","HP 24 dB/oct"};
        button(g,{12,184,110,24},modes[mode]+"   v",[this,c,modes,mode]{menu(modes,mode,[c](int n){c[HPMode].set(float(n));});});
        field(12,217,110,"HP Hz",c[HP],true);
        toggle(g,{12,275,110,24},"EQ",c[EQ]);
        for(int i=0;i<4;++i) {
            int x=136+123*i;
            field(x,174,116,StringArray{"Low Hz","Low mid Hz","High mid Hz","High Hz"}[i],c[Freq+i],true);
            field(x,222,55,"Gain dB",c[Boost+i]);field(x+60,222,56,"Q",c[Q+i]);
            if((bus!=14||modelled)&&(i==0||i==3)) toggle(g,{x,275,116,24},c[i?BellHi:BellLo]>.5f?"Bell":"Shelf",c[i?BellHi:BellLo]);
        }
        toggle(g,{12,331,110,25},"Compressor",c[Comp]);
        for(int i=0;i<6;++i) field(136+i*82,312,75,StringArray{bus==14&&modelled?"Thresh dB":"In dB","Attack ms","Release ms","Out dB","Mix","Ratio"}[i],c[Input+i],i==1||i==2);
        toggle(g,{12,390,110,25},"Saturation",c[Sat]);
        field(136,371,106,"Drive",c[Drive]);field(253,371,106,"Trim dB",c[Trim]);
        if(mic) {
            field(374,371,110,"Fader dB",c[Level]);
            button(g,{494,390,128,25},output(int(c[Route]))+"   v",[this,c,output]{
                StringArray list;for(int i=0;i<=14;++i) list.add(output(i));
                menu(list,int(c[Route]),[c](int n){c[Route].set(float(n));});
            });
            button(g,{12,456,110,26},c[PreSend]>.5f?"Pre-fader":"Post-fader",[c]{c[PreSend].set(1-c[PreSend]);});
            toggle(g,{136,456,110,26},"Reverb",c[Verb]);field(254,437,110,"Send",c[Send]);
            toggle(g,{374,456,110,26},"Parallel",c[Parallel]);field(494,437,128,"Send",c[ParallelSend]);
            if(modelled) field(12,490,110,"Bus trim dB",c[BusTrim]);
            else label(g,{12,511,195,23},String::fromUTF8("Aux 1–4   /   Pre-fader outputs"),12,Justification::centredLeft);
            bool sources=modelled&&bus>=11&&showSources;
            if(modelled&&bus>=11) button(g,{128,509,77,25},sources?"Input dB":String::fromUTF8("Aux 1–4"),[this]{showSources=!showSources;});
            for(int i=0;i<4;++i) field(211+i*104,492,99,sources?StringArray{"Kick","Snare","Toms","Cymbals"}[i]:"Aux "+String(i+1),c[(sources?SourceDB:Aux)+i]);
        } else if(bus==14) {
            if(modelled) field(494,438,128,"Main trim dB",c[BusTrim]);
            button(g,{12,457,110,26},"Swap EQ / Comp",[c]{c[Order].set(1-c[Order]);});
            toggle(g,{136,457,110,26},"Tape",c[Tape]);
            field(254,438,110,modelled?"Tape in dB":"Heat",c[modelled?TapeInput:Heat]);field(374,438,110,"Warmth",c[Warmth]);
        } else {
            toggle(g,{12,457,110,26},"Return on",master[Parallel]);
            field(136,438,110,"Return dB",c[Level]);
        }

    }
