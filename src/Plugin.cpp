#include "Engine.h"

namespace cbdrums {
class Plugin final : public AudioProcessor {
    static BusesProperties buses() {
        BusesProperties list;
        list.addBus(false,"Master",AudioChannelSet::stereo(),true);
        for(int i=0;i<14;++i) list.addBus(false,channels[i],AudioChannelSet::stereo(),true);
        for(int i=1;i<=4;++i) list.addBus(false,"Aux "+String(i),AudioChannelSet::stereo(),true);
        return list;
    }
public:
    static File location() {
        return File::getSpecialLocation(File::userApplicationDataDirectory)
            .getChildFile("CBdrums").getChildFile("library-path.txt");
    }
    Engine engine;
    Plugin(): AudioProcessor(buses()) {
        auto path=location().loadFileAsString().trim();
        auto library=File::isAbsolutePath(path)?File(path):File();
       #if JUCE_WINDOWS || JUCE_MAC
        if(!library.isDirectory()) {
            auto installed=Impulse::installedLibrary();
            if(installed.getChildFile("Instruments").isDirectory()) library=installed;
        }
       #endif
        if(library!=File()) engine.loader.load(library);
    }
    void select(File root) {
        engine.loader.load(root,true,location());
    }
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        if(l.getMainOutputChannelSet()!=AudioChannelSet::stereo()) return false;
        for(auto& set:l.outputBuses) if(!set.isDisabled()&&set!=AudioChannelSet::stereo()) return false;
        return true;
    }
    const String getName() const override {return JucePlugin_Name;}
    bool acceptsMidi() const override {return true;}
    bool producesMidi() const override {return false;}
    bool isMidiEffect() const override {return false;}
    double getTailLengthSeconds() const override {return 15;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override {return {};}
    void changeProgramName(int,const String&) override {}
    bool hasEditor() const override {return true;}
    AudioProcessorEditor* createEditor() override;
    void prepareToPlay(double rate,int) override {engine.prepare(rate);}
    void releaseResources() override {engine.silence();}
    void processBlock(AudioBuffer<float>& buffer,MidiBuffer& midi) override {
        ScopedNoDenormals denormals;
        buffer.clear();
        Mixer::Outputs outputs{};
        for(int i=0;i<19;++i) {
            if(getChannelCountOfBus(false,i)!=2) continue;
            auto bus=getBusBuffer(buffer,false,i);
            outputs[i]={bus.getWritePointer(0),bus.getWritePointer(1)};
        }
        engine.render(outputs,buffer.getNumSamples(),midi);
    }
    void getStateInformation(MemoryBlock& data) override {
        XmlElement xml("CBdrums");
        xml.setAttribute("version",1);
        xml.setAttribute("path",engine.loader.path().getFullPathName());
        engine.s.state(xml,false);
        engine.groups.save(xml);
        xml.setAttribute("irFile",engine.impulse().filename());
        xml.setAttribute("convolution",engine.impulse().requested());
        copyXmlToBinary(xml,data);
    }
    void setStateInformation(const void* data,int bytes) override {
        auto xml=getXmlFromBinary(data,bytes);
        if(!xml||!xml->hasTagName("CBdrums")||xml->getIntAttribute("version")!=1) return;
        engine.s.state(*xml,true);
        engine.groups.restore(*xml);
        auto path=xml->getStringAttribute("path");
        auto previous=engine.loader.path();
        auto root=File::isAbsolutePath(path)?File(path):previous;
        engine.loader.load(root,false,{},previous);
        auto ir=xml->getStringAttribute("irFile");
        if(Impulse::isCapture(ir)&&(!File::isAbsolutePath(ir)||!File(ir).existsAsFile())) {
            auto profile=Impulse::profileOf(ir);
            auto file=Impulse::factoryResponse(root,getSampleRate(),profile);
            if(!file.existsAsFile()&&previous!=root)
                file=Impulse::factoryResponse(previous,getSampleRate(),profile);
            if(file.existsAsFile()) ir=file.getFullPathName();
        }
        engine.impulse().select(ir,xml->getBoolAttribute("convolution"),engine.s.strip[14]);
    }
};
}
#include "Editor.h"
juce::AudioProcessorEditor* cbdrums::Plugin::createEditor() {return new Editor(*this);}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {return new cbdrums::Plugin();}
