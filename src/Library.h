#pragma once
#include "GroupSettings.h"
#include <bit>
#include <cstring>
#if JUCE_LINUX
#include <sys/mman.h>
#endif

namespace cbdrums {
extern "C" bool decode_ncw_pcm(const void*,size_t,void*,
    bool(*)(void*,const int32_t*,size_t,unsigned,unsigned,unsigned));

class Pcm {
    // Drop only redundant sign bytes. Each block remains directly addressable,
    // including across interpolation boundaries and arbitrary Wave offsets.
    static constexpr size_t blockSize=256;
    struct Block {size_t offset; unsigned bytes;};
    vector<Block> blocks;
    struct Release {
        size_t mapped=0;
        void operator()(uint8_t* p) const noexcept {
           #if JUCE_LINUX
            if(mapped) {::munmap(p,mapped);return;}
           #endif
            delete[] p;
        }
    };
    std::unique_ptr<uint8_t[],Release> data{nullptr,Release{}};
    void allocate(size_t bytes) {
       #if JUCE_LINUX
        // Return large samples to the OS even when surviving hits interleave
        // with them in the loader's heap. Only the loader touches new pages.
        if(bytes>=65536) {
            void* p=::mmap(nullptr,bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
            if(p!=MAP_FAILED) {
                data.reset(static_cast<uint8_t*>(p));
                data.get_deleter().mapped=bytes;
                return;
            }
        }
       #endif
        data.reset(new uint8_t[bytes]);
        data.get_deleter().mapped=0;
    }
    size_t count=0;
    float scale=0;
public:
    bool store(const int32_t* src,size_t n,unsigned bits) {
        count=n;
        if(!bits||bits==32) {
            // Keep the original float32 representation for float and wide PCM.
            allocate(4*n);
            for(size_t i=0;i<n;++i) {
                float x=bits?float(src[i])*0x1p-31f:std::bit_cast<float>(src[i]);
                if(!std::isfinite(x)) return false;
                std::memcpy(data.get()+4*i,&x,4);
            }
            return true;
        }
        scale=std::ldexp(1.f,1-int(bits));
        size_t length=3; // guard bytes before the first unaligned 32-bit read
        blocks.reserve((n+blockSize-1)/blockSize);
        for(size_t i=0;i<n;i+=blockSize) {
            size_t end=std::min(n,i+blockSize);
            uint32_t magnitude=0;
            for(size_t j=i;j<end;++j) magnitude|=uint32_t(src[j]^(src[j]>>31));
            unsigned bytes=magnitude<128?1u:magnitude<32768?2u:magnitude<8388608?3u:4u;
            blocks.push_back({length,bytes});
            length+=(end-i)*bytes;
        }
        allocate(length);
        std::memset(data.get(),0,3);
        static_assert(std::endian::native==std::endian::little);
        for(size_t i=0;i<n;i+=blockSize) {
            auto b=blocks[i/blockSize];
            auto* dst=data.get()+b.offset;
            size_t samples=std::min(n-i,blockSize);
            auto copy=[&](size_t bytes) {
                for(size_t j=0;j<samples;++j) std::memcpy(dst+j*bytes,src+i+j,bytes);
            };
            switch(b.bytes) {
                case 1: copy(1);break;
                case 2: copy(2);break;
                case 3: copy(3);break;
                default: std::memcpy(dst,src+i,4*samples);break;
            }
        }
        return true;
    }
    size_t size() const {return count;}
    // Fast path when the entire mono span, including its interpolation
    // neighbours, fits one packed block. No table lookup in the inner loop.
    struct Window {
        const uint8_t* start;
        unsigned bytes;
        float scale;
        float interpolate(size_t pos,float frac) const noexcept {
            const auto* p=start+(pos%blockSize)*bytes;
            int32_t a,b;
            std::memcpy(&a,p,4);
            std::memcpy(&b,p+bytes,4);
            unsigned shift=32-8*bytes;
            float x=float(a>>shift)*scale,y=float(b>>shift)*scale;
            return x+frac*(y-x);
        }
    };
    Window window(size_t pos,double limit) const noexcept {
        if(!scale||limit>=double((pos/blockSize+1)*blockSize)) return {};
        auto b=blocks[pos/blockSize];
        return {data.get()+b.offset+b.bytes-4,b.bytes,scale};
    }
    float operator[](size_t i) const noexcept {
        if(!scale) {
            float x;
            std::memcpy(&x,data.get()+4*i,4);
            return x;
        }
        auto b=blocks[i/blockSize];
        int32_t x;
        std::memcpy(&x,data.get()+b.offset+((i%blockSize)+1)*b.bytes-4,4);
        return float(x>>(32-8*b.bytes))*scale;
    }
};
struct Sample {
    Pcm pcm;
    unsigned rate=0, width=0;
    static bool store(void* owner,const int32_t* src,size_t n,unsigned w,unsigned r,unsigned bits) noexcept {
        auto& self=*static_cast<Sample*>(owner);
        self.rate=r; self.width=w;
        try { return self.pcm.store(src,n,bits); } catch(...) {return false;}
    }
    bool load(File file,bool& unsupported) {
        MemoryBlock bytes;
        if(!file.loadFileAsData(bytes)||!bytes.getSize()) return false;
        // Some auxiliary mic files have a record header instead of NCW audio.
        unsupported=bytes.getSize()>=4&&!std::memcmp(bytes.getData(),"RCRD",4);
        return decode_ncw_pcm(bytes.getData(),bytes.getSize(),this,store);
    }
};
struct Recording {
    String model,take;
    int side=-1,piece=-1,art=-1,mic=-1,layer=0;
    bool turbo=false;
    File file;
    static int modelId(const String& name) { return 1+int(uint32_t(name.hashCode())%2147483646u); }
    int id() const { return modelId(model); }
};
inline String clean(String s) { return s.toLowerCase().retainCharacters("abcdefghijklmnopqrstuvwxyz0123456789"); }
inline int microphone(String m) {
    static const StringArray aliases[]={
        {"kickin","kikin","kin","ki","kckin","bdin","kick"},
        {"kicko","kickout","kikout","kout","ko","kckout","bdout"},
        {"kicks","kicksub","kiksub","sub","ks","ksub","kcksub","bdsub"},
        {"snrt","snrtop","snaretop","sntop","st","snr","snare"},
        {"snrb","snrbot","snarebot","snarebottom","snrbottom","snbot","sb"},
        {"rt1","rt01","rack1","racktom1","tom1","t1","tom01"},
        {"rt2","rt02","rack2","racktom2","tom2","t2","tom02"},
        {"ft1","ft01","floor1","floortom1","tom3","t3","tom03"},
        {"ft2","ft02","floor2","floortom2","tom4","t4","tom04"},
        {"hats","hh","hat","hihat","hihats"},{"ride","rd"},
        {"oh","ohs","overhead","overheads","ovh"},
        {"nr","near","nearroom","roomnear","room1","rm1"},
        {"fr","far","farroom","roomfar","room2","rm2"}
    };
    for(int i=0;i<14;++i) if(aliases[i].contains(m)) return i;
    return -1;
}
inline bool parse(Recording& r) {
    auto t=StringArray::fromTokens(r.file.getFileNameWithoutExtension(),"_","");
    if(t.size()<4) return false;
    r.model=t[0];
    static const StringArray sources{"Kick","Snr","Tom","Hats","Ride","Crash1","Crash2","Crash3","Splash","China"};
    constexpr int pieces[]={Kick,Snare,Rack1,Hats,Ride,Crash1,Crash2,Crash3,Splash,China};
    int src=sources.indexOf(r.model.upToFirstOccurrenceOf(".",false,false));
    if(src<0) return false;
    r.piece=pieces[src];
    if(r.piece==Rack1) {
        int n=r.model.getTrailingIntValue();
        r.piece=n==1?Rack1:n==2?Rack2:n==3?Floor1:Floor2;
    }
    auto mic=clean(t[1]);
    r.turbo=mic=="turbo";
    if(mic=="ohl"||mic=="ohr"||mic=="room1l"||mic=="room1r"||mic=="room2l"||mic=="room2r") {
        r.side=mic.endsWithChar('r')?1:0;
        mic=mic.dropLastCharacters(1);
    }
    r.mic=r.turbo?mainMic[r.piece]:microphone(mic);
    if(r.mic<0) return false;
    r.take=t[t.size()-1];
    // Sort by variation first, then hand, to alternate L1 R1 L2 R2 ...
    if(r.take.startsWithChar('L')||r.take.startsWithChar('R'))
        r.take=r.take.substring(1)+r.take.substring(0,1);
    int end=t.size()-2;
    r.layer=1;
    if(t[end].startsWithChar('V')) r.layer=t[end--].substring(1).getIntValue();
    auto technique=end==2?t[2]:String();
    r.art=firstArt(r.piece);
    if(r.piece==Kick) r.model+=" "+technique;
    else if(r.piece==Snare) {
        if(technique=="RS") r.art=2;
        else if(technique=="SS") r.art=3;
        else if(technique=="Rim") r.art=4;
    } else if(r.piece==Hats) {
        static const StringArray types{"ShOpen","ShSemiO","ShSemiCl","ShClosed","TipOpen","TipSemiO","TipSemiCl","TipCl","PedalC","PedalO"};
        int offset=types.indexOf(technique);
        if(offset<0) return false;
        r.art+=offset;
    } else if(r.piece>=Ride) {
        if(technique=="Choke") r.art+=(r.piece==Ride?3:r.piece>=Splash?1:2);
        else if(technique=="Bell") r.art+=2;
        else if(technique=="TipBow") ++r.art;
    }
    return r.layer>0;
}
struct Track { int mic,side; bool turbo; std::shared_ptr<Sample> sample; };
struct Hit { vector<Track> tracks; String take; };
struct Layer {
    int number;
    vector<Hit> hits;
    int maxVelocity=127;
    bool paired=false;
    // Only the audio thread advances the take history.
    int last[2]{-1,-1}, previous[2]{-1,-1};
    const Hit& choose(Random& rng,int hand) {
        int stride=paired?2:1, side=paired?hand:0;
        int n=int(hits.size())/stride;
        int a=last[side], b=previous[side];
        int skipA=n>1&&a>=0, skipB=n>3&&b>=0;
        int pick=rng.nextInt(n-skipA-skipB);
        if(skipB&&b<a) std::swap(a,b);
        if(skipA&&pick>=a) ++pick;
        if(skipB&&pick>=b) ++pick;
        previous[side]=last[side]; last[side]=pick;
        return hits[size_t(pick*stride+side)];
    }
};
// Upper MIDI velocity of each zone in the mapping editor, in NCW
// layer order. Only apply a curve to the matching complete articulation.
inline void mapVelocity(vector<Layer>& layers,int art,const String& model) {
    auto zones=[&](std::initializer_list<int> upper,int first=1) {
        if(layers.size()!=upper.size()) return;
        for(auto& l:layers) if(l.number!=first++) return;
        size_t i=0;
        for(int limit:upper) layers[i++].maxVelocity=limit;
    };
    int piece=arts[art].piece;
    if(piece==Kick) zones({87,97,107,117,127});
    else if(art==firstArt(Snare)) {
        if(model=="Snr.05") zones({78,87,97,107,117,127});
        else zones({48,58,68,78,87,97,107,117,127});
    } else if(piece>=Rack1&&piece<=Floor2) zones({78,87,97,107,117,127});
    else if(piece==Hats) {
        if(model=="Hats.02") {
            switch(art-firstArt(Hats)) {
                case 0: zones({95,112,127}); break;
                case 1: case 3: zones({94,112,127}); break;
                case 2: zones({79,112,127}); break;
                case 4: zones({101,117,127}); break;
                case 5: zones({94,109,127}); break;
                case 6: zones({105,117,127}); break;
                case 7: zones({89,109,127}); break;
            }
        } else switch(art-firstArt(Hats)) {
            case 0: zones({70,104,127}); break; // shoulder open
            case 1: zones({70,100,127}); break;
            case 2: case 3: zones({79,109,127}); break;
            case 4: case 5: zones({89,112,127}); break; // tip open
            case 6: zones({83,109,127}); break;
            case 7: zones({96,112,127}); break;
        }
    } else if(piece==Ride) {
        if(art==firstArt(Ride)) zones({109,127});
        if(art==firstArt(Ride)+1) {
            if(model=="Ride.01") zones({101,127},2);
            if(model=="Ride.02") zones({80,127});
            if(model=="Ride.03") zones({110,127});
        }
    }
    if(piece>=Crash1&&piece<=Crash3) {
        bool bow=art==firstArt(piece)+1;
        if(!bow && art!=firstArt(piece)) return;
        if(model=="Crash1.01") { if(bow) zones({95,127}); else zones({74,94,127}); }
        if(model=="Crash1.02"||model=="Crash1.03") { if(bow) zones({89,127}); else zones({79,109,127}); }
        if(model=="Crash2.01") { if(bow) zones({106,127}); else zones({74,101,127}); }
        if(model=="Crash2.02") { if(bow) zones({82,127}); else zones({76,100,127}); }
        if(model=="Crash2.03") { if(bow) zones({109,127}); else zones({89,109,127}); }
        if(model=="Crash3.01") { if(bow) zones({93,127}); else zones({74,101,127}); }
        if(model=="Crash3.02") { if(bow) zones({93,127}); else zones({89,116,127}); }
    }
}

struct Catalogue {
    bool customIndex=false;
    File root;
    vector<Recording> files;
    array<std::map<int,String>,Pieces> choices;
    int skipped=0, containers=0, impulses=0;
    String example;
    void add(Recording r) {
        choices[r.piece][r.id()]=r.model;
        files.push_back(std::move(r));
    }
    void scan(File folder,Thread& thread) {
        root=folder;
        // Optional explicit index in the selected folder, paths relative to root.
        auto index=root.getChildFile("cbdrums.tsv");
        customIndex=index.existsAsFile();
        if(customIndex) for(auto line:StringArray::fromLines(index.loadFileAsString())) {
            if(line.isEmpty()||line.startsWithChar('#')) continue;
            auto col=StringArray::fromTokens(line,"\t","");
            Recording r;
            r.file=root.getChildFile(col[0]); r.model=col[1];
            for(int i=0;i<N;++i) if(arts[i].note==col[2].getIntValue()) {r.art=i;r.piece=arts[i].piece;}
            r.mic=microphone(clean(col[3])); r.layer=col[4].getIntValue(); r.take=col[5]; r.turbo=col[6]=="1";
            if(col.size()>=6 && r.art>=0 && r.mic>=0 && r.model.isNotEmpty() && r.file.isAChildOf(root)
                && r.file.hasFileExtension("ncw") && r.file.existsAsFile()) add(r);
            else ++skipped;
        }
        for(auto entry:RangedDirectoryIterator(root,true,"*",File::findFiles,File::FollowSymlinks::no)) {
            if(thread.threadShouldExit()) return;
            auto f=entry.getFile();
            if(f.hasFileExtension("nki;nkm;nkr;nkx")) ++containers;
            if(f.hasFileExtension("wav;aif;aiff") && (f.getFileName().containsIgnoreCase("reverb")||f.getFileName().containsIgnoreCase("impulse"))) ++impulses;
            if(customIndex||!f.hasFileExtension("ncw")) continue;
            Recording r; r.file=f;
            if(!parse(r)) { ++skipped; if(example.isEmpty()) example=f.getFileName(); continue; }
            add(r);
            // Retain each tom's original mic perspective when moving it to another slot.
            if(r.piece>=Rack1&&r.piece<=Floor2) {
                int origin=r.piece;
                for(int p=origin<=Rack2?Rack1:Floor1;p<=(origin<=Rack2?Rack2:Floor2);++p) {
                    if(p==origin) continue;
                    auto alt=r;
                    alt.piece=p; alt.art=firstArt(p);
                    if(r.mic==mainMic[origin]) alt.mic=mainMic[p];
                    else if(r.mic==mainMic[p]) alt.mic=mainMic[origin];
                    add(alt);
                }
            }
        }
    }
};
struct Zones {
    const vector<Layer>& layers;
    const vector<int>* custom=nullptr;
    Zones(const vector<Layer>& data,const SoundEdit& edit):layers(data) {
        if(data.empty()||data.size()!=edit.ends.size()||edit.ends.back()!=127) return;
        int last=0;
        for(size_t i=0;i<data.size();++i) {
            if(data[i].number!=edit.numbers[i]||edit.ends[i]<=last) return;
            last=edit.ends[i];
        }
        custom=&edit.ends;
    }
    int end(int i) const {return i<0?0:custom?(*custom)[i]:layers[i].maxVelocity;}
    int index(int v) const {int i=0;while(end(i)<v) ++i;return i;}
};
struct KitSelection {
    array<int,Pieces> models{};
    bool full=false;
    bool operator==(const KitSelection&) const =default;
};
struct Bank {
    KitSelection selection;
    unsigned generation=0;
    int available[N]{};
    SoundKey key(int a) const {return {a,chosen[arts[a].piece]};}
    bool isolated(const Edits& edits) const {
        for(auto& [k,v]:edits) if((v.mask(true)&available[k.first])&&key(k.first)==k) return true;
        return false;
    }
    std::shared_ptr<Catalogue> cat;
    struct Articulations {
        array<std::shared_ptr<vector<Layer>>,N> data;
        vector<Layer> empty;
        vector<Layer>& operator[](int a) {return data[a]?*data[a]:empty;}
    } sound;
    struct Problems {int failed=0,collisions=0; String first;};
    array<Problems,Pieces> problems;
    int tracks[Pieces]{};
    int chosen[Pieces]{};
    int loaded=0, failed=0, collisions=0, missing=0;
    String error;
};
class Loader : private Thread {
    Settings& settings;
    CriticalSection lock;
    File requested,fallback,saveLocation;
    KitSelection selection;
    std::atomic<unsigned> version{0},ready{0};
    unsigned scanId=0;
    std::shared_ptr<Bank> current;

