#pragma once
#include "Model.h"
namespace cbdrums {
// Build a complete convolution engine off the render thread. Retire the old
// engine on the worker, even when the host changes its sample rate.
class Impulse final : private Thread {
public:
    static File captures() {
        return File::getSpecialLocation(File::userMusicDirectory).getChildFile("CBdrums/Impulse Responses");
    }
    static String captureName(int hz,String profile) {return "CB_IR1 - "+profile+" - "+String(hz)+".wav";}
    static String profileOf(const String& file) {
        if(File::isAbsolutePath(file)) {
            auto name=File(file).getFileName();
            for(auto profile:{"Studio","Heavy Metal","Thump","Flat"})
                if(name==captureName(44100,profile)||name==captureName(48000,profile)) return profile;
        }
        return {};
    }
    static bool isCapture(const String& file) {return profileOf(file).isNotEmpty();}
    static File captureFor(File folder,double sr,String profile="Studio") {
        int hz=sr>=46050?48000:44100;
        auto preferred=folder.getChildFile(captureName(hz,profile));
        auto other=folder.getChildFile(captureName(hz==48000?44100:48000,profile));
        return !preferred.existsAsFile()&&other.existsAsFile()?other:preferred;
    }
private:
    using Convolver=dsp::Convolution;
    CriticalSection lock;
    String path;
    double rate=0;
    float size=100;
    bool normalize=true,enabled=false,ready=false;
    int revision=0;
    std::unique_ptr<Convolver> pending,current,retired;
    void schedule() {
        ++revision;
        ready=false;
        status=enabled&&path.isNotEmpty()?1:0;
        notify();
    }
    std::unique_ptr<Convolver> build(String& file,double sr,double scale,bool automatic,int job) {
        if(isCapture(file)) {
            auto local=captureFor(File(file).getParentDirectory(),sr,profileOf(file));
            if(local.existsAsFile()) file=local.getFullPathName();
        }
        auto stream=File::isAbsolutePath(file)?File(file).createInputStream():nullptr;
        if(!stream) return {};
        WavAudioFormat format;
        std::unique_ptr<AudioFormatReader> reader(format.createReaderFor(stream.release(),true));
        if(!reader||reader->sampleRate<=0||!reader->numChannels||reader->lengthInSamples<=0
            ||reader->lengthInSamples>reader->sampleRate*30) return {};
        AudioBuffer<float> data(int(std::min(2u,reader->numChannels)),int(reader->lengthInSamples));
        if(!reader->read(&data,0,data.getNumSamples(),0,true,true)) return {};
        {
            ScopedLock guard(lock);
            if(job!=revision||threadShouldExit()) return {};
        }
        // Keep the zero-latency head. Longer FFT partitions for the tail
        // use fewer input spectra without changing the processing block.
        auto next=std::make_unique<Convolver>(Convolver::NonUniform{512});
        next->loadImpulseResponse(std::move(data),reader->sampleRate/scale,Convolver::Stereo::yes,
            Convolver::Trim::no,automatic?Convolver::Normalise::yes:Convolver::Normalise::no);
        next->prepare({sr,128,2});
        return next;
    }
    void run() override {
        int last=0;
        while(!threadShouldExit()) {
            wait(100);
            String file;
            double sr,scale;
            bool automatic;
            {
                std::unique_ptr<Convolver> old,unused;
                ScopedLock guard(lock);
                old=std::move(retired);
                if(last==revision) continue;
                unused=std::move(pending);
                last=revision;
                if(!enabled||path.isEmpty()) {ready=true;continue;}
                if(rate<=0) continue;
                file=path;sr=rate;scale=size/100.;automatic=normalize;
            }
            std::unique_ptr<Convolver> next;
            try { next=build(file,sr,scale,automatic,last); }
            catch(...) { next.reset(); }
            ScopedLock guard(lock);
            if(last==revision) {
                pending=std::move(next);ready=true;
                if(pending) path=file;
                else status=3;
            }
        }
    }
public:
    std::atomic<int> status{0};
    Impulse():Thread("CBdrums IR") {startThread();}
    ~Impulse() override {stopThread(-1);}
    void prepare(double sr) {
        ScopedLock guard(lock);
        if(rate==sr) {
            if(current) current->reset();
            return;
        }
        rate=sr;active=false;schedule();
    }
    void select(String file,bool use,Param* master) {
        ScopedLock guard(lock);
        float newSize=master[IRSize];
        bool automatic=master[IRAuto]>.5f;
        if(enabled==use&&file==path&&size==newSize&&normalize==automatic&&status!=3) return;
        path=file;enabled=use;size=newSize;normalize=automatic;schedule();
    }
    String filename() {ScopedLock guard(lock);return path;}
    bool requested() {ScopedLock guard(lock);return enabled;}
    std::atomic<bool> active{false};
    Convolver* begin() {
        ScopedTryLock guard(lock);
        if(guard.isLocked()&&ready&&!retired) {
            retired=std::move(current);current=std::move(pending);ready=false;
            active=current!=nullptr;
            if(current) status=2;
        }
        return active?current.get():nullptr;
    }
};
}
