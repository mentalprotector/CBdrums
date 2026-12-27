#pragma once
namespace cbdrums {
class Editor final : public AudioProcessorEditor, private Timer {
    using Box=Rectangle<int>;
    using Action=std::function<void()>;
    using Choice=std::function<void(int)>;
    struct Control {
        Box box;
        Action click;
        Param* value=nullptr;
        int range=0;
        String label;
        bool circular=false;
        bool contains(int x,int y) const {
            if(!box.contains(x,y)) return false;
            if(!circular) return true;
            int dx=x-box.getCentreX(),dy=y-box.getCentreY(),r=box.getWidth()/2;
            return dx*dx+dy*dy<=r*r;
        }
    };
    Plugin& plugin;
    Engine& engine;
    Settings& s;
    vector<Control> controls;
    Control drag{};
    float start=0;
    int tab=0,piece=Snare,channel=0;
    std::shared_ptr<Bank> bank;
    std::unique_ptr<FileChooser> picker;
    static inline const Colour ink{0xff1c1521},paper{0xfffff7e6},cream{0xffede2d7},
                               pink{0xffff96ae},gold{0xffffd25d};
    void brand(Graphics& g) {
        // CBdrums lettering from the landing banner.
        constexpr int glyphs[][8]={
            {6,30,33,32,32,32,33,30},{6,62,33,33,62,33,33,62},
            {6,1,1,29,35,33,35,29},{5,0,0,23,24,16,16,16},
            {6,0,0,33,33,33,35,29},{7,0,0,118,73,73,73,73},{5,0,0,15,16,14,1,30}
        };
        g.setColour(pink);g.fillRect(1,72,158,27);
        for(int border:{2,1,0}) {
            g.setColour(border==1?paper:ink);
            int x=7;
            for(auto& glyph:glyphs) {
                int width=glyph[0];
                for(int j=0;j<7;++j) for(int i=0;i<width;++i)
                    if(glyph[j+1]&(1<<(width-i-1)))
                        g.fillRect(x+3*i+(6-j)*3/4-border,75+3*j-border,3+2*border,3+2*border);
                x+=3*(width+1);
            }
        }
    }
    void timerCallback() override {
        auto next=engine.loader.snapshot();
        if(next!=bank) {
            bool changedModel=next&&bank&&bank->key(mapArt)!=next->key(mapArt);
            bool trackModel=changedModel&&(selected.empty()||focusRow.first==bank->key(mapArt));
            bool newCatalogue=!bank||!next||bank->cat!=next->cat;
            bank=std::move(next);
            controls.clear();drag={};
            indexGroups(newCatalogue);
            if(changedModel) zone=-1;
            if(trackModel&&bank->cat) selectArt(mapArt);
        }
        repaint();
    }
    void changed() {plugin.updateHostDisplay(AudioProcessor::ChangeDetails().withNonParameterStateChanged(true));repaint();}
    void bind(Box b,Action action) {controls.push_back({b,std::move(action),nullptr,0,{}});}
    void param(Box b,Param& v,String name,int range=130) {controls.push_back({b,{},&v,range,name});}
    void label(Graphics& g,Box b,String text,float size=11,int align=Justification::centred,Colour colour=paper) {
        g.setColour(colour);g.setFont(FontOptions(size,Font::bold));g.drawFittedText(text,b,align,1,.65f);
    }
    void plate(Graphics& g,Box b,Colour colour) {
        g.setColour(ink);g.fillRect(b);
        auto inner=b.reduced(1);
        g.setColour(colour);g.fillRect(inner);
        if(colour==ink) return;
        g.setColour(colour.darker(.32f));
        g.fillRect(inner.removeFromBottom(1));g.fillRect(inner.removeFromRight(1));
        g.setColour(colour==pink?Colour(0xffffe2ed):colour.brighter(.35f));
        g.fillRect(inner.removeFromTop(1));g.fillRect(inner.removeFromLeft(1));
    }
    void button(Graphics& g,Box b,String name,Action a,bool on=false,float size=11) {
        plate(g,b,on?pink:cream);
        label(g,b,name,size,Justification::centred,ink);
        bind(b,std::move(a));
    }
    void toggle(Graphics& g,Box b,String name,Param& v,Action after={}) {
        button(g,b,name,[&v,after]{v.set(v>.5f?0:1);if(after)after();},v>.5f);
    }
    static auto popupStyle() {
        auto menuStyle=std::make_shared<LookAndFeel_V4>();
        menuStyle->setColour(PopupMenu::backgroundColourId,paper);
        menuStyle->setColour(PopupMenu::textColourId,ink);
        menuStyle->setColour(PopupMenu::highlightedBackgroundColourId,pink);
        menuStyle->setColour(PopupMenu::highlightedTextColourId,ink);
        return menuStyle;
    }
    void menu(StringArray items,int current,Choice choose) {
        auto menuStyle=popupStyle();
        PopupMenu m;
        m.setLookAndFeel(menuStyle.get());
        for(int i=0;i<items.size();++i) m.addItem(i+1,items[i],true,i==current);
        m.showMenuAsync(PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(
            {Desktop::getMousePosition().x,Desktop::getMousePosition().y,1,1}).withParentComponent(nullptr),
            [safe=Component::SafePointer<Editor>(this),choose,menuStyle](int id){if(safe&&id){choose(id-1);safe->changed();}});
    }
    void folder() {
        picker=std::make_unique<FileChooser>("CBdrums — Select sample library",engine.loader.path());
        picker->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectDirectories,
            [safe=Component::SafePointer<Editor>(this)](const FileChooser& f){
                if(safe&&f.getResult().isDirectory()) {safe->plugin.select(f.getResult());safe->changed();}
            });
    }
    void knob(Graphics& g,int x,int y,int r,Param& v,String title,Colour base=Colour(0xffede2d7),bool log=false) {
        Box b(x-r,y-r,2*r,2*r);
        g.setColour(Colours::black.withAlpha(.7f));g.fillEllipse(b.expanded(1).translated(1,2).toFloat());
        g.setGradientFill(ColourGradient(base.brighter(.7f),float(x-r/2),float(y-r/2),base.darker(.6f),float(x+r),float(y+r),true));
        g.fillEllipse(b.toFloat());
        float frac=log?std::log(v/v.lo)/std::log(v.hi/v.lo):(v-v.lo)/(v.hi-v.lo);
        float angle=(frac-.5f)*4.85f;
        g.setColour(base.getBrightness()<.55f?paper:ink);
        g.drawLine(float(x),float(y),x+std::sin(angle)*(r-1),y-std::cos(angle)*(r-1),1.8f);
        param(b.expanded(2),v,title,log?-150:150);
    }
    void slide(Graphics& g,int x,int y,int w,Param& v,String title) {
        g.setColour(ink);g.fillRect(x,y-6,w,12);
        g.setColour(cream);g.fillRect(x,y,w,1);
        int px=x+roundToInt((w-10)*(v-v.lo)/(v.hi-v.lo));
        plate(g,{px,y-5,10,11},cream);
        param({x,y-7,w,14},v,title,w);
    }
    void reload() {engine.loader.load(engine.loader.path(),false);}
    void selectPiece(int p) {
        focusPiece(p);
        StringArray options{"Auto","None"};vector<int> keys{0,-1};
        if(bank&&bank->cat) for(auto& [key,name]:bank->cat->choices[p]) {options.add(name);keys.push_back(key);}
        int current=int(std::find(keys.begin(),keys.end(),s.model[p].load())-keys.begin());
        menu(options,current,[this,keys,p](int i){s.model[p]=keys[i];reload();});
    }
    // Factory kit choices, microphone levels and MIDI velocity controls. inserts and
    // master processing are not part of this recall.
    struct KitPreset {
        const char* name;
        const char* models[Pieces];
        float levels[14];
        int dynamicsPercent[Pieces], velocityGain[Pieces];
    };
    static constexpr KitPreset kits[]={
        {"01 - Studio",
         {"Kick.01 FB","Snr.01","Tom.01","Tom.02","Tom.03","Tom.04","Hats.02","Ride.01",
          "Crash1.01","Crash2.01","Crash3.01","Splash.01","China.01"},
         {0,-5.9f,-9.1f,-3.9f,-13.1f,0,-0.3f,0,0,-7.6f,-7.2f,-3.1f,-5.4f,-3.9f},
         {75,100,100,100,76,100,100,100,100,100,100,100,100}, {}},
        {"02 - Heavy Metal",
         {"Kick.01 PB","Snr.02","Tom.01","Tom.02","Tom.03","Tom.04","Hats.02","Ride.03",
          "Crash1.03","Crash2.03","Crash3.01","Splash.01","China.01"},
         {0,-60,-10.6f,-1.4f,-11.9f,-0.9f,-0.9f,-0.7f,-0.7f,-7.6f,-9.8f,-3.1f,-12.5f,-5.2f},
         {100,55,100,100,100,100,100,100,100,100,100,100,100}, {}},
        {"03 - Loose",
         {"Kick.01 FB","Snr.03","Tom.01","Tom.02","Tom.03","Tom.04","Hats.02","Ride.01",
          "Crash1.01","Crash2.01","Crash3.01","Splash.01","China.01"},
         {0,-5.9f,-9.1f,-2.7f,-8.8f,-0.5f,-0.2f,0,-0.2f,-7.6f,-6.5f,-2.5f,-6,-6.5f},
         {100,100,100,100,100,100,100,100,100,100,100,100,100}, {}},
        {"04 - Direct",
         {"Kick.01 FB","Snr.01","Tom.01","Tom.02","Tom.03","Tom.04","Hats.01","Ride.01",
          "Crash1.02","Crash2.02","Crash3.01","Splash.01","China.01"},
         {-1.1f,-5.9f,-9.1f,-1.4f,-7.9f,0.4f,0.4f,0.7f,0.9f,-7.6f,-7.2f,-1.2f,-8.3f,-5.8f},
         {100,100,100,100,100,100,100,100,100,100,100,100,100}, {14}},
        {"05 - Thump",
         {"Kick.02 PB","Snr.04","Tom.01","Tom.02","Tom.03","Tom.06","Hats.01","Ride.02",
          "Crash1.02","Crash2.02","Crash3.01","Splash.01","China.01"},
         {-5,-0.7f,-18.5f,-3.7f,-19.9f,0.5f,0.5f,0.5f,0.5f,-4.8f,-6,-4.1f,-1.8f,-4.3f},
         {87,100,100,100,100,100,100,100,100,100,100,100,100}, {}},
        {"06 - Crunch",
         {"Kick.02 FB","Snr.04","Tom.01","Tom.02","Tom.03","Tom.06","Hats.01","Ride.02",
          "Crash1.03","Crash2.03","Crash3.01","Splash.01","China.01"},
         {-3.9f,-2,-16.8f,-2.4f,-14.8f,-0.9f,-0.9f,-0.5f,-0.5f,-7.4f,-8.1f,-3.7f,-8.4f,-21.9f},
         {87,100,100,100,100,100,100,100,100,100,100,100,100}, {}},
        {"07 - Flat",
         {"Kick.01 FB","Snr.01","Tom.01","Tom.02","Tom.03","Tom.04","Hats.01","Ride.01",
          "Crash1.01","Crash2.01","Crash3.01","Splash.01","China.01"},
         {0,0,0,0,0,0,-0.3f,0,0,0,0,0,0,0},
         {100,100,100,100,100,100,100,100,100,100,100,100,100}, {}}
    };
    bool selectedKit(const KitPreset& kit) const {
        for(int p=0;p<Pieces;++p)
            if(s.model[p]!=Recording::modelId(kit.models[p])
               || std::abs(s.drum[p][Dynamics]-kit.dynamicsPercent[p]/100.f)>.0001f
               || s.drum[p][Gain]!=kit.velocityGain[p]) return false;
        for(int m=0;m<14;++m)
            if(std::abs(s.strip[m][Level]-kit.levels[m])>.001f) return false;
        return s.global[Full]<.5f && s.global[RandomPitch]>.5f && s.global[RandomVelocity]>.5f;
    }
    void kitMenu(Graphics& g) {
        StringArray items;
        int current=-1;
        for(auto& kit:kits) {
            if(selectedKit(kit)) current=items.size();
            items.add(kit.name);
        }
        button(g,{8,106,125,23},(current<0?String("Kit Presets"):items[current])+"   v",[this,items,current]{
            menu(items,current,[this](int n){
                auto& kit=kits[n];
                for(int p=0;p<Pieces;++p) {
                    s.model[p]=Recording::modelId(kit.models[p]);
                    s.drum[p][Dynamics].set(kit.dynamicsPercent[p]/100.f);
                    s.drum[p][Gain].set(float(kit.velocityGain[p]));
                }
                for(int m=0;m<14;++m) s.strip[m][Level].set(kit.levels[m]);
                s.global[Full].set(0);
                s.global[RandomPitch].set(1);
                s.global[RandomVelocity].set(1);
                reload();
            });
        });
    }
    struct MixPreset {
        const char* name;
        float kick,snare,toms,metalwork,overheads,nearRoom,farRoom;
    };
    static constexpr MixPreset mixes[]={
        {"Default",   -12,-12,-12,-12,-15,-15,-15},
        {"Dry Studio",-11,-11,-12,-14,-16,-26,-38},
        {"Tight Punk",-10, -9,-11,-16,-17,-17,-26},
        {"Heavy",      -8,-10, -9,-17,-18,-16,-18},
        {"Snare Up",  -12, -8,-12,-14,-16,-14,-19},
        {"Live Room", -14,-13,-13,-18,-15,-10,-12},
        {"Far Room",  -13,-12,-13,-18,-16,-17, -8},
        {"Overheads", -14,-15,-16,-22, -9,-19,-22}
    };
    static float mixLevel(const MixPreset& m,int i) {
        return i<3?m.kick:i<5?m.snare:i<9?m.toms:i<11?m.metalwork:
            i==11?m.overheads:i==12?m.nearRoom:m.farRoom;
    }
    void mixMenu(Graphics& g) {
        int current=-1;
        StringArray items;
        for(auto& m:mixes) {
            bool match=true;
            for(int i=0;i<14;++i) match &= s.strip[i][Level]==mixLevel(m,i);
            if(match) current=items.size();
            items.add(m.name);
        }
        button(g,{139,106,97,23},(current<0?String("Mix Presets"):items[current])+"   v",
            [this,items,current]{menu(items,current,[this](int n){
                for(int i=0;i<14;++i) s.strip[i][Level].set(mixLevel(mixes[n],i));
            });});
    }
    Image kitImage;
    vector<Control> kitControls;
    int drawnPiece=-1;
    void drawKit(Graphics& g) {
        g.setColour(Colour(0xff211b23));g.fillRect(0,135,636,317);
        g.setColour(Colour(0xff2c252d));
        for(int y=135,row=0;y<452;y+=14,++row)
            for(int x=(row%2)*14;x<636;x+=28) g.fillRect(x,y,14,14);
        g.setColour(ink);g.fillRect(0,100,636,35);
        g.setColour(Colour(0xff382d37));g.fillRect(0,452,636,137);
        // Drummer's view. The kick shell runs front to back below the rack toms.
        struct Position { int x,y,r; };
        constexpr Position layout[]={{307,275,60},{209,345,54},{220,242,41},{310,238,45},
            {402,345,53},{516,378,59},{101,301,47},{441,245,65},
            {127,196,55},{374,184,47},{547,195,53},{242,173,33},{560,290,51}};
        auto chrome=[](Box b){
            ColourGradient c(Colour(0xff574954),float(b.getX()),float(b.getY()),
                             Colour(0xff928796),float(b.getRight()),float(b.getBottom()),false);
            c.addColour(.22,Colour(0xfffff7e6));c.addColour(.48,Colour(0xff513743));
            c.addColour(.74,Colour(0xfff8e9dc));return c;
        };
        for(int p=Hats;p<Pieces;++p) {
            auto [x,y,r]=layout[p];
            for(int i=0;i<3;++i) {
                float a=i*MathConstants<float>::twoPi/3+.4f;
                Line<float> leg(float(x),float(y),x+(r+16)*std::sin(a),y+(r+16)*std::cos(a));
                g.setColour(ink);g.drawLine(leg,6);
                g.setColour(cream);g.drawLine(leg,2);
            }
        }
        for(int p:{Kick,Crash1,Crash2,Crash3,China,Hats,Ride,Splash,Floor2,Floor1,Rack1,Rack2,Snare}) {
            auto [x,y,r]=layout[p];
            Box b(x-r,y-r,2*r,2*r);
            auto face=b.toFloat();
            g.setColour(Colours::black.withAlpha(.46f));
            g.fillEllipse(face.expanded(3).translated(2,6));
            if(p==Kick) {
                ColourGradient shell(Colour(0xff511832),x-r,0,Colour(0xff48132b),x+r,0,false);
                shell.addColour(.32,Colour(0xffff96ae));shell.addColour(.68,Colour(0xffcb375d));
                g.setGradientFill(shell);g.fillRoundedRectangle(face,7);
                for(int dy:{-r+3,r-13}) {
                    Box hoop(x-r-2,y+dy,2*r+4,10);
                    g.setGradientFill(chrome(hoop));g.fillRoundedRectangle(hoop.toFloat(),2);
                }
                g.setColour(cream);g.fillRoundedRectangle(x-10.f,y+r,20,45,6);
                g.setColour(ink);g.fillRoundedRectangle(x-7.f,y+r+3.f,14,39,5);
            } else if(p>=Hats) {
                Colour brass(p==China?0xffe47291:0xffffd25d);
                g.setColour(brass.darker());g.fillEllipse(face);
                for(int i=0;i<64;++i) {
                    float a=i*MathConstants<float>::twoPi/64;
                    Path wedge;wedge.addPieSegment(face,a,a+.101f,0);
                    g.setColour(brass.interpolatedWith(Colour(0xffffefb0),.32f+.3f*std::cos(4*a+.8f)));
                    g.fillPath(wedge);
                }
                g.setColour(Colour(0x563e210f));
                for(int j=2;j<r-9;j+=3) g.drawEllipse(face.reduced(float(j)),.65f);
                if(p==China)g.drawEllipse(face.reduced(10),5);
                g.setGradientFill(ColourGradient(brass.brighter(.7f),x-5,y-6,brass.darker(.7f),x+8,y+7,false));
                g.fillEllipse(x-12.f,y-12.f,24,24);
                g.setColour(ink);g.fillEllipse(x-5.f,y-5.f,10,10);
                g.setColour(paper);g.fillEllipse(x-2.f,y-2.f,4,4);
            } else {
                g.setGradientFill(chrome(b));g.fillEllipse(face);
                g.setColour(ink);g.fillEllipse(face.reduced(5));
                auto head=p==Snare?paper:Colour(0xfff8e9dc);
                g.setGradientFill(ColourGradient(head,x-9,y-12,head.darker(.48f),x+r,y,true));
                g.fillEllipse(face.reduced(7));
                g.setColour(Colour(0x55342921));g.drawEllipse(face.reduced(10),1);
                for(int i=0;i<10;++i) {
                    float a=i*MathConstants<float>::twoPi/10;
                    float u=x+(r-2)*std::sin(a),v=y+(r-2)*std::cos(a);
                    g.setColour(ink);g.fillEllipse(u-3,v-3,6,6);
                    g.setColour(paper);g.fillEllipse(u-2,v-2,3,3);
                }
            }
            if(piece==p) {
                g.setColour(pink);
                if(p==Kick) g.drawRoundedRectangle(face,7,3);
                else g.drawEllipse(face.reduced(1),3);
            }
            auto audition=[this,p]{focusPiece(p);s.audition=firstArt(p);};
            bind(b,audition);
            controls.back().circular=p!=Kick;
            int w=p>=Rack1&&p<=Floor2?79:p==Snare?82:65;
            Box tag(x-w/2,y+(p==Kick?16:p>=Hats?11:-10),w,20);
            g.setColour(piece==p?pink:Colour(0xf21c1521));g.fillRoundedRectangle(tag.toFloat(),4);
            label(g,tag.withTrimmedRight(14),names[p],11,Justification::centred,piece==p?ink:paper);
            Path arrow;float ax=float(tag.getRight()-11),ay=float(tag.getCentreY()-2);
            arrow.addTriangle(ax,ay,ax+7,ay,ax+3.5f,ay+4);g.fillPath(arrow);
            bind(tag,audition);
            bind(tag.removeFromRight(17),[this,p]{selectPiece(p);});
        }
    }
    void kit(Graphics& g) {
        if(drawnPiece!=piece) {
            kitImage=Image(Image::RGB,636,489,true);
            Graphics background(kitImage);
            background.setOrigin(0,-100);
            drawKit(background);
            kitControls=controls;
            drawnPiece=piece;
        } else controls=kitControls;
        g.drawImageAt(kitImage,0,100);
        kitMenu(g);
        mixMenu(g);
        toggle(g,{242,106,108,23},"FULL MIC BLEED",s.global[Full],[this]{reload();});
        toggle(g,{386,106,118,23},"HUMANIZE PITCH",s.global[RandomPitch]);
        toggle(g,{510,106,112,23},"HUMANIZE VEL",s.global[RandomVelocity]);

        const char* titles[]={"DRUM SELECT","SUSTAIN CONTROL","PITCH CONTROL","MIDI VELOCITY"};
        for(int i=0;i<4;++i) label(g,{i*159,460,159,24},titles[i],14);
        button(g,{27,495,109,19},String(names[piece])+"   v",[this]{
            menu(StringArray(names,Pieces),piece,[this](int n){focusPiece(n);});
        });
        String model=s.model[piece]==-1?"None":"Auto";
        if(bank&&bank->cat) {
            auto& options=bank->cat->choices[piece];auto it=options.find(bank->chosen[piece]);
            if(it!=options.end()) model=it->second;
            else if(bank->chosen[piece]!=-1) model="Missing model";
        }
        button(g,{27,524,109,19},model+"   v",[this]{selectPiece(piece);});
        auto& d=s.drum[piece];
        g.setColour(Colour(0xff382d37));g.fillRect(166,487,145,59);
        for(int i=0;i<3&&piece<Hats;++i) {
            if(i==2&&s.global[Full]<.5f) continue;
            String name=i==0?"CLOSE MICS":i==1?"ROOM MICS":"BLEED MICS";
            label(g,{167,491+i*18,64,16},name,10);
            slide(g,234,499+i*18,73,d[i],name);
        }
        knob(g,396,512,20,d[Pitch],"Pitch st");
        knob(g,526,512,20,d[Dynamics],"Dynamics");
        knob(g,593,512,20,d[Gain],"Velocity gain");
        label(g,{335,534,122,18},String(float(d[Pitch]),2)+" st",13);
        label(g,{478,534,92,18},"Dynamics "+String(roundToInt(100*d[Dynamics]))+"%");
        label(g,{570,534,60,18},"Gain "+String(int(d[Gain])));
        for(int j=0;j<3;++j) for(int all=0;all<2;++all)
            button(g,{175+159*j+67*all,555,59,16},all?"Global Reset":"Drum Reset",[this,j,all]{
                for(int p=0;p<Pieces;++p) if(all||piece==p)
                    for(int i=0;i<=Gain;++i) if((i<Pitch?0:i==Pitch?1:2)==j) s.drum[p][i].reset();
            },false,10);
    }
    void shortcuts() {
        menu({"Clear solos","Clear mutes","All to Master","Separate outputs","Bypass all FX","Reset mixer"},-1,[this](int n){
            for(int i=0;i<16;++i) {
                auto& c=s.strip[i];
                if(n<2) c[n==0?Solo:Mute].reset();
                else if(n<4&&i<14) c[Route].set(n==2?0:float(i+1));
                else if(n==4) for(int id:{EQ,Comp,Sat,Verb,Tape,Parallel,HPMode}) c[id].set(0);
                else if(n==5) for(auto& v:c) v.reset();
            }
            if(n==5) engine.impulse().select({},false,s.strip[14]);
        });
    }
    void mixer(Graphics& g) {
        button(g,{379,78,108,16},"MIXER SHORTCUTS v",[this]{shortcuts();});
        button(g,{514,78,98,16},"MASTER CHANNEL FX",[this]{channel=14;},channel==14);
        for(int i=0;i<14;++i) {
            auto& c=s.strip[i];int x=3+45*i;
            plate(g,{x,100,45,180},cream);
            knob(g,x+(i<11?22:12),114,9,c[Pan],"Pan",ink);
            if(i>=11) knob(g,x+32,114,9,c[PanR],"Right pan",ink);
            g.setColour(ink);g.fillRect(x+7,133,9,60);
            int h=jlimit(0,59,roundToInt(59+Decibels::gainToDecibels(s.meter[i].load())));
            g.setColour(h>=59?Colours::red:gold);g.fillRect(x+8,192-h,7,h);
            Box fader(x+20,143,21,106);
            plate(g,fader,cream);g.setColour(ink);g.fillRect(x+29,146,3,99);
            int y=146+roundToInt(97*(1-std::sqrt((c[Level]+60)/72)));
            plate(g,{x+21,y-10,19,21},paper);g.setColour(ink);g.fillRect(x+22,y,17,1);
            param({x+20,133,23,127},c[Level],"Level dB");
            param({x+2,260,41,18},c[Level],"Level dB");
            g.setColour(ink);g.fillRect(x+2,260,41,18);
            label(g,{x+2,260,41,18},String(float(c[Level]),1)+" dB",11,Justification::centred,pink);
            for(int tick:{-48,-24,-12,0,12}) {
                int at=146+roundToInt(97*(1-std::sqrt((tick+60)/72.f)));
                g.setColour(tick==0?Colour(0xff8f183d):ink);g.fillRect(x+40,at,4,1);
            }
            toggle(g,{x+3,202,16,16},"S",c[Solo]);
            toggle(g,{x+3,222,16,16},"M",c[Mute]);
            toggle(g,{x+3,242,16,16},String::charToString(216),c[Invert]);
            Box b(x,280,45,31);
            {
                plate(g,b,i==channel?Colour(0xff8f183d):ink);
                auto text=String(channels[i]).toUpperCase().replace(" TOM "," ");
                int cut=text.lastIndexOfChar(' ');
                if(i==11) cut=4;
                label(g,b.withHeight(15),cut<0?text:text.substring(0,cut),10);
                if(cut>0) label(g,b.withTrimmedTop(14),text.substring(cut).trim(),10);
            }
            bind(b,[this,i]{channel=i;});
        }
        auto& c=s.strip[channel];bool master=channel==14;
        plate(g,{7,316,450,108},Colour(0xff493043));
        plate(g,{7,427,450,73},ink);
        plate(g,{7,503,450,79},Colour(0xff342935));
        toggle(g,{14,322,62,20},c[EQ]>.5f?"EQ ON":"EQ OFF",c[EQ]);
        int mode=roundToInt(float(c[HPMode]));
        StringArray modes{"With EQ","Bypass","12 dB/oct","24 dB/oct"};
        button(g,{14,395,62,22},modes[mode],[this,&c,modes,mode]{
            menu(modes,mode,[&c](int n){c[HPMode].set(float(n));});
        },mode>=2);
        label(g,{12,344,66,15},"HPF Hz",12);
        knob(g,45,370,10,c[HP],"HPF Hz",cream,true);
        controls.back().box={12,358,66,36};
        label(g,{12,380,66,15},String(roundToInt(float(c[HP]))),12);
        for(int i=0;i<4;++i) {
            int x=83+93*i;
            g.setColour(ink);g.fillRect(x,321,1,98);
            bool shape=(i==0||i==3)&&(!master||c[FactoryDSP]>.5f);
            label(g,{x+2,319,shape?43:88,22},StringArray{"LOW","LOW MID","HIGH MID","HIGH"}[i],12);
            if(shape) {
                auto& bell=c[i==0?BellLo:BellHi];
                toggle(g,{x+45,321,43,18},bell>.5f?"Bell":"Shelf",bell);
            }
            auto row=[&](int y,Param& v,String name,String value,bool log=false) {
                knob(g,x+14,y,9,v,name,cream,log);
                controls.back().box={x+2,y-12,89,24};
                label(g,{x+26,y-12,62,11},name.upToFirstOccurrenceOf(" ",false,false),10,Justification::centredLeft,cream);
                label(g,{x+26,y-1,62,13},value,12,Justification::centredLeft,paper);
            };
            row(354,c[Freq+i],"Frequency Hz",String(roundToInt(float(c[Freq+i])))+" Hz",true);
            row(379,c[Boost+i],"Gain dB",String(float(c[Boost+i]),1)+" dB");
            row(404,c[Q+i],"Q",String(float(c[Q+i]),2));
        }
        toggle(g,{16,434,125,23},"COMPRESSOR",c[Comp]);
        for(int i=0;i<5;++i) {
            int ratio=std::array<int,5>{2,4,8,12,20}[i];
            button(g,{13+27*i,466,26,23},String(ratio)+":1",[&c,ratio]{c[Ratio].set(float(ratio));},int(c[Ratio])==ratio,10);
            int x=180+61*i;
            String name=StringArray{master&&c[FactoryDSP]>.5f?"Thresh dB":"Input dB","Attack ms","Release ms","Output dB","Mix %"}[i];
            auto& v=c[Input+i];
            label(g,{x-30,429,60,17},name,11);
            knob(g,x,462,15,v,name,paper,i==1||i==2);
            controls.back().box={x-29,446,58,51};
            label(g,{x-29,480,58,17},String(float(v)*(i==4?100:1),1),12);
        }
        label(g,{54,505,144,17},"SATURATION",14);
        label(g,{258,505,144,17},master?"TAPE":"REVERB",14);
        label(g,{49,559,78,18},"Drive",12);label(g,{119,559,100,18},"Output gain dB",12);
        if(!master)label(g,{283,559,102,18},"Send level",12);
        toggle(g,{14,529,40,21},c[Sat]>.5f?"ON":"OFF",c[Sat]);
        auto& effect=c[master?Tape:Verb];
        toggle(g,{408,529,40,21},effect>.5f?"ON":"OFF",effect);
        knob(g,88,539,16,c[Drive],"Drive",Colour(0xff871338));
        knob(g,169,539,16,c[Trim],"Output gain dB",cream);
        plate(g,{464,322,158,253},Colour(0xff382d37));
        if(master) {
            if(c[FactoryDSP]>.5f) knob(g,289,539,16,c[TapeInput],"Tape input dB");
            else knob(g,289,539,16,c[Heat],"Heat");knob(g,369,539,16,c[Warmth],"Warmth");
            label(g,{254,556,70,15},c[FactoryDSP]>.5f?"Input dB":"HEAT");label(g,{334,556,70,15},"WARMTH");
            label(g,{470,330,146,18},"ORDER");
            button(g,{477,352,132,22},c[Order]>.5f?"COMP > EQ":"EQ > COMP",[&c]{c[Order].set(1-c[Order]);});
            button(g,{477,375,132,19},engine.impulse().active?"Convolution >":"Algorithmic >",[this]{fxPage=2;tab=7;});
            toggle(g,{477,395,132,21},"MASTER REVERB",c[Verb]);
            for(int i=0;i<5;++i) {
                if(engine.impulse().active&&(i==1||i==2)) continue;
                auto name=StringArray{"Level","Size","Damping","Width","Delay ms"}[i];
                label(g,{471,428+i*27,62,18},name);
                slide(g,537,437+i*27,74,c[i==0?int(Send):Size+i-1],name);
            }
            return;
        }
        knob(g,334,539,17,c[Send],"Reverb send",ink);
        if(channel==0||channel==3||(channel>=5&&channel<=8)) {
            label(g,{475,325,104,14},"TURBO TRACK");
            toggle(g,{582,326,33,13},"SOLO",c[TurboSolo]);
            label(g,{468,340,47,14},"VOLUME",9);slide(g,516,347,51,c[Turbo],"Turbo level");
            label(g,{468,355,47,14},"SUSTAIN",9);slide(g,516,362,51,c[Tail],"Turbo sustain");
            label(g,{574,339,46,14},"THRESH.",9);plate(g,{580,353,35,15},ink);
            label(g,{580,353,35,15},String(roundToInt(float(c[Threshold]))));param({580,353,35,15},c[Threshold],"Threshold");
        }
        label(g,{470,375,145,14},"BLEED CONTROLS");
        label(g,{470,452,145,14},"PRE FADER SENDS");
        for(int i=0;i<4;++i) {
            String name=StringArray{"KICK","SNARE","TOMS","CYMBALS"}[i];
            if(channel>=11||(s.global[Full]>.5f&&!(i==0&&channel<=2)&&!(i==1&&(channel==3||channel==4)))) {
                label(g,{470,390+i*14,58,14},name,10);slide(g,530,397+i*14,72,c[Leak+i],name);
            }
            label(g,{470,469+i*14,58,14},"SEND "+String(i+1),10);
            slide(g,530,476+i*14,72,c[Aux+i],"Aux "+String(i+1));
        }
        label(g,{470,530,145,16},"CHANNEL OUTPUT");
        button(g,{482,549,125,19},String(int(c[Route])?channels[int(c[Route])-1]:"Master")+"    v",[this,&c]{
            StringArray list{"Master"};for(int i=0;i<14;++i)list.add(channels[i]);
            menu(list,int(c[Route]),[&c](int n){c[Route].set(float(n));});
        });
    }
    void keymap(Graphics& g) {
        for(int x:{21,245}) {
            label(g,{x,100,105,18},"ARTICULATION",11,Justification::centredLeft,cream);
            label(g,{x+105,100,33,18},"NOTE",11,Justification::centred,cream);
            label(g,{x+143,100,59,18},"LEARN",11,Justification::centred,cream);
        }
        constexpr int rows[]={126,159,177,195,213,246,264,282,300,333,351,369,387,420,438,456,474,507,525,543,561,
            126,144,162,180,198,246,264,282,300,318,336,354,372,390,408,456,474,492,525,543,561};
        for(int a=0;a<N;++a) {
            int x=a<21?21:245,y=rows[a]-8;
            Box b(x,y,138,16);
            {
                plate(g,b,mapArt==a?Colour(0xff8f183d):ink);
                label(g,{x+4,y,105,16},String(names[arts[a].piece])+" - "+arts[a].name,10,Justification::centredLeft);
            }
            Box note(x+106,y+1,31,14);
            g.setColour(Colour(0xff513743));g.fillRect(note);
            label(g,note,MidiMessage::getMidiNoteName(int(s.note[a]),true,true,3),11);
            bind(b.withWidth(105),[this,a]{if(mapArt!=a) selectArt(a);s.audition=a;});
            param(note,s.note[a],"MIDI note",127);
            button(g,{x+143,y,59,16},"MIDI LEARN",[this,a]{s.learn=s.learn==a?-1:a;},s.learn==a,10);
        }
        button(g,{479,138,125,19},"Keymap Presets    v",[this]{
            menu({"Default","Save user map","Load user map"},-1,[this](int n){
                s.learn=-1;
                for(int a=0;a<N;++a) {
                    if(!n) s.note[a].reset();
                    if(n==1) s.saved[a].set(s.note[a]);
                    if(n==2) s.note[a].set(s.saved[a]);
                }
            });
        });
        plate(g,{462,397,158,175},Colour(0xff382d37));
        label(g,{464,406,154,22},"CC4 HI HAT PEDAL CONTROL",12);
        toggle(g,{484,433,112,16},"CC4 HI-HAT CONTROL",s.global[Pedal]);
        label(g,{470,455,141,20},"Current CC4 Value     "+(s.cc<0?String("n/a"):String(s.cc.load())));
        for(int i=0;i<4;++i) {
            int y=542-i*21;
            label(g,{476,y,65,16},StringArray{"Closed","Semi-Closed","Semi-Open","Open"}[i],10,Justification::centredLeft);
            label(g,{541,y,26,16},String(i?1+int(s.global[Low+i-1]):1));
            label(g,{567,y,13,16},">");
            plate(g,{581,y,27,16},ink);
            label(g,{581,y,27,16},String(i==3?127:int(s.global[Low+i])));
            if(i<3)param({581,y,27,16},s.global[Low+i],"CC4",127);
            if(i)param({541,y,26,16},s.global[Low+i-1],"CC4",127);
        }
    }
    void spreadSlider(Graphics& g,int x,int y,int p,int id) {
        auto& v=s.drum[p][id];
        bool velocity=id==VelocitySpread;
        bool enabled=s.global[velocity?RandomVelocity:RandomPitch]>.5f;
        int amount=roundToInt(float(v));
        auto accent=enabled?(velocity?pink:gold):cream.darker(.35f);
        Box b(x,y-12,150,24);
        int px=x+5+roundToInt(140.f*amount/v.hi);
        g.setColour(ink);g.fillRoundedRectangle(x+5.f,y-3.f,140,6,3);
        g.setColour(accent);
        if(amount) g.fillRoundedRectangle(x+5.f,y-3.f,float(px-x-5),6,3);
        g.fillEllipse(px-5.f,y-5.f,10,10);
        label(g,{x+152,y-11,45,22},amount?String::charToString(0xb1)+String(amount):String("Off"),
              13,Justification::centredRight,enabled?paper:cream);
        param(b,v,String(names[p])+(velocity?" velocity":" cents"),140);
    }
    void humanize(Graphics& g) {
        g.setColour(ink);g.fillRect(0,100,636,47);
        label(g,{19,105,110,36},"KIT PIECE",13,Justification::centredLeft,cream);
        for(int i=0;i<2;++i) {
            int x=137+216*i;
            auto& master=s.global[i?RandomPitch:RandomVelocity];
            label(g,{x,105,132,36},i?"PITCH  /  CENTS":"VELOCITY  /  MIDI",13,Justification::centredLeft);
            toggle(g,{x+141,112,56,22},master>.5f?"ON":"OFF",master);
        }
        button(g,{563,112,62,22},"Reset All",[this]{
            for(auto& d:s.drum) {d[VelocitySpread].reset();d[PitchSpread].reset();}
        });
        for(int p=0;p<Pieces;++p) {
            int y=164+p*32;
            g.setColour(p%2?Colour(0xff2c252d):Colour(0xff382d37));g.fillRect(0,y-16,636,32);
            if(p==Hats) {g.setColour(cream);g.fillRect(0,y-16,636,1);}
            Path play;play.addTriangle(18,y-5.f,18,y+5.f,25,float(y));
            g.setColour(piece==p?pink:cream);g.fillPath(play);
            label(g,{34,y-12,98,24},names[p],13,Justification::centredLeft,piece==p?pink:paper);
            bind({10,y-14,121,28},[this,p]{focusPiece(p);s.audition=firstArt(p);});
            spreadSlider(g,137,y,p,VelocitySpread);
            spreadSlider(g,353,y,p,PitchSpread);
            button(g,{568,y-9,52,18},"Reset",[this,p]{
                s.drum[p][VelocitySpread].reset();s.drum[p][PitchSpread].reset();
            });
        }
        label(g,{18,564,600,24},"Click a kit piece to audition. Double-click a slider to reset.",12,Justification::centredLeft,cream);
    }
    #include "UserPresets.inc"
    #include "SampleEditors.inc"
    #include "WaveEditor.inc"
    #include "Factory.inc"
    #include "BusEditor.inc"
    bool discreteControl() const {
        return tab==2||drag.range==127||drag.label=="Threshold"||drag.label=="Velocity gain";
    }
    void adjust(float value) {
        auto* v=drag.value;
        if(!v) return;
        for(int i=Low;i<=High;++i) if(v==&s.global[i])
            value=jlimit(i==Low?1.f:float(s.global[i-1])+1,i==High?126.f:float(s.global[i+1])-1,value);
        if(discreteControl()) value=std::round(value);
        v->set(value);
        for(int i=0;i<4;++i) if(v==&waveParams[i]) writeWave(i);
        if(v==&s.strip[14][IRSize]&&engine.impulse().requested()) refreshIR();
        changed();
    }
public:
    explicit Editor(Plugin& p):AudioProcessorEditor(p),plugin(p),engine(p.engine),s(engine.s) {
        addChildComponent(search);
        search.setBounds(10,36,512,25);
        search.setTextToShowWhenEmpty("Search groups, e.g. Snr.01_SnrT",cream);
        search.setColour(TextEditor::backgroundColourId,ink);
        search.setColour(TextEditor::textColourId,paper);
        search.setColour(TextEditor::focusedOutlineColourId,pink);
        search.setColour(TextEditor::highlightColourId,pink);
        search.setColour(TextEditor::highlightedTextColourId,ink);
        search.onTextChange=[this]{offset=0;repaint();};
        setSize(636,540);timerCallback();startTimerHz(24);
    }
    ~Editor() override {stopTimer();s.learn=-1;}
    void paint(Graphics& g) override {
        controls.clear();
        g.fillAll(Colour(0xff2c252d));
        g.addTransform(AffineTransform::translation(0,-71));
        search.setVisible(tab==4&&bank&&bank->cat);
        plate(g,{0,71,636,29},ink);
        brand(g);
        button(g,{165,75,105,21},"User Presets   v",[this]{presetMenu();});
        if(tab==1) label(g,{275,71,100,29},String(channels[channel])+"   /   FX",14,Justification::centredLeft,pink);
        else if(tab>=4&&tab<=6)
            label(g,{275,71,349,29},String(names[arts[mapArt].piece])+"   /   "+arts[mapArt].name,14,Justification::centredRight,pink);
        if(tab==0)kit(g);
        if(tab==1)mixer(g);
        if(tab==2)humanize(g);
        if(tab==3)keymap(g);
        if(tab>=4&&tab<=6)sampleEditors(g);
        if(tab==7)busEditor(g);
        String status;
        if(engine.loader.busy()) {
            int total=engine.loader.total.load();
            status=total?"Loading "+String(engine.loader.progress.load())+"/"+String(total):String("Scanning library...");
        }
        else if(engine.loader.failed) status=bank&&bank->loaded?"Load failed · Kit kept":"Kit load failed";
        else if(!bank) status="Select library folder";
        else if(!bank->cat) status="Kit load failed";
        else if(bank->failed) status=String(bank->failed)+" files failed";
        else if(bank->cat->files.empty()) status="No samples found";
        else if(bank->missing) status=String(bank->missing)+" missing pieces";
        else if(!bank->loaded) status="No samples loaded";
        else if(bank->collisions) status=String(bank->collisions)+" duplicates";
        else if(bank->cat->skipped) status=String(bank->cat->skipped)+" files skipped";
        else if(engine.impulse().status==3) status="IR unavailable";
        else if(engine.impulse().status==1) status="Loading IR...";
        else status="Library...";
        if(presetNoticeUntil>Time::getMillisecondCounterHiRes()) status=presetNotice;
        if(drag.value)status=drag.label+"  "+String(float(*drag.value)*(drag.label=="Mix %"?100:1),2);
        g.setColour(ink);g.fillRect(0,589,636,22);
        for(int i=0;i<8;++i) {
            Box b(4+i*63,591,61,17);
            plate(g,b,i==tab?pink:Colour(0xff513743));
            label(g,b.reduced(2,0),StringArray{"Kit Select","Mixer","Humanize","Keymap","Groups","Mapping","Wave","Bus FX"}[i],11,Justification::centred,i==tab?ink:paper);
            bind(b,[this,i]{tab=i;s.learn=-1;});
        }
        button(g,{510,591,122,16},status,[this]{
            if(!bank) {folder();return;}
            if(!bank->cat) {
                menu({"Select library folder...","Retry",bank->error},-1,[this](int n){
                    if(!n) folder();
                    if(n==1) engine.loader.load(engine.loader.path());
                });
                return;
            }
            auto& cat=*bank->cat;
            menu({"Select library folder...","Reload",String(bank->loaded)+" tracks loaded, "+String(bank->failed)+" failed",
                String(cat.skipped)+" skipped, "+String(bank->collisions)+" duplicates",String(bank->missing)+" missing kit pieces",
                bank->error.isNotEmpty()?bank->error:cat.example,"Reverb impulse..."},-1,
                [this](int n){if(n==0) folder();if(n==1) engine.loader.load(engine.loader.path());if(n==6){tab=7;fxPage=2;}});
        },false,10);
    }
    void mouseDown(const MouseEvent& e) override {
        drag={};
        for(auto it=controls.rbegin();it!=controls.rend();++it) if(it->contains(e.x,e.y+71)) {
            drag=*it;
            if(drag.value) {
                if(tab==2&&!e.mods.isShiftDown())
                    adjust((e.x-drag.box.getX()-5)*drag.value->hi/drag.range);
                start=*drag.value;
            }
            else if(drag.click){drag.click();changed();}
            break;
        }
    }
    void mouseUp(const MouseEvent&) override {drag={};handle=-1;}
    void mouseDoubleClick(const MouseEvent&) override {
        if(drag.value)adjust(drag.value->initial);
    }
    void mouseDrag(const MouseEvent& e) override {
        if(handle>=0) {moveBoundary(handle,roundToInt((e.x-16)*127.f/604));changed();return;}
        if(auto* v=drag.value) {
            float delta=float(e.getDistanceFromDragStartX()-e.getDistanceFromDragStartY())/std::abs(drag.range);
            if(e.mods.isShiftDown())delta*=.1f;
            adjust(drag.range<0?start*std::pow(v->hi/v->lo,delta):start+delta*(v->hi-v->lo));
        }
    }
    void mouseWheelMove(const MouseEvent& e,const MouseWheelDetails& w) override {
        int step=w.deltaY>0?1:-1;
        if(tab==4) {
            auto& pos=e.x<400?offset:detailOffset;
            pos=std::max(0,pos-step*3);repaint();return;
        }
        if(tab==5&&e.y<130) {probe=jlimit(1,127,probe+step);follow=false;repaint();return;}
        for(auto& control:controls)if(control.value&&control.box.contains(e.x,e.y+71)) {
            drag=control;auto& v=*drag.value;
            if(tab==6) {adjust(v+step*(e.mods.isShiftDown()?.1f:1.f));drag={};return;}
            bool discrete=discreteControl();
            float scale=e.mods.isShiftDown()?.1f:1.f;
            adjust(discrete?v+step:drag.range<0?v*std::pow(v.hi/v.lo,step*scale/100):v+step*scale*(v.hi-v.lo)/100);
            drag={};break;
        }
    }
};
}
