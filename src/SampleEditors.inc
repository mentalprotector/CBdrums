    // Editor members. Each row represents a microphone (both sides together)
    // for a single model and articulation. Turbo has its own slot.
    using Row=std::pair<SoundKey,int>;
    struct Inventory {
        String model;
        std::map<int,std::set<String>> takes;
        int files=0,loaded=0;
    };
    std::map<Row,Inventory> inventory;
    std::set<Row> selected;
    Row focusRow{};
    TextEditor search;
    String filters[4];
    int offset=0,detailOffset=0,mapArt=1,probe=102,zone=-1,handle=-1,zoneOffset=0;
    bool follow=true;
    SoundKey dragKey{};
    static String micName(int slot) {
        static const char* ids[]={"KickIn","KickOut","KickSub","SnrT","SnrB","RT1","RT2","FT1","FT2","Hats","Ride","OH","Room1","Room2"};
        return slot>=14?"Turbo":ids[slot];
    }
    static String takeName(String t) {
        if(t.endsWithChar('L')||t.endsWithChar('R')) return t.getLastCharacters(1)+t.dropLastCharacters(1);
        return t;
    }
    static String micList(int mask) {
        StringArray list;
        for(int i=0;i<28;++i) if(mask&(1<<i)) list.add(micName(i));
        return list.joinIntoString("   ");
    }
    void indexGroups(bool newCatalogue) {
        handle=-1;
        if(newCatalogue) inventory.clear();
        if(!bank||!bank->cat) return;
        for(auto& [row,item]:inventory) item.loaded=0;
        if(newCatalogue) for(auto& r:bank->cat->files) {
            auto& item=inventory[{{r.art,r.id()},micSlot(r.mic,r.turbo)}];
            item.model=r.model;
            item.takes[r.layer].insert(takeName(r.take));
            ++item.files;
        }
        for(int a=0;a<N;++a) for(auto& layer:bank->sound[a])
            for(auto& hit:layer.hits) for(auto& track:hit.tracks)
                ++inventory[{bank->key(a),micSlot(track.mic,track.turbo)}].loaded;
        std::erase_if(selected,[this](auto row){return !inventory.count(row);});
        if(selected.empty()) {
            for(auto& [row,item]:inventory) if(item.loaded&&row.first.first==mapArt&&row.second==mainMic[arts[mapArt].piece]) {
                selected.insert(row);break;
            }
        }
        if(!selected.count(focusRow)&&!selected.empty()) focusRow=*selected.begin();
        if(!selected.empty()) {mapArt=focusRow.first.first;piece=arts[mapArt].piece;}
    }
    void clearFilters() {
        for(auto& f:filters) f.clear();
        search.clear();offset=0;
    }
    void linkGroups(SoundKey key,int mask) {
        clearFilters();
        selected.clear();mapArt=key.first;piece=arts[mapArt].piece;detailOffset=0;
        for(auto& [row,item]:inventory) if(row.first==key&&(mask&(1<<row.second))) {
            selected.insert(row);
            filters[0]=names[arts[mapArt].piece];filters[1]=item.model;filters[2]=arts[mapArt].name;
        }
        if(!selected.empty()&&!selected.count(focusRow)) {
            Row main{key,mainMic[piece]};
            focusRow=selected.count(main)?main:*selected.begin();
        }
    }
    int layerMask(const Layer& layer) const {
        int mask=0;
        for(auto& hit:layer.hits) for(auto& t:hit.tracks) mask|=1<<micSlot(t.mic,t.turbo);
        return mask;
    }
    void chooseZone(int i) {
        zone=i;takeIndex=0;
        auto& layer=bank->sound[mapArt][i];
        linkGroups(bank->key(mapArt),layerMask(layer));
        for(int t=0;t<int(layer.hits.size());++t) {
            auto& tracks=layer.hits[t].tracks;
            if(std::any_of(tracks.begin(),tracks.end(),[this](const Track& track) {
                return micSlot(track.mic,track.turbo)==focusRow.second;
            })) {takeIndex=t;break;}
        }
    }
    void lastHit(Graphics& g,const TriggerInfo& h) {
        g.setColour(ink);g.fillRect(0,540,636,49);
        if(h.art<0||bank->key(h.art).second!=h.model) {
            label(g,{10,542,616,43},"Waiting for a hit",13);return;
        }
        String take;
        for(auto& l:bank->sound[h.art]) if(l.number==h.layer&&h.take<int(l.hits.size())) take=takeName(l.hits[h.take].take);
        button(g,{10,546,80,35},"Last hit",[this,h]{
            linkGroups({h.art,h.model},h.mask);tab=4;zone=-1;
        });
        label(g,{100,542,525,21},String(names[arts[h.art].piece])+"   /   "+arts[h.art].name+"     V"+String(h.layer)
              +"     Take "+take+"     "+String(h.files)+" recordings     "+String(h.input)+String::fromUTF8(" → ")+String(h.velocity),13,Justification::centredLeft,pink);
        label(g,{100,564,525,20},micList(h.mask),12,Justification::centredLeft);
    }
    void editSelection(int id,int value) {
        engine.groups.change([&](Edits& data){
            for(auto& [key,slot]:selected) {
                auto& v=data[key];int bit=1<<slot;
                if(id==0) {
                    v.disabled=value?v.disabled&~bit:v.disabled|bit;
                    if(!value) v.solo&=~bit;
                }
                if(id==1) {
                    v.solo=value?v.solo|bit:v.solo&~bit;
                    if(value) v.disabled&=~bit;
                }
                if(id==2) v.mode=value;
                if(id==3) v.limit=value;
                if(id==4) v.fadeMs=value;
                if(id==5) {
                    v.disabled&=~bit;v.solo&=~bit;
                    v.mode=0;v.limit=128;v.fadeMs=16;
                }
            }
        });
    }
    void groupControls(Graphics& g,const Edits& edits) {
        if(selected.empty()) {
            label(g,{10,440,400,80},"Select groups to edit",14);
            button(g,{425,465,170,28},"Clear all solos",[this]{engine.groups.change([](Edits& e){for(auto& x:e)x.second.solo=0;});});
            return;
        }
        int common[5]{};
        bool first=true;
        for(auto& [key,slot]:selected) {
            auto& v=edits.lookup(key);
            int values[]={int(!(v.disabled&(1<<slot))),int(bool(v.solo&(1<<slot))),v.mode,v.limit,v.fadeMs};
            for(int i=0;i<5;++i) if(first) common[i]=values[i];else if(common[i]!=values[i]) common[i]=-1;
            first=false;
        }
        label(g,{10,430,92,27},String(int(selected.size()))+" selected",12);
        for(int i=0;i<2;++i) {
            int v=common[i];
            button(g,{105+i*85,430,80,27},String(i?"Solo":"Enabled")+(v<0?String::fromUTF8(" • mixed"):v?String::fromUTF8(" • on"):String::fromUTF8(" • off")),
                   [this,i,v]{editSelection(i,v!=1);},v==1,12,i?gold:pink);
        }
        button(g,{277,430,92,27},"Clear all solos",[this]{engine.groups.change([](Edits& e){for(auto& x:e)x.second.solo=0;});});
        button(g,{375,430,117,27},"Reset selected",[this]{editSelection(5,0);});
        if(inventory.at(focusRow).loaded)
            button(g,{498,430,128,27},"Play  /  110",[this]{s.audition=focusRow.first.first;});
        label(g,{12,463,610,23},"Shared by all mics of each selected model and articulation",12,Justification::centredLeft,cream);
        for(int i=2;i<=4;++i) {
            StringArray options;
            if(i==2) options={"Auto","Cycle",String::fromUTF8("Shuffle • no repeat")};
            else if(i==3) options={"1","2","3","4","6","8","12","16","24","32","48","64","96","128"};
            else options={"1","2","4","8","12","16","24","32","50","80","100","150","250","500"};
            int v=common[i],current=i==2?v:options.indexOf(String(v));
            String title=i==2?"Takes":i==3?"Hit limit":"Fade (ms)";
            button(g,{10+(i-2)*207,490,201,32},title+"   /   "+(v<0?String("Mixed"):i==2?options[v]:String(v)),
                [this,i,options,current]{menu(options,current,[this,i,options](int n){editSelection(i,i==2?n:options[n].getIntValue());});},false,13);
        }
    }
    void groupEditor(Graphics& g,const Edits& edits,const TriggerInfo& h) {
        StringArray options[4];
        vector<Row> visible;
        auto query=search.getText().trim();
        for(auto& [row,item]:inventory) {
            int a=row.first.first;
            String fields[]={names[arts[a].piece],item.model,arts[a].name,micName(row.second)};
            bool match=true;
            for(int i=0;i<4;++i) {
                options[i].addIfNotAlreadyThere(fields[i]);
                if(filters[i].isNotEmpty()&&filters[i]!=fields[i]) match=false;
            }
            if(match&&(query.isEmpty()||(item.model+"_"+fields[3]+" "+fields[0]+" "+fields[2]).containsIgnoreCase(query))) visible.push_back(row);
        }
        button(g,{530,107,96,25},"Clear filters",[this]{clearFilters();});
        for(int i=0;i<4;++i) {
            auto list=options[i];list.sortNatural();
            list.insert(0,StringArray{"All pieces","All models","All articulations","All mics"}[i]);
            button(g,{10+155*i,139,150,25},(filters[i].isEmpty()?list[0]:filters[i])+"   v",[this,i,list]{
                menu(list,filters[i].isEmpty()?0:list.indexOf(filters[i]),[this,i,list](int n){filters[i]=n?list[n]:String();offset=0;});
            },filters[i].isNotEmpty());
        }
        int count=int(visible.size());
        offset=jlimit(0,std::max(0,count-9),offset);
        label(g,{10,168,300,22},count?String(offset+1)+String::fromUTF8("–")+String(std::min(count,offset+9))+" of "+String(count)+" groups":"No matches",12,Justification::centredLeft);
        for(int i=0;i<2;++i) button(g,{317+39*i,169,35,20},i?">":"<",[this,i]{offset+=i?9:-9;});
        for(int i=0;i<9&&offset+i<count;++i) {
            auto row=visible[offset+i];auto& item=inventory.at(row);
            auto [key,slot]=row;int a=key.first,bit=1<<slot;
            auto& v=edits.lookup(key);
            int y=193+i*25;
            bool on=selected.count(row)!=0;
            g.setColour(on?selectedPanel:i%2?ink:panel);g.fillRect(10,y,385,24);
            button(g,{12,y+2,20,20},on?String::fromUTF8("✓"):"+",[this,row]{
                if(!selected.erase(row)) selected.insert(row);
                if(!selected.empty()) focusRow=selected.count(row)?row:*selected.begin();
                if(!selected.empty()) {mapArt=focusRow.first.first;piece=arts[mapArt].piece;}
                zone=-1;zoneOffset=detailOffset=0;
            },on);
            label(g,{38,y,142,24},item.model+"_"+micName(slot),12,Justification::centredLeft);
            label(g,{180,y,105,24},arts[a].name,11,Justification::centredLeft);
            String state=(v.disabled&bit)?"Off":(v.solo&bit)?"Solo":"";
            if(h.art==a&&h.model==key.second&&(h.mask&bit)) state+=" Hit";
            label(g,{285,y,52,24},state,11,Justification::centred,(v.solo&bit)?gold:paper);
            label(g,{337,y,56,24},String(item.loaded)+"/"+String(item.files),11);
            bind({34,y,361,24},[this,row]{
                selected={row};focusRow=row;mapArt=row.first.first;piece=arts[mapArt].piece;zone=-1;zoneOffset=detailOffset=0;
            });
        }
        if(!selected.empty()) {
            auto& item=inventory.at(focusRow);
            if(!item.loaded&&bank->key(mapArt)==focusRow.first&&focusRow.second<11
                &&!closeMic(arts[mapArt].piece,focusRow.second)&&s.global[Full]<.5f)
                button(g,{498,430,128,27},"Load full bleed",[this]{s.global[Full].set(1);reload();});
            label(g,{401,168,225,22},item.model+"_"+micName(focusRow.second),13,Justification::centred,pink);
            label(g,{401,191,225,22},String(names[arts[mapArt].piece])+"   /   "+arts[mapArt].name,12);
            label(g,{401,214,225,22},String(item.loaded)+" / "+String(item.files)+" recordings loaded",12);
            StringArray lines;
            for(auto& [num,takes]:item.takes) {
                String line="V"+String(num)+"    ";
                for(auto& t:takes) {
                    if(line.length()+t.length()>34) {lines.add(line);line="       ";}
                    line+=t+" ";
                }
                lines.add(line);
            }
            detailOffset=jlimit(0,std::max(0,lines.size()-7),detailOffset);
            for(int j=0;j<7&&detailOffset+j<lines.size();++j)
                label(g,{408,238+j*20,216,20},lines[detailOffset+j],12,Justification::centredLeft);
            if(lines.size()>7) for(int j=0;j<2;++j) button(g,{404+j*34,388,30,24},j?">":"<",[this,j]{detailOffset+=j?7:-7;});
            if(bank->key(mapArt)==focusRow.first)
                button(g,{475,388,151,24},"Mapping Editor  >",[this]{tab=5;});
            else button(g,{475,388,151,24},"Load model",[this]{s.model[arts[mapArt].piece]=focusRow.first.second;reload();});
        }
        groupControls(g,edits);
    }
    void moveBoundary(int i,int value) {
        if(!bank||bank->key(mapArt)!=dragKey) return;
        auto& layers=bank->sound[mapArt];
        if(i<0||i+1>=int(layers.size())) return;
        engine.groups.change([&](Edits& data){
            auto& v=data[dragKey];
            Zones z(layers,v);
            if(!z.custom) {
                v.numbers.clear();v.ends.clear();
                for(auto& l:layers) {v.numbers.push_back(l.number);v.ends.push_back(l.maxVelocity);}
            }
            v.ends[i]=jlimit(z.end(i-1)+1,z.end(i+1)-1,value);
        });
    }
    void focusPiece(int p) {
        if(arts[mapArt].piece!=p) selectArt(firstArt(p));
        piece=p;
    }
    void selectArt(int a) {
        piece=arts[a].piece;mapArt=a;zone=-1;zoneOffset=0;follow=true;
        if(!bank||!bank->cat) {selected.clear();return;}
        linkGroups(bank->key(a),bank->available[a]);
    }
    void mappingEditor(Graphics& g,const Edits& edits,const TriggerInfo& h) {
        int p=arts[mapArt].piece;
        auto key=bank->key(mapArt);
        auto& layers=bank->sound[mapArt];
        auto& choices=bank->cat->choices[p];
        button(g,{10,108,124,27},String(names[p])+"   v",[this,p]{
            StringArray list;for(auto name:names) list.add(name);
            menu(list,p,[this](int n){selectArt(firstArt(n));});
        });
        button(g,{140,108,154,27},String(arts[mapArt].name)+"   v",[this,p]{
            StringArray list;for(auto& a:arts) if(a.piece==p) list.add(a.name);
            menu(list,mapArt-firstArt(p),[this,p](int n){selectArt(firstArt(p)+n);});
        });
        label(g,{300,108,125,27},choices.count(key.second)?choices.at(key.second):String("No model"),14);
        label(g,{427,108,87,27},"MIDI "+String(int(s.note[mapArt])),13);
        button(g,{518,108,108,27},"Reset zones",[this,key]{
            engine.groups.change([&](Edits& data){data[key].ends.clear();data[key].numbers.clear();});
        });
        if(!selected.empty()&&focusRow.first.first==mapArt&&focusRow.first!=key) {
            label(g,{10,220,616,45},inventory.at(focusRow).model+" is not loaded",15);
            button(g,{140,277,170,30},"Load selected model",[this,p]{s.model[p]=focusRow.first.second;reload();});
            button(g,{326,277,170,30},"Use current model",[this]{selectArt(mapArt);});
            return;
        }
        if(layers.empty()) {label(g,{10,230,616,52},"No playable layers for this articulation",15);return;}
        Zones zones(layers,edits.lookup(key));
        int n=int(layers.size());
        if(zone>=n) zone=-1;
        bool live=follow&&h.art==mapArt&&h.model==key.second;
        int input=live?h.input:probe;
        VelocityRange range(s,p,input);
        button(g,{10,146,101,26},"Follow MIDI",[this]{follow=!follow;},follow);
        for(int i=0;i<2;++i) button(g,{120+107*i,146,25,26},i?"+":"-",[this,input,i]{
            probe=jlimit(1,127,input+(i?1:-1));follow=false;
        });
        label(g,{146,146,80,26},"Input "+String(input),13);
        button(g,{262,146,68,26},"Play",[this,input]{engine.previewNote=128*mapArt+input;follow=true;});
        label(g,{336,146,290,26},"Dynamics "+String(roundToInt(100*s.drum[p][Dynamics]))+"%    Gain "+String(float(s.drum[p][Gain]),1)
              +"    Centre "+String(range.centre),13);
        StringArray possible;
        for(int i=zones.index(range.low);i<=zones.index(range.high);++i) possible.add("V"+String(layers[i].number));
        String spread=s.global[RandomVelocity]>.5f?"-"+String(roundToInt(float(s.drum[p][VelocitySpread])))+" / +"+String(roundToInt(float(s.drum[p][VelocityUp]))):String("off");
        label(g,{10,178,616,24},"Humanize "+spread+"      "+String(range.low)+String::fromUTF8("–")+String(range.high)+"      "+possible.joinIntoString("   ")
              +(live?"       Played "+String(h.velocity)+"  /  V"+String(h.layer):String("       Preview")),14,Justification::centred,pink);
        auto x=[](int edge){return 16+roundToInt(edge*604.f/127);};
        for(int v:{1,16,32,48,64,80,96,112,127})
            label(g,{x(v-1)-15,204,32,20},String(v),11);
        int nearest=-1;
        for(int i=0;i<n;++i) {
            int left=x(zones.end(i-1)),right=x(zones.end(i));
            Box b(left,226,right-left,38);
            plate(g,b,i==zone?pink:i%2?cream:paper);
            if(b.getWidth()>15) label(g,b,"V"+String(layers[i].number),13,Justification::centred,ink);
            bind(b,[this,i]{chooseZone(i);});
            if(i+1<n&&(nearest<0||std::abs(zones.end(i)+1-range.centre)<std::abs(zones.end(nearest)+1-range.centre))) nearest=i;
        }
        g.setColour(pink);g.fillRect(x(range.low-1),268,x(range.high)-x(range.low-1),5);
        g.setColour(gold);g.fillRect(x(range.centre-1)+1,264,2,13);
        for(int i=0;i<n-1;++i) {
            int at=x(zones.end(i));
            g.setColour(ink);g.fillRect(at-2,223,4,43);
            g.setColour(handle==i?gold:cream);g.fillRect(at-1,235,2,20);
            bind({at-4,222,9,45},[this,i,key]{handle=i;dragKey=key;chooseZone(i);});
        }
        String hint="Single layer";
        if(nearest>=0) {
            int threshold=zones.end(nearest)+1,lo=0,hi=0;
            for(int v=1;v<=127;++v) {
                VelocityRange test(s,p,v,4);
                if(test.low<threshold&&test.high>=threshold) {if(!lo) lo=v;hi=v;}
            }
            hint="Nearest threshold   "+String(threshold)+String::fromUTF8("      /      With ±4   ")+(lo?"inputs "+String(lo)+String::fromUTF8("–")+String(hi):String("no crossing"));
        }
        label(g,{10,278,616,25},hint,13);
        label(g,{12,304,378,21},"LAYER                VELOCITY                 NEXT START",11,Justification::centredLeft,cream);
        zoneOffset=jlimit(0,std::max(0,n-9),zoneOffset);
        for(int i=zoneOffset;i<std::min(n,zoneOffset+9);++i) {
            int y=326+(i-zoneOffset)*23;
            button(g,{12,y,193,21},"V"+String(layers[i].number)+"          "+String(zones.end(i-1)+1)+String::fromUTF8(" – ")+String(zones.end(i)),
                   [this,i]{chooseZone(i);},i==zone,12);
            if(i==n-1) continue;
            label(g,{242,y,60,21},String(zones.end(i)+1),13);
            for(int j=0;j<2;++j) button(g,{212+j*91,y,29,21},j?"+":"-",[this,i,key,j,value=zones.end(i)]{
                dragKey=key;moveBoundary(i,value+(j?1:-1));chooseZone(i);
            });
        }
        if(n>9) for(int j=0;j<2;++j) button(g,{345,330+j*27,28,23},j?">":"<",[this,j]{zoneOffset+=j?9:-9;});
        label(g,{383,305,242,22},"SHARED BOUNDARIES",12,Justification::centredLeft,cream);
        int affected=bank->available[mapArt];
        if(zone>=0&&zone<n) affected=layerMask(layers[zone]);
        vector<std::pair<int,String>> mics;
        int linked=0;
        for(auto& row:selected) if(row.first==key) linked|=1<<row.second;
        for(auto& [row,item]:inventory) if(row.first==key) {
            bool included=false;
            for(auto& l:layers) if(item.takes.count(l.number)) {included=true;break;}
            if(included) mics.emplace_back(row.second,micName(row.second)+(item.loaded?"":" *"));
        }
        for(int i=0;i<int(mics.size());++i) {
            auto& [slot,text]=mics[i];
            label(g,{383+i%3*81,332+i/3*20,80,20},text,12,Justification::centredLeft,(linked&(1<<slot))?pink:paper);
        }
        label(g,{383,454,242,20},"* Not loaded",11,Justification::centredLeft,cream);
        button(g,{382,486,242,30},zone<0?"Show all loaded groups":"Show V"+String(layers[zone].number)+" groups",
               [this,key,affected]{linkGroups(key,affected);tab=4;});
    }
    void sampleEditors(Graphics& g) {
        if(!bank||!bank->cat) {
            String message=engine.loader.busy()?String::fromUTF8("Loading library…"):"Select a library folder below";
            if(bank&&!engine.loader.busy()) message=bank->error;
            label(g,{10,220,616,70},message,16);return;
        }
        auto edits=engine.groups.snapshot();
        auto h=engine.monitor.read();
        if(tab==4) groupEditor(g,*edits,h);
        else if(tab==6) waveEditor(g,*edits);
        else mappingEditor(g,*edits,engine.byArt[mapArt].read());
        lastHit(g,h);
    }
