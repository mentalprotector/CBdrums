    using Scope=PresetScope;
    static String scopeName(Scope kind) {
        return StringArray{"Full","Kit","Mix","FX"}[int(kind)];
    }
    static File presetFolder(Scope kind) {
        return File::getSpecialLocation(File::userApplicationDataDirectory)
            .getChildFile("CBdrums/Presets").getChildFile(scopeName(kind));
    }
    File currentPreset[4];
    String presetNotice;
    double presetNoticeUntil=0;
    void presetFeedback(String action,const File& file) {
        presetNotice=action+" "+file.getFileNameWithoutExtension();
        presetNoticeUntil=Time::getMillisecondCounterHiRes()+2500;
        repaint();
    }
    void presetError(String message) {
        AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,"User Presets",message);
    }
    void capturePreset(XmlElement& xml,Scope kind) {
        xml.setAttribute("version",1);
        xml.setAttribute("scope",scopeName(kind));
        s.state(xml,false,kind);
        if(kind==Scope::Full||kind==Scope::Kit) engine.groups.save(xml);
        if(kind==Scope::Full||kind==Scope::FX) {
            auto path=engine.impulse().filename();
            xml.setAttribute("ir",File::isAbsolutePath(path)?File(path).getFileName():String());
            xml.setAttribute("convolution",int(engine.impulse().requested()));
        }
    }
    bool writePreset(const File& file,const XmlElement& xml) {
        if(file.getParentDirectory().createDirectory().wasOk()&&xml.writeTo(file)) return true;
        presetError("Could not save "+file.getFullPathName());
        return false;
    }
    void savePreset(Scope kind,File file,bool exporting) {
        if(file.exists()) {
            AlertWindow::showOkCancelBox(MessageBoxIconType::QuestionIcon,"Replace preset?",
                file.getFileName(),"Replace","Cancel",this,ModalCallbackFunction::create(
                [safe=Component::SafePointer<Editor>(this),kind,file,exporting](int ok) {
                    if(safe&&ok) safe->storePreset(kind,file,exporting);
                }));
        } else storePreset(kind,file,exporting);
    }
    void storePreset(Scope kind,const File& file,bool exporting) {
        XmlElement xml("CBdrumsPreset");
        capturePreset(xml,kind);
        if(!exporting&&xml.hasAttribute("ir")) xml.setAttribute("localIR",engine.impulse().filename());
        if(!writePreset(file,xml)) return;
        if(!exporting) currentPreset[int(kind)]=file;
        presetFeedback(exporting?"Exported":"Saved",file);
    }
    void namePreset(Scope kind) {
        auto* dialog=new AlertWindow("Save "+scopeName(kind)+" preset as",{},MessageBoxIconType::NoIcon,this);
        dialog->addTextEditor("name",currentPreset[int(kind)].getFileNameWithoutExtension(),"Name");
        dialog->addButton("Save",1,KeyPress(KeyPress::returnKey));
        dialog->addButton("Cancel",0,KeyPress(KeyPress::escapeKey));
        dialog->enterModalState(true,ModalCallbackFunction::create(
            [safe=Component::SafePointer<Editor>(this),dialog,kind](int ok) {
                if(!safe||!ok) return;
                auto name=dialog->getTextEditorContents("name").trim();
                if(name.isEmpty()||name!=File::createLegalFileName(name)||name.containsAnyOf("/\\:")||name.startsWithChar('.'))
                    return safe->presetError("Enter a file name without path separators or a leading dot.");
                safe->savePreset(kind,presetFolder(kind).getChildFile(name+".cbpreset"),false);
            }),true);
    }
    bool validPreset(const XmlElement& xml,Scope kind) {
        if(!xml.hasTagName("CBdrumsPreset")||xml.getIntAttribute("version")!=1||
           xml.getStringAttribute("scope")!=scopeName(kind)) return false;
        XmlElement schema("CBdrumsPreset");
        s.state(schema,false,kind);
        for(int i=0;i<schema.getNumAttributes();++i)
            if(!xml.hasAttribute(schema.getAttributeName(i))) return false;
        for(auto* row:schema.getChildIterator()) {
            auto* stored=xml.getChildByName(row->getTagName());
            if(!stored) return false;
            for(int i=0;i<row->getNumAttributes();++i) {
                auto key=row->getAttributeName(i);
                if(!stored->hasAttribute(key)) {
                    // Presets through 0.1.6 have one velocity spread and no sticking controls.
                    if(row->hasTagName("global") && key.getTrailingIntValue()>=Sticking) continue;
                    if(row->getTagName().startsWith("drum") && key=="v"+String(VelocityUp)) continue;
                    return false;
                }
                if(!std::isfinite(stored->getDoubleAttribute(key))) return false;
            }
        }
        return (kind!=Scope::Full&&kind!=Scope::FX)||(xml.hasAttribute("ir")&&xml.hasAttribute("convolution"));
    }
    void loadPreset(File file,bool importing,Scope kind) {
        auto xml=XmlDocument::parse(file);
        if(importing&&xml)
            for(auto k:{Scope::Full,Scope::Kit,Scope::Mix,Scope::FX})
                if(xml->getStringAttribute("scope")==scopeName(k)) kind=k;
        if(!xml||!validPreset(*xml,kind))
            return presetError("Invalid or incompatible CBdrums preset: "+file.getFileName());
        auto irName=xml->getStringAttribute("ir");
        if(irName.containsAnyOf("/\\:")||irName=="."||irName=="..") return presetError("Invalid impulse name.");
        File ir;
        if(irName.isNotEmpty()) {
            auto existing=importing?String():xml->getStringAttribute("localIR");
            if(File::isAbsolutePath(existing)&&File(existing).getFileName()==irName&&File(existing).existsAsFile())
                ir=File(existing);
            else if(file.getSiblingFile(irName).existsAsFile()) ir=file.getSiblingFile(irName);
            else ir=Impulse::findResponse(engine.loader.path(),irName,plugin.getSampleRate());
        }
        if(xml->getBoolAttribute("convolution")&&!ir.existsAsFile())
            return presetError("Missing impulse. Place "+irName+" next to the preset and try again.");
        if(importing&&file.getParentDirectory()!=presetFolder(kind)) {
            xml->removeAttribute("localIR");
            if(ir.existsAsFile()) xml->setAttribute("localIR",ir.getFullPathName());
            file=presetFolder(kind).getChildFile(file.withFileExtension(".cbpreset").getFileName()).getNonexistentSibling();
            if(!writePreset(file,*xml)) return;
        }
        s.state(*xml,true,kind);
        if(kind==Scope::Full||kind==Scope::Kit) {
            s.learn=-1;
            engine.groups.restore(*xml);
            if(engine.loader.path().isDirectory()) reload();
        }
        if(kind==Scope::Full||kind==Scope::FX)
            engine.impulse().select(ir.getFullPathName(),xml->getBoolAttribute("convolution"),s.strip[14]);
        currentPreset[int(kind)]=file;
        presetFeedback(importing?"Imported":"Loaded",file);
        changed();
    }
    void transferPreset(bool importing,Scope kind=Scope::Full) {
        auto dest=File::getSpecialLocation(File::userDocumentsDirectory);
        if(!importing) dest=dest.getChildFile(currentPreset[int(kind)].existsAsFile()?
            currentPreset[int(kind)].getFileName():scopeName(kind)+".cbpreset");
        picker=std::make_unique<FileChooser>(importing?String("Import and load preset"):"Export current "+scopeName(kind)+" preset",dest,"*.cbpreset");
        picker->launchAsync(FileBrowserComponent::canSelectFiles|
            (importing?FileBrowserComponent::openMode:FileBrowserComponent::saveMode),
            [safe=Component::SafePointer<Editor>(this),kind,importing](const FileChooser& chooser) {
                auto file=chooser.getResult();
                if(!safe||file==File()) return;
                if(importing) safe->loadPreset(file,true,kind);
                else {
                    if(!file.hasFileExtension("cbpreset")) file=file.getSiblingFile(file.getFileName()+".cbpreset");
                    safe->savePreset(kind,file,true);
                }
            });
    }
    void presetMenu() {
        auto style=popupStyle();
        PopupMenu root;
        root.setLookAndFeel(style.get());
        vector<Action> actions;
        auto add=[&](PopupMenu& m,String title,Action action,bool enabled=true) {
            actions.push_back(std::move(action));
            m.addItem(int(actions.size()),title,enabled);
        };
        for(auto kind:{Scope::Full,Scope::Kit,Scope::Mix,Scope::FX}) {
            PopupMenu list;
            list.setLookAndFeel(style.get());
            auto current=currentPreset[int(kind)];
            add(list,current.existsAsFile()?"Save "+current.getFileNameWithoutExtension():String("Save"),
                [this,kind,current]{if(current.existsAsFile()) savePreset(kind,current,false);else namePreset(kind);});
            add(list,"Save As...",[this,kind]{namePreset(kind);});
            add(list,"Export current...",[this,kind]{transferPreset(false,kind);});
            list.addSeparator();
            auto files=presetFolder(kind).findChildFiles(File::findFiles,false,"*.cbpreset");
            files.sort();
            if(files.isEmpty()) add(list,"No saved presets",{},false);
            for(auto file:files) add(list,file.getFileNameWithoutExtension(),[this,file,kind]{loadPreset(file,false,kind);});
            root.addSubMenu(scopeName(kind),list);
        }
        root.addSeparator();
        add(root,"Import and load...",[this]{transferPreset(true);});
        root.showMenuAsync(PopupMenu::Options().withTargetScreenArea(localAreaToGlobal(Box(165,4,105,21))),
            [safe=Component::SafePointer<Editor>(this),style,actions=std::move(actions)](int id){
                if(safe&&id>0&&id<=int(actions.size())) actions[id-1]();
            });
    }
