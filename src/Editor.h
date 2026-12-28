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
        int track=0;
        bool fader=false;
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
    static inline const Colour ink{0xff19151d},paper{0xfffff7e6},cream{0xffefe3d3},
                               pink{0xffff8eaa},gold{0xffffd166},red{0xffff656b},mint{0xff80dbb0},
                               panel{0xff392f3d},basePanel{0xff2d2530},selectedPanel{0xff86314e};
    #include "Metering.inc"

    int zoomPercent=100;
    float zoom() const {return zoomPercent*.01f;}
    static File zoomFile() {return Plugin::location().getSiblingFile("ui-scale.txt");}
    void setZoom(int percent) {
        zoomPercent=jlimit(4,8,roundToInt(percent/25.f))*25;
        search.setTransform(AffineTransform::scale(zoom()));
        drawnPiece=-1;
        setSize(636*zoomPercent/100,576*zoomPercent/100);
        repaint();
    }
    void zoomMenu() {
        menu({"100%","125%","150%","175%","200%"},zoomPercent/25-4,[this](int n){
            setZoom(100+25*n);
            auto file=zoomFile();
            if(file.getParentDirectory().createDirectory().failed()||!file.replaceWithText(String(zoomPercent))) {
                presetNotice="Cannot save UI scale";
                presetNoticeUntil=Time::getMillisecondCounterHiRes()+2500;
            }
        });
    }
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
        readMeters();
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
        g.setColour(colour);g.setFont(FontOptions(std::max(11.f,size),Font::bold));
        g.drawFittedText(text,b,align,1,.72f);
    }
    void number(Graphics& g,Box b,const String& text,float size=14,Colour colour=pink) {
        g.setColour(colour);
        g.setFont(FontOptions(Font::getDefaultMonospacedFontName(),size,Font::bold));
        g.drawFittedText(text,b,Justification::centred,1,.78f);
    }
    void plate(Graphics& g,Box b,Colour colour) {
        g.setColour(colour);g.fillRect(b);
        if(colour==ink) return;
        g.setColour(ink.withAlpha(.55f));g.drawRect(b);
        g.setColour(paper.withAlpha(.16f));g.fillRect(b.getX()+1,b.getY()+1,b.getWidth()-2,1);
    }
    void button(Graphics& g,Box b,String name,Action a,bool on=false,float size=12,Colour accent=pink) {
        auto face=b.toFloat().reduced(.6f);
        auto colour=on?accent:cream;
        g.setColour(ink);g.fillRoundedRectangle(face.translated(0,1),2.5f);
        g.setGradientFill(ColourGradient(colour,float(b.getX()),float(b.getY()),
                                         colour.darker(.12f),float(b.getX()),float(b.getBottom()),false));
        g.fillRoundedRectangle(face,2.5f);
        g.setColour(paper.withAlpha(.38f));g.drawRoundedRectangle(face.reduced(.5f),2.f,.8f);
        auto textBox=b.reduced(3,0);
        if(name.endsWith("  v")) {
            name=name.dropLastCharacters(1).trimEnd();
            auto centre=textBox.removeFromRight(11).getCentre().toFloat();
            Path arrow;arrow.addTriangle(centre.x-3.5f,centre.y-1.5f,centre.x+3.5f,centre.y-1.5f,centre.x,centre.y+2.5f);
            g.setColour(ink);g.fillPath(arrow);
        }
        label(g,textBox,name,size,Justification::centred,ink);
        bind(b,std::move(a));
    }
    void toggle(Graphics& g,Box b,String name,Param& v,Action after={},Colour accent=pink) {
        button(g,b,name,[&v,after]{v.set(v>.5f?0:1);if(after)after();},v>.5f,12,accent);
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
        picker=std::make_unique<FileChooser>(String::fromUTF8("CBdrums — Select sample library"),engine.loader.path());
        picker->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectDirectories,
            [safe=Component::SafePointer<Editor>(this)](const FileChooser& f){
                if(safe&&f.getResult().isDirectory()) {safe->plugin.select(f.getResult());safe->changed();}
            });
    }
    void knob(Graphics& g,int x,int y,int r,Param& v,String title,Colour base=cream,bool log=false) {
        Box b(x-r,y-r,2*r,2*r);
        auto face=b.toFloat();
        bool dark=base==ink;
        g.setColour(Colours::black.withAlpha(.46f));g.fillEllipse(face.translated(0,1.5f));
        g.setColour(ink);g.fillEllipse(face);
        float frac=log?std::log(v/v.lo)/std::log(v.hi/v.lo):(v-v.lo)/(v.hi-v.lo);
        float angle=(frac-.5f)*4.85f;
        float origin=v.lo<0&&v.hi>0?(-v.lo/(v.hi-v.lo)-.5f)*4.85f:-2.425f;
        float radius=r-1.f;
        Path arc;arc.addCentredArc(x,y,radius,radius,0,std::min(angle,origin),std::max(angle,origin),true);
        g.setColour(dark?gold:pink);g.strokePath(arc,PathStrokeType(1.7f));
        auto tick=[&](float a,float start,float end,float width) {
            g.drawLine(x+std::sin(a)*start,y-std::cos(a)*start,x+std::sin(a)*end,y-std::cos(a)*end,width);
        };
        g.setColour(paper);
        tick(origin,r-3.f,float(r),1.2f);
        if(r>=15) {
            g.setColour(cream.withAlpha(.65f));
            for(int i=-5;i<=5;++i) tick(i*.485f,r+1.f,r+2.5f,1);
        }
        g.setGradientFill(ColourGradient(dark?panel.brighter(.25f):base.brighter(.4f),x-r*.3f,y-r*.6f,
                                         base.darker(.55f),float(x+r),float(y+r),true));
        g.fillEllipse(face.reduced(2.5f));
        g.setColour(base.getBrightness()<.55f?paper:ink);
        tick(angle,0,r-2.f,1.8f);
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
        g.setGradientFill(ColourGradient(panel,318,290,ink,631,460,true));g.fillRect(0,135,636,317);
        g.setColour(paper.withAlpha(.025f));
        for(int y=135,row=0;y<452;y+=14,++row)
            for(int x=(row%2)*14;x<636;x+=28) g.fillRect(x,y,14,14);
        // Fixed grain, baked into the kit background only when its cache changes.
        Random grain(471);
        g.setColour(paper.withAlpha(.045f));
        for(int i=0;i<6200;++i) {
            int x=grain.nextInt(636),y=135+grain.nextInt(317);
            g.fillRect(x,y,1,1);
        }
        g.setColour(ink);g.fillRect(0,100,636,35);
        g.setColour(panel);g.fillRect(0,452,636,137);
        for(int i=1;i<4;++i) {g.setColour(ink);g.fillRect(i*159,461,1,118);}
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
            for(int i=1;i<=5;++i) {
                g.setColour(Colours::black.withAlpha(.14f));
                auto shadow=face.expanded(float(i)).translated(2,5);
                if(p==Kick) g.fillRoundedRectangle(shadow,8);else g.fillEllipse(shadow);
            }
            if(p==Kick) {
                ColourGradient shell(Colour(0xff511832),x-r,0,Colour(0xff48132b),x+r,0,false);
                shell.addColour(.17,Colour(0xffbf395c));shell.addColour(.32,pink);shell.addColour(.68,Colour(0xffcb375d));
                g.setGradientFill(shell);g.fillRoundedRectangle(face,7);
                for(int dx:{-r+9,-r+22,r-25,r-12}) {
                    Box rod(x+dx,y-r+8,4,2*r-16);
                    g.setGradientFill(chrome(rod));g.fillRoundedRectangle(rod.toFloat(),1);
                }
                for(int dy:{-r+3,r-13}) {
                    Box hoop(x-r-2,y+dy,2*r+4,10);
                    g.setGradientFill(chrome(hoop));g.fillRoundedRectangle(hoop.toFloat(),2);
                }
                g.setColour(cream);g.fillRoundedRectangle(x-10.f,y+r,20,45,6);
                g.setColour(ink);g.fillRoundedRectangle(x-7.f,y+r+3.f,14,39,5);
            } else if(p>=Hats) {
                Colour brass=p==China?Colour(0xffe47291):gold;
                g.setColour(ink);g.fillEllipse(face.translated(0,3));
                g.setColour(brass.darker(.55f));g.fillEllipse(face.translated(0,2));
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
                ColourGradient skin(head,x-9,y-12,head.darker(.56f),x+r,y,true);
                skin.addColour(.55,head.darker(.08f));
                g.setGradientFill(skin);
                g.fillEllipse(face.reduced(7));
                g.setColour(Colour(0x44342921));g.drawEllipse(face.reduced(8),2);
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
            kitImage=Image(Image::RGB,getWidth(),int(std::ceil(489*zoom())),true);
            Graphics background(kitImage);
            background.addTransform(AffineTransform::translation(0,-100).scaled(zoom()));
            auto first=controls.size();
            drawKit(background);
            kitControls.assign(controls.begin()+first,controls.end());
            drawnPiece=piece;
        } else controls.insert(controls.end(),kitControls.begin(),kitControls.end());
        g.drawImageTransformed(kitImage,AffineTransform::scale(1/zoom()).translated(0,100));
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
        if(piece>=Hats) label(g,{165,488,147,60},"Not available",13,Justification::centred,cream);
        for(int i=0;i<3&&piece<Hats;++i) {
            if(i==2&&s.global[Full]<.5f) continue;
            String name=i==0?"CLOSE MICS":i==1?"ROOM MICS":"BLEED MICS";
            label(g,{167,491+i*18,64,16},name,10);
            slide(g,234,499+i*18,73,d[i],name);
        }
        knob(g,396,512,20,d[Pitch],"Pitch st");
        knob(g,526,512,20,d[Dynamics],"Dynamics");
        knob(g,593,512,20,d[Gain],"Velocity gain");
        number(g,{335,534,122,18},String(float(d[Pitch]),2)+" st");
        label(g,{478,534,92,18},"Dynamics "+String(roundToInt(100*d[Dynamics]))+"%");
        label(g,{570,534,60,18},"Gain "+String(int(d[Gain])));
        for(int j=piece>=Hats?1:0;j<3;++j) for(int all=0;all<2;++all)
            button(g,{166+159*j+73*all,557,70,21},all?"Global Reset":"Drum Reset",[this,j,all]{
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
    static constexpr int faderTravel=118;
    static float faderPosition(float dB) {return std::sqrt((dB+60)/72);}
    void mixer(Graphics& g) {
        button(g,{365,75,108,21},"Mixer Shortcuts   v",[this]{shortcuts();});
        button(g,{478,75,85,21},"Master FX",[this]{channel=14;},channel==14);
        auto faderY=[](float dB){return 143+roundToInt(faderTravel*(1-faderPosition(dB)));};
        constexpr int ticks[]={12,0,-12,-24,-48,-60};
        label(g,{0,108,19,17},"dB",11);
        for(int tick:ticks)
            label(g,{0,faderY(tick)-5,19,11},tick==-60?String::fromUTF8("−∞"):String(tick),11,
                  Justification::centred,tick==0?pink:cream);
        for(int i=0;i<14;++i) {
            auto& c=s.strip[i];int x=19+44*i;
            bool selectedStrip=i==channel;
            Colour groupColour=i<3?Colour(0xff9ec7f5):i<5?pink:i<9?Colour(0xffefab75):i<11?gold:mint;
            plate(g,{x,100,44,193},selectedStrip?cream.interpolatedWith(pink,.45f):cream);
            knob(g,x+(i<11?22:12),115,9,c[Pan],i<11?"Pan":"Left pan",ink);
            if(i>=11) knob(g,x+32,115,9,c[PanR],"Right pan",ink);
            levelMeter(g,{x+5,132,11,78},i);
            g.setColour(ink);g.fillRect(x+28,142,3,faderTravel+2);
            for(int tick:ticks) {
                g.setColour(tick==0?selectedPanel:ink);
                g.fillRect(x+38,faderY(tick),tick==0?6:4,1);
            }
            int y=faderY(c[Level]);
            Box cap(x+20,y-9,19,19);
            ColourGradient metal(paper,x,y-9,Colour(0xff9e8d90),x,y+9,false);
            metal.addColour(.28,Colour(0xffb6a7a5));metal.addColour(.55,paper);
            g.setGradientFill(metal);g.fillRoundedRectangle(cap.toFloat(),2);
            g.setColour(ink);g.drawRoundedRectangle(cap.toFloat(),2,1);
            g.fillRect(x+21,y,17,2);
            param({x+20,131,23,141},c[Level],"Level dB",faderTravel);
            controls.back().fader=true;
            Box value(x+2,273,40,18);
            param(value,c[Level],"Level dB");
            g.setColour(ink);g.fillRect(value);
            number(g,value,c[Level]<=-60?String::fromUTF8("−∞"):String(float(c[Level]),1),13);
            toggle(g,{x+1,213,19,19},"S",c[Solo],{},gold);
            toggle(g,{x+1,233,19,19},"M",c[Mute],{},red);
            toggle(g,{x+1,253,19,19},String::charToString(216),c[Invert]);
            Box b(x,293,44,32);
            plate(g,b,selectedStrip?selectedPanel:ink);
            g.setColour(groupColour);g.fillRect(x+1,293,42,3);
            auto text=String(channels[i]).toUpperCase().replace(" TOM "," ");
            int cut=i==11?4:text.lastIndexOfChar(' ');
            if(cut<0) label(g,b.withTrimmedTop(3),text,11);
            else {
                label(g,{x,296,44,14},text.substring(0,cut),11);
                label(g,{x,310,44,14},text.substring(cut).trim(),11);
            }
            if(selectedStrip) {g.setColour(pink);g.drawRect(x,100,44,225,2);}
            bind(b,[this,i]{channel=i;});
        }
        auto& c=s.strip[channel];bool master=channel==14;
        plate(g,{7,328,450,97},panel);
        plate(g,{7,427,450,73},ink);
        plate(g,{7,503,450,79},panel);
        toggle(g,{12,332,58,19},c[EQ]>.5f?"EQ ON":"EQ OFF",c[EQ]);
        int mode=roundToInt(float(c[HPMode]));
        StringArray modes{"With EQ","Bypass","12 dB/oct","24 dB/oct"};
        button(g,{74,332,74,19},modes[mode]+"   v",[this,&c,modes,mode]{
            menu(modes,mode,[&c](int n){c[HPMode].set(float(n));});
        },mode>=2);
        eqCurve(g,{12,354,136,35});
        knob(g,27,412,9,c[HP],"HPF Hz",cream,true);
        controls.back().box={12,401,136,22};
        label(g,{41,401,105,22},"HPF   "+String(roundToInt(float(c[HP])))+" Hz",12);
        for(int i=0;i<4;++i) {
            int x=152+76*i;
            g.setColour(ink);g.fillRect(x,332,1,89);
            bool shape=(i==0||i==3)&&(!master||c[FactoryDSP]>.5f);
            label(g,{x+2,331,shape?33:72,20},StringArray{"LOW","LOW MID","HIGH MID","HIGH"}[i],12);
            if(shape) {
                auto& bell=c[i==0?BellLo:BellHi];
                toggle(g,{x+35,332,38,19},bell>.5f?"Bell":"Shelf",bell);
            }
            auto row=[&](int y,Param& v,String name,String value,bool log=false) {
                knob(g,x+13,y,9,v,name,cream,log);
                controls.back().box={x+2,y-11,73,23};
                label(g,{x+25,y-11,49,22},value,12,Justification::centredLeft);
            };
            row(364,c[Freq+i],"Frequency Hz",String(roundToInt(float(c[Freq+i])))+" Hz",true);
            row(388,c[Boost+i],"Gain dB",String(float(c[Boost+i]),1)+" dB");
            row(412,c[Q+i],"Q","Q "+String(float(c[Q+i]),2));
        }
        toggle(g,{13,431,134,21},"COMPRESSOR",c[Comp]);
        compressorMeter(g);
        for(int i=0;i<5;++i) {
            int ratio=std::array<int,5>{2,4,8,12,20}[i];
            button(g,{13+27*i,469,26,24},String(ratio)+":1",[&c,ratio]{c[Ratio].set(float(ratio));},int(c[Ratio])==ratio,10);
            int x=180+61*i;
            String name=StringArray{master&&c[FactoryDSP]>.5f?"Thresh dB":"Input dB","Attack ms","Release ms","Output dB","Mix %"}[i];
            auto& v=c[Input+i];
            label(g,{x-30,429,60,17},name,11);
            knob(g,x,462,15,v,name,paper,i==1||i==2);
            controls.back().box={x-29,446,58,51};
            number(g,{x-29,480,58,17},String(float(v)*(i==4?100:1),1),13,paper);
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
        plate(g,{464,328,158,254},panel);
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
            label(g,{469,329,103,16},"TURBO TRACK");
            toggle(g,{574,329,45,17},"SOLO",c[TurboSolo],{},gold);
            label(g,{468,346,47,14},"VOLUME",9);slide(g,516,353,51,c[Turbo],"Turbo level");
            label(g,{468,360,47,14},"SUSTAIN",9);slide(g,516,367,51,c[Tail],"Turbo sustain");
            label(g,{574,346,46,14},"THRESH.",9);plate(g,{580,360,35,15},ink);
            label(g,{580,360,35,15},String(roundToInt(float(c[Threshold]))));param({580,360,35,15},c[Threshold],"Threshold");
        }
        label(g,{470,375,145,14},"BLEED CONTROLS");
        label(g,{470,452,145,14},"PRE FADER SENDS");
        if(channel<11&&s.global[Full]<.5f)
            label(g,{471,392,144,50},"Full Mic Bleed off",12,Justification::centred,cream);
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
        for(int x:{8,235}) {
            label(g,{x,100,130,18},"ARTICULATION",11,Justification::centredLeft,cream);
            label(g,{x+131,100,34,18},"NOTE",11,Justification::centred,cream);
            label(g,{x+168,100,51,18},"MIDI",11,Justification::centred,cream);
        }
        constexpr int rows[]={126,159,177,195,213,246,264,282,300,333,351,369,387,420,438,456,474,507,525,543,561,
            126,144,162,180,198,246,264,282,300,318,336,354,372,390,408,456,474,492,525,543,561};
        for(int a=0;a<N;++a) {
            int x=a<21?8:235,y=rows[a]-8;
            Box b(x,y,130,17);
            plate(g,b,mapArt==a?selectedPanel:ink);
            label(g,b.reduced(3,0),String(names[arts[a].piece])+" - "+arts[a].name,12,Justification::centredLeft);
            Box note(x+131,y,34,17);
            g.setColour(panel);g.fillRect(note);
            label(g,note,MidiMessage::getMidiNoteName(int(s.note[a]),true,true,3),12,Justification::centred,pink);
            bind(b,[this,a]{if(mapArt!=a) selectArt(a);s.audition=a;});
            param(note,s.note[a],"MIDI note",127);
            button(g,{x+168,y,51,17},s.learn==a?"Cancel":"Learn",[this,a]{s.learn=s.learn==a?-1:a;},s.learn==a);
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
        plate(g,{462,397,158,175},panel);
        label(g,{464,406,154,22},"CC4 HI HAT PEDAL CONTROL",12);
        toggle(g,{474,430,134,22},"CC4 HI-HAT CONTROL",s.global[Pedal]);
        label(g,{470,455,141,20},"Current CC4 Value     "+(s.cc<0?String("n/a"):String(s.cc.load())));
        for(int i=0;i<4;++i) {
            int y=542-i*21;
            label(g,{476,y,65,16},StringArray{"Closed","Semi-Closed","Semi-Open","Open"}[i],10,Justification::centredLeft);
            label(g,{541,y,26,16},String(i?1+int(s.global[Low+i-1]):0));
            label(g,{567,y,13,16},String::fromUTF8("–"));
            plate(g,{581,y,27,16},ink);
            label(g,{581,y,27,16},String(i==3?127:int(s.global[Low+i])));
            if(i<3)param({581,y,27,16},s.global[Low+i],"CC4",127);
            if(i)param({541,y,26,16},s.global[Low+i-1],"CC4 min",127);
        }
    }
    void humanSlider(Graphics& g,int x,int y,int width,Param& v,String name,
                     String prefix,String suffix,Colour accent,bool enabled) {
        int track=width-48;
        int px=x+5+roundToInt(track*(v-v.lo)/(v.hi-v.lo));
        g.setColour(ink);g.fillRoundedRectangle(x+5.f,y-3.f,float(track),6,3);
        g.setColour(enabled?accent:cream.darker(.35f));
        if(px>x+5) g.fillRoundedRectangle(x+5.f,y-3.f,float(px-x-5),6,3);
        g.fillEllipse(px-5.f,y-5.f,10,10);
        label(g,{x+width-39,y-11,39,22},prefix+String(roundToInt(float(v)))+suffix,
              12,Justification::centredRight,enabled?paper:cream);
        param({x,y-11,width,22},v,name,track);
        controls.back().track=track;
    }
    void resetSpread(int p) {
        for(int id:{VelocitySpread,VelocityUp,PitchSpread}) s.drum[p][id].reset();
    }
    void humanize(Graphics& g) {
        auto& vel=s.global[RandomVelocity];
        auto& pitch=s.global[RandomPitch];
        g.setColour(ink);g.fillRect(0,100,636,36);
        label(g,{16,100,110,36},"KIT PIECE",12,Justification::centredLeft,cream);
        label(g,{134,100,178,36},String::fromUTF8("VELOCITY    −  /  +     MIDI"),12,Justification::centredLeft);
        toggle(g,{330,107,58,22},vel>.5f?"ON":"OFF",vel);
        label(g,{405,100,98,36},"PITCH  /  ct",12,Justification::centredLeft);
        toggle(g,{500,107,52,22},pitch>.5f?"ON":"OFF",pitch);
        button(g,{563,107,62,22},"Reset All",[this]{
            for(int p=0;p<Pieces;++p) resetSpread(p);
            for(int i=Sticking;i<GlobalCount;++i) s.global[i].reset();
        });
        for(int p=0;p<Pieces;++p) {
            int y=148+p*25;
            g.setColour(piece==p?selectedPanel:p%2?basePanel:panel);g.fillRect(0,y-12,636,25);
            if(p==Hats) {g.setColour(cream);g.fillRect(0,y-12,636,1);}
            Path play;play.addTriangle(18,y-5.f,18,y+5.f,25,float(y));
            g.setColour(piece==p?pink:cream);g.fillPath(play);
            label(g,{34,y-12,98,24},names[p],13,Justification::centredLeft,paper);
            bind({10,y-12,121,25},[this,p]{focusPiece(p);s.audition=firstArt(p);});
            auto& d=s.drum[p];
            humanSlider(g,134,y,119,d[VelocitySpread],"Velocity down",String::fromUTF8("−"),"",pink,vel>.5f);
            humanSlider(g,269,y,119,d[VelocityUp],"Velocity up","+","",pink,vel>.5f);
            humanSlider(g,405,y,147,d[PitchSpread],"Pitch",String::fromUTF8("±"),"",gold,pitch>.5f);
            button(g,{568,y-10,52,21},"Reset",[this,p]{resetSpread(p);});
        }
        auto& on=s.global[Sticking];
        auto& right=s.global[LeadRight];
        g.setColour(ink);g.fillRect(0,461,636,36);
        label(g,{16,461,155,36},"STICKING HUMANIZE",13,Justification::centredLeft);
        toggle(g,{172,468,56,22},on>.5f?"ON":"OFF",on);
        static constexpr int ids[]={SpeedThreshold,HandImbalance,ToneVariation,VolumeComp,Fatigue};
        static constexpr int presets[][5]={{220,20,90,60,14},{220,20,90,45,14},{200,13,75,90,9}};
        bool dynamic=s.global[DynamicSticking]>.5f;
        StringArray modes{"Dynamic","Raw","Hardcore","Manual"};
        int selected=-1;
        for(int i=0;i<3;++i) {
            bool match=dynamic==(i==0);
            for(int j=0;j<5;++j) match &= s.global[ids[j]]==presets[i][j];
            if(match) selected=i;
        }
        String title=selected>=0?modes[selected]:dynamic?String("Dynamic *"):String("Manual");
        button(g,{240,468,120,22},title+"  v",[this,modes,selected,dynamic]{
            menu(modes,selected<0&&!dynamic?3:selected,[this](int i){
                s.global[DynamicSticking].set(i==0?1.f:0.f);
                if(i==3) return;
                for(int j=0;j<5;++j) s.global[ids[j]].set(float(presets[i][j]));
                s.global[Sticking].set(1);
            });
        });
        label(g,{370,461,115,36},"Dominant hand",12,Justification::centredRight,cream);
        for(int i=0;i<2;++i)
            button(g,{495+66*i,468,62,22},i?"Right":"Left",[this,i]{s.global[LeadRight].set(float(i));},(right>.5f)==bool(i));
        const char* labels[]={"Speed threshold","Hand imbalance","Tone variation","Volume comp.","Fatigue"};
        for(int i=0;i<5;++i) {
            int x=12+i*124;
            label(g,{x,505,116,20},labels[i],12,Justification::centred,cream);
            humanSlider(g,x,541,116,s.global[ids[i]],labels[i],"",i==0?" ms":i==2||i==3?"%":"",pink,on>.5f);
        }
        label(g,{12,559,612,22},dynamic?"Snare + toms   /   Values at 180 BPM (16ths). Faster rolls use less imbalance and fatigue, more compensation."
                     :"Snare + toms   /   Speed threshold sets the longest gap between strokes. Manual keeps the current values.",
              12,Justification::centred,cream);
    }
    #include "UserPresets.inc"
    #include "SampleEditors.inc"
    #include "WaveEditor.inc"
    #include "Factory.inc"
    #include "BusEditor.inc"
    Point<int> logical(Point<float> point) const {
        return {int(std::floor(point.x/zoom())),int(std::floor(point.y/zoom()))+71};
    }
    const Control* controlAt(Point<int> pos) const {
        for(auto it=controls.rbegin();it!=controls.rend();++it)
            if(it->contains(pos.x,pos.y)) return &*it;
        return nullptr;
    }
    static String valueText(const Param& v) {
        if(v.lo==-60&&v<=-60) return String::fromUTF8("−∞");
        if(v.lo==0&&v.hi==1) return String(100*float(v),1)+"%";
        return String(float(v),v.hi>=1000?0:2);
    }
    String readout(const Control& control) const {
        auto& v=*control.value;
        auto name=control.label;
        if(name=="Mix %") name="Mix";
        if(name=="MIDI note") return name+"   "+String(int(v))+"   "+MidiMessage::getMidiNoteName(int(v),true,true,3);
        if(name=="CC4 min") return name+"   "+String(1+int(v));
        if(name=="Level dB")
            return name+"   "+(v<=-60?String::fromUTF8("−∞"):String(float(v),1));
        if(name=="Pitch") name="Pitch ct";
        if(&v==&s.global[SpeedThreshold]) name+=" ms";
        if(&v==&s.global[ToneVariation]||&v==&s.global[VolumeComp]) name+=" %";
        if(tab==2||name=="Threshold"||name=="Velocity gain"||name=="CC4")
            return name+"   "+String(roundToInt(float(v)));
        if(tab==6) return name+"   "+String(float(v),2);
        return name+"   "+valueText(v);
    }
    void feedback(Graphics& g) {
        auto pos=logical(getMouseXYRelative().toFloat());
        auto* hovered=isMouseOver()?controlAt(pos):nullptr;
        bool pressed=drag.value||drag.click;
        auto* active=pressed?&drag:hovered;
        if(active&&!(tab==0&&active->box.getY()>=135&&active->box.getY()<452)) {
            auto box=active->box.toFloat().reduced(.6f);
            g.setColour((pressed?ink:paper).withAlpha(pressed?.18f:.10f));
            g.fillRoundedRectangle(box,2);
            g.setColour(pressed?gold:pink);
            g.drawRoundedRectangle(box,2,1.3f);
        }
        String info;
        if(drag.value) info=readout(drag);
        else if(presetNoticeUntil>Time::getMillisecondCounterHiRes()) info=presetNotice;
        else if(hovered&&hovered->value) info=readout(*hovered);
        else if(tab==1&&Box(12,354,136,47).contains(pos)) info=String::fromUTF8("EQ    ±18 dB    20 Hz – 20 kHz");
        label(g,{217,590,217,24},info,13,Justification::centred,pink);
    }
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
        setZoom(zoomFile().loadFileAsString().getIntValue());timerCallback();startTimerHz(24);
    }
    ~Editor() override {stopTimer();s.learn=-1;}
    void paint(Graphics& g) override {
        controls.clear();
        g.fillAll(basePanel);
        g.addTransform(AffineTransform::translation(0,-71).scaled(zoom()));
        search.setVisible(tab==4&&bank&&bank->cat);
        plate(g,{0,71,636,29},ink);
        brand(g);
        button(g,{165,75,105,21},"User Presets   v",[this]{presetMenu();});
        button(g,{570,75,62,21},String(zoomPercent)+"%   v",[this]{zoomMenu();});
        if(tab==1) label(g,{275,71,87,29},String(channels[channel])+" / FX",13,Justification::centredLeft,pink);
        else if(tab>=4&&tab<=6)
            label(g,{275,71,285,29},String(names[arts[mapArt].piece])+"   /   "+arts[mapArt].name,14,Justification::centredRight,pink);
        if(tab==0)kit(g);
        if(tab==1)mixer(g);
        if(tab==2)humanize(g);
        if(tab==3)keymap(g);
        if(tab>=4&&tab<=6)sampleEditors(g);
        if(tab==7)busEditor(g);
        String status;
        bool loading=engine.loader.busy();
        if(loading) {
            int total=engine.loader.total.load();
            status=total?"Loading "+String(engine.loader.progress.load())+"/"+String(total):String("Scanning library...");
        }
        else if(engine.loader.failed) status=bank&&bank->loaded?String::fromUTF8("Load failed · Kit kept"):"Kit load failed";
        else if(!bank) status="Select library folder";
        else if(!bank->cat) status="Kit load failed";
        else if(bank->failed) status=String(bank->failed)+" files failed";
        else if(bank->cat->files.empty()) status="No samples found";
        else if(bank->missing) status=String(bank->missing)+" missing pieces";
        else if(!bank->loaded) status="No samples loaded";
        else if(bank->collisions) status=String(bank->collisions)+" duplicates";
        else if(bank->cat->skipped) status=String(bank->cat->skipped)+" files skipped";
        bool warning=status.isNotEmpty()&&!loading;
        int ir=engine.impulse().status;
        if(status.isEmpty()) status="Library...";
        g.setColour(ink);g.fillRect(0,589,636,58);
        masterMeter(g);
        if(ir==1||ir==3) {
            button(g,{440,592,73,21},ir==3?"IR missing":"Loading IR",[this]{fxPage=2;tab=7;},true,11,ir==3?gold:cream);
        }
        for(int i=0;i<8;++i) {
            int gap=i>=4?6:0;
            Box b(3+i*78+gap,617,76,26);
            plate(g,b,i==tab?pink:panel);
            label(g,b.reduced(2,0),StringArray{"Kit Select","Mixer","Humanize","Keymap","Groups","Mapping","Wave","Bus FX"}[i],13,Justification::centred,i==tab?ink:paper);
            bind(b,[this,i]{tab=i;s.learn=-1;});
        }
        int left=ir==1||ir==3?516:440;
        button(g,{left,592,632-left,21},status,[this]{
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
        },warning,12,gold);
        feedback(g);
    }
    void mouseDown(const MouseEvent& e) override {
        drag={};
        auto pos=logical(e.position);
        if(auto* control=controlAt(pos)) {
            drag=*control;
            if(drag.value) {
                int dx=pos.x-drag.box.getX()-5;
                if(drag.track&&dx<=drag.track&&!e.mods.isShiftDown()&&e.getNumberOfClicks()==1)
                    adjust(drag.value->lo+dx*(drag.value->hi-drag.value->lo)/drag.track);
                start=*drag.value;
            } else if(drag.click) {drag.click();changed();}
            repaint();
        }
    }
    void mouseUp(const MouseEvent&) override {drag={};handle=-1;repaint();}
    void mouseDoubleClick(const MouseEvent&) override {
        if(drag.value) adjust(drag.value->initial);
    }
    void mouseDrag(const MouseEvent& e) override {
        if(handle>=0) {moveBoundary(handle,roundToInt((e.position.x/zoom()-16)*127.f/604));changed();return;}
        if(auto* v=drag.value) {
            auto distance=e.position-e.mouseDownPosition;
            float delta=((drag.fader?0.f:distance.x)-distance.y)/(zoom()*std::abs(drag.range));
            if(e.mods.isShiftDown())delta*=.1f;
            if(drag.fader) {
                auto p=jlimit(0.f,1.f,faderPosition(start)+delta);
                adjust(72*p*p-60);
            } else adjust(drag.range<0?start*std::pow(v->hi/v->lo,delta):start+delta*(v->hi-v->lo));
        }
    }
    void mouseWheelMove(const MouseEvent& e,const MouseWheelDetails& w) override {
        if(w.deltaY==0) return;
        auto point=logical(e.position);
        int step=w.deltaY>0?1:-1;
        if(tab==4) {
            auto& pos=point.x<400?offset:detailOffset;
            pos=std::max(0,pos-step*3);repaint();return;
        }
        if(tab==5&&point.y<201) {probe=jlimit(1,127,probe+step);follow=false;repaint();return;}
        if(auto* control=controlAt(point);control&&control->value) {
            drag=*control;auto& v=*drag.value;
            float scale=e.mods.isShiftDown()?.1f:1.f;
            if(tab==6) adjust(v+step*scale);
            else adjust(discreteControl()?v+step:drag.range<0?v*std::pow(v.hi/v.lo,step*scale/100):v+step*scale*(v.hi-v.lo)/100);
            drag={};
        }
    }
};
}
