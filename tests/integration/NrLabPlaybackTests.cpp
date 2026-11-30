#include "veyra/engine/EngineController.h"
#include "veyra/Log.h"
#include "veyra/ui/QmlPlayerBridge.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>

using namespace std::chrono_literals;
using veyra::engine::TransportState;

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    const auto args=app.arguments();
    const bool colorMatrix=args.size()==4&&args[3]==QStringLiteral("--color-order");
    if((args.size()!=3&&!colorMatrix)||!QDir().mkpath(args[2]))return 2;
    const auto output=std::filesystem::path(args[2].toStdWString());
    veyra::Logger::instance().openFile((output/L"preview-engine.log").wstring());
    veyra::Logger::instance().setConsoleEnabled(false);
    const auto window=CreateWindowExW(0,L"STATIC",L"Veyra NR playback test",WS_POPUP,
        0,0,960,540,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!window)return 2;
    int failures=0;
    {
        veyra::engine::EngineController engine;
        const auto profile=output/L"profile";
        std::filesystem::create_directories(profile);
        veyra::ui::QmlPlayerBridge bridge(engine,profile);
        if(!bridge.setPreference(QStringLiteral("screenshotDir"),args[2]))return 2;
        QObject::connect(&bridge,&veyra::ui::QmlPlayerBridge::notice,[](const QString& message,bool error){
            if(error)std::cerr<<message.toUtf8().constData()<<'\n';
        });
        bridge.attachVideoWindow(qulonglong(reinterpret_cast<uintptr_t>(window)));
        engine.setVolume(0,true);
        const auto wait=[&](auto condition) {
            const auto deadline=std::chrono::steady_clock::now()+18s;
            do {
                app.processEvents();
                const auto snapshot=engine.snapshot();
                if(snapshot.failed)return false;
                if(condition(snapshot))return true;
                std::this_thread::sleep_for(5ms);
            } while(std::chrono::steady_clock::now()<deadline);
            return false;
        };
        const auto check=[&](bool ok,const char* label) {
            std::cout<<(ok?"PASS ":"FAIL ")<<label<<std::endl;
            failures+=!ok;
            return ok;
        };
        const auto screenshot=[&](const wchar_t* name) {
            const auto path=output/name;
            engine.saveFrame(path.wstring());
            if(!wait([&](const auto& s){return s.savedFramePath==path.wstring();}))return QImage{};
            return QImage(QString::fromStdWString(path.wstring()));
        };
        const bool capture=args[1].startsWith(QStringLiteral("capture:"))||args[1].startsWith(QStringLiteral("capture2:"));
        if(colorMatrix){
            bridge.setNrEnabled(true);
            bridge.setColorEnabled(true);
            bridge.setNrMotionSource(0);
            bridge.openPath(args[1]);
            if(check(wait([](const auto& s){return s.frames>=4&&s.nrActive&&s.transport==TransportState::Playing;}),
                     "real NR graph renders the color-order fixture")){
                bridge.togglePlayPause();
                check(wait([&](const auto& s){return s.transport==TransportState::Paused&&bridge.paused();}),"hold the color-order source frame");
                const auto position=engine.snapshot().position;
                struct GradeControl {const char* name;double value;};
                constexpr std::array controls{
                    GradeControl{"exposure",.65},GradeControl{"temperature",60},GradeControl{"tint",55},
                    GradeControl{"contrast",65},GradeControl{"highlights",68},GradeControl{"shadows",60},
                    GradeControl{"whites",-50},GradeControl{"blacks",50},GradeControl{"vibrance",55},
                    GradeControl{"saturation",-60}};
                std::array<QImage,controls.size()> before;
                QImage neutralBefore;
                for(const bool after:{false,true}){
                    check(bridge.setColourAfterNr(after)&&wait([&](const auto& s){return !s.applying&&s.applied.color.afterNr==after;}),
                          after?"move the grade after actual NR":"place the grade before actual NR");
                    // Use the same cached-frame re-render for the neutral and edited
                    // shots so the baseline does not retain the playing NR history.
                    const auto refresh=engine.snapshot().pausedFrameRefreshes;
                    const auto exposure=QStringLiteral("exposure");
                    check(bridge.setColourParameter(exposure,.125)&&wait([&](const auto& s){
                              return s.applied.color.exposure==.125f&&s.pausedFrameRefreshes>refresh;
                          })&&bridge.resetColourParameter(exposure),"re-render the neutral sample with the same pause history");
                    const auto baseline=screenshot(after?L"color-after-neutral.png":L"color-before-neutral.png");
                    check(!baseline.isNull(),"save neutral comparison");
                    if(after)check(baseline==neutralBefore,"neutral grade placement gives the same frozen output");
                    else neutralBefore=baseline;
                    for(size_t i=0;i<controls.size();++i){
                        const auto& control=controls[i];
                        const auto key=QString::fromLatin1(control.name);
                        const std::wstring name=(key+(after?QStringLiteral("-after.png"):QStringLiteral("-before.png"))).toStdWString();
                        const auto accepted=bridge.setColourParameter(key,control.value);
                        const auto image=screenshot(name.c_str());
                        const std::string label=std::string(control.name)+(after?" changes pixels after NR":" changes pixels before NR");
                        check(accepted&&!image.isNull()&&image.size()==baseline.size()&&image!=baseline&&
                                  engine.snapshot().position==position,label.c_str());
                        if(after){
                            const std::string orderLabel=std::string(control.name)+" produces different pixels on the two sides of NR";
                            check(!before[i].isNull()&&image!=before[i],orderLabel.c_str());
                        }else before[i]=image;
                        if(!check(bridge.resetColourParameter(key),"reset the tested color uniform"))break;
                    }
                }
            }
        }else if(capture){
            using namespace veyra::engine;
            EnhancementSettings settings;
            settings.nr=true;
            settings.nrPolicy=veyra::pipeline::NrSizePolicy::P720;
            settings.residual.fineTune.enabled=true;
            settings.residual.fineTune.maxBrighten=.2f;
            settings.nrModelLab.set(445,.95f,1);
            settings.nrModelLab.setEnabled(veyra::ngx::NrWeightModel::B,true);
            engine.open(window,args[1].toStdWString(),PlayerOptions::from(settings));
            // The source-rate requirement has its own direct driver test. This
            // smoke checks the enhancement and settings transaction on real input.
            if(check(wait([](const auto& s){return s.capture&&s.sourceWidth==3840&&s.sourceHeight==2160&&
                s.nrActive&&s.nrEvaluated>=12&&s.nrModelLabModels==2;}),"physical 4K capture evaluates tuned model B")){
                const auto first=engine.snapshot();
                std::cout<<"CAPTURE_LAB frames="<<first.frames<<" evaluations="<<first.nrEvaluated<<" fps="<<first.fps
                    <<" flow="<<first.metrics.resolution.flow.width<<'x'<<first.metrics.resolution.flow.height<<std::endl;
                auto stock=first.applied;
                stock.nrModelLab.setEnabled(veyra::ngx::NrWeightModel::B,false);
                check(engine.requestSettings(stock)&&wait([&](const auto& s){return s.capture&&!s.applying&&s.nrActive&&
                    s.nrModelLabModels==0&&s.frames>first.frames+8;}),"capture continues with B stock after a live weight change");
            }
        }else if(QFileInfo(args[1]).suffix().compare(QStringLiteral("png"),Qt::CaseInsensitive)==0){
            using namespace veyra::engine;
            const QImage source(args[1]);
            if(!check(!source.isNull(),"load the still-image fixture"))return 1;
            const bool tiled=quint64(source.width())*source.height()>16777216;
            EnhancementSettings settings;
            settings.nr=true;
            settings.nrMotion=MotionSource::Zero;
            settings.nrModelLab.set(445,.82f,1);
            settings.nrModelLab.setEnabled(veyra::ngx::NrWeightModel::B,true);
            settings.color.enabled=true;
            const ChainRuntimeOrder beforeNr{{EffectType::Color,EffectType::NrEnhance,EffectType::FrameGeneration},3};
            const ChainRuntimeOrder afterNr{{EffectType::NrEnhance,EffectType::Color,EffectType::FrameGeneration},3};
            engine.open(window,args[1].toStdWString(),PlayerOptions::from(settings,beforeNr));
            if(check(wait([&](const auto& s){return s.image&&s.nrEvaluated>=(tiled?2u:1u)&&s.nrModelLabModels==2;}),
                     tiled?"full-size still image runs tuned B across its tiles":"ordinary still image evaluates tuned B")){
                const auto initial=engine.snapshot().applied;
                const auto baseline=screenshot(L"tiled-baseline.png");
                check(!baseline.isNull()&&baseline.size()==source.size(),"save the original full-size result");
                auto brighter=initial;
                brighter.color.exposure=.65f;
                uint64_t uniformRevision=0;
                check(engine.requestSettings(brighter,beforeNr,&uniformRevision)&&uniformRevision==initial.revision,
                      "submit a color uniform at the current graph revision");
                const auto grade=screenshot(L"tiled-grade.png");
                const auto graded=engine.snapshot();
                check(!grade.isNull()&&grade.size()==baseline.size()&&grade!=baseline&&
                          !graded.applying&&graded.applied.color.exposure==.65f&&graded.applied.revision==uniformRevision,
                      "immediate save contains the new color uniform at the same revision");
                uint64_t topologyRevision=0;
                check(engine.requestSettings(brighter,afterNr,&topologyRevision)&&topologyRevision>uniformRevision,
                      "submit only a change in color and NR node order");
                const auto reordered=screenshot(L"tiled-reordered.png");
                const auto ordered=engine.snapshot();
                check(!reordered.isNull()&&reordered.size()==grade.size()&&reordered!=grade&&
                          !ordered.applying&&ordered.applied.revision==topologyRevision,
                      "immediate save contains the result of the new node order");
                auto clamped=ordered.applied;
                clamped.residual.fineTune.enabled=true;
                clamped.residual.fineTune.maxBrighten=.03f;
                clamped.residual.fineTune.maxDarken=.03f;
                uint64_t fineRevision=0;
                check(engine.requestSettings(clamped,afterNr,&fineRevision)&&fineRevision==topologyRevision,
                      "submit NR fine-tune limits as uniforms");
                const auto fine=screenshot(L"tiled-fine-tune.png");
                check(!fine.isNull()&&fine.size()==reordered.size()&&fine!=reordered&&
                          engine.snapshot().applied.residual.fineTune.maxBrighten==.03f,
                      "full-size save uses the updated NR limits");
                if(!tiled){
                    clamped.multiplier=2;
                    check(engine.requestSettings(clamped,afterNr),"submit a video recipe while the image stays open");
                    const auto imageFromVideoRecipe=screenshot(L"still-from-video-recipe.png");
                    check(!fine.isNull()&&imageFromVideoRecipe==fine&&engine.snapshot().applied.multiplier==1,
                          "saving the still image uses the effective image recipe with FG disabled");
                }
            }
        }else{
        bridge.setNrEnabled(true);
        bridge.setColorEnabled(true);
        bridge.setNrMotionSource(0);
        const int first=bridge.nrLayers().value(0).toMap().value("index",-1).toInt();
        const int second=bridge.duplicateNrLayer(first);
        const bool setup=check(second>=0&&bridge.setNrLayerParameter(second,QStringLiteral("performance"),0)&&
            bridge.nrModelLabAxes(first,2).size()==86&&bridge.nrModelLabAxes(second,1).size()==168,
            "real QML bridge exposes all B and A axes on the selected layers");
        if(setup){
            bridge.openPath(args[1]);
            if(check(wait([](const auto& s){return s.frames>=4&&s.nrActive&&s.transport==TransportState::Playing;}),
                "normal file playback evaluates both stock layers")) {
                bridge.togglePlayPause();
                check(wait([&](const auto& s){return s.transport==TransportState::Paused&&bridge.paused();}),"pause a real video frame");
                const auto position=engine.snapshot().position;
                const auto stock=screenshot(L"preview-stock.png");
                check(!stock.isNull(),"save a stock same-frame image");
                const bool configured=bridge.setNrModelLabAxis(second,1,152,.90)&&bridge.setNrModelLabAxis(first,2,445,.92)&&
                    bridge.setNrModelLabEnabled(second,1,true)&&bridge.setNrModelLabEnabled(first,2,true);
                check(configured&&wait([](const auto& s){return !s.applying&&s.nrModelLabModels==3;}),
                    "both edited models reach real feature evaluation while paused");
                const auto edited=screenshot(L"preview-edited.png");
                check(!edited.isNull()&&edited.size()==stock.size()&&edited!=stock&&engine.snapshot().position==position,
                    "edited and stock outputs differ on the same source position");
                check(bridge.setNrLabPreviewMode(2,first,2)&&wait([](const auto& s){return !s.applying&&s.nrModelLabModels==1;}),
                    "previous B recipe keeps the edited A layer and restores stock B");
                const auto previous=screenshot(L"preview-previous.png");
                check(!previous.isNull()&&previous!=edited&&engine.snapshot().position==position,
                    "previous recipe renders a different output on the same frame");
                check(bridge.setNrLabPreviewMode(1,first,2)&&wait([](const auto& s){return !s.applying&&s.applied.activeNrLayerCount()==1&&s.nrModelLabModels==2;}),
                    "quick preview evaluates only the selected first layer B");
                check(bridge.setNrLabPreviewMode(1,second,1)&&wait([](const auto& s){return !s.applying&&s.applied.activeNrLayerCount()==1&&s.nrModelLabModels==1;}),
                    "quick preview evaluates only the selected second layer A");
                check(bridge.takeScreenshot()&&wait([&](const auto& s){return bridge.nrLabPreviewMode()==0&&
                    !bridge.lastScreenshot().isEmpty()&&!s.applying&&s.nrModelLabModels==3;}),
                    "the screenshot action restores the complete recipe and waits for its actual frame");
                const QImage full(bridge.lastScreenshot());
                check(!full.isNull()&&full==edited&&engine.snapshot().position==position,
                    "screenshot pixels agree with the full recipe at the frozen position");
                const auto colorRevision=engine.snapshot().applied.revision;
                check(bridge.setColourParameter(QStringLiteral("exposure"),.65),"adjust paused color without closing the video");
                const auto graded=screenshot(L"preview-graded.png");
                check(!graded.isNull()&&graded.size()==full.size()&&graded!=full&&engine.snapshot().position==position&&
                          engine.snapshot().applied.revision==colorRevision,
                    "immediate paused save includes a uniform edit at the same graph revision");
                bridge.setNrLayerParameter(first,QStringLiteral("fine.enabled"),1);
                bridge.setNrLayerParameter(first,QStringLiteral("fine.maxBrighten"),.1);
                check(wait([](const auto& s){return !s.applying&&s.applied.nrLayers[0].residual.fineTune.maxBrighten==.1f;}),
                    "fine-tune edits apply to the paused frame through the normal bridge");
                const auto good=engine.snapshot().applied;
                auto invalid=good;
                invalid.nrModelLab.set(152,-1.f,1.f);
                uint64_t rejected=0;
                check(engine.requestSettings(invalid,std::nullopt,&rejected)&&wait([&](const auto& s){
                    return s.rejectedRevision==rejected&&!s.applying&&s.desired.nrModelLab==good.nrModelLab&&s.nrActive;
                }),"an invalid candidate preserves the last working weights and the playback session");
            }
        }
        }
        bridge.stopPlayback();
        check(wait([&](const auto&){return engine.idle();}),"stop and release active edited NR");
    }
    DestroyWindow(window);
    return failures?1:0;
}