    // One render thread. A block enters an odd epoch before reading published.
    // After replacing the pointer, only that epoch can still see the old bank.
    std::atomic<Bank*> published{nullptr};
    std::atomic<uint64_t> epoch{0};
    struct Retired {std::shared_ptr<Bank> bank; uint64_t epoch;};
    vector<Retired> retired;
    struct Entry {
        std::weak_ptr<Sample> sample;
        unsigned scan=0;
        int64 size=0,modified=0;
    };
    std::map<String,Entry> cache;
    // Keep the final PCM reference off the audio thread, even after a rescan.
    vector<std::shared_ptr<Sample>> pool;
    void collect() {
        auto now=epoch.load();
        std::erase_if(retired,[now](auto& old){
            return (!(now&1)||old.epoch!=now)&&old.bank.use_count()==1;
        });
        std::erase_if(pool,[](auto& p){return p.use_count()==1;});
    }
    std::shared_ptr<Sample> sampleFor(const File& file,unsigned scan,bool& unsupported) {
        auto& entry=cache[file.getFullPathName()];
        auto sample=entry.sample.lock();
        if(sample&&entry.scan==scan) return sample;
        auto size=file.getSize(),modified=file.getLastModificationTime().toMilliseconds();
        if(!sample||entry.size!=size||entry.modified!=modified) {
            sample=std::make_shared<Sample>();
            if(!sample->load(file,unsupported)) return {};
            pool.push_back(sample);
        }
        entry={sample,scan,size,modified};
        return sample;
    }
    struct LoadFailure {};
    void run() override {
        unsigned done=0,scanned=0;
        std::shared_ptr<Catalogue> cat;
        while(!threadShouldExit()) {
            collect();
            if(done==version.load()) {wait(100);continue;}
            unsigned v,id;
            File root,alternate;
            KitSelection target;
            {
                ScopedLock guard(lock);
                v=version.load();id=scanId;root=requested;alternate=fallback;
                target=selection;
            }
            std::shared_ptr<Bank> b;
            try {
                b=std::make_shared<Bank>();
                b->selection=target;
                if(current) retired.reserve(retired.size()+1);
                if(!cat||id!=scanned) {
                    if(alternate!=File()&&!root.isDirectory()) root=alternate;
                    cat=std::make_shared<Catalogue>();
                    cat->scan(root,*this); scanned=id;
                    std::erase_if(cache,[](auto& e){return e.second.sample.expired();});
                }
                if(threadShouldExit()||v!=version.load()) continue;
                b->cat=cat;
                bool working=current&&current->loaded>0;
                bool invalid=false;
                for(int p=0;p<Pieces;++p) {
                    int choice=b->selection.models[p];
                    if(choice==0) {
                        StringArray sorted;
                        for(auto& [key,label]:cat->choices[p]) sorted.add(label);
                        sorted.sortNatural();
                        int slot=int(p==Rack2||p==Floor2);
                        if(!sorted.isEmpty()) for(auto& [key,label]:cat->choices[p])
                            if(label==sorted[slot%sorted.size()]) choice=key;
                    }
                    if(choice!=-1&&!cat->choices[p].count(choice)) {
                        ++b->missing;
                        if(working&&(current->tracks[p]||choice!=current->chosen[p])) invalid=true;
                    }
                    b->chosen[p]=choice;
                }
                if(invalid) throw LoadFailure{};

                bool reuse[Pieces]{};
                if(current&&current->cat==cat&&current->selection.full==b->selection.full) {
                    for(int p=0;p<Pieces;++p) if(current->chosen[p]==b->chosen[p]) {
                        reuse[p]=true;
                        b->problems[p]=current->problems[p];
                        b->tracks[p]=current->tracks[p];
                        b->loaded+=b->tracks[p];
                    }
                }
                // Exclude bleed-only takes before reading their files.
                std::set<std::tuple<int,int,String>> playable;
                for(auto& r:cat->files)
                    if(!reuse[r.piece]&&b->chosen[r.piece]==r.id()&&!r.turbo&&
                       (r.mic>=11||closeMic(r.piece,r.mic)))
                        playable.emplace(r.art,r.layer,r.take);
                auto needed=[&](const Recording& r) {
                    return !reuse[r.piece]&&b->chosen[r.piece]==r.id()&&
                           (b->selection.full||r.mic>=11||closeMic(r.piece,r.mic))&&
                           playable.contains({r.art,r.layer,r.take});
                };
                int processed=b->loaded;
                progress=processed;
                total=processed+int(std::count_if(cat->files.begin(),cat->files.end(),needed));
                for(int a=0;a<N;++a) {
                    if(reuse[arts[a].piece]) {
                        b->sound.data[a]=current->sound.data[a];
                        b->available[a]=current->available[a];
                    } else b->sound.data[a]=std::make_shared<vector<Layer>>();
                }
                std::map<int,std::map<int,std::map<String,Hit>>> hits;
                for(auto& r:cat->files) {
                    if(threadShouldExit()||v!=version.load()) break;
                    if(!needed(r)) continue;
                    progress=++processed;
                    auto& tracks=hits[r.art][r.layer][r.take].tracks;
                    if(std::any_of(tracks.begin(),tracks.end(),[&](auto& t){return t.mic==r.mic&&t.side==r.side&&t.turbo==r.turbo;})) {
                        ++b->problems[r.piece].collisions; continue;
                    }
                    bool unsupported=false;
                    auto data=sampleFor(r.file,id,unsupported);
                    if(!data) {
                        bool bleed=!r.turbo&&r.mic<11&&!closeMic(r.piece,r.mic);
                        if(working&&!(unsupported&&bleed)) throw LoadFailure{};
                        auto& problem=b->problems[r.piece];
                        ++problem.failed;
                        if(problem.first.isEmpty()) problem.first=r.file.getFileName();
                        continue;
                    }
                    if((processed&127)==0) collect();
                    ++b->tracks[r.piece];
                    tracks.push_back({r.mic,r.side,r.turbo,data}); ++b->loaded;
                }
                if(threadShouldExit()||v!=version.load()) continue;
                for(auto& problem:b->problems) {
                    b->failed+=problem.failed;
                    b->collisions+=problem.collisions;
                    if(b->error.isEmpty()) b->error=problem.first;
                }
                if(working) for(int p=0;p<Pieces;++p)
                    if(b->chosen[p]!=-1&&!b->tracks[p]&&(current->tracks[p]||b->chosen[p]!=current->chosen[p]))
                        throw LoadFailure{};
                for(auto& [art,layers]:hits) for(auto& [number,takes]:layers) {
                    Layer l{number,{}};
                    l.paired=arts[art].piece==Snare;
                    String left;
                    for(auto& [key,h]:takes) {
                        // Ride.01 TipBow V1 contains only bleed in the loose NCWs.
                        // Never substitute other takes into a missing microphone slot.
                        auto audible=[art](const Track& t) {
                            return !t.turbo&&(t.mic>=11||closeMic(arts[art].piece,t.mic));
                        };
                        if(!std::any_of(h.tracks.begin(),h.tracks.end(),audible)) continue;
                        if(l.hits.size()%2==0) {
                            left=key.dropLastCharacters(1);
                            l.paired &= key.endsWithChar('L');
                        } else l.paired &= key==left+"R";
                        h.take=key;
                        l.hits.push_back(std::move(h));
                    }
                    if(l.hits.size()%2) l.paired=false;
                    if(!l.hits.empty()&&b->sound[art].size()<127) {
                        for(auto& hit:l.hits) for(auto& t:hit.tracks)
                            b->available[art]|=1<<micSlot(t.mic,t.turbo);
                        b->sound[art].push_back(std::move(l));
                    }
                }
                for(int a=0;a<N;++a) {
                    if(reuse[arts[a].piece]) continue;
                    auto& layers=b->sound[a];
                    if(layers.size()<2) continue;
                    for(size_t i=0;i<layers.size();++i)
                        layers[i].maxVelocity=int(((i+1)*127+layers.size()-1)/layers.size());
                    int p=arts[a].piece;
                    if(!cat->customIndex) mapVelocity(layers,a,cat->choices[p].at(b->chosen[p]));
                }
            } catch(...) {
                if(threadShouldExit()||v!=version.load()) continue;
                b.reset();
                cat=current?current->cat:nullptr;
                ScopedLock guard(lock);
                if(v!=version.load()) {cat.reset();continue;}
                if(current) {
                    requested=cat->root;
                    scanned=id;
                    fallback=File();saveLocation=File();
                    selection=current->selection;
                    for(int p=0;p<Pieces;++p) {
                        int expected=target.models[p];
                        settings.model[p].compare_exchange_strong(expected,selection.models[p]);
                    }
                    float expected=target.full?1.f:0.f;
                    settings.global[Full].value.compare_exchange_strong(expected,selection.full?1.f:0.f);
                }
                failed=true;done=v;ready=v;
                continue;
            }
            if(threadShouldExit()||v!=version.load()) continue;
            File save;
            {
                ScopedLock guard(lock);
                if(v!=version.load()) continue;
                b->generation=v;
                published.store(b.get());
                if(current) retired.push_back({std::move(current),epoch.load()});
                current=b;
                requested=b->cat->root;
                if(b->loaded) save=saveLocation;
                fallback=File();saveLocation=File();
                failed=false;done=v;ready=v;
            }
            if(save!=File()) {
                save.getParentDirectory().createDirectory();
                save.replaceWithText(b->cat->root.getFullPathName());
            }
        }
    }
public:
    std::atomic<int> progress{0},total{0};
    std::atomic<bool> failed{false};
    explicit Loader(Settings& s):Thread("CBdrums NCW"),settings(s) {startThread();}
    ~Loader() override {stopThread(-1);}
    File path() {ScopedLock guard(lock);return requested;}
    bool busy() const {return ready.load()!=version.load();}
    void load(File f,bool rescan=true,File save={},File alternate={}) {
        ScopedLock guard(lock);
        if(f==File()) return;
        KitSelection next;
        for(int p=0;p<Pieces;++p) next.models[p]=settings.model[p];
        next.full=settings.global[Full]>.5f;
        if(!rescan&&requested==f&&next==selection) return;
        if(rescan||requested!=f) {
            ++scanId;fallback=alternate;saveLocation=save;
        }
        selection=next;requested=f;total=0;progress=0;++version;notify();
    }
    std::shared_ptr<Bank> snapshot() {ScopedLock guard(lock);return current;}
    Bank* beginBlock() {
        ++epoch;
        return published.load();
    }
    void endBlock() {++epoch;}
};
}
