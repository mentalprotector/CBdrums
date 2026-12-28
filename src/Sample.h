#pragma once
#include "Model.h"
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
    // Every full block occupies 32 * width bytes, leaving five low
    // offset bits available for the encoded width (1..32).
    struct Block {
        size_t packed;
        size_t offset() const {return packed & ~size_t(31);}
        unsigned width() const {return unsigned(packed & 31)+1;}
    };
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
        size_t length=0;
        blocks.reserve((n+blockSize-1)/blockSize);
        for(size_t i=0;i<n;i+=blockSize) {
            size_t end=std::min(n,i+blockSize);
            uint32_t magnitude=0;
            for(size_t j=i;j<end;++j) magnitude|=uint32_t(src[j]^(src[j]>>31));
            unsigned width=1+std::bit_width(magnitude);
            // Two unaligned values must fit in 64 bits, including up to 7 leading bits.
            if(width>28) width=32;
            blocks.push_back({length | (width-1)});
            length+=((end-i)*width+7)/8;
        }
        // Unaligned reads fetch up to two adjacent samples in one word.
        static_assert(std::endian::native==std::endian::little);
        allocate(length+7);
        std::memset(data.get()+length,0,7);
        for(size_t i=0;i<n;i+=blockSize) {
            auto b=blocks[i/blockSize];
            auto* dst=data.get()+b.offset();
            unsigned width=b.width(),pending=0;
            uint64_t word=0,mask=(uint64_t(1)<<width)-1;
            for(size_t j=i;j<std::min(n,i+blockSize);++j) {
                word|=(uint64_t(src[j])&mask)<<pending;
                pending+=width;
                if(pending>=32) {
                    std::memcpy(dst,&word,4);
                    dst+=4;word>>=32;pending-=32;
                }
            }
            if(pending) std::memcpy(dst,&word,(pending+7)/8);
        }
        return true;
    }
    size_t size() const {return count;}
    // Fast path when the entire mono span, including its interpolation
    // neighbours, fits one packed block. No table lookup in the inner loop.
    struct Window {
        const uint8_t* start;
        unsigned width;
        float scale;
        uint64_t read(size_t pos) const noexcept {
            unsigned bit=unsigned(pos%blockSize)*width;
            uint64_t word;
            std::memcpy(&word,start+bit/8,8);
            return word>>(bit%8);
        }
        float unpack(uint64_t word) const noexcept {
            unsigned shift=32-width;
            return float(int32_t(uint32_t(word)<<shift)>>shift)*scale;
        }
        float interpolate(size_t pos,float frac) const noexcept {
            auto word=read(pos);
            float x=unpack(word),y=unpack(word>>width);
            return x+frac*(y-x);
        }
    };
    Window window(size_t pos,double limit) const noexcept {
        if(!scale||limit>=double((pos/blockSize+1)*blockSize)) return {};
        auto b=blocks[pos/blockSize];
        return {data.get()+b.offset(),b.width(),scale};
    }
    float operator[](size_t i) const noexcept {
        if(!scale) {
            float x;
            std::memcpy(&x,data.get()+4*i,4);
            return x;
        }
        auto b=blocks[i/blockSize];
        Window w{data.get()+b.offset(),b.width(),scale};
        return w.unpack(w.read(i));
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
}
