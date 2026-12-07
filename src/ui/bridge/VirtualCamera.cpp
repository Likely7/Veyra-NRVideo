// Virtual camera controls; pixels and device lifetime are owned by the engine.
#include "../QmlPlayerBridge_p.h"
#include "veyra/ui/UiLanguage.h"
#include "veyra/Log.h"
#include <exception>
namespace veyra::ui {
namespace {
template<class Action>
void cameraAction(QmlPlayerBridge& bridge,Action&& action){
    try{action();return;}
    catch(const std::exception& e){log::error("virtual-camera",e.what());}
    catch(...){log::error("virtual-camera","unknown camera action failure");}
    emit bridge.notice(QmlPlayerBridge::tr("虚拟摄像机操作失败，请查看日志"),true);
}
}
bool QmlPlayerBridge::virtualCameraEnabled()const{return impl_->virtualCameraState.value("active").toBool();}
QVariantMap QmlPlayerBridge::virtualCameraState()const{return impl_->virtualCameraState;}
int QmlPlayerBridge::virtualCameraFps()const{
    // 0 (the default): the camera follows the rate its consumer negotiated; 30/60/120 cap it.
    const int n=impl_->prefInt("virtualCameraFps",0);return n==30||n==60||n==120?n:0;
}
void QmlPlayerBridge::setVirtualCameraEnabled(bool enabled){
    cameraAction(*this,[&]{
        std::wstring error;
        const bool before=virtualCameraEnabled();
        const auto previousError=impl_->virtualCameraState.value("error").toString();
        if(enabled)impl_->engine.setVirtualCameraIncludeOverlays(impl_->prefBool("virtualCameraSubtitles",false));
        if(impl_->engine.setVirtualCamera(enabled,uint32_t(virtualCameraFps()),error)){
            if(enabled&&!before)emit notice(tr("虚拟摄像机已启用，在直播软件中选择 Veyra Virtual Camera"),false);
            pollVirtualCamera();
            if(!enabled||!virtualCameraEnabled()){
                impl_->captureSubtitleRasterizer.clearCache();
                if(impl_->engine.captureOverlays().subtitles.serial()!=0)
                    impl_->engine.captureOverlays().subtitles.publish({});
                if(!impl_->activeRecordingHudMailbox)impl_->recordingHud.reset();
                if(impl_->engine.captureOverlays().gameSubHud.serial()!=0)
                    impl_->engine.captureOverlays().gameSubHud.publish({});
                updateGameSubGpuPriorityCap();
            }else{
                drawSubtitleOverlay();
            }
        }else{
            pollVirtualCamera();
            if(!virtualCameraEnabled()){
                impl_->captureSubtitleRasterizer.clearCache();
                if(impl_->engine.captureOverlays().subtitles.serial()!=0)
                    impl_->engine.captureOverlays().subtitles.publish({});
                if(!impl_->activeRecordingHudMailbox)impl_->recordingHud.reset();
                if(impl_->engine.captureOverlays().gameSubHud.serial()!=0)
                    impl_->engine.captureOverlays().gameSubHud.publish({});
                updateGameSubGpuPriorityCap();
            }
            if(!error.empty()){
                const auto translated=i18n::text(error);
                if(previousError==translated||!impl_->virtualCameraState.value("failed").toBool()||
                   impl_->virtualCameraState.value("error").toString()!=translated)
                    emit notice(translated,true);
            }
        }
    });
}
void QmlPlayerBridge::uninstallVirtualCamera(){
    cameraAction(*this,[&]{
        std::wstring error;
        const auto previousError=impl_->virtualCameraState.value("setupError").toString();
        if(!impl_->engine.uninstallVirtualCamera(error)){
            pollVirtualCamera();
            const auto translated=i18n::text(error);
            if(previousError==translated||impl_->virtualCameraState.value("setupError").toString()!=translated)
                emit notice(translated,true);
        }else{
            if(!impl_->engine.virtualCameraSnapshot().installing)emit notice(tr("已卸载当前用户的 Veyra 虚拟摄像机"),false);
            pollVirtualCamera();
        }
    });
}
void QmlPlayerBridge::installVirtualCamera(){
    cameraAction(*this,[&]{
        std::wstring error;
        const auto previousError=impl_->virtualCameraState.value("setupError").toString();
        if(!impl_->engine.installVirtualCamera(error)){
            pollVirtualCamera();
            const auto translated=i18n::text(error);
            if(previousError==translated||impl_->virtualCameraState.value("setupError").toString()!=translated)
                emit notice(translated,true);
        }else{
            emit notice(tr("请在 Windows 弹窗中确认管理员安装"),false);
            pollVirtualCamera();
        }
    });
}
void QmlPlayerBridge::pollVirtualCamera(){
    cameraAction(*this,[&]{
        const auto s=impl_->engine.virtualCameraSnapshot();
        auto& i=*impl_;
        if(i.hasLastVirtualCam &&
           s.active==i.lastVcActive && s.installed==i.lastVcInstalled && s.failed==i.lastVcFailed &&
           s.systemInstalled==i.lastVcSysInstalled && s.installing==i.lastVcInstalling &&
           s.systemOutdated==i.lastVcOutdated && s.width==i.lastVcW && s.height==i.lastVcH &&
           s.fpsLimit==i.lastVcFpsLim && s.processingWidth==i.lastVcProcW && s.processingHeight==i.lastVcProcH &&
           s.consumerFps==i.lastVcConsFps && s.presentedFps==i.lastVcPresFps &&
           s.frames==i.lastVcFrames && s.dropped==i.lastVcDropped &&
           s.error==i.lastVcError && s.setupError==i.lastVcSetupError) return;
        i.hasLastVirtualCam=true;
        i.lastVcActive=s.active; i.lastVcInstalled=s.installed; i.lastVcFailed=s.failed;
        i.lastVcSysInstalled=s.systemInstalled; i.lastVcInstalling=s.installing;
        i.lastVcOutdated=s.systemOutdated; i.lastVcW=s.width; i.lastVcH=s.height;
        i.lastVcFpsLim=s.fpsLimit; i.lastVcProcW=s.processingWidth; i.lastVcProcH=s.processingHeight;
        i.lastVcConsFps=s.consumerFps; i.lastVcPresFps=s.presentedFps;
        i.lastVcFrames=s.frames; i.lastVcDropped=s.dropped;
        i.lastVcError=s.error; i.lastVcSetupError=s.setupError;
        QVariantMap state{{"active",s.active},{"installed",s.installed},{"failed",s.failed},
            {"systemInstalled",s.systemInstalled},{"installing",s.installing},
            {"width",s.width},{"height",s.height},{"fpsLimit",s.fpsLimit},{"consumerFps",s.consumerFps},
            {"presentedFps",s.presentedFps},{"systemOutdated",s.systemOutdated},
            {"processingWidth",s.processingWidth},{"processingHeight",s.processingHeight},
            {"frames",QVariant::fromValue(qulonglong(s.frames))},{"dropped",QVariant::fromValue(qulonglong(s.dropped))},
            {"error",s.error.empty()?QString():i18n::text(s.error)},
            {"setupError",s.setupError.empty()?QString():i18n::text(s.setupError)}};
        if(state==impl_->virtualCameraState)return;
        const auto old=impl_->virtualCameraState;impl_->virtualCameraState=state;
        if(old.value("active").toBool()&&!s.active){
            impl_->captureSubtitleRasterizer.clearCache();
            if(impl_->engine.captureOverlays().subtitles.serial()!=0)
                impl_->engine.captureOverlays().subtitles.publish({});
            if(!impl_->activeRecordingHudMailbox)impl_->recordingHud.reset();
            if(impl_->engine.captureOverlays().gameSubHud.serial()!=0)
                impl_->engine.captureOverlays().gameSubHud.publish({});
            updateGameSubGpuPriorityCap();
        }
        emit virtualCameraChanged();
        if(s.failed&&!s.error.empty()&&old.value("error")!=state.value("error"))emit notice(state.value("error").toString(),true);
        if(!s.setupError.empty()&&old.value("setupError")!=state.value("setupError"))emit notice(state.value("setupError").toString(),true);
        if(old.value("installing").toBool()&&!s.installing&&s.setupError.empty())
            emit notice(s.systemInstalled?tr("摄像机组件已安装，请刷新或重新打开直播软件"):tr("虚拟摄像机设备已卸载"),false);
    });
}
}
