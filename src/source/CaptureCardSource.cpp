#include "veyra/source/CaptureCardSource.h"
#include "veyra/source/CaptureStartFallback.h"
#include "veyra/sink/AudioGain.h"
#include "veyra/source/DeckLinkCapture.h"
#include "veyra/source/CaptureFrameRate.h"
#include "veyra/source/WasapiAudioInput.h"
#include "veyra/source/CaptureTiming.h"
#include "veyra/source/CaptureMediaType.h"
#include "veyra/source/DirectShowCaptureSetup.h"
#include "veyra/source/CaptureSignalProbe.h"
#include "veyra/pipeline/CaptureUploadFrame.h"
#include "veyra/source/NativeCaptureSink.h"
#include "veyra/source/CaptureDriverCadence.h"
#include <unordered_set>
#include <avrt.h>
#include "veyra/source/CaptureBuffer.h"
#include "veyra/source/CaptureFormatRank.h"
#include "veyra/source/CaptureFrameIntervals.h"
#include "veyra/source/DirectShowFormatDiscovery.h"
#include "veyra/source/CaptureCodec.h"
#include "veyra/source/CaptureCompressedDecoder.h"
#include "veyra/source/AverMediaAudioSwitch.h"
#include "veyra/source/AverMediaVendorAudio.h"
#include "veyra/source/CaptureAudioDeliveryPolicy.h"
#include "veyra/source/ElgatoHdrControl.h"
#include "veyra/pipeline/ColorMetadata.h"
#include "veyra/FileIdentity.h"
#include "veyra/Log.h"
#include "veyra/sink/AudioFormat.h"
#include "veyra/sink/BitstreamAudio.h"
#include "veyra/sink/BitstreamAudioSink.h"
#include "veyra/sink/HdmiBitstreamOutput.h"
#include <windows.h>
#include <cfgmgr32.h>
#include <tlhelp32.h>
#include <dshow.h>
#include <dvdmedia.h>
#include <ks.h>
#include <ksmedia.h>
#include <d3d12.h>
#include <wrl/client.h>
extern "C" {
#include <libavcodec/avcodec.h>
}
#include <vector>
#include <algorithm>
#include <deque>
#include <thread>
#include <array>
#include <cstdint>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <optional>
#include <format>
#include <chrono>
#include "veyra/source/CaptureAudioClock.h"
#include <cmath>
#include <cwctype>
#include <string_view>
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
}
#include "veyra/source/MagewellCapture.h"
namespace veyra::source {
using Microsoft::WRL::ComPtr;

namespace {
class CaptureInterfaceMonitor {
public:
    ~CaptureInterfaceMonitor() { stop(); }

    void watch(std::wstring path) {
        constexpr std::wstring_view monikerPrefix = L"@device:pnp:";
        if (path.starts_with(monikerPrefix)) path.erase(0, monikerPrefix.size());
        if (path == path_) return;
        stop();
        const auto begin = path.find(L"#{");
        if (!path.starts_with(L"\\\\?\\") || begin == std::wstring::npos) return;
        const auto end = path.find(L'}', begin + 2);
        if (end == std::wstring::npos) return;
        CM_NOTIFY_FILTER filter{};
        filter.cbSize = sizeof(filter);
        filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
        if (FAILED(CLSIDFromString(path.substr(begin + 1, end - begin).c_str(),
                                   &filter.u.DeviceInterface.ClassGuid))) return;
        path_ = std::move(path);
        const CONFIGRET result = CM_Register_Notification(&filter, this, notify, &registration_);
        if (result != CR_SUCCESS) {
            registration_ = nullptr;
            path_.clear();
            log::warn("capture-pnp", std::format("register interface notification result=0x{:X}", result));
        }
    }

    void flush() {
        writeEvent("arrived", arrival_);
        writeEvent("removed", removal_);
    }

private:
    HCMNOTIFICATION registration_ = nullptr;
    std::wstring path_;
    std::atomic<int64_t> arrival_{}, removal_{};

    static DWORD CALLBACK notify(HCMNOTIFICATION, void* context, CM_NOTIFY_ACTION action,
                                 CM_NOTIFY_EVENT_DATA* event, DWORD) noexcept {
        auto& self = *static_cast<CaptureInterfaceMonitor*>(context);
        if ((action != CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL &&
             action != CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL) ||
            event->FilterType != CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE ||
            _wcsicmp(self.path_.c_str(), event->u.DeviceInterface.SymbolicLink) != 0) return ERROR_SUCCESS;
        // The PnP thread performs no IO. Preserve the callback time even if
        // the owner is inside a driver call and cannot write the log yet.
        const auto elapsed = std::chrono::system_clock::now().time_since_epoch();
        const auto unixUs = std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
        auto& target = action == CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL ? self.arrival_ : self.removal_;
        target.store(unixUs, std::memory_order_relaxed);
        return ERROR_SUCCESS;
    }

    static void writeEvent(const char* action, std::atomic<int64_t>& time) {
        if (time.load(std::memory_order_relaxed) == 0) return;
        const auto unixUs = time.exchange(0, std::memory_order_relaxed);
        log::info("capture-pnp", std::format("interface={} eventUnixUs={}", action, unixUs));
    }

    void stop() {
        if (registration_) CM_Unregister_Notification(registration_);
        registration_ = nullptr;
        flush();
        path_.clear();
    }
};

DWORD otherVeyraPid() {
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;
    const DWORD self = GetCurrentProcessId();
    DWORD pid = 0;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry)) {
        // Skip our own worker subprocesses. Existence of another process only
        // makes contention possible. The device reservation verifies ownership.
        if (entry.th32ProcessID != self && entry.th32ParentProcessID != self
            && _wcsicmp(entry.szExeFile, L"veyra_qml_ui.exe") == 0) {
            pid = entry.th32ProcessID;
            break;
        }
    }
    CloseHandle(snapshot);
    return pid;
}
}

bool isCaptureDisconnect(long code) {
    return code == HRESULT_FROM_WIN32(ERROR_NO_SUCH_DEVICE)
        || code == HRESULT_FROM_WIN32(ERROR_GEN_FAILURE)
        || code == HRESULT_FROM_WIN32(ERROR_OPERATION_ABORTED);
}

std::wstring captureFailureAdvice(long code) {
    if (isCaptureDisconnect(code)) {
        return L"采集卡可能已断开或 USB 连接不稳定。请直连电脑的 USB 3 接口，避开扩展坞和延长线，尝试换线。笔记本请接上电源，也可检查 USB 选择性暂停设置。若问题仍在，请用厂商软件或 OBS 对照。";
    }
    switch (code) {
    case HRESULT_FROM_WIN32(ERROR_NO_SYSTEM_RESOURCES):
        if (const auto pid = otherVeyraPid())
            return std::format(L"驱动报告系统资源不足。另一个 Veyra（PID {}）可能正在使用采集卡，请关闭后重试。", pid);
        return L"驱动报告系统资源不足。请退出 OBS、Windows 相机或采集卡厂商软件后重试，并检查设备连接和驱动。";
    case HRESULT_FROM_WIN32(ERROR_BUSY):
        if (const auto pid = otherVeyraPid())
            return std::format(L"设备当前忙。另一个 Veyra（PID {}）可能正在使用采集卡，请关闭后重试。", pid);
        return L"设备当前忙。请关闭可能正在采集的应用后重试。";
    case HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION):
        return L"设备当前忙。请关闭可能正在采集的应用后重试。";
    case E_ACCESSDENIED:
        return L"访问被拒绝。请在 Windows 隐私设置中允许桌面应用访问摄像头和麦克风。";
    case VFW_E_INVALIDMEDIATYPE:
    case VFW_E_NO_ACCEPTABLE_TYPES:
    case VFW_E_CANNOT_CONNECT:
    case VFW_E_TYPE_NOT_ACCEPTED:
        return L"驱动无法连接所选格式。请刷新并选择与输入信号匹配的采集格式。";
    case VFW_E_NOT_FOUND:
    case HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED):
        return L"找不到所选设备。请检查连接并刷新采集设备列表。";
    default:
        return L"请检查设备连接与驱动，重试后查看诊断日志。";
    }
}

void CaptureCardSource::clearFailure() {
    error_.clear();
    lastFailureCode_ = 0;
    deviceRemoved_ = false;
    noVideoAfterRun_ = false;
}

void CaptureCardSource::setFailure(const wchar_t* stage, long code) {
    lastFailureCode_ = code;
    error_ = std::format(L"采集失败（{}，0x{:08X}）。{}", stage, uint32_t(code), captureFailureAdvice(code));
}

class CaptureCardSource::DriverCall {
public:
    DriverCall(CaptureCardSource& source, CaptureDriverStage stage) : source_(source), previous_(source.driverStage_) {
        set(stage);
    }
    ~DriverCall() { set(previous_); }
    DriverCall(const DriverCall&) = delete;
    DriverCall& operator=(const DriverCall&) = delete;

private:
    void set(CaptureDriverStage stage) {
        if (source_.driverStage_ == stage) return;
        source_.driverStage_ = stage;
        if (source_.driverStageObserver_) source_.driverStageObserver_(stage);
    }
    CaptureCardSource& source_;
    CaptureDriverStage previous_;
};

void CaptureCardSource::setDriverStageObserver(std::function<void(CaptureDriverStage)> observer) {
    driverStageObserver_ = std::move(observer);
}

namespace {
std::wstring deviceLeaseName(std::wstring path) {
    if (path.empty()) return {};
    CharLowerBuffW(path.data(), DWORD(path.size()));
    const auto key = sha256Hex(reinterpret_cast<const uint8_t*>(path.data()), path.size() * sizeof(wchar_t));
    return key.empty() ? std::wstring{} : L"Local\\Veyra.Capture." + std::wstring(key.begin(), key.end());
}

// Legacy qedit interfaces are intentionally declared without obsolete qedit.h,
// which conflicts with modern D3D headers. ABI follows Microsoft DirectShow.
struct __declspec(uuid("0579154A-2B53-4994-B0D0-E773148EFF85")) ISampleGrabberCB: IUnknown {virtual HRESULT STDMETHODCALLTYPE SampleCB(double,IMediaSample*)=0;virtual HRESULT STDMETHODCALLTYPE BufferCB(double,BYTE*,long)=0;};
struct __declspec(uuid("6B652FFF-11FE-4FCE-92AD-0266B5D7C78F")) ISampleGrabber:IUnknown {virtual HRESULT STDMETHODCALLTYPE SetOneShot(BOOL)=0;virtual HRESULT STDMETHODCALLTYPE SetMediaType(const AM_MEDIA_TYPE*)=0;virtual HRESULT STDMETHODCALLTYPE GetConnectedMediaType(AM_MEDIA_TYPE*)=0;virtual HRESULT STDMETHODCALLTYPE SetBufferSamples(BOOL)=0;virtual HRESULT STDMETHODCALLTYPE GetCurrentBuffer(long*,long*)=0;virtual HRESULT STDMETHODCALLTYPE GetCurrentSample(IMediaSample**)=0;virtual HRESULT STDMETHODCALLTYPE SetCallback(ISampleGrabberCB*,long)=0;};
const CLSID SampleGrabberClass={0xc1f400a0,0x3f08,0x11d3,{0x9f,0x0b,0x00,0x60,0x08,0x03,0x9e,0x37}};
const CLSID NullRendererClass={0xc1f400a4,0x3f08,0x11d3,{0x9f,0x0b,0x00,0x60,0x08,0x03,0x9e,0x37}};
void freeType(AM_MEDIA_TYPE* t,bool pointer=true){if(!t)return;CoTaskMemFree(t->pbFormat);if(t->pUnk)t->pUnk->Release();if(pointer)CoTaskMemFree(t);}
// Adapted from obsproject/libdshowcapture c13d4b7b0c66979396ba0a9060c9aafc15bb7b22,
// source/device-vendor.cpp SetTonemapperAvermedia (Lain Bailey, LGPL-2.1-or-later).
// Veyra scopes the request to the selected AVerMedia PCI/USB filter, logs Set
// and readback, and reissues it on EVERY connection (including after OBS).
// Only the P010/P016 passthrough request is issued. Forcing the hardware
// tonemapper ON for 8-bit formats is NOT done: on the reported GC573 the 4K
// RGB24 path ran at 15 fps until another app switched the tonemapper off, so
// re-enabling it on every connect could pin users to that state. For 8-bit
// formats the current device state is only read back and logged.
void configureAverToneMap(IBaseFilter* filter,std::wstring_view devicePath,bool passthrough) {
    const bool enable=false;
    std::wstring path(devicePath);
    std::transform(path.begin(),path.end(),path.begin(),[](wchar_t c){return wchar_t(towlower(c));});
    if(path.find(L"ven_1461")==path.npos&&path.find(L"vid_07ca")==path.npos)return;
    constexpr GUID property{0x8A80D56F,0xFAC5,0x4692,{0xA4,0x16,0xCF,0x20,0xD4,0xA1,0x8F,0x47}};
    struct Payload {KSPROPERTY property;DWORD enable;} data{};data.enable=enable;
    ComPtr<IKsPropertySet> ps;
    const auto query=filter->QueryInterface(IID_PPV_ARGS(&ps));
    if(FAILED(query)){log::warn("capture-tonemap",std::format("AVerMedia IKsPropertySet unavailable hr=0x{:X}",unsigned(query)));return;}
    const auto set=passthrough?ps->Set(property,2,&data.enable,sizeof(data)-sizeof(data.property),&data,sizeof(data)):S_FALSE;
    Payload actual{};DWORD returned=0;
    const auto get=ps->Get(property,2,&actual.enable,sizeof(actual)-sizeof(actual.property),&actual,sizeof(actual),&returned);
    const bool readable=SUCCEEDED(get)&&returned>=sizeof(actual)&&actual.enable<=1;
    log::info("capture-tonemap",std::format("AVerMedia request={} setHr=0x{:X} getHr=0x{:X} returned={} hardwareTonemap={} readbackKnown={} (P010/P016: passthrough requested; other formats: device state left unchanged, read only)",passthrough?"disable":"none",unsigned(set),unsigned(get),returned,actual.enable,readable));
    if(passthrough&&(FAILED(set)||(readable&&actual.enable!=data.enable)))log::warn("capture-tonemap","hardware tonemap request not confirmed; driver state may remain from another capture app");
}
// MPEG2VIDEOINFO carries the codec's sequence header (SPS/PPS) for compressed
// capture formats. Drivers are inconsistent: some store Annex-B with start
// codes, some store 4-byte length-prefixed NAL units, some an
// AVCDecoderConfigurationRecord / HEVCDecoderConfigurationRecord. Normalize
// everything to the Annex-B form the FFmpeg decoders consume. An empty result
// means the caller relies on the bitstream's in-band parameter sets, and a
// decoder that still cannot start falls back to the RGB32 compatibility path.
std::vector<uint8_t> captureCompressedExtradata(const AM_MEDIA_TYPE& type,CaptureCodec codec){
    std::vector<uint8_t> result;
    if(codec==CaptureCodec::None||codec==CaptureCodec::Mjpeg)return result;
    if(type.formattype!=FORMAT_MPEG2Video||!type.pbFormat||type.cbFormat<sizeof(MPEG2VIDEOINFO))return result;
    const auto& info=*reinterpret_cast<const MPEG2VIDEOINFO*>(type.pbFormat);
    const size_t bytes=size_t(info.cbSequenceHeader);
    if(bytes<4||bytes>256*1024)return result;
    if(offsetof(MPEG2VIDEOINFO,dwSequenceHeader)+bytes>size_t(type.cbFormat))return result;
    const uint8_t* data=reinterpret_cast<const uint8_t*>(info.dwSequenceHeader);
    const auto appendNal=[&result](const uint8_t* nal,size_t length){
        result.insert(result.end(),{0,0,0,1});
        result.insert(result.end(),nal,nal+length);
    };
    // Already Annex-B (start code with 3 or 4 bytes).
    if(data[0]==0&&data[1]==0&&(data[2]==1||(data[2]==0&&data[3]==1))){result.assign(data,data+bytes);return result;}
    // AVCDecoderConfigurationRecord: version 1, SPS/PPS length-prefixed lists.
    if(codec==CaptureCodec::H264&&data[0]==1&&bytes>=7){
        size_t offset=5;
        const unsigned spsCount=data[offset++]&0x1f;
        for(unsigned i=0;i<spsCount;++i){
            if(offset+2>bytes)return {};
            const size_t length=(size_t(data[offset])<<8)|data[offset+1];offset+=2;
            if(!length||offset+length>bytes)return {};
            appendNal(data+offset,length);offset+=length;
        }
        if(offset>=bytes)return {};
        const unsigned ppsCount=data[offset++];
        for(unsigned i=0;i<ppsCount;++i){
            if(offset+2>bytes)return {};
            const size_t length=(size_t(data[offset])<<8)|data[offset+1];offset+=2;
            if(!length||offset+length>bytes)return {};
            appendNal(data+offset,length);offset+=length;
        }
        return result;
    }
    // HEVCDecoderConfigurationRecord: version 1, array of NAL units.
    if(codec==CaptureCodec::Hevc&&data[0]==1&&bytes>=23){
        const unsigned arrayCount=data[22];
        size_t offset=23;
        for(unsigned i=0;i<arrayCount;++i){
            if(offset+3>bytes)return {};
            const unsigned nalType=data[offset]&0x3f;++offset;
            const unsigned count=(unsigned(data[offset])<<8)|data[offset+1];offset+=2;
            for(unsigned j=0;j<count;++j){
                if(offset+2>bytes)return {};
                const size_t length=(size_t(data[offset])<<8)|data[offset+1];offset+=2;
                if(!length||offset+length>bytes)return {};
                // Keep VPS(32)/SPS(33)/PPS(34) only; other arrays are optional.
                if(nalType==32||nalType==33||nalType==34)appendNal(data+offset,length);
                offset+=length;
            }
        }
        return result;
    }
    // Consecutive 4-byte length-prefixed NAL units.
    std::vector<uint8_t> converted;
    size_t offset=0;
    while(offset+4<=bytes){
        const size_t length=(size_t(data[offset])<<24)|(size_t(data[offset+1])<<16)|(size_t(data[offset+2])<<8)|size_t(data[offset+3]);
        offset+=4;
        if(!length||offset+length>bytes)return {};
        converted.insert(converted.end(),{0,0,0,1});
        converted.insert(converted.end(),data+offset,data+offset+length);
        offset+=length;
    }
    if(offset!=bytes||converted.empty())return {};
    return converted;
}
std::wstring propertyString(IMoniker* moniker,LPCOLESTR property){
    if(!moniker)return {};
    ComPtr<IPropertyBag> bag;VARIANT value;VariantInit(&value);std::wstring result;
    if(SUCCEEDED(moniker->BindToStorage(nullptr,nullptr,IID_PPV_ARGS(&bag)))&&
       SUCCEEDED(bag->Read(property,&value,nullptr))&&value.vt==VT_BSTR&&value.bstrVal)result=value.bstrVal;
    VariantClear(&value);return result;
}
std::wstring monikerPath(IMoniker* moniker){
    if(auto path=propertyString(moniker,L"DevicePath");!path.empty())return path;
    ComPtr<IBindCtx> context;LPOLESTR display=nullptr;
    if(SUCCEEDED(CreateBindCtx(0,&context))&&SUCCEEDED(moniker->GetDisplayName(context.Get(),nullptr,&display))&&display){
        std::wstring path(display);CoTaskMemFree(display);return path;
    }
    return {};
}
// Plain C-data SEH wrappers (no C++ objects with destructors in scope, avoiding
// MSVC C2712) so broken third-party DirectShow filters (e.g. virtual cameras)
// raising access violations during binding or pin probing cannot crash the app.
HRESULT sehBindToObjectRaw(IMoniker* moniker, IBaseFilter** out, DWORD* sehCode) {
    if (!moniker || !out) return E_POINTER;
    *out = nullptr;
    if (sehCode) *sehCode = 0;
    __try {
        return moniker->BindToObject(nullptr, nullptr, IID_IBaseFilter, reinterpret_cast<void**>(out));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (sehCode) *sehCode = GetExceptionCode();
        *out = nullptr;
        return E_FAIL;
    }
}
HRESULT sehEnumPinsRaw(IBaseFilter* filter, IEnumPins** out, DWORD* sehCode) {
    if (!filter || !out) return E_POINTER;
    *out = nullptr;
    if (sehCode) *sehCode = 0;
    __try {
        return filter->EnumPins(out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (sehCode) *sehCode = GetExceptionCode();
        *out = nullptr;
        return E_FAIL;
    }
}
HRESULT sehNextPinRaw(IEnumPins* pins, IPin** out, DWORD* sehCode) {
    if (!pins || !out) return E_POINTER;
    *out = nullptr;
    if (sehCode) *sehCode = 0;
    __try {
        return pins->Next(1, out, nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (sehCode) *sehCode = GetExceptionCode();
        *out = nullptr;
        return E_FAIL;
    }
}
HRESULT sehQueryPinDirectionRaw(IPin* pin, PIN_DIRECTION* direction, DWORD* sehCode) {
    if (!pin || !direction) return E_POINTER;
    if (sehCode) *sehCode = 0;
    __try {
        return pin->QueryDirection(direction);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (sehCode) *sehCode = GetExceptionCode();
        return E_FAIL;
    }
}
HRESULT sehPinQueryInterfaceRaw(IPin* pin, const GUID* iid, void** out, DWORD* sehCode) {
    if (!pin || !iid || !out) return E_POINTER;
    *out = nullptr;
    if (sehCode) *sehCode = 0;
    __try {
        return pin->QueryInterface(*iid, out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (sehCode) *sehCode = GetExceptionCode();
        *out = nullptr;
        return E_FAIL;
    }
}
HRESULT sehEnumMediaTypesRaw(IPin* pin, IEnumMediaTypes** out, DWORD* sehCode) {
    if (!pin || !out) return E_POINTER;
    *out = nullptr;
    if (sehCode) *sehCode = 0;
    __try {
        return pin->EnumMediaTypes(out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (sehCode) *sehCode = GetExceptionCode();
        *out = nullptr;
        return E_FAIL;
    }
}
HRESULT sehNextMediaTypeRaw(IEnumMediaTypes* types, AM_MEDIA_TYPE** out, DWORD* sehCode) {
    if (!types || !out) return E_POINTER;
    *out = nullptr;
    if (sehCode) *sehCode = 0;
    __try {
        return types->Next(1, out, nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (sehCode) *sehCode = GetExceptionCode();
        *out = nullptr;
        return E_FAIL;
    }
}
HRESULT sehGetFormatRaw(IAMStreamConfig* config, AM_MEDIA_TYPE** out, DWORD* sehCode) {
    if (!config || !out) return E_POINTER;
    *out = nullptr;
    if (sehCode) *sehCode = 0;
    __try {
        return config->GetFormat(out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (sehCode) *sehCode = GetExceptionCode();
        *out = nullptr;
        return E_FAIL;
    }
}
HRESULT sehGetNumberOfCapabilitiesRaw(IAMStreamConfig* config, int* count, int* bytes, DWORD* sehCode) {
    if (!config || !count || !bytes) return E_POINTER;
    *count = 0;
    *bytes = 0;
    if (sehCode) *sehCode = 0;
    __try {
        return config->GetNumberOfCapabilities(count, bytes);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (sehCode) *sehCode = GetExceptionCode();
        *count = 0;
        *bytes = 0;
        return E_FAIL;
    }
}
HRESULT sehGetStreamCapsRaw(IAMStreamConfig* config, int index, AM_MEDIA_TYPE** out, BYTE* capabilities, DWORD* sehCode) {
    if (!config || !out || !capabilities) return E_POINTER;
    *out = nullptr;
    if (sehCode) *sehCode = 0;
    __try {
        return config->GetStreamCaps(index, out, capabilities);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (sehCode) *sehCode = GetExceptionCode();
        *out = nullptr;
        return E_FAIL;
    }
}
HRESULT sehKsPropertyGetRaw(IKsPropertySet* props, const GUID* set, DWORD id, void* out, DWORD outBytes, DWORD* returned, DWORD* sehCode) {
    if (!props || !set || !out || !returned) return E_POINTER;
    *returned = 0;
    if (sehCode) *sehCode = 0;
    __try {
        return props->Get(*set, id, nullptr, 0, out, outBytes, returned);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (sehCode) *sehCode = GetExceptionCode();
        *returned = 0;
        return E_FAIL;
    }
}
void logDshowSehFault(const char* op, DWORD code) {
    static std::atomic<uint32_t> faults{0};
    const uint32_t n = faults.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 8 || (n & (n - 1)) == 0)
        log::warn("capture-dshow", std::format("DirectShow {} raised SEH 0x{:08X} (count={}; isolated)", op, code, n));
}
HRESULT safeBindToObject(IMoniker* moniker, ComPtr<IBaseFilter>& filter, const char* op) {
    filter.Reset();
    IBaseFilter* raw = nullptr;
    DWORD sehCode = 0;
    const HRESULT hr = sehBindToObjectRaw(moniker, &raw, &sehCode);
    if (sehCode) { logDshowSehFault(op, sehCode); return E_FAIL; }
    if (SUCCEEDED(hr) && raw) filter.Attach(raw);
    else if (raw) raw->Release();
    return hr;
}
HRESULT safeEnumPins(IBaseFilter* filter, ComPtr<IEnumPins>& pins) {
    pins.Reset();
    IEnumPins* raw = nullptr;
    DWORD sehCode = 0;
    const HRESULT hr = sehEnumPinsRaw(filter, &raw, &sehCode);
    if (sehCode) { logDshowSehFault("EnumPins", sehCode); return E_FAIL; }
    if (SUCCEEDED(hr) && raw) pins.Attach(raw);
    else if (raw) raw->Release();
    return hr;
}
HRESULT safeNextPin(IEnumPins* pins, ComPtr<IPin>& pin) {
    pin.Reset();
    IPin* raw = nullptr;
    DWORD sehCode = 0;
    const HRESULT hr = sehNextPinRaw(pins, &raw, &sehCode);
    if (sehCode) { logDshowSehFault("IEnumPins::Next", sehCode); return E_FAIL; }
    if (hr == S_OK && raw) pin.Attach(raw);
    else if (raw) raw->Release();
    return hr;
}
HRESULT safeQueryPinDirection(IPin* pin, PIN_DIRECTION* direction) {
    DWORD sehCode = 0;
    const HRESULT hr = sehQueryPinDirectionRaw(pin, direction, &sehCode);
    if (sehCode) { logDshowSehFault("QueryDirection", sehCode); return E_FAIL; }
    return hr;
}
template <typename T>
HRESULT safePinQueryInterface(IPin* pin, ComPtr<T>& out) {
    out.Reset();
    void* raw = nullptr;
    DWORD sehCode = 0;
    const GUID iid = __uuidof(T);
    const HRESULT hr = sehPinQueryInterfaceRaw(pin, &iid, &raw, &sehCode);
    if (sehCode) { logDshowSehFault("IPin::QueryInterface", sehCode); return E_FAIL; }
    if (SUCCEEDED(hr) && raw) out.Attach(static_cast<T*>(raw));
    else if (raw) static_cast<IUnknown*>(raw)->Release();
    return hr;
}
HRESULT safeEnumMediaTypes(IPin* pin, ComPtr<IEnumMediaTypes>& types) {
    types.Reset();
    IEnumMediaTypes* raw = nullptr;
    DWORD sehCode = 0;
    const HRESULT hr = sehEnumMediaTypesRaw(pin, &raw, &sehCode);
    if (sehCode) { logDshowSehFault("EnumMediaTypes", sehCode); return E_FAIL; }
    if (SUCCEEDED(hr) && raw) types.Attach(raw);
    else if (raw) raw->Release();
    return hr;
}
HRESULT safeNextMediaType(IEnumMediaTypes* types, AM_MEDIA_TYPE** out) {
    DWORD sehCode = 0;
    const HRESULT hr = sehNextMediaTypeRaw(types, out, &sehCode);
    if (sehCode) { logDshowSehFault("IEnumMediaTypes::Next", sehCode); return E_FAIL; }
    return hr;
}
HRESULT safeGetFormat(IAMStreamConfig* config, AM_MEDIA_TYPE** out) {
    DWORD sehCode = 0;
    const HRESULT hr = sehGetFormatRaw(config, out, &sehCode);
    if (sehCode) { logDshowSehFault("GetFormat", sehCode); return E_FAIL; }
    return hr;
}
HRESULT safeGetNumberOfCapabilities(IAMStreamConfig* config, int* count, int* bytes) {
    DWORD sehCode = 0;
    const HRESULT hr = sehGetNumberOfCapabilitiesRaw(config, count, bytes, &sehCode);
    if (sehCode) { logDshowSehFault("GetNumberOfCapabilities", sehCode); return E_FAIL; }
    return hr;
}
HRESULT safeGetStreamCaps(IAMStreamConfig* config, int index, AM_MEDIA_TYPE** out, BYTE* capabilities) {
    DWORD sehCode = 0;
    const HRESULT hr = sehGetStreamCapsRaw(config, index, out, capabilities, &sehCode);
    if (sehCode) { logDshowSehFault("GetStreamCaps", sehCode); return E_FAIL; }
    return hr;
}
HRESULT safeKsPropertyGet(IKsPropertySet* props, const GUID& set, DWORD id, void* out, DWORD outBytes, DWORD* returned) {
    DWORD sehCode = 0;
    const HRESULT hr = sehKsPropertyGetRaw(props, &set, id, out, outBytes, returned, &sehCode);
    if (sehCode) { logDshowSehFault("IKsPropertySet::Get", sehCode); return E_FAIL; }
    return hr;
}
bool audioOutputPin(IPin* pin){
    if(!pin)return false;PIN_DIRECTION direction{};if(FAILED(safeQueryPinDirection(pin,&direction))||direction!=PINDIR_OUTPUT)return false;
    ComPtr<IAMStreamConfig> config;
    if(SUCCEEDED(safePinQueryInterface(pin,config))&&config){
        AM_MEDIA_TYPE* type=nullptr;const auto hr=safeGetFormat(config.Get(),&type);
        const bool audio=SUCCEEDED(hr)&&type&&type->majortype==MEDIATYPE_Audio;
        const bool video=SUCCEEDED(hr)&&type&&type->majortype==MEDIATYPE_Video;
        if(type)freeType(type);
        if(audio)return true;
        if(video)return false;
    }
    ComPtr<IEnumMediaTypes> types;if(FAILED(safeEnumMediaTypes(pin,types))||!types)return false;
    for(;;){AM_MEDIA_TYPE* type=nullptr;const HRESULT hr=safeNextMediaType(types.Get(),&type);if(hr!=S_OK||!type)break;const bool audio=type->majortype==MEDIATYPE_Audio;freeType(type);if(audio)return true;}
    return false;
}
// Widest PCM layout an audio pin offers (current format and every enumerated
// type). Used to choose between several audio pins on one filter.
unsigned maxAudioChannels(IPin* pin){
    unsigned best=0;if(!pin)return best;
    auto consider=[&best](const AM_MEDIA_TYPE* type){
        if(type&&type->majortype==MEDIATYPE_Audio&&type->formattype==FORMAT_WaveFormatEx&&type->pbFormat&&type->cbFormat>=sizeof(WAVEFORMATEX))
            best=std::max(best,unsigned(reinterpret_cast<const WAVEFORMATEX*>(type->pbFormat)->nChannels));
    };
    ComPtr<IAMStreamConfig> config;
    if(SUCCEEDED(safePinQueryInterface(pin,config))&&config){AM_MEDIA_TYPE* type=nullptr;if(SUCCEEDED(safeGetFormat(config.Get(),&type)))consider(type);if(type)freeType(type);}
    ComPtr<IEnumMediaTypes> types;if(FAILED(safeEnumMediaTypes(pin,types))||!types)return best;
    for(;;){AM_MEDIA_TYPE* type=nullptr;const HRESULT hr=safeNextMediaType(types.Get(),&type);if(hr!=S_OK||!type)break;consider(type);freeType(type);}
    return best;
}
std::wstring pinName(IPin* pin){
    PIN_INFO info{};if(!pin||FAILED(pin->QueryPinInfo(&info)))return {};if(info.pFilter)info.pFilter->Release();return info.achName;
}
// Some filters expose more than one audio capture pin (e.g. AVerMedia GC573
// lists a stereo-only "Audio Mixer" pin before an 8-channel "Audio" pin).
// Keep the earliest pin unless a later one offers more channels.
void keepWidestAudioPin(ComPtr<IPin>& best,unsigned& bestChannels,const ComPtr<IPin>& candidate){
    const unsigned channels=maxAudioChannels(candidate.Get());
    if(!best||channels>bestChannels){best=candidate;bestChannels=channels;}
}
HRESULT findAudioOutputPin(IBaseFilter* filter,ComPtr<IPin>& result){
    result.Reset();if(!filter)return E_POINTER;ComPtr<IEnumPins> pins;HRESULT hr=safeEnumPins(filter,pins);if(FAILED(hr)||!pins)return FAILED(hr)?hr:E_FAIL;
    ComPtr<IPin> fallback,capture;unsigned fallbackChannels=0,captureChannels=0;
    for(;;){ComPtr<IPin> pin;hr=safeNextPin(pins.Get(),pin);if(hr!=S_OK||!pin)break;if(!audioOutputPin(pin.Get()))continue;
        keepWidestAudioPin(fallback,fallbackChannels,pin);
        // Prefer a pin explicitly classified as capture, but accept a driver
        // that omits the category and exposes only an audio output pin.
        ComPtr<IKsPropertySet> properties;if(SUCCEEDED(safePinQueryInterface(pin.Get(),properties))&&properties){GUID category{};DWORD returned=0;
            if(SUCCEEDED(safeKsPropertyGet(properties.Get(),AMPROPSETID_Pin,AMPROPERTY_PIN_CATEGORY,&category,sizeof(category),&returned))&&category==PIN_CATEGORY_CAPTURE)
                keepWidestAudioPin(capture,captureChannels,pin);}
    }
    if(capture){result=capture;return S_OK;}
    if(fallback){result=fallback;return S_OK;}return VFW_E_NOT_FOUND;
}
std::vector<ComPtr<IMoniker>> monikers(bool audio){std::vector<ComPtr<IMoniker>> out;ComPtr<ICreateDevEnum> de;ComPtr<IEnumMoniker> en;if(FAILED(CoCreateInstance(CLSID_SystemDeviceEnum,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&de)))||de->CreateClassEnumerator(audio?CLSID_AudioInputDeviceCategory:CLSID_VideoInputDeviceCategory,&en,0)!=S_OK)return out;for(;;){ComPtr<IMoniker> m;if(en->Next(1,&m,nullptr)!=S_OK)break;out.push_back(m);}return out;}
bool bind(unsigned index,bool audio,ComPtr<IBaseFilter>& filter){auto list=monikers(audio);return index<list.size()&&SUCCEEDED(safeBindToObject(list[index].Get(),filter,audio?"bind-audio":"bind-video"));}
bool bindPath(std::wstring_view wanted,bool audio,ComPtr<IBaseFilter>& filter,HRESULT* status=nullptr){
    if(status)*status=HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    if(wanted.empty())return false;
    for(auto& moniker:monikers(audio))
        if(monikerPath(moniker.Get())==wanted){
            const HRESULT hr=safeBindToObject(moniker.Get(),filter,audio?"bindPath-audio":"bindPath-video");
            if(status)*status=hr;
            return SUCCEEDED(hr);
        }
    return false;
}

std::wstring captureDeviceName(std::wstring_view path){
    for(auto& moniker:monikers(false))if(monikerPath(moniker.Get())==path)return propertyString(moniker.Get(),L"FriendlyName");
    return {};
}
bool createConfiguration(ComPtr<IGraphBuilder>& g,ComPtr<ICaptureGraphBuilder2>& b,HRESULT* status=nullptr){
    HRESULT hr=CoCreateInstance(CLSID_FilterGraph,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&g));
    if(SUCCEEDED(hr))hr=CoCreateInstance(CLSID_CaptureGraphBuilder2,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&b));
    if(SUCCEEDED(hr))hr=b->SetFiltergraph(g.Get());if(status)*status=hr;return SUCCEEDED(hr);
}
bool videoConfiguration(ComPtr<IGraphBuilder>& g,ComPtr<ICaptureGraphBuilder2>& b,ComPtr<IBaseFilter>& f,ComPtr<IAMStreamConfig>& c,HRESULT* status){
    HRESULT hr=g->AddFilter(f.Get(),L"Capture card");
    ComPtr<IPin> pin;
    if(SUCCEEDED(hr))hr=dshow::findCaptureVideoPin(f.Get(),pin);
    if(SUCCEEDED(hr))hr=pin.As(&c);
    if(status)*status=hr;
    log::info("capture-formats",std::format("video configuration hr=0x{:08X}",uint32_t(hr)));
    return SUCCEEDED(hr);
}
bool configuration(unsigned device,ComPtr<IGraphBuilder>& g,ComPtr<ICaptureGraphBuilder2>& b,ComPtr<IBaseFilter>& f,ComPtr<IAMStreamConfig>& c,HRESULT* status=nullptr){
    if(!createConfiguration(g,b,status))return false;
    const auto list=monikers(false);
    const HRESULT hr=device<list.size()?safeBindToObject(list[device].Get(),f,"configuration-index"):VFW_E_NOT_FOUND;
    if(FAILED(hr)){if(status)*status=hr;return false;}
    return videoConfiguration(g,b,f,c,status);
}
bool configuration(std::wstring_view path,ComPtr<IGraphBuilder>& g,ComPtr<ICaptureGraphBuilder2>& b,ComPtr<IBaseFilter>& f,ComPtr<IAMStreamConfig>& c,HRESULT* status=nullptr){
    if(!createConfiguration(g,b,status))return false;
    HRESULT hr=VFW_E_NOT_FOUND;
    for(auto& moniker:monikers(false))if(monikerPath(moniker.Get())==path){hr=safeBindToObject(moniker.Get(),f,"configuration-path");break;}
    if(FAILED(hr)){if(status)*status=hr;return false;}
    return videoConfiguration(g,b,f,c,status);
}
HRESULT audioPinFor(ICaptureGraphBuilder2* builder,IBaseFilter* filter,ComPtr<IPin>& pin){
    if(!builder||!filter)return E_POINTER;
    // FindPin index 0 is only the first audio capture pin; walk all of them.
    ComPtr<IPin> best;unsigned bestChannels=0;
    for(int index=0;index<32;++index){
        ComPtr<IPin> candidate;
        if(FAILED(builder->FindPin(filter,PINDIR_OUTPUT,&PIN_CATEGORY_CAPTURE,&MEDIATYPE_Audio,FALSE,index,&candidate))||!candidate)break;
        keepWidestAudioPin(best,bestChannels,candidate);
    }
    if(best){pin=best;return S_OK;}
    pin.Reset();return findAudioOutputPin(filter,pin);
}
using AudioType = std::unique_ptr<AM_MEDIA_TYPE, decltype([](AM_MEDIA_TYPE* type) { freeType(type); })>;

std::vector<AudioType> audioStreamCaps(IAMStreamConfig* config) {
    int count = 0, bytes = 0;
    if (!config || safeGetNumberOfCapabilities(config, &count, &bytes) != S_OK ||
        count <= 0 || count > 1024 || bytes <= 0 || bytes > 4096) return {};
    std::vector<AudioType> formats;
    std::vector<BYTE> capabilities(static_cast<size_t>(bytes));
    for (int i = 0; i < count; ++i) {
        AM_MEDIA_TYPE* raw = nullptr;
        const auto hr = safeGetStreamCaps(config, i, &raw, capabilities.data());
        AudioType type(raw);
        if (hr == S_OK && type) formats.push_back(std::move(type));
    }
    return formats;
}

bool audioPcm(const AM_MEDIA_TYPE& type, sink::WavePcmFormat& pcm) {
    return type.majortype == MEDIATYPE_Audio && type.formattype == FORMAT_WaveFormatEx &&
           sink::parseWavePcm(type.pbFormat, type.cbFormat, pcm);
}

unsigned pcmSurroundChannels(const AM_MEDIA_TYPE& type) {
    sink::WavePcmFormat pcm{};
    if (!audioPcm(type, pcm)) return 0;
    switch (pcm.layout.mask) {
    case KSAUDIO_SPEAKER_5POINT1:
    case KSAUDIO_SPEAKER_5POINT1_SURROUND: return 6;
    case KSAUDIO_SPEAKER_7POINT1:
    case KSAUDIO_SPEAKER_7POINT1_SURROUND: return 8;
    default: return 0;
    }
}

std::vector<AudioType> audioPinFormats(IPin* pin, IAMStreamConfig* config) {
    std::vector<AudioType> formats;
    if (config) {
        AM_MEDIA_TYPE* raw = nullptr;
        const auto hr = safeGetFormat(config, &raw);
        AudioType current(raw);
        if (SUCCEEDED(hr) && current) formats.push_back(std::move(current));
    }
    ComPtr<IEnumMediaTypes> types;
    if (SUCCEEDED(safeEnumMediaTypes(pin, types)) && types) {
        for (;;) {
            AM_MEDIA_TYPE* raw = nullptr;
            const auto hr = safeNextMediaType(types.Get(), &raw);
            AudioType type(raw);
            if (hr != S_OK || !type) break;
            formats.push_back(std::move(type));
        }
    }
    return formats;
}

std::vector<ComPtr<IPin>> audioOutputPins(IBaseFilter* filter, IPin* first = nullptr) {
    std::vector<ComPtr<IPin>> pins;
    if (first) pins.emplace_back(first);
    ComPtr<IEnumPins> enumerator;
    if (FAILED(safeEnumPins(filter, enumerator)) || !enumerator) return pins;
    for (;;) {
        ComPtr<IPin> pin;
        if (safeNextPin(enumerator.Get(), pin) != S_OK || !pin) break;
        if (pin.Get() != first && audioOutputPin(pin.Get())) pins.push_back(std::move(pin));
    }
    return pins;
}

std::vector<AudioType> surroundAudioFormats(IPin* pin) {
    ComPtr<IAMStreamConfig> config;
    safePinQueryInterface(pin, config);
    auto types = audioPinFormats(pin, config.Get());
    for (auto& type : audioStreamCaps(config.Get())) types.push_back(std::move(type));
    std::erase_if(types, [](const AudioType& type) { return !pcmSurroundChannels(*type); });
    return types;
}

AudioType gc573LpcmFormat(IAMStreamConfig* config) {
    for (auto& type : audioStreamCaps(config)) {
        sink::WavePcmFormat pcm{};
        if (audioPcm(*type, pcm) && pcm.layout.mask == KSAUDIO_SPEAKER_7POINT1_SURROUND &&
            pcm.wave.nSamplesPerSec == 48000 && pcm.wave.wBitsPerSample == 16 && pcm.validBits == 16 && !pcm.floating)
            return std::move(type);
    }
    return {};
}
std::wstring encodePath(std::wstring_view value){
    static constexpr wchar_t digits[]=L"0123456789ABCDEF";std::wstring encoded;encoded.reserve(value.size()*4);
    for(const wchar_t character:value){const uint16_t unit=static_cast<uint16_t>(character);for(int shift=12;shift>=0;shift-=4)encoded.push_back(digits[(unit>>shift)&0xF]);}return encoded;
}
std::string pathTag(std::wstring_view value){const auto encoded=encodePath(value);std::string tag;tag.reserve(encoded.size());for(const wchar_t character:encoded)tag.push_back(static_cast<char>(character));return tag;}
// Audio devices are selected by ordinal in the legacy path form, so the log has
// to carry the friendly name: without it a field log cannot say which endpoint
// actually produced the samples.
std::string narrowForLog(const std::wstring& value){if(value.empty())return {};const int size=WideCharToMultiByte(CP_UTF8,0,value.c_str(),int(value.size()),nullptr,0,nullptr,nullptr);if(size<=0)return {};std::string out(size_t(size),'\0');WideCharToMultiByte(CP_UTF8,0,value.c_str(),int(value.size()),out.data(),size,nullptr,nullptr);return out;}
std::wstring filterName(IBaseFilter* filter){if(!filter)return {};FILTER_INFO info{};if(FAILED(filter->QueryFilterInfo(&info)))return {};std::wstring name=info.achName;if(info.pGraph)info.pGraph->Release();return name;}
int hexValue(wchar_t character){if(character>=L'0'&&character<=L'9')return character-L'0';if(character>=L'A'&&character<=L'F')return character-L'A'+10;if(character>=L'a'&&character<=L'f')return character-L'a'+10;return -1;}
bool decodePath(std::wstring_view encoded,std::wstring& value){
    if(encoded.size()%4!=0)return false;value.clear();value.reserve(encoded.size()/4);
    for(size_t i=0;i<encoded.size();i+=4){int unit=0;for(size_t j=0;j<4;++j){const int nibble=hexValue(encoded[i+j]);if(nibble<0)return false;unit=(unit<<4)|nibble;}value.push_back(static_cast<wchar_t>(unit));}return true;
}
bool parseInt(std::wstring_view text,int& value){
    if(text.empty())return false;const std::wstring copy(text);size_t consumed=0;try{value=std::stoi(copy,&consumed);}catch(...){return false;}return consumed==copy.size();
}
bool parseUnsigned(std::wstring_view text,unsigned& value){int parsed=0;if(!parseInt(text,parsed)||parsed<0)return false;value=static_cast<unsigned>(parsed);return true;}
struct CaptureSelection {MjpegDecoderMode decoder=MjpegDecoderMode::Legacy;unsigned videoIndex=0;int format=0;int audio=kCaptureAudioDisabled;unsigned colorOverride=0,audioChannels=0;double requestedFps=0;bool stable=false;std::wstring videoPath,audioPath,formatKey;};
bool parseCapturePath(std::wstring_view path,CaptureSelection& selection){
    selection={};
    if(const auto query=path.find(L'?');query!=std::wstring_view::npos){
        std::wstring encodedKey;
        if(!parseCapturePathOptions(path.substr(query+1),selection.requestedFps,encodedKey,selection.audioChannels,&selection.decoder)||!decodePath(encodedKey,selection.formatKey))return false;
        path=path.substr(0,query);
    }
    constexpr std::wstring_view prefix=L"capture2:";
    if(path.starts_with(prefix)){
        std::array<std::wstring_view,5> fields{};size_t cursor=prefix.size();
        for(size_t i=0;i<fields.size();++i){const size_t end=path.find(L':',cursor);if(i+1<fields.size()){if(end==std::wstring_view::npos)return false;fields[i]=path.substr(cursor,end-cursor);cursor=end+1;}else{if(end!=std::wstring_view::npos)return false;fields[i]=path.substr(cursor);}}
        if(fields[0].empty()||!decodePath(fields[0],selection.videoPath)||!parseInt(fields[1],selection.format)||!parseInt(fields[2],selection.audio)||!decodePath(fields[3],selection.audioPath)||!parseUnsigned(fields[4],selection.colorOverride)||selection.format<0||!validCaptureColorOverride(selection.colorOverride))return false;
        if(selection.audio!=kCaptureAudioDisabled&&!captureAudioIsEmbedded(selection.audio)&&!captureAudioIsWasapi(selection.audio)&&selection.audio<0)return false;
        if(selection.audio==kCaptureAudioGc573Lpcm&&!isGc573CaptureDevice(selection.videoPath))return false;
        if(selection.audioChannels&&((selection.audio<0&&selection.audio!=kCaptureAudioFromVideoDevice)||
           (selection.audio==kCaptureAudioFromVideoDevice&&decklink::isPath(selection.videoPath))))return false;
        if((selection.audio>=0||captureAudioIsWasapi(selection.audio))&&selection.audioPath.empty())return false;selection.stable=true;return true;
    }
    unsigned videoIndex=0,colorOverride=0;int format=0,audio=kCaptureAudioDisabled;const std::wstring legacy(path);
    const int fields=swscanf_s(legacy.c_str(),L"capture:%u:%d:%d:%u",&videoIndex,&format,&audio,&colorOverride);
    if(fields<3||format<0||audio<kCaptureAudioFromVideoDevice||selection.audioChannels||!validCaptureColorOverride(colorOverride))return false;
    selection.videoIndex=videoIndex;selection.format=format;selection.audio=audio;selection.colorOverride=fields>=4?colorOverride:0;return true;
}
}
bool isGc573CaptureDevice(std::wstring_view path) {
    constexpr std::wstring_view id = L"ven_1461&dev_0054&subsys_57301461";
    return std::search(path.begin(), path.end(), id.begin(), id.end(),
                       [](wchar_t a, wchar_t b) { return towlower(a) == b; }) != path.end();
}
// Content dedup (ContentDedup.h): compares the driver sample - every payload
// component of every plane, never the write-combined copy - with the last new
// picture (PictureCompare.h) and tags the frame with its picture number. About
// 0.3 ms for 1440p NV12 plus a copy of each new picture, so only while a
// content mode asks for it.
static unsigned capturePicturePlanes(const CaptureMediaLayout& layout,const uint8_t* data,pipeline::PicturePlane (&planes)[3]){
    planes[0]={data,layout.stride,layout.rowBytes,layout.height};unsigned count=1;
    for(unsigned p=1;p<layout.planes&&p<3;++p)planes[count++]={data+(p==1?layout.chromaOffset:layout.secondChromaOffset),layout.chromaStride,layout.chromaRowBytes,layout.chromaRows()};
    return count;
}
// Returns true when the sample is a new picture whose copy into the reference
// is still owed: commitCaptureSample() after the frame was published, while the
// driver sample is still valid. Publishing first keeps that 12 MB copy (4K NV12)
// off every new frame's capture-to-engine path.
static bool compareCaptureSample(const CaptureMediaLayout& layout,const uint8_t* data,AVFrame& frame,pipeline::PictureReference& reference){
    auto* info=pipeline::captureUploadFrame(&frame);if(!info)return false;
    pipeline::PicturePlane planes[3];const unsigned count=capturePicturePlanes(layout,data,planes);
    // Word-based YUV, 32-bit opaque BGRX, v210 and bit-packed RGB have different comparison layouts.
    const bool p016=layout.packing==CapturePacking::P016,words=captureUses16BitWords(layout.packing);
    const bool v210=layout.packing==CapturePacking::V210;
    const bool bgrx=layout.packing==CapturePacking::Bgr32||layout.packing==CapturePacking::Bgra32;
    const bool exact=layout.packing==CapturePacking::Rgb10xLE||layout.packing==CapturePacking::Rgb555||
        layout.packing==CapturePacking::Rgb565||layout.packing==CapturePacking::Unknown;
    const auto kind=v210?pipeline::PictureComponents::V210
        :exact?pipeline::PictureComponents::Exact
        :words?pipeline::PictureComponents::Words
        :bgrx?pipeline::PictureComponents::BytesIgnore4th
        :pipeline::PictureComponents::Bytes;
    const unsigned band=v210?pipeline::PictureReference::bandFor(10,0)
        :words?pipeline::PictureReference::bandFor(p016?16:10,p016?0:6)
        :pipeline::PictureReference::kBand8;
    const auto r=reference.observe(planes,count,kind,band,true);
    info->pictureId=r.id;info->pictureRepeat=r.repeat;info->pictureOver=r.over;info->pictureMax8=r.max8;info->pictureMaxDelta=r.maxDelta;info->pictureValid=true;
    return r.commit;
}
static void commitCaptureSample(const CaptureMediaLayout& layout,const uint8_t* data,pipeline::PictureReference& reference){
    pipeline::PicturePlane planes[3];const unsigned count=capturePicturePlanes(layout,data,planes);
    reference.commit(planes,count);
}
// Copies pixels and proxy for a frame whose upload target (and optional picture
// comparison metadata) has already been prepared by selectCaptureUploadTarget().
static bool copyCapturePixels(const CaptureMediaLayout& layout,const uint8_t* data,size_t bytes,AVFrame& frame,bool flipRows){
    auto* upload=pipeline::captureUploadFrame(&frame);
    const bool flip=layout.bottomUp!=flipRows;
    const auto sampleProxy=[&]{
        if(layout.packing==CapturePacking::V210)pipeline::sampleCaptureV210Proxy(frame,data,layout.stride,flip);
        else pipeline::sampleCaptureUploadProxy(frame,data,layout.stride,flip);
    };
    // F1 (2.2.3 plan): a repeat of the picture this frame's target already holds
    // needs no copy: a still screen, a map or "no signal" wrote the same 12-25 MB
    // (4K) 60 times a second, 1-3 ms each on the capture thread. Only when the
    // selected target (upload memory or CPU planes) is the one holding it.
    // VEYRA_TEST_CAPTURE_COPY_REPEATS=1 copies every sample (A/B).
    static const bool copyRepeats=GetEnvironmentVariableW(L"VEYRA_TEST_CAPTURE_COPY_REPEATS",nullptr,0)>0;
    if(!copyRepeats&&upload&&upload->pictureValid&&upload->pictureRepeat&&upload->contentPictureId&&
       upload->pictureId==upload->contentPictureId&&upload->contentDirect==upload->direct&&upload->contentFlipped==flip){
        sampleProxy();
        return true;
    }
    if(upload)upload->contentPictureId=0;
    if(layout.planes==3&&frame.format==AV_PIX_FMT_NV12&&upload){
        if(!data||bytes<layout.sampleBytes)return false;
        pipeline::interleaveCaptureI420(frame,data,layout.stride,data+layout.chromaOffset,data+layout.secondChromaOffset,layout.chromaStride,layout.width,layout.height,flip);
    }else if(!copyCaptureSample(layout,data,bytes,frame,flipRows))return false;
    if(upload&&upload->pictureValid){upload->contentPictureId=upload->pictureId;upload->contentDirect=upload->direct;upload->contentFlipped=flip;}
    sampleProxy();
    return true;
}
// One native sample into a mailbox frame. Upload-backed frames
// (CaptureUploadFrame.h) are written once, straight into GPU upload memory, or
// into their CPU planes while the GPU still reads the buffer; planar I420/YV12
// is interleaved into the frame's NV12 layout here instead of in the graph.
// commit: the caller copies a new picture into `pictures` after publishing the
// frame (commitCaptureSample); without it the copy happens here.
static bool writeCaptureFrame(const CaptureMediaLayout& layout,const uint8_t* data,size_t bytes,AVFrame& frame,bool flipRows,pipeline::PictureReference* pictures,bool* commit=nullptr,bool* skipCopyIfRepeat=nullptr,uint64_t expectedRepeatId=0){
    pipeline::selectCaptureUploadTarget(frame);
    // Compare on the CPU-cached driver sample BEFORE touching write-combined
    // upload memory. When the caller only wants to retain an already-unread
    // first copy of the same picture, skip the 12-25 MB upload copy completely.
    if(pictures){
        if(compareCaptureSample(layout,data,frame,*pictures)){
            if(commit)*commit=true;else commitCaptureSample(layout,data,*pictures);
        }else if(skipCopyIfRepeat){
            const auto* info=pipeline::captureUploadFrame(&frame);
            if(info&&info->pictureValid&&info->pictureRepeat&&info->pictureId==expectedRepeatId){
                *skipCopyIfRepeat=true;
                return true;
            }
        }
    }
    return copyCapturePixels(layout,data,bytes,frame,flipRows);
}
struct CaptureCardSource::Impl:ISampleGrabberCB {
    using Clock=std::chrono::steady_clock;
    static constexpr auto videoGapTimeout=std::chrono::seconds(3);
    HANDLE deviceLease = nullptr;
    const std::atomic<bool>* cancelled = nullptr;
    std::atomic<bool> deliveryPaused{true};
    bool acceptingSamples() const {
        return !deliveryPaused.load(std::memory_order_relaxed)
            && !(cancelled && cancelled->load(std::memory_order_relaxed));
    }
    void pauseDelivery() {
        deliveryPaused = true;
        if (audioSession) audioSession->setGain(0);
        if (wasapi) wasapi->setGain(0);
        if (vendorDelivering) vendorDelivering->store(false);
        if (hdmiBitstream) hdmiBitstream->reset();
    }
    CaptureInterfaceMonitor interfaceMonitor;
    std::atomic<ULONG> refs{1};std::mutex mutex;std::condition_variable wake;
    // One pending frame plus one reader-owned frame, never an IMediaSample
    // reference. Holding the producer's sole RGB32 sample starves its allocator.
    AVFrame* frame=nullptr;AVFrame* pendingFrame=nullptr;bool pending=false,callbackError=false,configured=false;
    // Native path only: the callback copies the driver sample into
    // stagingFrame WITHOUT holding the mailbox lock (a 4K NV12 copy is
    // 1-3 ms and used to block tryRead for its whole duration, sweep
    // 2026-09-22 C3), then publishes it by pointer swap.
    AVFrame* stagingFrame=nullptr;bool stagingBusy=false;
    // Owner wake event for tryRead callers that prefer an event over a timer
    // (capture latency review item 2).
    HANDLE frameEvent=nullptr;
    double pendingTime=0,lastPts=0,readAgeMs=0;bool pendingDiscontinuity=false,forceDiscontinuity=false;
    int64_t nominalDuration100ns=0;pipeline::Rational pendingDuration=pipeline::Rational::unknown();
    uint64_t received=0,dropped=0,lastDrop=0,sequence=0;
    uint64_t pendingSequence=0,retainedRepeats=0;
    bool pendingRetained=false;
    uint64_t discontinuitySamples=0;
    CaptureDriverDiscontinuity driverDiscontinuity;
    uint64_t suppressedDriverDiscontinuities=0;
    Clock::time_point pendingArrival{},readArrival{},firstArrival{},latestArrival{};
    std::deque<Clock::time_point> recentArrivals;
    ComPtr<IGraphBuilder> graph;ComPtr<ICaptureGraphBuilder2> builder;ComPtr<IBaseFilter> device,grabFilter,nullFilter,audioFilter;ComPtr<IAMStreamConfig> config;ComPtr<ISampleGrabber> grab;ComPtr<IMediaControl> control;ComPtr<IMediaEvent> events;
    float lastAudioGain=-1;bool audioGainSupported=false;
    ComPtr<IBaseFilter> audioSink;ComPtr<IReferenceClock> referenceClock;
    std::unique_ptr<ElgatoHdrControl> elgatoHdr;
    std::unique_ptr<sink::CaptureAudioSession> audioSession;
    // AVerMedia cards expose no usable DirectShow audio pin: the console's
    // compressed multichannel stream only leaves the vendor's own audio graph,
    // which this object drives in-process while it is bound to the source.
    std::unique_ptr<AverMediaVendorAudio> vendorAudio;
    std::shared_ptr<std::atomic<bool>> vendorDelivering;
    std::shared_ptr<sink::HdmiBitstreamOutput> hdmiBitstream;
    AverMediaAudioCarrier::BurstCallback hdmiTap(std::shared_ptr<std::atomic<bool>> delivering = {}) {
        if(!hdmiBitstream)return {};
        return [output=std::weak_ptr(hdmiBitstream),delivering=std::move(delivering)](
            uint16_t pc,uint16_t pd,unsigned rate,std::span<const uint8_t> words) {
            if(auto sink=output.lock()){
                if(rate==0)sink->reset();
                else if(!delivering||delivering->load())sink->submit(pc,pd,rate,words);
            }
        };
    }
    // Dolby/DTS passthrough: when the device offers only compressed media types
    // the raw bursts are decoded here and the session is configured with the
    // decoded layout on the first frame (that is why its start is deferred).
    std::shared_ptr<sink::BitstreamDecoder> audioBitstream;
    // Bitstream-first mode: the compressed stream is forwarded unmodified to a
    // receiver over an exclusive WASAPI IEC 61937 carrier when one accepts it.
    std::shared_ptr<sink::BitstreamAudioSink> audioPassthrough;
    bool audioSessionDeferred=false;
    std::wstring audioBitstreamKind;
    // Read-only IEC 61937 probe on the PCM carrier. AVerMedia cards can deliver
    // the Dolby stream inside a media type that still says PCM, and the same
    // card downmixes to real 2.0 when passthrough is not armed - only the bytes
    // tell the two apart. Observational: it never changes what is played.
    std::shared_ptr<sink::Iec61937Probe> carrierProbe;
    // Friendly name of the DirectShow audio device being connected, resolved
    // before the graph is built. The log has to carry it: the stored path may
    // be an opaque class-manager display name, which made the 2026-09-17 field
    // log impossible to interpret.
    std::wstring pendingAudioName;
    // AVerMedia GC553G2 / GC553PRO / GC575 only forward compressed HDMI audio
    // after the installed vendor component arms non-PCM passthrough. The
    // component is loaded from the user's own OBS installation (never
    // redistributed); see AverMediaAudioSwitch.h for the measured behaviour.
    AverMediaAudioSwitch averMediaSwitch;
    // "Use the video device's built-in audio" is unrecoverable when the video
    // filter has no audio pin at all: retrying that is pure log noise.
    bool embeddedAudioUnavailable=false;
    // 0 automatic, 1 PCM only, 2 bitstream preferred (see
    // engine::CaptureAudioIngress). Read when the audio graph is built.
    unsigned audioIngressMode=0;
    // Video-pin allocator policy (0 auto, 1 minimum, 2 driver default); read
    // when the capture graph is built. See CaptureBuffer.h.
    unsigned bufferMode=0;
    // N1 diagnostic: legacy per-pixel CPU unpack instead of GPU unpack.
    bool cpuUnpack=false;
    // MPEG chain stage 2: MJPEG direct-connect + our own FFmpeg decode backend.
    // Decoding happens on the DirectShow callback thread for now (one decoder);
    // a bounded parallel decode queue is a later refinement.
    bool compressedPath=false;CaptureCodec codec=CaptureCodec::None;
    unsigned compressedRangeOverride=0;
    CaptureCompressedDecoder compressedDecoder;
    ID3D12Device* decodeDevice=nullptr;ID3D12CommandQueue* decodeQueue=nullptr;
    CaptureDecodeWindow mjpegWindow;
    uint64_t compressedDecoded=0,compressedErrors=0;
    // D3D12VA frames are decoder-owned surfaces, so they travel through their
    // own mailbox slot instead of the preallocated NV12 buffer.
    AVFrame* pendingHardware=nullptr;AVFrame* hardwareRead=nullptr;bool pendingIsHardware=false;
    // Decode worker: keeps the DirectShow callback cheap (payload copy only)
    // and lets the decode overlap with graph work. The worker owns workerFrame
    // and swaps it into the mailbox once a frame is ready.
    struct CompressedSample{std::vector<uint8_t> payload;double time=0;Clock::time_point arrival;REFERENCE_TIME start=0,end=0;bool completeTime=false,bad=false,reset=false;uint64_t order=0;};
    std::deque<CompressedSample> compressedQueue;size_t compressedQueueLimit=3;
    // MJPEG is intra-only, so several decoders work on consecutive payloads at
    // once (mjpegLoop). One software decoder manages about 110 fps at 1440p;
    // at 144 fps the queue stayed full and every frame waited ~18 ms for its
    // turn. A frame that finishes after a newer one was published is dropped.
    bool mjpegParallel=false;uint64_t compressedOrder=0,lastPublishedOrder=0,pendingOrder=0,reorderDrops=0;
    std::vector<std::unique_ptr<CaptureCompressedDecoder>> extraDecoders;std::vector<std::thread> extraDecodeThreads;
    // Recycled payload buffers: the callback used to allocate a fresh vector
    // per sample under the mailbox lock (MJPEG 4K = several MB); the worker
    // returns the buffer after decode (sweep 2026-09-22 C4).
    std::vector<std::vector<uint8_t>> payloadPool;
    std::vector<uint8_t> takePayload(){if(payloadPool.empty())return {};auto v=std::move(payloadPool.back());payloadPool.pop_back();v.clear();return v;}
    void returnPayload(std::vector<uint8_t>&& v){if(payloadPool.size()<8){v.clear();payloadPool.push_back(std::move(v));}}
    std::thread decodeThread;std::condition_variable decodeWake;bool decodeStop=false;
    AVFrame* workerFrame=nullptr;uint64_t compressedDropped=0;double lastCallbackTime=0;
    // NV12 frames the decode worker may write into. A frame enters this pool
    // only when it was never delivered, or when a read() call released it
    // (the caller's ownership ends at the next read), so a frame the caller
    // still holds is never overwritten underneath it.
    std::vector<AVFrame*> compressedFree;
    // Manual capture flip; read by the DirectShow callback thread.
    std::atomic<bool> verticalFlip{false};
    // Content dedup wants picture numbers; the reference lives on the callback thread.
    std::atomic<bool> pictureCompare{false}, retainFirstUnread{false};
    pipeline::PictureReference pictureReference{1};
    std::unique_ptr<WasapiAudioInput> wasapi;
    std::unique_ptr<decklink::Capture> decklink;
    std::wstring audioError;
    AudioInputRecovery audioRecovery;
    SourceInfo info;CaptureMediaLayout layout;Clock::time_point lastFrame;
    bool signalProbeEnabled=false;Clock::time_point nextSignalProbe{};CaptureSignalProbeState signalProbe;
    // SDK video and DirectShow use the same native mailbox. With separate audio the
    // negotiated DirectShow graph stays stopped until SDK capture needs a fallback.
    std::unique_ptr<magewell::LowLatencyVideo> magewell;
    magewell::VideoRequest magewellRequest;bool magewellWanted=false;
    std::atomic<bool> magewellDelivering{false};
    bool magewellDeferredGraph=false;
    // Compare the run-relative driver PTS with an independent host clock.
    // Its epoch is captured before Run, so this is useful for drift, not a
    // measurement of capture latency or display scanout.
    Clock::time_point driverRunAt{},nextDriverAgeWarning{};
    bool driverAgeAnchored=false;
    int64_t driverAgeOrigin100ns=0;
    std::vector<double> driverAges;
    CaptureDriverCadence driverCadence;
    bool watchDriverCadence=false,driverCadenceLost=false;
    void markDriverRun(){
        driverRunAt=Clock::now();
        driverAgeAnchored=false;
        driverAgeOrigin100ns=0;
        driverAges.clear();
        driverCadence.reset();
        nextDriverAgeWarning={};
        driverCadenceLost=false;
    }
    int64_t observeDriverAge(REFERENCE_TIME sampleStart,Clock::time_point arrival){
        if(driverRunAt==Clock::time_point{}||sampleStart<0)return -1;
        const auto rawAge=std::chrono::duration_cast<std::chrono::nanoseconds>(arrival-driverRunAt).count()/100-sampleStart;
        // Calibrate on the first received frame so Run() startup latency or a
        // non-zero initial driver PTS epoch does not look like permanent drift.
        if(!driverAgeAnchored){
            driverAgeOrigin100ns=rawAge;
            driverAgeAnchored=true;
        }else if(rawAge<driverAgeOrigin100ns&&driverAgeOrigin100ns-rawAge<CaptureDriverCadence::kSecond){
            driverAgeOrigin100ns=rawAge;
        }
        const auto age=rawAge-driverAgeOrigin100ns;
        if(age<-CaptureDriverCadence::kSecond)return -1;
        const double ms=double(age)/10000.0;
        if(age>=CaptureDriverCadence::kSecond&&arrival>=nextDriverAgeWarning){
            nextDriverAgeWarning=arrival+std::chrono::minutes(1);
            log::warn("capture-driver-age",std::format("ageMs={:.1f} samplePts100ns={} driverBuffers={} clock=host-monotonic",
                ms,sampleStart,driverBuffers));
        }
        driverAges.push_back(ms);
        if(driverAges.size()<600)return age;
        std::sort(driverAges.begin(),driverAges.end());
        log::info("capture-driver-age",std::format("frames={} p50Ms={:.1f} p95Ms={:.1f} minMs={:.1f} maxMs={:.1f} driverBuffers={} clock=host-monotonic",
            driverAges.size(),driverAges[driverAges.size()/2],driverAges[driverAges.size()*95/100],driverAges.front(),driverAges.back(),driverBuffers));
        driverAges.clear();
        return age;
    }
    long driverBuffers=0;
    bool externalTimeAnchored=false;double externalTimeOffset=0;
    int64_t pendingNativePts100ns=0;
    void deliverExternal(const uint8_t* data,size_t bytes,double deviceSeconds,bool discontinuity,int64_t duration100ns=0,int64_t nativePts100ns=0){
        if(!acceptingSamples())return;
        const auto arrival=Clock::now();
        AVFrame* staged=nullptr;bool written=false,commitPicture=false;
        // A new picture's reference copy runs when this call returns, after the publish below.
        struct CommitAfterPublish{Impl& p;const uint8_t* data;bool& owed;~CommitAfterPublish(){if(owed)commitCaptureSample(p.layout,data,p.pictureReference);}} commitLater{*this,data,commitPicture};
        {std::lock_guard lock(mutex);if(stagingFrame&&!stagingBusy){stagingBusy=true;staged=stagingFrame;}}
        if(staged)written=writeCaptureFrame(layout,data,bytes,*staged,verticalFlip.load(),pictureCompare.load(std::memory_order_relaxed)?&pictureReference:nullptr,&commitPicture);
        {
            std::lock_guard lock(mutex);
            if(staged)stagingBusy=false;
            if(!staged||!written||!pendingFrame){++dropped;return;}
            // Continue the stream's timeline from the last DirectShow sample instead of jumping
            // to the card's clock, so the audio mapping and cadence checks see one timeline.
            if(!externalTimeAnchored||(discontinuity&&received&&deviceSeconds+externalTimeOffset<=lastCallbackTime)){
                externalTimeOffset=(received?lastCallbackTime+(nominalDuration100ns>0?double(nominalDuration100ns)/1e7:1.0/60):0.0)-deviceSeconds;
                externalTimeAnchored=true;
            }
            const double time=deviceSeconds+externalTimeOffset;
            std::swap(stagingFrame,pendingFrame);
            if(pending)++dropped;
            pendingDiscontinuity=captureDiscontinuity(pending,pendingDiscontinuity,discontinuity,received>0,lastCallbackTime,time,info.averageFps);
            pending=true;pendingRetained=false;pendingTime=time;pendingArrival=arrival;
            pendingNativePts100ns=nativePts100ns;
            pendingSequence=received+1;lastCallbackTime=time;
            pendingDuration=captureDuration(0,duration100ns,duration100ns>0,nominalDuration100ns);
            if(!received)firstArrival=arrival;
            ++received;latestArrival=arrival;
            recentArrivals.push_back(arrival);
            while(recentArrivals.size()>1&&(recentArrivals.size()>1024||arrival-recentArrivals.front()>std::chrono::seconds(2)))recentArrivals.pop_front();
            if(frameEvent)SetEvent(frameEvent);
        }
        wake.notify_one();
    }
    bool allocateFrames(const SourceOpenDesc& desc){auto& p=*this;
    // Native capture with the graph's device: the three mailbox frames are
    // D3D12 upload buffers, so the callback's copy is the only CPU copy of a
    // frame (CaptureUploadFrame.h). Semiplanar and packed layouts keep their
    // format; planar I420/YV12 becomes NV12. Layouts that are converted per
    // pixel on the CPU (NV21, legacy rollback, 32-bit RGB) keep ordinary frames,
    // as does VEYRA_TEST_CAPTURE_CPU_FRAMES=1 for A/B runs.
    const bool packed10=p.layout.packing==CapturePacking::V210||p.layout.packing==CapturePacking::Rgb10xLE;
    AVPixelFormat uploadFormat=AV_PIX_FMT_NONE;
    if(desc.d3d12Device&&!p.compressedPath&&GetEnvironmentVariableW(L"VEYRA_TEST_CAPTURE_CPU_FRAMES",nullptr,0)==0){
        const bool legacyYuy2=p.layout.format==AV_PIX_FMT_YUYV422&&(p.layout.packing==CapturePacking::Uyvy||p.layout.packing==CapturePacking::Yvyu);
        if(packed10)uploadFormat=AV_PIX_FMT_BGRA;
        else if(p.layout.planes==3&&p.layout.format==AV_PIX_FMT_YUV420P&&p.info.width%2==0&&p.info.height%2==0)uploadFormat=AV_PIX_FMT_NV12;
        else if(p.layout.planes==(pipeline::captureUploadPixelBytes(p.layout.format)&&pipeline::captureUploadSemiplanar(p.layout.format)?2u:1u)&&
            p.layout.packing!=CapturePacking::Nv21&&!legacyYuy2)uploadFormat=p.layout.format;
    }
    const bool uploadFrames=uploadFormat!=AV_PIX_FMT_NONE;
    unsigned uploadBacked=0;
    for(auto** f:{&p.frame,&p.pendingFrame,&p.stagingFrame}){
        *f=uploadFrames?pipeline::allocCaptureUploadFrame(static_cast<ID3D12Device*>(desc.d3d12Device),uploadFormat,unsigned(p.info.width),unsigned(p.info.height),packed10):nullptr;
        if(*f){++uploadBacked;continue;}
        *f=av_frame_alloc();if(!*f)return false;
        (*f)->format=p.layout.format;(*f)->width=p.info.width;(*f)->height=p.info.height;
        // 256-byte row alignment matches the graph's D3D12 upload pitch, so
        // the ingest copy is one memcpy per plane instead of one per row.
        if(av_frame_get_buffer(*f,256)<0)return false;
    }
    log::info("capture",std::format("mailbox frames uploadBacked={} of 3 layoutFormat={} frameFormat={} (single CPU copy when 3)",uploadBacked,int(p.layout.format),int(uploadFrames&&uploadBacked==3?uploadFormat:p.layout.format)));
    p.stagingBusy=false;
    if(!p.frameEvent)p.frameEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    else ResetEvent(p.frameEvent);
    return p.frameEvent!=nullptr;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** pp)override{if(!pp)return E_POINTER;*pp=nullptr;if(id==IID_IUnknown||id==__uuidof(ISampleGrabberCB)){*pp=static_cast<ISampleGrabberCB*>(this);AddRef();return S_OK;}return E_NOINTERFACE;}
    ULONG STDMETHODCALLTYPE AddRef()override{return ++refs;}ULONG STDMETHODCALLTYPE Release()override{return --refs;}
    // Decode worker loop: pop a compressed payload, decode it with our own
    // backend (software MJPEG / D3D12VA for H.264/HEVC/AV1/VP9), then hand the
    // result to the mailbox. No source lock is held during decoding.
    void mjpegLoop(CaptureCompressedDecoder& decoder){
        for(;;){
            CompressedSample sample;AVFrame* target=nullptr;
            {
                std::unique_lock lock(mutex);
                decodeWake.wait(lock,[&]{return decodeStop||(!compressedQueue.empty()&&!compressedFree.empty());});
                if(decodeStop)return;
                sample=std::move(compressedQueue.front());compressedQueue.pop_front();
                target=compressedFree.back();compressedFree.pop_back();
            }
            // Upload-backed target: written once, straight into GPU upload memory.
            pipeline::selectCaptureUploadTarget(*target);
            if(auto* upload=pipeline::captureUploadFrame(target))upload->contentPictureId=0;
            AVFrame* decodedFrame=nullptr;bool hardware=false;
            // Wall time through final conversion or CUDA completion, excluding
            // queue residence, target selection and the publication lock.
            const auto decodeStart = Clock::now();
            const bool produced=decoder.decode(sample.payload.data(),sample.payload.size(),int64_t(sample.time*1e7),target,&decodedFrame,hardware)&&!hardware;
            const auto elapsed = Clock::now() - decodeStart;
            {
                std::lock_guard lock(mutex);
                if(sample.payload.capacity())returnPayload(std::move(sample.payload));
                if(!produced){++compressedErrors;compressedFree.push_back(target);continue;}
                mjpegWindow.add(elapsed, decoder.mjpegBackend(), Clock::now());
                if(sample.order<=lastPublishedOrder){
                    // A newer picture is already in the mailbox.
                    ++reorderDrops;++compressedDropped;++dropped;compressedFree.push_back(target);continue;
                }
                lastPublishedOrder=sample.order;
                if(pendingFrame){compressedFree.push_back(pendingFrame);if(pending)++dropped;}
                pendingFrame=target;pendingIsHardware=false;
                pendingDiscontinuity=(pending&&pendingDiscontinuity)||sample.bad;
                pending=true;pendingTime=sample.time;pendingArrival=sample.arrival;pendingOrder=sample.order;
                pendingDuration=captureDuration(sample.start,sample.end,sample.completeTime,nominalDuration100ns);
                ++compressedDecoded;
                if((compressedDecoded%600)==0)log::info("capture-decode",std::format("decoded={} errors={} queueDrops={} reorderDrops={} decodeMs={:.3f} convertMs={:.3f} workers={} backend={} (parallel MJPEG)",
                    compressedDecoded,compressedErrors,compressedDropped,reorderDrops,decoder.decodeMsAverage(),decoder.convertMsAverage(),1+extraDecodeThreads.size(),decoder.backendName()));
                if(frameEvent)SetEvent(frameEvent);
            }
            wake.notify_one();decodeWake.notify_one();
        }
    }
    void decodeLoop(){
        std::deque<CompressedSample> metadata;
        bool recoveryBoundary=false;
        bool draining=false;
        for(;;){
            CompressedSample sample;AVFrame* target=nullptr;
            {
                std::unique_lock lock(mutex);
                // The worker needs both a payload and a frame it may write
                // into; the pool is refilled by read() releasing the caller's
                // previous frame.
                decodeWake.wait(lock,[&]{return decodeStop||((draining||!compressedQueue.empty())&&workerFrame!=nullptr);});
                if(decodeStop)return; // close() clears the queue; do not decode without a write target
                if(!draining){sample=std::move(compressedQueue.front());compressedQueue.pop_front();}
                target=workerFrame;workerFrame=nullptr;
            }
            AVFrame* decodedFrame=nullptr;bool hardware=false;
            if(sample.reset){compressedDecoder.recoverAtKeyframe();metadata.clear();recoveryBoundary=true;}
            CompressedSample stamp;
            stamp.time=sample.time;stamp.arrival=sample.arrival;stamp.start=sample.start;stamp.end=sample.end;
            stamp.completeTime=sample.completeTime;stamp.bad=sample.bad;stamp.order=sample.order;
            if(!draining){metadata.push_back(stamp);if(metadata.size()>64)metadata.pop_front();}
            // Upload-backed target (single-thread MJPEG): choose upload memory or CPU fallback
            // before decoding so the decoder never overwrites a GPU-busy buffer or leaves
            // direct=false with data[] pointing at write-combined upload memory.
            pipeline::selectCaptureUploadTarget(*target);
            if(auto* upload=pipeline::captureUploadFrame(target))upload->contentPictureId=0;
            const auto decodeStart = Clock::now();
            const bool produced=compressedDecoder.decode(draining?nullptr:sample.payload.data(),draining?0:sample.payload.size(),
                int64_t(sample.time*1e7),target,&decodedFrame,hardware);
            const auto elapsed = Clock::now() - decodeStart;
            if(!draining&&sample.payload.capacity()){std::lock_guard lock(mutex);returnPayload(std::move(sample.payload));}
            if(!produced){
                draining=false;
                // A decoder that needs more input before it can emit a frame is
                // normal for the first payload; a real error is not.
                if(!compressedDecoder.waitingForInput())++compressedErrors;
                std::lock_guard lock(mutex);
                workerFrame=target; // no output consumed the frame
                continue;
            }
            draining=codec!=CaptureCodec::Mjpeg;
            const int64_t decodedPts=decodedFrame->pts!=AV_NOPTS_VALUE?decodedFrame->pts:decodedFrame->best_effort_timestamp;
            if(decodedPts==AV_NOPTS_VALUE){
                log::warn("capture-decode","discarding decoded frame without a presentation timestamp");
                recoveryBoundary=true;
                std::lock_guard lock(mutex);workerFrame=target;++compressedErrors;++dropped;continue;
            }
            const auto match=std::find_if(metadata.begin(),metadata.end(),[&](const auto& item){return int64_t(item.time*1e7)==decodedPts;});
            if(match!=metadata.end()){stamp=*match;metadata.erase(match);}
            else{
                log::warn("capture-decode","discarding decoded frame without matching input metadata");
                recoveryBoundary=true;
                std::lock_guard lock(mutex);workerFrame=target;++compressedErrors;++dropped;continue;
            }
            {
                std::lock_guard lock(mutex);
                if (codec == CaptureCodec::Mjpeg)
                    mjpegWindow.add(elapsed, compressedDecoder.mjpegBackend(), Clock::now());
                if(hardware){
                    AVFrame* cloned=av_frame_clone(decodedFrame);
                    if(!cloned){++compressedErrors;workerFrame=target;continue;}
                    if(pending)++dropped;          // mailbox semantics: newest wins
                    if(pendingHardware)av_frame_free(&pendingHardware);
                    pendingHardware=cloned;
                    workerFrame=target;
                }else{
                    // The caller only releases its frame on the next read, so
                    // a replaced pending frame goes back to the pool instead of
                    // being reused directly.
                    if(pending){compressedFree.push_back(pendingFrame);++dropped;}
                    pendingFrame=target;
                    if(!compressedFree.empty()){workerFrame=compressedFree.back();compressedFree.pop_back();}
                }
                pendingIsHardware=hardware;
                pendingDiscontinuity=(pending&&pendingDiscontinuity)||stamp.bad||recoveryBoundary;
                recoveryBoundary=false;
                pending=true;pendingTime=stamp.time;pendingArrival=stamp.arrival;pendingOrder=stamp.order;
                pendingDuration=captureDuration(stamp.start,stamp.end,stamp.completeTime,nominalDuration100ns);
                ++compressedDecoded;
                if((compressedDecoded%600)==0)log::info("capture-decode",std::format("decoded={} errors={} queueDrops={} decodeMs={:.3f} convertMs={:.3f} backend={} (decode worker)",compressedDecoded,compressedErrors,compressedDropped,compressedDecoder.decodeMsAverage(),compressedDecoder.convertMsAverage(),compressedDecoder.backendName()));
                // Signal under mutex so readWithWait()'s ResetEvent can never race ahead of SetEvent.
                if(frameEvent)SetEvent(frameEvent);
            }
            wake.notify_one();decodeWake.notify_one();
        }
    }
    HRESULT STDMETHODCALLTYPE SampleCB(double time,IMediaSample* sample)override{
        if(!acceptingSamples()||magewellDelivering.load())return S_OK;
        // Register the DirectShow delivery thread with MMCSS once; the handle
        // lives for the thread (revert happens when the thread exits).
        static thread_local HANDLE mmcss=[]{DWORD index=0;HANDLE h=AvSetMmThreadCharacteristicsW(L"Pro Audio",&index);if(!h)log::warn("capture","MMCSS unavailable for the capture callback thread");return h;}();(void)mmcss;
        const auto arrival=Clock::now();BYTE* data=nullptr;
        REFERENCE_TIME sampleStart=0,sampleEnd=0;
        const HRESULT timeHr=sample?sample->GetTime(&sampleStart,&sampleEnd):E_POINTER;
        const bool hasStartTime=SUCCEEDED(timeHr);
        const bool hasStopTime=timeHr==S_OK;
        if(!hasStopTime)sampleEnd=0;
        const bool valid=sample&&std::isfinite(time)&&SUCCEEDED(sample->GetPointer(&data))&&data&&
            (compressedPath?sample->GetActualDataLength()>0:sample->GetActualDataLength()>=LONG(layout.sampleBytes));
        bool enqueued=false,publishedNewPending=false;uint64_t timingSequence=0,repeatCount=0;int64_t copied100ns=0;double lockWaitMs=0,arrivalDeltaMs=0,ptsDeltaMs=0;
        // Native path: claim the staging frame, copy outside the lock.
        AVFrame* staged=nullptr;bool stagedOk=false,probeNow=false,commitPicture=false,skippedRepeatCopy=false;CaptureSignalSample signalSample;
        bool canSkipRepeatCopy=false;uint64_t unreadPictureId=0;
        // A new picture's reference copy runs when this call returns (every path), after the publish below.
        struct CommitAfterPublish{Impl& p;const uint8_t* data;bool& owed;~CommitAfterPublish(){if(owed)commitCaptureSample(p.layout,data,p.pictureReference);}} commitLater{*this,data,commitPicture};
        if(valid&&!compressedPath){
            {std::lock_guard lock(mutex);if(stagingFrame&&!stagingBusy){stagingBusy=true;staged=stagingFrame;}
                if(!pendingRetained&&pending&&pendingSequence==received&&retainFirstUnread.load(std::memory_order_relaxed)&&pendingFrame){
                    const auto* unread=pipeline::captureUploadFrame(pendingFrame);
                    if(unread&&unread->pictureValid&&!unread->pictureRepeat){canSkipRepeatCopy=true;unreadPictureId=unread->pictureId;}
                }
                if(signalProbeEnabled&&arrival>=nextSignalProbe){nextSignalProbe=arrival+std::chrono::seconds(1);probeNow=true;}}
            if(probeNow)signalSample=sampleCaptureSignal(layout,data,size_t(sample->GetActualDataLength()));
            if(staged)stagedOk=writeCaptureFrame(layout,data,size_t(sample->GetActualDataLength()),*staged,verticalFlip.load(),pictureCompare.load(std::memory_order_relaxed)?&pictureReference:nullptr,&commitPicture,canSkipRepeatCopy?&skippedRepeatCopy:nullptr,unreadPictureId);
        }
        {
            std::lock_guard lock(mutex);
            if(probeNow){
                const bool wasBlack=signalProbe.persistentBlack();signalProbe.observe(signalSample);
                if(signalProbe.samples<=6||wasBlack!=signalProbe.persistentBlack()||signalProbe.samples%30==0)
                    log::info("capture-source-pixels",std::format("samples={} known={} points={} min={} max={} mean={:.2f} chromaDeviation={} blackLike={} blackStreak={} persistentBlack={} sourceCpuSample=1 notSignalDetection=1",
                        signalProbe.samples,signalSample.known,signalSample.points,signalSample.minimum,signalSample.maximum,signalSample.mean,signalSample.chromaDeviation,signalSample.blackLike,signalProbe.blackStreak,signalProbe.persistentBlack()));
            }
            lockWaitMs=std::chrono::duration<double,std::milli>(Clock::now()-arrival).count();
            // The compressed path decodes in its own worker and keeps its own
            // frame pool, so the preallocated NV12 mailbox is legitimately
            // empty between reads; only the native path requires it here.
            if(!valid||(!compressedPath&&!pendingFrame)){callbackError=true;if(staged)stagingBusy=false;}
            else {
                const double previous=lastCallbackTime;
                if(received){arrivalDeltaMs=std::chrono::duration<double,std::milli>(arrival-latestArrival).count();ptsDeltaMs=(time-previous)*1000;}
                const bool driverFlag=sample->IsDiscontinuity()==S_OK;
                const bool validSampleTime=hasStartTime&&(!hasStopTime||sampleEnd>sampleStart);
                const bool mjpegPath=compressedPath&&codec==CaptureCodec::Mjpeg;
                const bool driverBreak=mjpegPath
                    ?captureMjpegDriverBreak(driverFlag,validSampleTime,received>0,time-previous,arrivalDeltaMs/1000,info.averageFps)
                    :driverDiscontinuity.observe(driverFlag,!compressedPath,
                        validSampleTime,received>0,time-previous,arrivalDeltaMs/1000,info.averageFps);
                if(driverFlag&&!driverBreak){
                    ++suppressedDriverDiscontinuities;
                    if(suppressedDriverDiscontinuities<=4||suppressedDriverDiscontinuities%600==0)
                        log::warn("capture-driver-flag",std::format("suppressed={} {} discontinuity flag with continuous timestamps; ptsDeltaMs={:.4f} arrivalDeltaMs={:.4f}",suppressedDriverDiscontinuities,mjpegPath?"isolated MJPEG":"persistent raw-video",ptsDeltaMs,arrivalDeltaMs));
                }
                // Interframe packet PTS may move backwards in decode order.
                // Apply cadence checks to decoded output, not B-frame packets.
                const bool clockBreak=received&&(!compressedPath||codec==CaptureCodec::Mjpeg)&&
                    captureClockBreak(previous,time,info.averageFps);
                if(driverBreak||clockBreak){
                    ++discontinuitySamples;
                    if(discontinuitySamples<=4||discontinuitySamples%120==0)
                        log::warn("capture-discontinuity",std::format("source={} count={} driverFlag={} clockBreak={} previousPtsMs={:.4f} ptsMs={:.4f} deltaMs={:.4f} arrivalDeltaMs={:.4f} sampleStart={} sampleEnd={} completeTime={} nominalFps={:.4f}",received+1,discontinuitySamples,driverBreak,clockBreak,previous*1000,time*1000,(time-previous)*1000,received?std::chrono::duration<double,std::milli>(arrival-latestArrival).count():0.0,sampleStart,sampleEnd,hasStopTime,info.averageFps));
                }
                // Copy directly into our bounded mailbox; read() swaps frames
                // under this lock, so the frame consumed by the GPU is untouched.
                // Compressed payloads are decoded by our own backend instead of
                // being expanded by the system graph's decoder/color converter.
                if(compressedPath){
                    // MPEG chain: the callback only copies the compressed
                    // payload; the decode worker produces the NV12 frame.
                    const auto* payload=reinterpret_cast<const uint8_t*>(data);
                    const size_t bytes=size_t(sample->GetActualDataLength());
                    CompressedSample entry;entry.payload=takePayload();entry.payload.assign(payload,payload+bytes);
                    if(compressedQueue.size()>=compressedQueueLimit){
                        // MJPEG is intra-only: dropping a queued packet skips one picture and
                        // leaves every other frame and its timestamp intact. It is counted
                        // as a drop (bounded skip keeps NR/FG history), never as a
                        // discontinuity - marking it bad reset the whole temporal history
                        // on every overflow (field log: ~20 resets per second at 1440p144).
                        if(codec==CaptureCodec::Mjpeg){returnPayload(std::move(compressedQueue.front().payload));compressedQueue.pop_front();++compressedDropped;++dropped;}
                        else{
                            compressedDropped+=compressedQueue.size();dropped+=compressedQueue.size();
                            for(auto& queued:compressedQueue)returnPayload(std::move(queued.payload));
                            compressedQueue.clear();entry.reset=true;entry.bad=true;
                            log::warn("capture-decode","compressed queue overflow: discard damaged history and recover at keyframe");
                        }
                    }
                    entry.time=time;entry.arrival=arrival;entry.start=sampleStart;entry.end=sampleEnd;entry.completeTime=hasStopTime;
                    entry.order=++compressedOrder;
                    entry.bad=entry.bad||driverBreak||clockBreak;
                    entry.reset=entry.reset||((driverBreak||clockBreak)&&codec!=CaptureCodec::Mjpeg);
                    compressedQueue.push_back(std::move(entry));enqueued=true;
                }else{
                    bool retain=false;
                    if(staged){
                        stagingBusy=false;
                        if(!stagedOk){callbackError=true;wake.notify_one();return S_OK;}
                        // A repeat of the unread first copy would delay the
                        // same picture by a full slot. Keep it for one callback;
                        // on a longer backlog the mailbox still takes the latest.
                        if(!pendingRetained&&pending&&pendingSequence==received&&!driverBreak&&!clockBreak&&
                           retainFirstUnread.load(std::memory_order_relaxed)){
                            const auto* incoming=pipeline::captureUploadFrame(staged);
                            const auto* unread=pipeline::captureUploadFrame(pendingFrame);
                            retain=incoming&&unread&&incoming->pictureValid&&unread->pictureValid&&incoming->pictureRepeat&&
                                !unread->pictureRepeat&&incoming->pictureId==unread->pictureId;
                        }
                        if(!retain&&skippedRepeatCopy){
                            // Pending state changed while unlocked; finish copying pixels while
                            // preserving the valid picture comparison metadata on staged.
                            stagedOk=copyCapturePixels(layout,data,size_t(sample->GetActualDataLength()),*staged,verticalFlip.load());
                            if(!stagedOk){callbackError=true;wake.notify_one();return S_OK;}
                        }
                        if(!retain)std::swap(stagingFrame,pendingFrame);
                    }else{
                        // Staging frame unavailable (should not happen once
                        // configured); keep the locked copy as a safe fallback.
                        if(!writeCaptureFrame(layout,data,size_t(sample->GetActualDataLength()),*pendingFrame,verticalFlip.load(),pictureCompare.load(std::memory_order_relaxed)?&pictureReference:nullptr)){callbackError=true;wake.notify_one();return S_OK;}
                    }
                    if(pending&&!retain)++dropped;
                    if(retain){
                        repeatCount=++retainedRepeats;
                        pendingRetained=true;
                        // Advance sequence to the folded repeat slot while keeping the first
                        // copy's timestamp/arrival so CaptureHalfRate does not drop the frame.
                        pendingSequence=received+1;
                    }else{
                        // Preserve a driver/clock break when its sample is overwritten.
                        pendingDiscontinuity=captureDiscontinuity(pending,pendingDiscontinuity,
                            driverBreak,received>0,previous,time,info.averageFps);
                        publishedNewPending=true;
                        pending=true;pendingRetained=false;pendingTime=time;pendingArrival=arrival;
                        pendingSequence=received+1;pendingNativePts100ns=0;
                        pendingDuration=captureDuration(sampleStart,sampleEnd,hasStopTime,nominalDuration100ns);
                    }
                }
                if(watchDriverCadence){
                    if(clockBreak)driverAgeAnchored=false;
                    const auto driverAge=hasStartTime?observeDriverAge(sampleStart,arrival):-1;
                    if(driverBreak||clockBreak||!hasStartTime)driverCadence.reset();
                    else if(driverCadence.observe(
                        std::chrono::duration_cast<std::chrono::nanoseconds>(arrival.time_since_epoch()).count()/100,
                        sampleStart,driverAge,nominalDuration100ns,dropped)){
                        driverCadenceLost=true;
                        log::warn("capture-driver-rate",std::format("lowCallbackRate=1 samplePts100ns={} clockAgeMs={:.1f} expectedFps={:.3f} dropped={}",
                            sampleStart,double(driverAge)/10000,info.averageFps,dropped));
                    }
                }
                lastCallbackTime=time;
                if(!received)firstArrival=arrival;
                ++received;latestArrival=arrival;
                recentArrivals.push_back(arrival);
                while(recentArrivals.size()>1&&(recentArrivals.size()>1024||arrival-recentArrivals.front()>std::chrono::seconds(2)))recentArrivals.pop_front();
                timingSequence=received;copied100ns=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count()/100;
                // Signal manual-reset frameEvent while holding mutex so readWithWait()
                // cannot consume pending + ResetEvent before SetEvent fires (stale-signal spin).
                if((publishedNewPending||callbackError||driverCadenceLost)&&frameEvent)SetEvent(frameEvent);
            }
        }
        if(enqueued)decodeWake.notify_one();
        if(repeatCount==1||(repeatCount&&repeatCount%50==0))
            log::info("capture-mailbox",std::format("retainedFirstCopies={} (same-picture repeat discarded, original timestamp retained)",repeatCount));
        if(timingSequence&&(timingSequence%120==0||lockWaitMs>5))log::info("capture-callback",std::format("source={} entryToLockMs={:.3f} entryToCopiedMs={:.3f} bytes={} compressed={} arrivalDeltaMs={:.3f} ptsDeltaMs={:.3f} sampleDurationMs={:.3f} (callback cost, not display latency)",timingSequence,lockWaitMs,(copied100ns-std::chrono::duration_cast<std::chrono::nanoseconds>(arrival.time_since_epoch()).count()/100)/10000.0,sample->GetActualDataLength(),compressedPath,arrivalDeltaMs,ptsDeltaMs,hasStopTime?double(sampleEnd-sampleStart)/10000:-1));
        if(log::verboseFrameLogs()&&timingSequence)log::info("capture-ingress-sample",std::format("source={} arrival={} copied={} compressed={}",timingSequence,std::chrono::duration_cast<std::chrono::nanoseconds>(arrival.time_since_epoch()).count()/100,copied100ns,compressedPath));
        wake.notify_one();return S_OK;
    }
    HRESULT STDMETHODCALLTYPE BufferCB(double,BYTE*,long)override{return E_NOTIMPL;}
};
CaptureCardSource::CaptureCardSource():p_(std::make_unique<Impl>()){}
HANDLE CaptureCardSource::frameEvent()const{return p_->frameEvent;}
CaptureCardSource::~CaptureCardSource(){close();if(p_->frameEvent){CloseHandle(p_->frameEvent);p_->frameEvent=nullptr;}}
std::vector<CaptureDevice> CaptureCardSource::deviceDetails(bool audio,bool includePcmLayouts){
    std::vector<CaptureDevice> result;
    for(auto& moniker:monikers(audio)){
        CaptureDevice device;device.name=propertyString(moniker.Get(),L"FriendlyName");
        if(device.name.empty())device.name=L"Unknown capture device";
        device.path=monikerPath(moniker.Get());
        if(!audio||includePcmLayouts){
            ComPtr<IBaseFilter> filter;
            if(SUCCEEDED(safeBindToObject(moniker.Get(),filter,audio?"deviceDetails-audio":"deviceDetails-video"))){
                if(includePcmLayouts){
                    const auto pins=audioOutputPins(filter.Get());
                    device.hasEmbeddedAudio=!audio&&!pins.empty();
                    for(const auto& pin:pins)
                        for(const auto& type:surroundAudioFormats(pin.Get()))
                            device.pcmSurroundLayouts|=1u<<pcmSurroundChannels(*type);
                }else{
                    ComPtr<IPin> pin;
                    device.hasEmbeddedAudio=SUCCEEDED(findAudioOutputPin(filter.Get(),pin));
                }
            }
        }
        result.push_back(std::move(device));
    }
    if(!audio)for(auto& device:decklink::devices())result.push_back({std::move(device.name),std::move(device.path),true,false});
    if(audio)for(auto& endpoint:WasapiAudioInput::devices())result.push_back({std::move(endpoint.name),std::move(endpoint.id),false,true});
    return result;
}
std::vector<unsigned> CaptureCardSource::probeSurroundPcmLayouts(std::wstring_view devicePath,bool audio){
    if(devicePath.empty()||(!audio&&decklink::isPath(devicePath)))return {};
    ComPtr<IBaseFilter> filter;
    if(!bindPath(devicePath,audio,filter))return {};
    unsigned mask=0;
    for(const auto& pin:audioOutputPins(filter.Get()))
        for(const auto& type:surroundAudioFormats(pin.Get()))
            if(const unsigned channels=pcmSurroundChannels(*type))mask|=1u<<channels;
    std::vector<unsigned> layouts;
    if(mask&(1u<<6))layouts.push_back(6u);
    if(mask&(1u<<8))layouts.push_back(8u);
    return layouts;
}
std::vector<std::wstring> CaptureCardSource::devices(bool audio){std::vector<std::wstring> result;for(auto& device:deviceDetails(audio))result.push_back(std::move(device.name));return result;}
namespace {
std::wstring_view captureHardwareInstance(std::wstring_view path) {
    constexpr std::wstring_view monikerPrefix = L"@device:pnp:";
    if (path.starts_with(monikerPrefix)) path.remove_prefix(monikerPrefix.size());
    const auto interfaceClass = path.find(L"#{");
    if (!path.starts_with(L"\\\\?\\") || interfaceClass == std::wstring_view::npos) return {};
    return path.substr(0, interfaceClass);
}

bool sameCaptureHardwareInstance(std::wstring_view lhs, std::wstring_view rhs) {
    return !lhs.empty() && lhs.size() == rhs.size() &&
        CompareStringOrdinal(lhs.data(), int(lhs.size()), rhs.data(), int(rhs.size()), TRUE) == CSTR_EQUAL;
}

std::wstring elgatoAudioModel(std::wstring name) {
    std::ranges::transform(name, name.begin(), [](wchar_t ch) { return wchar_t(std::towlower(ch)); });
    std::wstring_view model = name;
    const auto parenthesis = model.find(L" (");
    if (parenthesis != std::wstring_view::npos && model.ends_with(L")")) {
        const auto prefix = model.substr(0, parenthesis);
        auto wrapped = model.substr(parenthesis + 2, model.size() - parenthesis - 3);
        // Strip Windows duplicate-instance prefix such as "2- Elgato 4K X".
        if (wrapped.size() > 3 && wrapped[0] >= L'0' && wrapped[0] <= L'9' && wrapped[1] == L'-' && wrapped[2] == L' ')
            wrapped.remove_prefix(3);
        if ((prefix == L"audio interface" || prefix == L"digital audio interface" ||
             prefix == LR"(数字音频接口)" || prefix == LR"(音频接口)" ||
             prefix.starts_with(L"elgato ") || prefix.starts_with(L"game capture ")) &&
            (wrapped.starts_with(L"elgato ") || wrapped.starts_with(L"game capture "))) model = wrapped;
    }
    for (const std::wstring_view brand : {L"elgato ", L"game capture "})
        if (model.starts_with(brand)) model.remove_prefix(brand.size());
    if (model.ends_with(L" audio")) model.remove_suffix(6);
    return std::wstring(model);
}

std::wstring captureToLower(std::wstring_view src) {
    std::wstring out(src);
    std::ranges::transform(out, out.begin(), [](wchar_t ch) { return wchar_t(std::towlower(ch)); });
    return out;
}

bool captureEqualI(std::wstring_view a, std::wstring_view b) {
    return !a.empty() && a.size() == b.size() &&
        CompareStringOrdinal(a.data(), int(a.size()), b.data(), int(b.size()), TRUE) == CSTR_EQUAL;
}

std::wstring pnpInstanceFromHardwarePath(std::wstring_view path) {
    const auto inst = captureHardwareInstance(path);
    if (inst.size() <= 4 || !inst.starts_with(L"\\\\?\\")) return {};
    std::wstring out(inst.substr(4));
    for (auto& ch : out) if (ch == L'#') ch = L'\\';
    return out;
}

std::wstring queryPnpParent(const std::wstring& instanceId) {
    if (instanceId.empty()) return {};
    DEVINST dev = 0, parent = 0;
    std::wstring mutableId = instanceId;
    if (CM_Locate_DevNodeW(&dev, mutableId.data(), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) return {};
    if (CM_Get_Parent(&parent, dev, 0) != CR_SUCCESS) return {};
    wchar_t buf[MAX_DEVICE_ID_LEN]{};
    if (CM_Get_Device_IDW(parent, buf, MAX_DEVICE_ID_LEN, 0) != CR_SUCCESS) return {};
    return std::wstring(buf);
}

std::wstring extractAudioEndpointPnpId(const CaptureDevice& audio) {
    if (audio.wasapi) {
        if (audio.path.starts_with(L"{")) return L"SWD\\MMDEVAPI\\" + audio.path;
        return {};
    }
    // DirectShow Wave wrapper: @device:cm:{...}\wave:{ENDPOINT-GUID}
    const auto lower = captureToLower(audio.path);
    const auto wavePos = lower.find(L"\\wave:{");
    if (wavePos != std::wstring::npos) {
        const auto guidStart = wavePos + 6;
        const auto guidEnd = audio.path.find(L'}', guidStart);
        if (guidEnd != std::wstring::npos) {
            return L"SWD\\MMDEVAPI\\{0.0.1.00000000}." + audio.path.substr(guidStart, guidEnd - guidStart + 1);
        }
    }
    return {};
}

bool sameCapturePnpHardware(std::wstring_view videoRawInst, const std::wstring& videoPnp,
                            const std::wstring& videoUsbCompositeParent, const CaptureDevice& audio) {
    if (!videoRawInst.empty() && sameCaptureHardwareInstance(videoRawInst, captureHardwareInstance(audio.path)))
        return true;
    if (videoPnp.empty()) return false;
    std::wstring audioPnp = pnpInstanceFromHardwarePath(audio.path);
    if (audioPnp.empty()) audioPnp = extractAudioEndpointPnpId(audio);
    if (audioPnp.empty()) return false;
    if (captureEqualI(audioPnp, videoPnp)) return true;
    const auto p1 = queryPnpParent(audioPnp);
    if (captureEqualI(p1, videoPnp)) return true;
    if (!videoUsbCompositeParent.empty()) {
        if (captureEqualI(p1, videoUsbCompositeParent)) return true;
        if (!p1.empty()) {
            const auto p2 = queryPnpParent(p1);
            if (captureEqualI(p2, videoUsbCompositeParent)) return true;
        }
    }
    return false;
}

int scoreCaptureAudioKind(std::wstring_view lower) {
    // Match both English and localized zh-CN Windows audio endpoint names (non-UI device strings).
    if (lower.find(L"mic") != std::wstring_view::npos ||
        lower.find(LR"(麦克风)") != std::wstring_view::npos ||
        lower.find(L"headset") != std::wstring_view::npos ||
        lower.find(LR"(耳机)") != std::wstring_view::npos ||
        lower.find(L"chat") != std::wstring_view::npos) {
        return -100;
    }
    if (lower.find(L"line in") != std::wstring_view::npos ||
        lower.find(L"line-in") != std::wstring_view::npos ||
        lower.find(L"linein") != std::wstring_view::npos ||
        lower.find(LR"(线路输入)") != std::wstring_view::npos ||
        lower.find(L"aux") != std::wstring_view::npos) {
        return -60;
    }
    if (lower.find(L"hdmi") != std::wstring_view::npos ||
        lower.find(L"digital audio") != std::wstring_view::npos ||
        lower.find(LR"(数字音频)") != std::wstring_view::npos ||
        lower.find(L"spdif") != std::wstring_view::npos ||
        lower.find(L"displayport") != std::wstring_view::npos) {
        return 120;
    }
    if (lower.find(L"audio") != std::wstring_view::npos ||
        lower.find(LR"(音频)") != std::wstring_view::npos ||
        lower.find(L"capture") != std::wstring_view::npos ||
        lower.find(L"sound") != std::wstring_view::npos) {
        return 80;
    }
    return 30;
}
}

std::optional<int> CaptureCardSource::recommendElgatoCaptureAudio(std::wstring_view videoPath,
    std::span<const CaptureDevice> videoDevices, std::span<const CaptureDevice> audioDevices) {
    const auto video = std::ranges::find_if(videoDevices, [&](const auto& device) { return device.path == videoPath; });
    if (video == videoDevices.end()) return {};
    const auto instance = captureHardwareInstance(video->path);
    if (instance.empty() || !isElgatoDevice(video->name)) return {};
    const std::optional<int> embedded = video->hasEmbeddedAudio ? std::optional{kCaptureAudioFromVideoDevice} : std::nullopt;

    const std::wstring videoPnp = pnpInstanceFromHardwarePath(video->path);
    const std::wstring videoPnpLower = captureToLower(videoPnp);
    std::wstring videoUsbCompositeParent;
    if (videoPnpLower.starts_with(L"usb\\") && videoPnpLower.find(L"&mi_") != std::wstring::npos) {
        const auto parent = queryPnpParent(videoPnp);
        if (captureToLower(parent).starts_with(L"usb\\vid_")) videoUsbCompositeParent = parent;
    }
    const auto model = elgatoAudioModel(video->name);
    const bool uniqueModelCard = !model.empty() &&
        std::ranges::count_if(videoDevices, [&](const auto& device) { return elgatoAudioModel(device.name) == model; }) == 1;

    // 1. Prefer an independent WASAPI endpoint for this card to keep audio off
    // the shared DirectShow video graph (avoids WaveIn E_FAIL and graph stops).
    {
        std::optional<int> hwWasapi;
        bool hwWasapiAmbiguous = false;
        for (size_t i = 0; i < audioDevices.size(); ++i) {
            const auto& audio = audioDevices[i];
            if (!audio.wasapi || audio.virtualSpeaker) continue;
            if (!sameCapturePnpHardware(instance, videoPnp, videoUsbCompositeParent, audio)) continue;
            if (scoreCaptureAudioKind(captureToLower(audio.name)) < 0) continue;
            if (hwWasapi) { hwWasapiAmbiguous = true; break; }
            hwWasapi = int(i);
        }
        if (hwWasapi && !hwWasapiAmbiguous) return hwWasapi;

        if (uniqueModelCard) {
            std::optional<int> modelWasapi;
            bool modelWasapiAmbiguous = false;
            for (size_t i = 0; i < audioDevices.size(); ++i) {
                const auto& audio = audioDevices[i];
                if (!audio.wasapi || audio.virtualSpeaker) continue;
                if (elgatoAudioModel(audio.name) != model) continue;
                if (scoreCaptureAudioKind(captureToLower(audio.name)) < 0) continue;
                if (modelWasapi) { modelWasapiAmbiguous = true; break; }
                modelWasapi = int(i);
            }
            if (modelWasapi && !modelWasapiAmbiguous) return modelWasapi;
        }
    }

    // 2. Fallback to DirectShow when no matching WASAPI endpoint is present:
    // physical PCI hardware filter first (MK.2), then unique Wave wrapper (USB).
    std::optional<int> match;
    for (size_t i = 0; i < audioDevices.size(); ++i) {
        const auto& audio = audioDevices[i];
        if (audio.wasapi || audio.virtualSpeaker || !sameCaptureHardwareInstance(instance, captureHardwareInstance(audio.path))) continue;
        if (match) return embedded;
        match = int(i);
    }
    if (match) return match;

    if (!uniqueModelCard) return embedded;
    for (size_t i = 0; i < audioDevices.size(); ++i) {
        const auto& audio = audioDevices[i];
        if (audio.wasapi || audio.virtualSpeaker || !audio.path.starts_with(L"@device:cm:") ||
            elgatoAudioModel(audio.name) != model) continue;
        if (match) return embedded;
        match = int(i);
    }
    return match ? match : embedded;
}

std::optional<int> CaptureCardSource::recommendCaptureAudio(std::wstring_view videoPath,
    std::span<const CaptureDevice> videoDevices, std::span<const CaptureDevice> audioDevices) {
    if (auto elgato = recommendElgatoCaptureAudio(videoPath, videoDevices, audioDevices))
        return elgato;
    const auto video = std::ranges::find_if(videoDevices, [&](const auto& device) { return device.path == videoPath; });
    if (video == videoDevices.end()) return {};
    const std::optional<int> embedded = video->hasEmbeddedAudio ? std::optional{kCaptureAudioFromVideoDevice} : std::nullopt;

    auto extractParenthesized = [](std::wstring_view lower) -> std::wstring_view {
        const auto close = lower.rfind(L')');
        if (close == std::wstring_view::npos) return {};
        const auto open = lower.rfind(L'(', close);
        if (open == std::wstring_view::npos || close <= open + 1) return {};
        auto inner = lower.substr(open + 1, close - open - 1);
        while (!inner.empty() && inner.front() == L' ') inner.remove_prefix(1);
        while (!inner.empty() && inner.back() == L' ') inner.remove_suffix(1);
        // Strip leading "2- " Windows duplicate-instance prefix
        if (inner.size() > 3 && inner[0] >= L'0' && inner[0] <= L'9' && inner[1] == L'-' && inner[2] == L' ')
            inner.remove_prefix(3);
        return inner;
    };
    auto extractChannelNum = [](std::wstring_view lower) -> std::optional<int> {
        // Match "... video 1", "... audio 2", "hdvideo1", "ch1"
        for (size_t i = 0; i < lower.size(); ++i) {
            if (lower[i] >= L'1' && lower[i] <= L'8') {
                const bool digitAfter = (i + 1 < lower.size() && std::iswdigit(lower[i + 1]));
                if (digitAfter) continue;
                const bool spaceBefore = (i > 0 && lower[i - 1] == L' ');
                const bool afterKeyword =
                    (i >= 5 && lower.substr(i - 5, 5) == L"video") ||
                    (i >= 5 && lower.substr(i - 5, 5) == L"audio") ||
                    (i >= 2 && lower.substr(i - 2, 2) == L"ch");
                const bool precededByToken = spaceBefore && (
                    (i >= 6 && lower.substr(i - 6, 5) == L"video") ||
                    (i >= 6 && lower.substr(i - 6, 5) == L"audio") ||
                    (i >= 3 && lower.substr(i - 3, 2) == L"ch") ||
                    (i >= 3 && lower.substr(i - 3, 2) == L"in"));
                if (afterKeyword || precededByToken) return int(lower[i] - L'0');
            }
        }
        return std::nullopt;
    };
    auto stripModelNoise = [&](std::wstring s) {
        for (const std::wstring_view suffix : {L" video capture", L" capture card", L" capture", L" video", L" audio", L" hdmi", L" line in", L" mic"}) {
            if (s.size() > suffix.size() + 3 && s.ends_with(suffix)) s.resize(s.size() - suffix.size());
        }
        while (!s.empty() && s.back() == L' ') s.pop_back();
        return s;
    };

    const auto videoRawInst = captureHardwareInstance(video->path);
    const std::wstring videoPnp = pnpInstanceFromHardwarePath(video->path);
    const std::wstring videoPnpLower = captureToLower(videoPnp);
    std::wstring videoUsbCompositeParent;
    if (videoPnpLower.starts_with(L"usb\\") && videoPnpLower.find(L"&mi_") != std::wstring::npos) {
        const auto parent = queryPnpParent(videoPnp);
        if (captureToLower(parent).starts_with(L"usb\\vid_")) videoUsbCompositeParent = parent;
    }

    const std::wstring videoLower = captureToLower(video->name);
    const auto videoParen = extractParenthesized(videoLower);
    const std::wstring videoCore = stripModelNoise(videoLower);
    const std::wstring videoPathLower = captureToLower(video->path);
    auto videoChan = extractChannelNum(videoLower);
    if (!videoChan) videoChan = extractChannelNum(videoPathLower);

    std::optional<int> bestIndex;
    int bestScore = -10000;
    bool bestIsHardware = false;

    for (size_t i = 0; i < audioDevices.size(); ++i) {
        const auto& audio = audioDevices[i];
        if (audio.virtualSpeaker) continue;

        const bool hwMatch = sameCapturePnpHardware(videoRawInst, videoPnp, videoUsbCompositeParent, audio);
        const std::wstring audioLower = captureToLower(audio.name);
        bool nameMatch = false;
        if (!hwMatch) {
            const auto audioParen = extractParenthesized(audioLower);
            if (!videoParen.empty() && videoParen.size() >= 4 && !audioParen.empty() &&
                (audioParen == videoParen || audioParen.find(videoParen) != std::wstring_view::npos)) {
                nameMatch = true;
            } else if (!audioParen.empty() && audioParen.size() >= 4 &&
                       (videoLower == audioParen || videoLower.find(audioParen) != std::wstring::npos ||
                        (!videoCore.empty() && videoCore.size() >= 4 && audioParen.find(videoCore) != std::wstring_view::npos))) {
                nameMatch = true;
            } else if (!videoParen.empty() && videoParen.size() >= 4 && audioLower.find(videoParen) != std::wstring::npos) {
                nameMatch = true;
            } else if (videoCore.size() >= 4 && audioLower.find(videoCore) != std::wstring::npos) {
                nameMatch = true;
            }
        }

        if (!hwMatch && !nameMatch) continue;

        const int kindScore = scoreCaptureAudioKind(audioLower);
        // Prefer independent WASAPI endpoints ahead of DirectShow audio filters
        // so audio failures or stalls never stop or destabilize the video graph.
        int score = (hwMatch ? 300 : 100) + kindScore + (audio.wasapi ? 20 : 0);
        if (videoChan) {
            if (const auto audioChan = extractChannelNum(audioLower)) {
                score += (*audioChan == *videoChan) ? 40 : -80;
            }
        }
        // Reject microphone-only name-only false matches when no hardware link exists
        if (!hwMatch && kindScore <= -100) continue;

        if (!bestIndex || score > bestScore) {
            bestIndex = int(i);
            bestScore = score;
            bestIsHardware = hwMatch;
        }
    }

    if (bestIndex && bestIsHardware && bestScore >= 280) return bestIndex;
    if (bestIndex && audioDevices[size_t(*bestIndex)].wasapi && bestScore >= 180) return bestIndex;
    if (embedded) return embedded;
    if (bestIndex && bestScore >= 120) return bestIndex;
    if (bestIndex && bestIsHardware) return bestIndex;
    return {};
}

bool CaptureCardSource::cudaMjpegBuilt() {
#ifdef VEYRA_CUDA_MJPEG
    return true;
#else
    return false;
#endif
}
std::wstring CaptureCardSource::makeCapturePath(unsigned videoIndex,const CaptureDevice& video,int format,int audioMode,const CaptureDevice* audio,unsigned colorOverride,double requestedFps,std::wstring_view formatKey,unsigned audioChannels,MjpegDecoderMode decoder){
    if(!validCaptureFrameRate(requestedFps)||!validCaptureColorOverride(colorOverride)||!validCaptureAudioChannels(audioChannels))return {};
    if(audioMode==kCaptureAudioGc573Lpcm&&(audio||!isGc573CaptureDevice(video.path)))return {};
    if(audioChannels&&(video.path.empty()||(audioMode==kCaptureAudioFromVideoDevice
       ? audio||decklink::isPath(video.path) : audioMode<0||!audio||audio->wasapi||audio->path.empty())))return {};
    const auto suffix=capturePathOptions(requestedFps,encodePath(formatKey),audioChannels,decoder);
    if(audio&&audio->wasapi){
        if(video.path.empty()||audio->path.empty())return {};
        return std::format(L"capture2:{}:{}:{}:{}:{}{}",encodePath(video.path),format,audio->audioMode(),encodePath(audio->path),colorOverride,suffix);
    }
    if(video.path.empty()||(audioMode>=0&&(!audio||audio->path.empty())))return std::format(L"capture:{}:{}:{}:{}{}",videoIndex,format,audioMode,colorOverride,suffix);
    return std::format(L"capture2:{}:{}:{}:{}:{}{}",encodePath(video.path),format,audioMode,audioMode>=0?encodePath(audio->path):L"",colorOverride,suffix);
}
std::vector<CaptureFormat> enumerateFormats(IAMStreamConfig* config,bool preferDriverCurrent=false,IBaseFilter* device=nullptr,IPin* capturePin=nullptr,
        std::span<const CaptureModeHint> hints={},dshow::CaptureNativeCapabilities* saved=nullptr,CaptureFormatQueryInfo* query=nullptr){
    std::vector<CaptureFormat> out;
    ComPtr<IPin> pin=capturePin;if(!pin&&config)config->QueryInterface(IID_PPV_ARGS(&pin));
    auto discovered=dshow::discoverCaptureTypes(config,pin.Get());
    if(query){query->code=discovered.result;query->stage=discovered.stage;query->advertised=discovered.advertised;
        query->rejected=discovered.rejected;query->partial=discovered.failed>0;query->fallback=discovered.fallback;}
    ComPtr<IAMVideoControl> control;if(device)device->QueryInterface(IID_PPV_ARGS(&control));
    if(!control&&pin)pin->QueryInterface(IID_PPV_ARGS(&control));
    std::wstring currentKey;
    if(preferDriverCurrent&&config){AM_MEDIA_TYPE* raw=nullptr;const auto hr=config->GetFormat(&raw);auto current=dshow::ownCaptureType(raw);
        if(SUCCEEDED(hr)&&current)currentKey=captureFormatIdentity(*current);
        log::info("capture-default-format",std::format("GetFormat hr=0x{:08X} key={} configurationOnly=1 notSignalDetection=1",uint32_t(hr),narrowForLog(currentKey)));}
    std::unordered_set<std::wstring> keys;
    for(size_t capabilityIndex=0;capabilityIndex<discovered.types.size();++capabilityIndex){
        const auto& capability=discovered.types[capabilityIndex];
        const auto header=dshow::captureVideoHeader(*capability.media);
        const auto originalWidth=header.bitmap->biWidth>0?unsigned(header.bitmap->biWidth):0;
        const auto originalHeight=std::abs(int64_t(header.bitmap->biHeight));
        const auto sizes=captureCandidateSizes(capability.range,originalWidth,originalHeight<=16384?unsigned(originalHeight):0,hints);
        log::info("capture-formats",std::format("cap={} origin={} template={}x{} interval={} range={}x{}..{}x{} step={},{} intervals={}..{} sizeCandidates={}",
            capability.nativeIndex,capability.origin==dshow::CaptureTypeOrigin::StreamCaps?"StreamCaps":"EnumMediaTypes",header.bitmap->biWidth,header.bitmap->biHeight,*header.interval,
            capability.range.minWidth,capability.range.minHeight,capability.range.maxWidth,capability.range.maxHeight,capability.range.stepX,capability.range.stepY,
            capability.range.minInterval,capability.range.maxInterval,sizes.size()));
        for(auto [width,height]:sizes){
            std::vector<int64_t> discrete;
            if(capability.origin==dshow::CaptureTypeOrigin::StreamCaps){
                HRESULT ratesHr=E_NOINTERFACE;
                const auto rates=captureFrameIntervals(control.Get(),pin.Get(),capability.nativeIndex,{LONG(width),LONG(height)},*header.interval,&ratesHr);
                discrete.assign(rates.begin(),rates.end());
            }
            const auto intervals=captureCandidateIntervals(*header.interval,discrete,capability.range,hints);
            for(const auto interval:intervals){
                auto type=dshow::captureTypeForMode(capability,width,height,interval);if(!type){if(query)++query->rejected;continue;}
                const auto key=captureFormatIdentity(*type);if(key.empty()||!keys.insert(key).second)continue;
                const auto pixel=capturePixelName(type->subtype);CaptureMediaLayout layout;
                const bool valid=captureMediaLayout(*type,layout),knownRaw=capturePacking(type->subtype)!=CapturePacking::Unknown;
                const wchar_t* support=valid?((layout.format==AV_PIX_FMT_P010||layout.format==AV_PIX_FMT_P016)?L"原生 · SDR":L"原生"):knownRaw?L"布局/颜色暂不支持":L"需系统解码/转换";
                const auto tier=valid?captureFormatTier(layout.packing):CaptureFormatTier::Decoded;
                const int rank=valid?captureFormatRank(layout.packing):captureFormatRank(CapturePacking::Unknown);
                const double fps=interval>0?1e7/interval:0;
                const auto rateLabel=interval>0?std::format(L"{:.3f} fps",fps):L"设备默认帧率";
                const auto candidateHeader=dshow::captureVideoHeader(*type);
                const bool interlaced=(candidateHeader.scan&AMINTERLACE_IsInterlaced)!=0;
                std::wstring scan;
                if(type->formattype==FORMAT_VideoInfo2)scan=interlaced?std::format(L"隔行（{:.2f} 场/秒）",fps*((candidateHeader.scan&AMINTERLACE_1FieldPerSample)?1:2)):L"逐行";
                const auto scanMark=scan.empty()?std::wstring{}:L" · "+scan;
                const bool supported=width<=3840&&height<=2160&&(!knownRaw||valid);
                const bool current=!currentKey.empty()&&currentKey==key;
                const bool rangeCandidate=width!=originalWidth||height!=originalHeight||
                    (interval!=*header.interval&&std::find(discrete.begin(),discrete.end(),interval)==discrete.end());
                const auto rangeMark=rangeCandidate?L" · 范围候选（连接时验证）":L"";
                CaptureFormat format{capability.nativeIndex,width,height,fps,
                    std::format(L"{} x {} @ {}{} · {} · {} · {}{}{}{} [format {}]",width,height,rateLabel,scanMark,pixel,support,captureFormatTierLabel(tier),
                        current?L" · 驱动默认":L"",supported?L"":L" · 当前播放器不支持",rangeMark,capability.nativeIndex),key,rank,int(tier),current,pixel,scan,interlaced,interval,supported};
                format.capability=int(capabilityIndex);format.rangeCandidate=rangeCandidate;out.push_back(std::move(format));
                if(out.size()>=131072){if(query){query->partial=true;query->code=E_OUTOFMEMORY;query->stage=L"Capability candidate limit";}break;}
            }
            if(out.size()>=131072)break;
        }
        if(out.size()>=131072)break;
    }
    log::info("capture-formats",std::format("discovery hr=0x{:08X} raw={} failed={} rejected={} fallback={} concrete={}",
        uint32_t(discovered.result),discovered.advertised,discovered.failed,query?query->rejected:discovered.rejected,discovered.fallback,out.size()));
    if(query&&out.empty()&&SUCCEEDED(query->code)&&query->advertised){query->code=VFW_E_INVALIDMEDIATYPE;query->stage=L"Parse video capabilities";}
    std::stable_sort(out.begin(),out.end(),[](const CaptureFormat& a,const CaptureFormat& b){return a.driverCurrent!=b.driverCurrent?a.driverCurrent:a.rank<b.rank;});
    if(saved)*saved=std::move(discovered);
    return out;
}
std::vector<CaptureFormat> CaptureCardSource::formats(unsigned device){
    const auto details=deviceDetails();if(device<details.size()&&decklink::isPath(details[device].path))return formatsByPath(details[device].path);
    ComPtr<IGraphBuilder> g;ComPtr<ICaptureGraphBuilder2>b;ComPtr<IBaseFilter>f;ComPtr<IAMStreamConfig>c;if(!configuration(device,g,b,f,c))return {};
    const auto list=monikers(false);const auto name=device<list.size()?propertyString(list[device].Get(),L"FriendlyName"):L"";
    ComPtr<IPin> pin;dshow::findCaptureVideoPin(f.Get(),pin);
    return enumerateFormats(c.Get(),isBlackmagicCaptureDevice(name),f.Get(),pin.Get());
}
std::vector<CaptureFormat> CaptureCardSource::formatsByPath(std::wstring_view devicePath,CaptureFormatQueryInfo* query,
        std::wstring_view preferredKey,std::wstring_view requestedResolution){
    if(query)*query={};
    if(decklink::isPath(devicePath)){
        std::vector<CaptureFormat> out;
        for(const auto& device:decklink::devices())if(device.path==devicePath&&device.autoDetection)
            out.push_back({0,0,0,0,L"自动检测实际信号 · BMD 原生",decklink::modeKey(0),0,0,true,L"自动选择像素格式",L"",false,0,true,true});
        int index=1;for(const auto& mode:decklink::modes(devicePath))out.push_back({index++,mode.width,mode.height,double(mode.scale)/mode.duration,
            std::format(L"{} · {} x {} @ {:.3f} fps · {} · BMD 原生",mode.name,mode.width,mode.height,double(mode.scale)/mode.duration,mode.interlaced?L"隔行":L"逐行"),decklink::modeKey(mode.id),1,0,false,L"自动选择像素格式",mode.interlaced?L"隔行":L"逐行",mode.interlaced,int64_t(1e7*mode.duration/mode.scale),mode.width<=3840&&mode.height<=2160});
        return out;
    }
    ComPtr<IGraphBuilder> g;ComPtr<ICaptureGraphBuilder2>b;ComPtr<IBaseFilter>f;ComPtr<IAMStreamConfig>c;HRESULT status=S_OK;
    if(!configuration(devicePath,g,b,f,c,&status)){
        if(query){query->code=status;query->stage=L"Bind device / video capture pin";}
        return {};
    }
    ComPtr<IPin> pin;dshow::findCaptureVideoPin(f.Get(),pin);
    const CaptureModeHint hints[]{captureKeyHint(preferredKey),captureResolutionHint(requestedResolution)};
    return enumerateFormats(c.Get(),isBlackmagicCaptureDevice(captureDeviceName(devicePath),devicePath),f.Get(),pin.Get(),hints,nullptr,query);
}
bool CaptureCardSource::showDeviceProperties(std::wstring_view devicePath,uintptr_t owner,bool inputSelector,std::wstring& error,std::wstring* changedFormatKey){
    error.clear();if(changedFormatKey)changedFormatKey->clear();
    if(decklink::isPath(devicePath)){error=L"请在视频输入设备列表选择这张 BMD 卡对应的 HDMI/SDI 输入口，再选择自动检测或匹配信号的手动制式。Driver 条目保留驱动当前输入。";return false;}
    ComPtr<IGraphBuilder> graph;ComPtr<ICaptureGraphBuilder2> builder;ComPtr<IBaseFilter> device;ComPtr<IAMStreamConfig> config;
    if(!configuration(devicePath,graph,builder,device,config)){error=L"无法打开驱动设置；请先断开采集并关闭占用设备的应用。";return false;}
    AM_MEDIA_TYPE* before=nullptr;const HRESULT beforeHr=config->GetFormat(&before);
    const std::wstring beforeKey=SUCCEEDED(beforeHr)&&before?captureFormatIdentity(*before):L"";freeType(before);
    const auto setup=dshow::connectCaptureCrossbar(graph.Get(),builder.Get(),device.Get());
    HRESULT hr=setup.hr;
    if(SUCCEEDED(hr)){
        if(inputSelector)hr=setup.filter?dshow::showPropertyPages(setup.filter.Get(),reinterpret_cast<HWND>(owner),L"采集输入选择"):E_NOINTERFACE;
        else{
            hr=dshow::showPropertyPages(device.Get(),reinterpret_cast<HWND>(owner),L"采集设备驱动设置");
            if(hr==E_NOINTERFACE){ComPtr<IPin> pin;
                if(SUCCEEDED(builder->FindPin(device.Get(),PINDIR_OUTPUT,&PIN_CATEGORY_CAPTURE,&MEDIATYPE_Video,FALSE,0,&pin)))
                    hr=dshow::showPropertyPages(pin.Get(),reinterpret_cast<HWND>(owner),L"采集视频格式");}
        }
    }
    AM_MEDIA_TYPE* after=nullptr;const HRESULT afterHr=config->GetFormat(&after);
    if(changedFormatKey&&SUCCEEDED(hr)&&SUCCEEDED(afterHr)&&after){const auto key=captureFormatIdentity(*after);if(key!=beforeKey)*changedFormatKey=key;}freeType(after);
    log::info("capture-driver-settings",std::format("inputSelector={} crossbarHr=0x{:08X} beforeGetFormatHr=0x{:08X} afterGetFormatHr=0x{:08X} pageHr=0x{:08X} changedFormat={}",inputSelector,uint32_t(setup.hr),uint32_t(beforeHr),uint32_t(afterHr),uint32_t(hr),changedFormatKey&&!changedFormatKey->empty()));
    if(FAILED(hr))error=hr==E_NOINTERFACE?L"驱动没有公开此设置页。Blackmagic 请用 Desktop Video Setup 选择 HDMI/SDI，并在采集面板匹配分辨率、帧率和逐行/隔行制式。":std::format(L"驱动设置无法打开（0x{:08X}）。",uint32_t(hr));
    return SUCCEEDED(hr);
}
const SourceInfo& CaptureCardSource::info()const{return p_->info;}
void CaptureCardSource::setHdmiBitstream(std::shared_ptr<sink::HdmiBitstreamOutput> output){
    p_->hdmiBitstream=std::move(output);
}
void CaptureCardSource::setAudioIngress(unsigned mode){
    auto& p=*p_;
    const unsigned clamped=mode>2?0:mode;
    if(p.audioIngressMode==clamped)return;
    p.audioIngressMode=clamped;
    log::info("capture-audio-ingress",std::format("mode={} ({}) takes effect on the next connect",clamped,
        clamped==1?"PCM only":clamped==2?"bitstream preferred":"automatic"));
}
void CaptureCardSource::setBufferMode(unsigned mode){
    auto& p=*p_;
    const unsigned clamped=mode>2?0:mode;
    if(p.bufferMode==clamped)return;
    p.bufferMode=clamped;
    const auto policy=static_cast<CaptureBufferMode>(clamped);
    log::info("capture-buffer",std::format("mode={} ({}) takes effect on the next connect",clamped,captureBufferModeKey(policy)));
}
void CaptureCardSource::setVerticalFlip(bool enabled){
    auto& p=*p_;
    if(p.verticalFlip.exchange(enabled)==enabled)return;
    log::info("capture-flip",std::format("manual vertical flip={} (applies to the next sample; ingest only)",enabled?1:0));
}
void CaptureCardSource::setPictureCompare(bool enabled,bool retainFirstUnread){
    p_->retainFirstUnread.store(enabled&&retainFirstUnread,std::memory_order_relaxed);
    if(p_->pictureCompare.exchange(enabled)!=enabled)log::info("capture-dedup",std::format("picture compare={} (whole driver sample against the last new picture, band {} levels of 255, about 5 per million components may lie beyond it; content dedup)",enabled?1:0,pipeline::PictureReference::kBand8));
}
void CaptureCardSource::setCpuUnpack(bool enabled){
    auto& p=*p_;
    if(p.cpuUnpack==enabled)return;
    p.cpuUnpack=enabled;
    log::warn("capture-unpack",std::format("legacy CPU per-pixel unpack={} (diagnostic; takes effect on the next connect)",enabled?1:0));
}
bool CaptureCardSource::driverAudioGainNeeded(float gain) const {
    const auto& p=*p_;
    gain=sink::clampAudioGain(gain);
    return !p.wasapi&&!p.audioSession&&p.graph&&p.audioFilter&&gain<=1.0f&&gain!=p.lastAudioGain;
}
bool CaptureCardSource::setAudioGain(float gain){
    gain=sink::clampAudioGain(gain);
    if(p_->wasapi){p_->wasapi->setGain(gain);return p_->wasapi->snapshot().available;}
    auto& p=*p_;if(p.audioSession){p.audioSession->setGain(gain);return p.audioSession->snapshot().available;}if(!p.graph||!p.audioFilter)return false;
    if(gain==p.lastAudioGain)return p.audioGainSupported;
    // All adjustable PCM paths above use the application renderer. The legacy
    // DirectShow attenuation API cannot amplify (nor may encoded passthrough
    // bytes be multiplied). Do not falsely report a 300% gain as applied.
    if(gain>1.0f){
        p.lastAudioGain=gain;p.audioGainSupported=false;
        log::warn("capture-audio","boost requires decoded PCM; legacy attenuation/receiver passthrough cannot amplify");
        return false;
    }
    DriverCall driver(*this,CaptureDriverStage::Configure);
    ComPtr<IBasicAudio> audio;HRESULT hr=p.graph.As(&audio);
    if(SUCCEEDED(hr)){long attenuation=gain<=0?-10000:long(std::clamp(2000.0*std::log10(double(gain)),-10000.0,0.0));hr=audio->put_Volume(attenuation);}
    p.lastAudioGain=gain;p.audioGainSupported=SUCCEEDED(hr);log::info("capture-audio",std::format("application gain={} hr=0x{:X}",gain,unsigned(hr)));return p.audioGainSupported;
}
void CaptureCardSource::videoPresented(double pts,int64_t time,int64_t arrival){
    if(p_->wasapi)p_->wasapi->videoPresented(double(arrival)/10000,time,arrival);
    else if(p_->audioSession)p_->audioSession->videoPresented(pts,time,arrival);
}
void CaptureCardSource::videoReset(bool resetAudio){if(p_->wasapi)p_->wasapi->videoReset(resetAudio);else if(p_->audioSession)p_->audioSession->videoReset(resetAudio);}
void CaptureCardSource::setAudioSync(unsigned mode,int offset){if(p_->wasapi)p_->wasapi->setSync(mode,offset);else if(p_->audioSession)p_->audioSession->setSync(mode,offset);}
sink::CaptureAudioState CaptureCardSource::audioState()const{
    auto state=p_->wasapi?p_->wasapi->snapshot():p_->audioSession?p_->audioSession->snapshot():sink::CaptureAudioState{};
    if(p_->vendorAudio){const auto vendor=p_->vendorAudio->state();
        if(!vendor.error.empty())state.error=vendor.error;
        else if(vendor.starting&&!state.inputBlocks)state.error=L"AVerMedia audio graph is initializing; waiting for actual audio samples";
    }
    if(!p_->audioError.empty())state.error=p_->audioError;return state;
}
bool CaptureCardSource::open(const SourceOpenDesc& desc){return configure(desc)&&start();}
bool CaptureCardSource::compressedVideo()const{return p_->compressedPath;}
bool CaptureCardSource::configureDeckLink(const SourceOpenDesc& desc){
    auto& p=*p_;CaptureSelection selection;if(!parseCapturePath(desc.path,selection))return false;
    const auto formats=formatsByPath(selection.videoPath);
    const auto* selected=selectCaptureFormat(formats,selection.format,selection.formatKey);
    if(!selected){error_=L"此采集卡无此格式，请重新选择分辨率、帧率和像素格式。";return false;}
    p.decklink=std::make_unique<decklink::Capture>();
    if(!p.decklink->configure(selection.videoPath,selected->key,selection.audio==kCaptureAudioFromVideoDevice)){
        error_=p.decklink->error();p.decklink.reset();return false;
    }
    const auto input=p.decklink->contract();const auto mode=p.decklink->mode();
    p.layout={};auto& layout=p.layout;layout.width=input.width;layout.height=input.height;layout.stride=input.stride;
    layout.rowBytes=unsigned(decklink::rowBytes(input.pixel,input.width));layout.sampleBytes=size_t(input.stride)*input.height;
    layout.bottomUp=input.bottomUp;layout.duration=input.duration100ns;layout.color=input.color;
    applyCaptureColorOverride(layout.color,selection.colorOverride);
    switch(input.pixel){
    case decklink::Pixel::Uyvy8:layout.packing=CapturePacking::Uyvy;layout.format=AV_PIX_FMT_UYVY422;break;
    case decklink::Pixel::Bgra8:layout.packing=CapturePacking::Bgra32;layout.format=AV_PIX_FMT_BGR0;break; // capture is opaque, ignore undefined alpha
    case decklink::Pixel::V210:layout.packing=CapturePacking::V210;layout.format=AV_PIX_FMT_BGRA;break;
    case decklink::Pixel::Rgb10xLE:layout.packing=CapturePacking::Rgb10xLE;layout.format=AV_PIX_FMT_BGRA;break;
    }
    if(layout.color.isHdrPath()&&input.pixel!=decklink::Pixel::V210&&input.pixel!=decklink::Pixel::Rgb10xLE){error_=L"BMD HDR 需要 10 位原生输入格式";p.decklink.reset();return false;}
    p.info={};p.info.kind=pipeline::SourceKind::CaptureCard;p.info.width=input.width;p.info.height=input.height;
    p.info.displayAspect=double(input.width)/input.height;p.info.duration=pipeline::Rational::unknown();p.info.color=layout.color;
    p.info.averageFps=double(mode.scale)/mode.duration;p.info.nominalRateNum=int(mode.scale);p.info.nominalRateDen=int(mode.duration);
    p.info.timestampQuantum=1e-7;p.info.videoDecodePath="decklink";
    p.info.videoPixelFormatName=input.pixel==decklink::Pixel::V210?"v210":input.pixel==decklink::Pixel::Rgb10xLE?"R10l":input.pixel==decklink::Pixel::Uyvy8?"UYVY":"BGRA";
    if(selection.requestedFps>0&&!captureFrameRateMatches(selection.requestedFps,layout.duration)){
        error_=std::format(L"BMD 实际信号为 {:.3f} FPS，与请求的 {:.3f} FPS 不一致；设为 0 可跟随实际信号",p.info.averageFps,selection.requestedFps);p.decklink.reset();return false;
    }
    p.nominalDuration100ns=layout.duration;p.externalTimeAnchored=true;p.externalTimeOffset=0;
    if(!p.allocateFrames(desc)){error_=L"BMD 采集帧缓冲分配失败";return false;}
    if(selection.audio==kCaptureAudioFromVideoDevice){
        WAVEFORMATEX wave{};wave.wFormatTag=WAVE_FORMAT_PCM;wave.nChannels=2;wave.nSamplesPerSec=48000;wave.wBitsPerSample=16;wave.nBlockAlign=4;wave.nAvgBytesPerSec=192000;
        p.audioSession=std::make_unique<sink::CaptureAudioSession>();
        if(!p.audioSession->configure(wave,sizeof(wave))){p.audioSession.reset();p.audioError=L"BMD PCM 音频配置失败；视频继续运行";}
    }else if(captureAudioIsWasapi(selection.audio)){
        p.wasapi=std::make_unique<WasapiAudioInput>();
        if(!p.wasapi->configure(selection.audioPath,selection.audio==kCaptureAudioVirtualSpeaker)){p.wasapi.reset();p.audioError=L"WASAPI 音频端点无效；视频继续运行";}
    }else if(selection.audio>=0){
        // Optional independent DirectShow audio, retaining the user's explicit
        // endpoint. Native video never opens a second DirectShow video stream.
        HRESULT hr=CoCreateInstance(CLSID_FilterGraph,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&p.graph));
        if(SUCCEEDED(hr))hr=CoCreateInstance(CLSID_CaptureGraphBuilder2,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&p.builder));
        if(SUCCEEDED(hr))hr=p.builder->SetFiltergraph(p.graph.Get());
        if(SUCCEEDED(hr)&&connectDirectShowAudio(desc))hr=p.graph.As(&p.control);
        else if(SUCCEEDED(hr))hr=E_FAIL;
        log::info("decklink-audio",std::format("separate DirectShow audio hr=0x{:08X}",uint32_t(hr)));
        if(FAILED(hr))p.audioError=L"独立采集音频配置失败；BMD 原生视频继续运行";
    }
    p.configured=true;reconnectDesc_=desc;reconnectFormat_=selected->key;reconnectInfo_=p.info;
    return true;
}
bool CaptureCardSource::configure(const SourceOpenDesc& desc) {
    close();
    clearFailure();
    p_->lastAudioGain = -1;
    p_->cancelled = desc.cancelled;
    if(desc.cancelled&&desc.cancelled->load())return false;
    {
        DriverCall driver(*this, CaptureDriverStage::Configure);
        if (configureDevice(desc)) return true;
    }
    close();
    return false;
}

bool CaptureCardSource::configureDevice(const SourceOpenDesc& desc) {
    auto& p = *p_;
    CaptureSelection selection;
    if (!parseCapturePath(desc.path, selection)) return false;
    const unsigned index = selection.videoIndex;
    int format = selection.format;
    const int audio = selection.audio;
    std::wstring devicePath = selection.videoPath;
    if (!selection.stable) {
        const auto devices = monikers(false);
        if (index < devices.size()) devicePath = monikerPath(devices[index].Get());
    }
    if (const auto name = deviceLeaseName(devicePath); !name.empty()) {
        // The handle covers negotiation as well as Run, and is closed only
        // after releasing the graph. Kernel cleanup releases it on process exit.
        const HANDLE lease = CreateMutexW(nullptr, FALSE, name.c_str());
        const auto result = GetLastError();
        if (!lease) {
            log::warn("capture-device", std::format("could not reserve device error={}", result));
            setFailure(L"Veyra device reservation", HRESULT_FROM_WIN32(result));
            return false;
        }
        if (result == ERROR_ALREADY_EXISTS) {
            CloseHandle(lease);
            log::warn("capture-device", "this device is reserved by an existing Veyra capture session");
            error_ = L"另一个 Veyra 采集会话正在使用此设备。请停止原会话中的采集后重试。";
            return false;
        }
        p.deviceLease = lease;
    }
    if(selection.stable&&decklink::isPath(selection.videoPath))return configureDeckLink(desc);
    p.interfaceMonitor.watch(devicePath);
    HRESULT configured = S_OK;
    const bool haveConfig = devicePath.empty()
        ? configuration(index, p.graph, p.builder, p.device, p.config, &configured)
        : configuration(devicePath, p.graph, p.builder, p.device, p.config, &configured);
    if (!haveConfig) {
        setFailure(L"DirectShow configuration", configured);
        log::warn("capture", std::format("DirectShow configuration failed hr=0x{:08X}", uint32_t(configured)));
        return false;
    }
    ComPtr<IPin> formatPin;dshow::findCaptureVideoPin(p.device.Get(),formatPin);
    dshow::CaptureNativeCapabilities capabilities;
    CaptureFormatQueryInfo query;
    const CaptureModeHint hint[]{captureKeyHint(selection.formatKey)};
    const auto available=enumerateFormats(p.config.Get(),false,p.device.Get(),formatPin.Get(),hint,&capabilities,&query);
    const auto* chosen=selectCaptureFormat(available,format,selection.formatKey);
    if(!chosen){error_=std::format(L"采集格式无法恢复：{}（0x{:08X}），请刷新并重新选择。",query.stage,uint32_t(query.code));return false;}
    format=chosen->index;
    if(!chosen->supported){error_=L"设备提供此格式，但当前播放器不支持其尺寸或像素布局，请选择其他格式";return false;}
    if(chosen->capability<0||size_t(chosen->capability)>=capabilities.types.size()){error_=L"采集格式的能力记录已失效，请刷新后重试。";return false;}
    const std::wstring selectedKey=chosen->key;
    const double expectedFps=selection.requestedFps>0?selection.requestedFps:chosen->fps;
    const auto interval=selection.requestedFps>0?captureFrameInterval(selection.requestedFps):chosen->interval100ns;
    auto requested=dshow::captureTypeForMode(capabilities.types[size_t(chosen->capability)],chosen->width,chosen->height,interval);
    if(!requested){error_=L"无法构造所选采集格式，请检查分辨率、帧率与驱动能力。";return false;}
    auto nativeOwner=dshow::cloneCaptureType(*requested);
    if(!nativeOwner){error_=L"采集格式内存分配失败";return false;}
    // Existing connection code owns this pointer through freeType().
    AM_MEDIA_TYPE* native=static_cast<AM_MEDIA_TYPE*>(CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));
    if(!native)return false;
    *native=*nativeOwner;nativeOwner->pbFormat=nullptr;nativeOwner->cbFormat=0;nativeOwner->pUnk=nullptr;
    log::info("capture-rate",std::format("requestFps={:.6f} interval100ns={} deviceNegotiation=1 softwareLimiter=0",expectedFps,interval));
    const auto deviceName=captureDeviceName(devicePath);p.signalProbeEnabled=isBlackmagicCaptureDevice(deviceName,devicePath);
    wchar_t legacyFlag[2]{};
    const bool bmdLegacy=GetEnvironmentVariableW(L"VEYRA_BMD_DSHOW_LEGACY",legacyFlag,2)==1&&legacyFlag[0]==L'1';
    const bool bmdCompat=p.signalProbeEnabled&&!bmdLegacy;
    if(p.signalProbeEnabled)log::info("capture-bmd-compat",std::format("enabled={} legacyOverride={} allocator={} bufferRequirements={} connectType={} dibOrientation={} notSignalDetection=1",bmdCompat,bmdLegacy,bmdCompat?"upstream":"sink-default",bmdCompat?"driver":"N4",bmdCompat?"output-selected":"explicit",bmdCompat?"driver":"request-top-down"));
    const auto upstream=dshow::connectCaptureCrossbar(p.graph.Get(),p.builder.Get(),p.device.Get());
    log::info("capture-upstream",std::format("name={} inputMediums={} crossbar={} existing={} hr=0x{:08X} routeChanged=0",narrowForLog(deviceName),upstream.inputMediums,bool(upstream.filter),upstream.existing,uint32_t(upstream.hr)));
    if(FAILED(upstream.hr)){setFailure(L"DirectShow crossbar",upstream.hr);freeType(native);return false;}
    configureAverToneMap(p.device.Get(),devicePath,native->subtype.Data1==MAKEFOURCC('P','0','1','0')||native->subtype.Data1==MAKEFOURCC('P','0','1','6'));
    log::info("capture-device",std::format("path={} selectedFormat={} requestedFps={} nativeSubtype=0x{:X}",narrowForLog(devicePath),format,expectedFps,native->subtype.Data1));
    HRESULT hr=p.config->SetFormat(native);const GUID requestedSubtype=native->subtype;
    const bool connectionNegotiation=hr==E_NOTIMPL;
    log::info("capture",std::format("SetFormat device={} nativeIndex={} subtype=0x{:08X} hr=0x{:08X} verifyConnection={}",index,format,native->subtype.Data1,uint32_t(hr),connectionNegotiation));
    freeType(native);native=nullptr;
    if(FAILED(hr)&&!connectionNegotiation){setFailure(L"DirectShow SetFormat",hr);return false;}
    hr=p.config->GetFormat(&native);
    if(FAILED(hr)&&hr!=E_NOTIMPL&&hr!=E_NOINTERFACE){error_=std::format(L"读取协商后的采集格式失败（0x{:08X}）。",uint32_t(hr));freeType(native);return false;}
    if(SUCCEEDED(hr)&&native&&!connectionNegotiation&&!dshow::captureTypesMatch(*requested,*native)){
        error_=L"驱动返回的分辨率、帧率、像素格式或扫描方式与所选模式不同，请重新选择。";freeType(native);return false;
    }
    // Drivers with unimplemented configuration methods must still accept the
    // exact type in ConnectDirect, whose actual media type is checked below.
    if(connectionNegotiation||FAILED(hr)||!native){
        freeType(native);auto copy=dshow::cloneCaptureType(*requested);if(!copy)return false;
        native=static_cast<AM_MEDIA_TYPE*>(CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));if(!native)return false;
        *native=*copy;copy->pbFormat=nullptr;copy->cbFormat=0;copy->pUnk=nullptr;
    }
    hr=S_OK;
    CaptureMediaLayout nativeLayout;const bool nativeSupported=captureMediaLayout(*native,nativeLayout);
    if(!nativeSupported&&capturePacking(native->subtype)!=CapturePacking::Unknown){log::error("capture","Known raw format has unsupported layout/color metadata; refusing implicit RGB conversion");freeType(native);return false;}
    if(nativeSupported&&captureUses16BitWords(nativeLayout.packing)&&desc.legacyCaptureRgbForDiagnostic){log::error("capture","10/16-bit capture cannot use the legacy 8-bit RGB diagnostic converter");freeType(native);return false;}
    // Some drivers advertise a bottom-up DIB (biHeight>0) while their samples
    // actually arrive top-down, which users reported as "RGB24 captures upside
    // down". Ask for an explicit top-down connection first: an accepted request
    // normalizes the mismatch (connected type is then negative and no flip is
    // applied), a refusal keeps the driver-declared sign and the existing flip.
    // Truthful bottom-up devices stay correct in both cases.
    if(nativeSupported&&!bmdCompat&&captureIsRgbDib(nativeLayout.packing)){
        if(auto* header=captureBitmapHeader(*native);header&&header->biHeight>0){
            const LONG advertised=header->biHeight;header->biHeight=-advertised;
            const HRESULT topDownHr=p.config->SetFormat(native);
            if(SUCCEEDED(topDownHr)){
                AM_MEDIA_TYPE* refreshed=nullptr;CaptureMediaLayout refreshedLayout;
                if(SUCCEEDED(p.config->GetFormat(&refreshed))&&refreshed&&captureMediaLayout(*refreshed,refreshedLayout)){
                    freeType(native);native=refreshed;nativeLayout=refreshedLayout;
                }else freeType(refreshed);
                log::info("capture",std::format("DIB top-down request hr=0x{:08X} subtype=0x{:08X} accepted=1 bottomUp={}",uint32_t(topDownHr),native->subtype.Data1,nativeLayout.bottomUp));
            }else{
                header->biHeight=advertised;
                log::info("capture",std::format("DIB top-down request hr=0x{:08X} subtype=0x{:08X} accepted=0 bottomUp={} (keeping driver-declared orientation)",uint32_t(topDownHr),native->subtype.Data1,nativeLayout.bottomUp));
            }
        }
    }
    if(native->subtype!=requestedSubtype){
        log::error("capture",std::format("Driver changed requested subtype 0x{:08X} to 0x{:08X}",requestedSubtype.Data1,native->subtype.Data1));
        error_=L"采集卡返回的像素格式与所选格式不符，请重新选择采集格式。";
        freeType(native);return false;
    }
    const bool direct=nativeSupported&&!desc.legacyCaptureRgbForDiagnostic;
    const CaptureCodec codec=captureCodecOf(native->subtype);
    unsigned compressedWidth=0,compressedHeight=0;int64_t compressedDuration=0;
    // MPEG chain: every compressed subtype (MJPEG/H.264/HEVC/AV1/VP9) now
    // bypasses the system decoder stack; our own backend decodes it. Any
    // failure below is explicit; a selected compressed format must never
    // silently open another format or an intelligent-connect RGB converter.
    const bool compressedPath=!direct&&!nativeSupported&&codec!=CaptureCodec::None&&!desc.legacyCaptureRgbForDiagnostic;
    if(compressedPath){p.compressedPath=true;p.codec=codec;}
    const auto mjpeg = selection.decoder;
    const bool legacyMjpeg = mjpeg == MjpegDecoderMode::Legacy;
    wchar_t gpuFlag[2]{}, bandFlag[2]{}, packedFlag[2]{};
    const bool useCuda = cudaMjpegBuilt() && (mjpeg == MjpegDecoderMode::Gpu ||
        (legacyMjpeg && GetEnvironmentVariableW(L"VEYRA_MJPEG_CUDA",gpuFlag,2)==1 && gpuFlag[0]==L'1'));
    const bool useBands = mjpeg == MjpegDecoderMode::CpuFast || mjpeg == MjpegDecoderMode::Gpu ||
        (legacyMjpeg && GetEnvironmentVariableW(L"VEYRA_MJPEG_BANDS",bandFlag,2)==1 && bandFlag[0]==L'1');
    const bool preserve422 = useCuda || (!legacyMjpeg && useBands) ||
        (legacyMjpeg && GetEnvironmentVariableW(L"VEYRA_MJPEG_422",packedFlag,2)==1 && packedFlag[0]==L'1');
    AM_MEDIA_TYPE connected{};
    if(compressedPath){
        ComPtr<IPin> input,output;
        const auto bufferPolicy=static_cast<CaptureBufferMode>(p.bufferMode);
        const long compressedBuffers=bufferPolicy==CaptureBufferMode::DriverDefault?4:2;
        hr=createCompressedCaptureSink(*native,timedCaptureDelivery([&p](double time,IMediaSample* sample){return p.SampleCB(time,sample);}),p.grabFilter,input,compressedBuffers);
        if(SUCCEEDED(hr))hr=p.graph->AddFilter(p.grabFilter.Get(),L"Compressed frame mailbox");
        if(SUCCEEDED(hr))output=formatPin;
        if(SUCCEEDED(hr))suggestCaptureVideoBuffering(output.Get(),4,512*1024);
        if(SUCCEEDED(hr))hr=p.graph->ConnectDirect(output.Get(),input.Get(),native);
        if(SUCCEEDED(hr))hr=input->ConnectionMediaType(&connected);
        if(SUCCEEDED(hr)){
            if(connected.formattype==FORMAT_VideoInfo2&&connected.cbFormat>=sizeof(VIDEOINFOHEADER2)){const auto& v=*reinterpret_cast<const VIDEOINFOHEADER2*>(connected.pbFormat);compressedWidth=unsigned(v.bmiHeader.biWidth);compressedHeight=unsigned(std::abs(int64_t(v.bmiHeader.biHeight)));compressedDuration=int64_t(v.AvgTimePerFrame);}
            else if(connected.formattype==FORMAT_VideoInfo&&connected.cbFormat>=sizeof(VIDEOINFOHEADER)){const auto& v=*reinterpret_cast<const VIDEOINFOHEADER*>(connected.pbFormat);compressedWidth=unsigned(v.bmiHeader.biWidth);compressedHeight=unsigned(std::abs(int64_t(v.bmiHeader.biHeight)));compressedDuration=int64_t(v.AvgTimePerFrame);}
            if(!compressedWidth||!compressedHeight||compressedWidth%2||compressedHeight%2){log::error("capture-decode","compressed dimensions unusable; refusing implicit RGB conversion");error_=L"采集卡返回的压缩格式尺寸无效，请重新选择采集格式。";hr=VFW_E_INVALIDMEDIATYPE;}
        }
        if(SUCCEEDED(hr)){
            const auto extradata=captureCompressedExtradata(*native,codec);
            if(!p.compressedDecoder.open(codec,compressedWidth,compressedHeight,extradata.data(),extradata.size(),
                static_cast<ID3D12Device*>(desc.d3d12Device),static_cast<ID3D12CommandQueue*>(desc.d3d12Queue),
                CaptureCompressedDecoder::HardwareMode::Default, mjpeg)){
                log::error("capture-decode",std::format("no usable decoder for codec={}; refusing implicit RGB conversion",captureCodecKey(codec)));
                error_=L"所选采集格式的解码器初始化失败，请选择其他格式。";
                hr=VFW_E_INVALIDMEDIATYPE;
            }else{
                // Keep the shared device/queue alive for the decode worker.
                if(desc.d3d12Device){p.decodeDevice=static_cast<ID3D12Device*>(desc.d3d12Device);p.decodeDevice->AddRef();}
                if(desc.d3d12Queue){p.decodeQueue=static_cast<ID3D12CommandQueue*>(desc.d3d12Queue);p.decodeQueue->AddRef();}
            }
        }
        log::info("capture-decode",std::format("compressed ConnectDirect codec={} subtype=0x{:08X} size={}x{} hr=0x{:08X}",captureCodecKey(codec),native->subtype.Data1,compressedWidth,compressedHeight,uint32_t(hr)));
        if(FAILED(hr)){
            if(error_.empty())setFailure(L"DirectShow compressed connection",hr);
            freeType(native);freeType(&connected,false);return false;
        }
    }else if(direct){
        // N4: suggest the video-pin allocator size before ConnectDirect. The
        // suggestion is advisory; a refusal keeps the driver's defaults and is
        // reported after the connect instead of failing the device.
        const auto bufferPolicy=static_cast<CaptureBufferMode>(p.bufferMode);
        const long suggestedBuffers=bmdCompat?0:captureDesiredVideoBuffers(bufferPolicy,long(nativeLayout.width),long(nativeLayout.height));
        ComPtr<IPin> input,output;
        hr=createNativeCaptureSink(*native,timedCaptureDelivery([&p](double time,IMediaSample* sample){return p.SampleCB(time,sample);}),p.grabFilter,input,bmdCompat?CaptureAllocatorMode::Upstream:CaptureAllocatorMode::SinkDefault,suggestedBuffers);
        if(SUCCEEDED(hr))hr=p.graph->AddFilter(p.grabFilter.Get(),L"Native frame mailbox");
        if(SUCCEEDED(hr))output=formatPin;
        if(SUCCEEDED(hr)&&suggestedBuffers>0)suggestCaptureVideoBuffering(output.Get(),suggestedBuffers,LONG(nativeLayout.sampleBytes));
        // OBS HDevice::ConnectPins (fixed commit/license in NativeCaptureSink.cpp)
        // lets the output pin supply its configured media type. Check the actual
        // layout after connection so this cannot silently pick another mode.
        if(SUCCEEDED(hr))hr=p.graph->ConnectDirect(output.Get(),input.Get(),bmdCompat?nullptr:native);
        if(SUCCEEDED(hr))hr=input->ConnectionMediaType(&connected);
        if(SUCCEEDED(hr)&&bmdCompat){
            const bool same=nativeCaptureContractsMatch(*native,connected);
            log::info("capture-bmd-compat",std::format("connectedContractMatches={} subtype=0x{:08X} converters=0",same,connected.subtype.Data1));
            if(!same){error_=L"BMD 驱动返回的连接格式与所选模式不同，请按实际信号重新选择格式。";hr=VFW_E_INVALIDMEDIATYPE;}
        }
        if(SUCCEEDED(hr)){
            ALLOCATOR_PROPERTIES actual{};
            const auto allocatorHr=queryCaptureAllocatorProperties(input.Get(),actual);
            const bool negotiated=suggestedBuffers>0;
            const bool honored=negotiated&&SUCCEEDED(allocatorHr)&&actual.cBuffers==suggestedBuffers;
            p.driverBuffers=SUCCEEDED(allocatorHr)?actual.cBuffers:0;
            log::info("capture-buffer",std::format("mode={} requested={} actual buffers={} bytes={} align={} hr=0x{:08X} {}",captureBufferModeKey(bufferPolicy),suggestedBuffers,actual.cBuffers,actual.cbBuffer,actual.cbAlign,uint32_t(allocatorHr),!negotiated?"(driver default)":honored?"(driver honored)":"(driver ignored; negotiation not applied)"));
        }
        log::info("capture",std::format("native ConnectDirect subtype=0x{:08X} hr=0x{:08X} converters=0",native->subtype.Data1,uint32_t(hr)));
    }else{
        log::warn("capture",std::format("explicit RGB32 compatibility path subtype=0x{:08X} diagnostic={} (decoder/color converter may be inserted)",requestedSubtype.Data1,desc.legacyCaptureRgbForDiagnostic));
        hr=CoCreateInstance(SampleGrabberClass,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&p.grabFilter));
        if(SUCCEEDED(hr))hr=p.grabFilter.As(&p.grab);
        if(SUCCEEDED(hr))hr=p.graph->AddFilter(p.grabFilter.Get(),L"Decoded RGB compatibility mailbox");
        AM_MEDIA_TYPE want{};want.majortype=MEDIATYPE_Video;want.subtype=MEDIASUBTYPE_RGB32;want.formattype=FORMAT_VideoInfo;
        if(SUCCEEDED(hr))hr=p.grab->SetMediaType(&want);
        if(SUCCEEDED(hr))hr=CoCreateInstance(NullRendererClass,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&p.nullFilter));
        if(SUCCEEDED(hr))hr=p.graph->AddFilter(p.nullFilter.Get(),L"Video sink");
        if(SUCCEEDED(hr))hr=p.builder->RenderStream(nullptr,&MEDIATYPE_Video,formatPin.Get(),p.grabFilter.Get(),p.nullFilter.Get());
        if(SUCCEEDED(hr))hr=p.grab->GetConnectedMediaType(&connected);
        if(SUCCEEDED(hr)){
            AM_MEDIA_TYPE sourceConnected{};hr=formatPin->ConnectionMediaType(&sourceConnected);
            if(SUCCEEDED(hr)&&!dshow::captureTypesMatch(*requested,sourceConnected))hr=VFW_E_INVALIDMEDIATYPE;
            freeType(&sourceConnected,false);
        }
    }
    if(FAILED(hr)){
        setFailure(L"DirectShow connection",hr);
        freeType(native);freeType(&connected,false);return false;
    }
    if(SUCCEEDED(hr)&&(direct||compressedPath)&&!dshow::captureTypesMatch(*requested,connected)){
        error_=L"实际连接的采集格式与所选模式不同，请刷新并重新选择。";
        log::error("capture-formats","connected media type differs from exact selection; refusing implicit mode substitution");
        freeType(native);freeType(&connected,false);return false;
    }
    bool layoutValid=false;
    if(compressedPath){
        freeType(native);freeType(&connected,false);
        p.layout={};
        p.layout.width=compressedWidth;p.layout.height=compressedHeight;
        p.layout.planes=2;p.layout.format=AV_PIX_FMT_NV12;
        p.layout.rowBytes=p.layout.width;p.layout.stride=p.layout.rowBytes;p.layout.chromaStride=p.layout.stride;p.layout.chromaRowBytes=p.layout.rowBytes;
        p.layout.chromaOffset=size_t(p.layout.stride)*p.layout.height;
        p.layout.sampleBytes=p.layout.chromaOffset+size_t(p.layout.chromaStride)*(p.layout.height/2);
        p.layout.duration=compressedDuration;
        if(codec==CaptureCodec::Mjpeg && compressedWidth==3840 && compressedHeight==2160 && preserve422){
            // Same compressed input, preserve vertical chroma in the existing packed GPU path.
            p.layout.format=AV_PIX_FMT_YUYV422;
            p.layout.packing=CapturePacking::Yuy2;
            p.layout.planes=1;
            p.layout.stride=p.layout.rowBytes=compressedWidth*2;
            p.layout.chromaStride=p.layout.chromaRowBytes=0;
            p.layout.chromaOffset=0;
            p.layout.sampleBytes=size_t(p.layout.stride)*compressedHeight;
            log::info("capture-decode","UHD MJPEG to YUY2 4:2:2 enabled");
        }
        AVFrame probe{};probe.format=p.layout.format;probe.width=int(p.layout.width);probe.height=int(p.layout.height);
        p.layout.color=pipeline::resolveFrameColor(probe);
        if(codec==CaptureCodec::Mjpeg){
            // JPEG planes are full-range by definition and our MJPEG software
            // decoder preserves that range in both NV12 and YUY2.
            p.layout.color.range=pipeline::ColorRange::Full;
            p.layout.color.transfer=pipeline::TransferFunction::SRGB;
            p.layout.color.preserveSdrCodeValues=true;
        }
        // Compressed video keeps the standard limited-range NV12 contract as
        // its declared fallback; the bitstream's own VUI metadata overrides it
        // per frame through resolveFrameColor().
        p.layout.color.rangeAssumed=p.layout.color.matrixAssumed=p.layout.color.transferAssumed=true;
        layoutValid=true;
    }else{
        freeType(native);layoutValid=SUCCEEDED(hr)&&captureMediaLayout(connected,p.layout);freeType(&connected,false);
    }
    if(!layoutValid){log::error("capture",std::format("unsupported negotiated layout/connect failure hr=0x{:08X}",uint32_t(hr)));if(error_.empty())setFailure(L"DirectShow negotiated layout",FAILED(hr)?hr:VFW_E_INVALIDMEDIATYPE);return false;}
    if(p.cpuUnpack&&captureLegacyCpuLayout(p.layout))log::warn("capture-unpack",std::format("legacy CPU unpack path active packing={} format={} (per-pixel conversion stays on the callback thread)",int(p.layout.packing),int(p.layout.format)));
    if(!validCaptureColorOverride(selection.colorOverride))return false;
    const unsigned colorOverride=effectiveCaptureColorOverride(selection.colorOverride,compressedPath);
    p.compressedRangeOverride=compressedPath?colorOverride:0;
    if(colorOverride!=selection.colorOverride)
        log::info("capture-color","compressed video uses bitstream transfer and primaries; retained explicit range override");
    log::info("capture-color",std::format("driver controlFlags=0x{:08X} colorInfoPresent={} transfer={} matrix={} primaries={} chroma={} override={}",p.layout.colorControlFlags,bool(p.layout.colorControlFlags&AMCONTROL_COLORINFO_PRESENT),int(p.layout.color.transfer),int(p.layout.color.matrix),int(p.layout.color.primaries),int(p.layout.color.chromaLocation),colorOverride));
    auto elgatoHdr=std::make_unique<ElgatoHdrControl>();
    // Elgato cards: P010 takes the HDR path, 8-bit native formats ask the card
    // to tone map (OBS parity). Other wide formats leave the card state alone.
    const bool wordPacking=captureUses16BitWords(p.layout.packing);
    const bool otherWide=(wordPacking&&p.layout.format!=AV_PIX_FMT_P010)||p.layout.packing==CapturePacking::V210||p.layout.packing==CapturePacking::Rgb10xLE;
    if(!compressedPath&&!otherWide){
        std::wstring deviceName;
        const auto devices=monikers(false);
        for(size_t i=0;i<devices.size();++i){
            if(selection.stable?monikerPath(devices[i].Get())==selection.videoPath:i==index){deviceName=propertyString(devices[i].Get(),L"FriendlyName");break;}
        }
        if(!elgatoHdr->configure(p.device.Get(),deviceName,p.layout.format==AV_PIX_FMT_P010,colorOverride,p.layout.color)){
            error_=L"Elgato HDR 输出模式设置失败，请关闭其他采集程序后重新连接，并检查日志中的 capture-elgato。";
            return false;
        }
    }
    if(colorOverride){
        const auto space=captureColorSpace(colorOverride);
        if((space==1||space==2)&&!wordPacking){error_=L"手动 HDR 需要 P010、P016、Y210 或 P210；SDR 信号请选择自动或 Rec.709。";log::error("capture-color","Explicit HDR requires P010, P016, Y210 or P210");return false;}
        applyCaptureColorOverride(p.layout.color,colorOverride);
        log::info("capture-color",std::format("manual space={} range={} effective transfer={} matrix={} primaries={} range={} (0=auto, space 1=PQ 2=HLG 3=709, range 1=limited 2=full)",space,captureColorRange(colorOverride),int(p.layout.color.transfer),int(p.layout.color.matrix),int(p.layout.color.primaries),int(p.layout.color.range)));
    }
    // Reconstruct at the declared chroma location. Untagged capture uses
    // left siting. Packed 4:2:2 formats interpolate in their ingress shaders.
    p.layout.color.reconstructChroma=true;
    p.info={};p.info.kind=pipeline::SourceKind::CaptureCard;p.info.width=p.layout.width;p.info.height=p.layout.height;p.info.displayAspect=p.layout.height>0?double(p.layout.width)/p.layout.height:0.0;p.info.averageFps=p.layout.duration>0?1e7/p.layout.duration:0;p.info.duration=pipeline::Rational::unknown();p.info.color=p.layout.color;
    if(expectedFps>0){
        const bool accepted=captureFrameRateMatches(expectedFps,p.layout.duration);
        log::info("capture-rate",std::format("requestedFps={:.6f} connectedFps={:.6f} accepted={} softwareLimiter=0",expectedFps,p.info.averageFps,accepted));
        if(!accepted){error_=std::format(L"所选格式为 {:.3f} FPS，但采集卡返回 {:.3f} FPS；请重新选择设备支持的格式。",expectedFps,p.info.averageFps);return false;}
    }
    if(chosen&&(p.info.width!=chosen->width||p.info.height!=chosen->height)){
        error_=L"采集卡返回的分辨率与所选格式不符，请重新选择采集格式。";return false;
    }
    if(!compressedPath&&!colorOverride&&wordPacking&&p.info.color.transferAssumed)
        log::warn("capture-color","No explicit HDR transfer from driver; bit depth does not identify HDR. Keeping SDR fallback; manual PQ/HLG remains available.");
    if(p.info.color.isHdrPath())log::info("capture-color",std::format("HDR input transfer={} matrix={} assumed={} primaries={} assumed={}",int(p.info.color.transfer),int(p.info.color.matrix),p.info.color.matrixAssumed,int(p.info.color.primaries),p.info.color.primariesAssumed));
    p.nominalDuration100ns=p.layout.duration;
    log::info("capture-color",std::format("format={} stride={} rowBytes={} bytes={} bottomUp={} matrix={} assumed={} range={} assumed={} workingTransfer={} assumed={} (explicit transfer contract)",int(p.layout.format),p.layout.stride,p.layout.rowBytes,p.layout.sampleBytes,p.layout.bottomUp,int(p.info.color.matrix),p.info.color.matrixAssumed,int(p.info.color.range),p.info.color.rangeAssumed,int(p.info.color.transfer),p.info.color.transferAssumed));
    if(captureAudioIsWasapi(audio)){
        p.wasapi=std::make_unique<WasapiAudioInput>();
        if(!p.wasapi->configure(selection.audioPath,selection.audio==kCaptureAudioVirtualSpeaker)){p.wasapi.reset();p.audioError=L"WASAPI 音频端点ID无效；视频继续运行";}
        log::info("capture-audio",selection.audio==kCaptureAudioVirtualSpeaker ? "binding=virtual-speaker loopback=1 explicitEndpoint=1" : "binding=wasapi shared=1 explicitEndpoint=1 videoClock=ingress-host-estimate");
    }else if(audio!=kCaptureAudioDisabled){
        std::wstring wantedName,wantedPath;
        if(audio>=0){
            auto list=monikers(true);
            for(size_t i=0;i<list.size();++i){
                const auto path=monikerPath(list[i].Get());
                if(!(selection.stable?path==selection.audioPath:i==size_t(audio)))continue;
                wantedName=propertyString(list[i].Get(),L"FriendlyName");wantedPath=path;break;
            }
            p.pendingAudioName=wantedName;
        }else if(audio==kCaptureAudioFromVideoDevice){
            wantedPath=selection.videoPath;
            if(!selection.stable){auto list=monikers(false);if(selection.videoIndex<list.size())wantedPath=monikerPath(list[selection.videoIndex].Get());}
            wantedName=captureDeviceName(wantedPath);
        }
        const bool useVendor=!selection.audioChannels&&avermedia::eligible(wantedName,wantedPath,p.audioIngressMode)
            &&!AverMediaAudioSwitch::locateComponentRoot().empty();
        // Preserve the explicit receiver passthrough preference. Automatic mode
        // uses the vendor graph, PCM-only never arms the non-PCM component.
        bool audioReady=false;
        if(audio==kCaptureAudioGc573Lpcm||selection.audioChannels){
            audioReady=connectDirectShowAudio(desc);
        }else if(p.audioIngressMode==2){
            if(useVendor)applyVendorAudioSwitch(wantedName,wantedPath);
            audioReady=connectDirectShowAudio(desc);
            if(!audioReady&&useVendor){p.averMediaSwitch.stop();audioReady=connectVendorAudio(wantedName,wantedName,wantedPath);}
        }else{
            if(useVendor)audioReady=connectVendorAudio(wantedName,wantedName,wantedPath);
            if(!audioReady)audioReady=connectDirectShowAudio(desc);
        }
        if(!audioReady){
            p.audioRecovery.disable();
            p.audioError=selection.audioChannels?L"所选多声道 PCM 输入不可用；视频继续运行":audio==kCaptureAudioGc573Lpcm
                ? L"GC573 的 HDMI LPCM 7.1 格式不可用；视频继续运行"
                : L"采集音频设备或 PCM 格式不可用；视频继续运行";
            log::warn("capture-audio","audio connection unavailable; retaining video capture (DirectShow audio recovery disabled)");
            if(p.audioFilter)p.graph->RemoveFilter(p.audioFilter.Get());
            p.audioFilter.Reset();
        }
        // A separate audio device and the video device need one common clock: pin
        // the system clock before Run (removing DirectShow's audio renderer must not
        // silently change the capture graph's reference). Audio from the video
        // filter's own pin comes from the same device; leave the clock to DirectShow
        // as OBS does and as the video-only graph does (start() picks the default).
        // GitHub #38: an AVerMedia GC550 sent audio but not one video frame with
        // the system clock pinned, and video alone with the default clock.
        const bool embeddedAudio=captureAudioIsEmbedded(audio)&&audioReady;
        if(!embeddedAudio||!embeddedAudioDeviceClock_){
            const auto clockFailure = [&](std::string_view operation, HRESULT result) {
                log::error("capture-clock", std::format("DirectShow clock failed: {} hr=0x{:08X}", operation, uint32_t(result)));
                setFailure(L"DirectShow clock", result);
                return false;
            };
            HRESULT clockResult = CoCreateInstance(CLSID_SystemClock, nullptr, CLSCTX_INPROC_SERVER,
                                                   IID_PPV_ARGS(&p.referenceClock));
            if (FAILED(clockResult)) return clockFailure("CoCreateInstance(CLSID_SystemClock)", clockResult);
            ComPtr<IMediaFilter> mediaFilter;
            clockResult = p.graph.As(&mediaFilter);
            if (FAILED(clockResult)) return clockFailure("QueryInterface(IMediaFilter)", clockResult);
            clockResult = mediaFilter->SetSyncSource(p.referenceClock.Get());
            if (FAILED(clockResult)) return clockFailure("IMediaFilter::SetSyncSource", clockResult);
        }
        log::info("capture-audio",std::format("graph clock={} embeddedAudio={}",embeddedAudio&&embeddedAudioDeviceClock_?"directshow-default":"system",embeddedAudio?1:0));
    }
    if(FAILED(p.graph.As(&p.control))||FAILED(p.graph.As(&p.events)))return false;
    if(p.grab&&(FAILED(p.grab->SetBufferSamples(FALSE))||FAILED(p.grab->SetCallback(&p,0))))return false;
    if(!p.allocateFrames(desc))return false;
    if(compressedPath){
        // Write targets: the frame the worker is filling plus one spare handed
        // out by read(). Frames are never reused while the caller still owns
        // them (see the pool contract in Impl).
        // Four frames total (delivered / pending / worker / one spare). A
        // larger pool was measured with two and three spares: the 4K18
        // read-age effect was not monotonic (23.6 vs 25.2 ms across runs), so
        // the extra memory buys nothing reproducible.
        const unsigned cores=std::thread::hardware_concurrency();
        // Keep a bounded 3-packet queue (matching 2.2.2) so USB bursts and
        // parallel MJPEG workers do not drop queue-head frames (#529).
        p.compressedQueueLimit=3u;
        p.mjpegParallel=p.codec==CaptureCodec::Mjpeg&&cores>=4&&GetEnvironmentVariableW(L"VEYRA_TEST_MJPEG_SINGLE",nullptr,0)==0;
        p.compressedOrder=p.lastPublishedOrder=p.reorderDrops=0;
        if(p.mjpegParallel){
            // Keep two frames in flight with the opt-in intra-frame workers.
            const bool bandMode=p.layout.width==3840 && p.layout.height==2160 && useBands;
            // A single ordered worker owns the GPU last-new-picture reference.
            const bool resident = p.layout.format == AV_PIX_FMT_YUYV422 && useCuda;
            const unsigned wanted = resident ? 1u : bandMode ? 2u : std::clamp(cores/4,2u,4u);
            for(unsigned i=1;i<wanted;++i){
                auto decoder=std::make_unique<CaptureCompressedDecoder>();
                if(!decoder->open(p.codec,p.layout.width,p.layout.height,nullptr,0,nullptr,nullptr,
                    CaptureCompressedDecoder::HardwareMode::Default, mjpeg))break;
                p.extraDecoders.push_back(std::move(decoder));
            }
            p.compressedQueueLimit=std::max<size_t>(3u,1u+p.extraDecoders.size());
            // Every worker holds one target while it decodes; two more cover the
            // mailbox and the frame the reader owns. The ordinary mailbox frames
            // are not part of this pool.
            av_frame_free(&p.frame);av_frame_free(&p.pendingFrame);
            unsigned uploadTargets=0;
            for(size_t i=0;i<p.extraDecoders.size()+3;++i){
                AVFrame* frame=GetEnvironmentVariableW(L"VEYRA_TEST_CAPTURE_CPU_FRAMES",nullptr,0)==0?
                    pipeline::allocCaptureUploadFrame(static_cast<ID3D12Device*>(desc.d3d12Device),p.layout.format,p.layout.width,p.layout.height):nullptr;
                if(frame)++uploadTargets;
                else{
                    frame=av_frame_alloc();if(!frame)return false;
                    frame->format=p.layout.format;frame->width=int(p.layout.width);frame->height=int(p.layout.height);
                    if(av_frame_get_buffer(frame,32)<0){av_frame_free(&frame);return false;}
                }
                p.compressedFree.push_back(frame);
            }
            p.decodeStop=false;p.decodeThread=std::thread([&p]{p.mjpegLoop(p.compressedDecoder);});
            for(auto& decoder:p.extraDecoders)p.extraDecodeThreads.emplace_back([&p,raw=decoder.get()]{p.mjpegLoop(*raw);});
            log::info("capture-decode",std::format("parallel MJPEG decode workers={} targets={} uploadBacked={} queue={}",1+p.extraDecoders.size(),p.compressedFree.size(),uploadTargets,p.compressedQueueLimit));
        }else{
        for(int i=0;i<2;++i){
            AVFrame* frame=(p.codec==CaptureCodec::Mjpeg&&GetEnvironmentVariableW(L"VEYRA_TEST_CAPTURE_CPU_FRAMES",nullptr,0)==0)?
                pipeline::allocCaptureUploadFrame(static_cast<ID3D12Device*>(desc.d3d12Device),p.layout.format,p.layout.width,p.layout.height):nullptr;
            if(!frame){
                frame=av_frame_alloc();if(!frame)return false;
                frame->format=p.layout.format;frame->width=int(p.layout.width);frame->height=int(p.layout.height);
                if(av_frame_get_buffer(frame,32)<0){av_frame_free(&frame);return false;}
            }
            if(i==0)p.workerFrame=frame;else p.compressedFree.push_back(frame);
        }
        p.decodeStop=false;p.decodeThread=std::thread([&p]{p.decodeLoop();});
        log::info("capture-decode",std::format("decode worker started queue={} backend={} (single decode thread)",p.compressedQueueLimit,p.compressedDecoder.backendName()));
        }
    }
    p.elgatoHdr=std::move(elgatoHdr);
    p.magewellWanted=false;
    if(magewell::lowLatencyPreference()&&magewell::isProCaptureDevicePath(devicePath)){
        const auto& l=p.layout;
        const bool semiplanarOk=l.chromaOffset==size_t(l.stride)*l.height&&l.chromaStride==l.stride;
        std::optional<magewell::Format> mw;
        if(compressedPath||!direct)mw.reset();
        else if(l.packing==CapturePacking::Nv12&&semiplanarOk)mw=magewell::Format::Nv12;
        else if(l.packing==CapturePacking::P010&&semiplanarOk)mw=magewell::Format::P010;
        else if(l.packing==CapturePacking::Yuy2)mw=magewell::Format::Yuy2;
        else if(l.packing==CapturePacking::Bgr32||l.packing==CapturePacking::Bgra32)mw=magewell::Format::Bgra;
        if(mw){
            p.magewellRequest={};p.magewellRequest.directShowPath=devicePath;p.magewellRequest.format=*mw;
            p.magewellRequest.width=l.width;p.magewellRequest.height=l.height;p.magewellRequest.stride=l.stride;
            p.magewellRequest.frameBytes=l.sampleBytes;p.magewellRequest.bottomUp=l.bottomUp;
            p.magewellWanted=true;
        }else{
            log::warn("magewell",std::format("low latency not available for this capture format (packing={} compressed={}); using DirectShow",int(l.packing),compressedPath));
        }
    }
    p.configured=true;
    reconnectDesc_=desc;reconnectInfo_=p.info;reconnectFormat_=selectedKey;
    // Log the upstream type after DirectShow has finished negotiation. The
    // RGB32 output's nominal FPS alone is not proof of actual callback cadence.
    AM_MEDIA_TYPE* actual=nullptr;const auto formatHr=p.config->GetFormat(&actual);
    veyra::log::info("capture",std::format("configured {}x{} nominalFps={:.3f} upstreamSubtype=0x{:08X} formatHr=0x{:X} mailbox=1 ownedBuffers=2 deferredRun=1 audioDevice={}",
        p.info.width,p.info.height,p.info.averageFps,actual?unsigned(actual->subtype.Data1):0,unsigned(formatHr),audio));freeType(actual);
    return true;
}
bool CaptureCardSource::applyVendorAudioSwitch(const std::wstring& audioName,const std::wstring& audioPath){
    auto& p=*p_;
    std::wstring name=audioName,path=audioPath;
    bool applied=false;
    if(!AverMediaAudioSwitch::isAverMediaDevicePath(path)){
        // These cards' DirectShow audio monikers often carry no DevicePath, so
        // the stored path is the class-manager display name
        // ("@device:cm:{...}\wave:{...}") and contains no vid_/pid_ - exactly
        // the tokens the vendor component parses. Ask the device tree instead:
        // the USB functions are still there.
        if(!avermedia::eligible(name,path,p.audioIngressMode))return false;
        auto functions=AverMediaAudioSwitch::findUsbFunctions(L"vid_07ca");
        const auto audioFunction=[](const AverMediaUsbFunction& f){
            return avermedia::lower(f.instanceId).find(L"mi_02")!=std::wstring::npos
                ||avermedia::lower(f.friendlyName).find(L"audio")!=std::wstring::npos;
        };
        if(std::any_of(functions.begin(),functions.end(),audioFunction))
            std::erase_if(functions,[&](const auto& f){return !audioFunction(f);});
        // A class-manager audio moniker has no USB serial. Require one unique
        // matching audio function, rather than arming every installed card.
        std::vector<avermedia::DeviceInfo> identities;
        for(const auto& f:functions)identities.push_back({f.friendlyName,f.interfacePath.empty()?f.instanceId:f.interfacePath});
        const auto selected=avermedia::selectDevice(identities,name,path);
        if(!selected){log::warn("capture-audio-vendor","non-PCM switch device identity absent/ambiguous; skipped");return false;}
        const auto chosenFunction=functions[*selected];functions={chosenFunction};
        for(const auto& function:functions)
            log::info("capture-audio-vendor",std::format("device tree: instance=\"{}\" friendly=\"{}\" interfacePath={}",
                narrowForLog(function.instanceId),narrowForLog(function.friendlyName),
                function.interfacePath.empty()?std::string("<none>"):pathTag(function.interfacePath)));
        const auto* chosen=AverMediaAudioSwitch::pickAudioFunction(functions);
        if(chosen==nullptr){
            log::info("capture-audio-vendor",std::format("skipped: no AVerMedia USB audio function present (selected device=\"{}\" directShowPath={})",
                narrowForLog(name),pathTag(path)));
            return false;
        }
        // Use the *device-tree* name, not the DirectShow endpoint name. The
        // component turns the UVC name into the camera name by replacing
        // "-Audio" with "-Video"; the DirectShow name here is
        // "HDMI/Line In (Live Gamer Ultra 2.1-Audio)", which would map to
        // "HDMI/Line In (Live Gamer Ultra 2.1-Video)" and never match the real
        // "Live Gamer Ultra 2.1-Video" function.
        const std::wstring directShowName=name;
        if(!chosen->friendlyName.empty())name=chosen->friendlyName;
        path=chosen->interfacePath.empty()?chosen->instanceId:chosen->interfacePath;
        log::info("capture-audio-vendor",std::format("using device-tree audio function instance=\"{}\" name=\"{}\" (directShowName=\"{}\")",
            narrowForLog(chosen->instanceId),narrowForLog(name),narrowForLog(directShowName)));
        // One hedge, no extra round trip: if the audio function is refused, try
        // the card's other USB function before giving up. The component maps
        // "-Audio" to "-Video" internally, so both are plausible inputs.
        applied=p.averMediaSwitch.apply(name,path);
        if(!applied){
            for(const auto& function:functions){
                if(&function==chosen)continue;
                std::wstring fallbackName=function.friendlyName.empty()?directShowName:function.friendlyName;
                const std::wstring fallbackPath=function.interfacePath.empty()?function.instanceId:function.interfacePath;
                log::info("capture-audio-vendor",std::format("retrying switch with function instance=\"{}\" name=\"{}\"",
                    narrowForLog(function.instanceId),narrowForLog(fallbackName)));
                if(p.averMediaSwitch.apply(fallbackName,fallbackPath)){applied=true;name=fallbackName;path=fallbackPath;break;}
            }
        }
    }
    else applied=p.averMediaSwitch.apply(name,path);
    const auto& status=p.averMediaSwitch.status();
    if(applied){
        log::info("capture-audio-vendor",std::format("non-PCM switch armed device=\"{}\" component=\"{}\" chipFormat={} nonPcmNow={} monitoring={}",
            narrowForLog(name),narrowForLog(status.componentRoot),status.chipAudioFormat,status.nonPcmActive?1:0,
            p.averMediaSwitch.active()?1:0));
    }else{
        log::warn("capture-audio-vendor",std::format("non-PCM switch unavailable device=\"{}\" componentFound={} dllsLoaded={} detail=\"{}\"",
            narrowForLog(name),status.componentFound?1:0,status.dllsLoaded?1:0,status.detail));
    }
    return applied;
}
bool CaptureCardSource::connectVendorAudio(const std::wstring& deviceName,const std::wstring& preferName,const std::wstring& preferPath){
    auto& p=*p_;
    if(AverMediaAudioSwitch::locateComponentRoot().empty()){
        log::info("capture-audio-vendor","multichannel component not installed; falling back to DirectShow PCM");
        return false;
    }
    auto session=std::make_unique<sink::CaptureAudioSession>();
    auto vendor=std::make_unique<AverMediaVendorAudio>();
    auto* target=session.get();
    struct FormatState {unsigned channels=0;uint32_t rate=0,mask=0;CaptureAudioClock clock;CaptureAudioDeliveryPolicy delivery;};
    auto format=std::make_shared<FormatState>();
    auto delivering=std::make_shared<std::atomic<bool>>(false);
    const bool started=vendor->start([target,format,delivering](const VendorPcmBlock& block){
        // Vendor Start may preroll during configure(). Owner gain/sync and video
        // Run must be committed before any sample reaches the output session.
        if(!delivering->load())return true;
        if(!block.samples||!block.frames||!block.channels||!block.rate||!block.mask)return false;
        const bool changed=format->channels!=block.channels||format->rate!=block.rate||format->mask!=block.mask;
        if(changed){
            target->stop();
            WAVEFORMATEXTENSIBLE wfx{};
            wfx.Format.wFormatTag=WAVE_FORMAT_EXTENSIBLE;wfx.Format.nChannels=WORD(block.channels);
            wfx.Format.nSamplesPerSec=block.rate;wfx.Format.wBitsPerSample=32;
            wfx.Format.nBlockAlign=WORD(block.channels*sizeof(float));
            wfx.Format.nAvgBytesPerSec=block.rate*wfx.Format.nBlockAlign;
            wfx.Format.cbSize=sizeof(wfx)-sizeof(WAVEFORMATEX);wfx.Samples.wValidBitsPerSample=32;
            wfx.dwChannelMask=block.mask;wfx.SubFormat=KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
            if(!target->configure(wfx.Format,sizeof(wfx))||!target->start())return false;
            format->channels=block.channels;format->rate=block.rate;format->mask=block.mask;
            log::info("capture-audio-vendor",std::format("session format channels={} mask=0x{:X} rate={} float=1",block.channels,block.mask,block.rate));
        }
        target->setInputBitstream(std::wstring(block.codec.begin(),block.codec.end()));
        const bool discontinuity=format->delivery.discontinuity(changed||block.discontinuity);
        const double arrival=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
        const double pts=format->clock.observe(std::nullopt,arrival,1000.0*double(block.frames)/block.rate,discontinuity);
        const size_t bytes=block.frames*block.channels*sizeof(float);
        const bool accepted=target->push(block.samples,bytes,pts,discontinuity);
        const bool keep=format->delivery.delivered(accepted);
        if(!accepted&&format->delivery.logRejection())
            log::warn("capture-audio-vendor",std::format("audio session rejected block bytes={} channels={} rate={} consecutive={} keepingStream={}",bytes,block.channels,block.rate,format->delivery.rejected(),keep));
        return keep;
    },preferName,preferPath,p.hdmiTap(delivering));
    const auto state=vendor->state();
    if(!started){
        log::warn("capture-audio-vendor",std::format("vendor graph unavailable device=\"{}\" error=\"{}\" callbacks={}",
            narrowForLog(deviceName),std::string(state.error.begin(),state.error.end()),state.callbacks));
        return false;
    }
    log::info("capture-audio-vendor",std::format("binding=vendor-graph device=\"{}\" carrier=\"{}\" bitstream={} channels={} rate={}",
        narrowForLog(deviceName),state.carrier,state.bitstream?1:0,state.channels,state.sampleRate));
    p.audioSession=std::move(session);
    p.vendorDelivering=std::move(delivering);
    p.vendorAudio=std::move(vendor);
    return true;
}
bool CaptureCardSource::connectDirectShowAudio(const SourceOpenDesc& desc){
    auto& p=*p_;CaptureSelection selection;if(!parseCapturePath(desc.path,selection))return false;
    const int audio=selection.audio;HRESULT hr=S_OK;
    const bool gc573Lpcm=audio==kCaptureAudioGc573Lpcm;
    ComPtr<IBaseFilter> audioFilter;const bool embedded=captureAudioIsEmbedded(audio);
    if(embedded){
        // Some capture cards expose video and HDMI audio on one
        // DirectShow filter. OBS calls this "use video device". Do not
        // AddFilter/RemoveFilter here: p.device owns the graph filter.
        audioFilter=p.device;log::info("capture-audio",std::format("binding=video-filter embedded=1 videoPathTag={}",pathTag(selection.videoPath)));
    }else{
        HRESULT bindHr=S_OK;
        const bool bound=selection.stable?bindPath(selection.audioPath,true,audioFilter,&bindHr):bind(unsigned(audio),true,audioFilter);
        if(!bound){log::warn("capture-audio",std::format("binding=separate failed mode={} audioIndex={} hr=0x{:08X} audioPathTag={}",audio,audio,uint32_t(bindHr),pathTag(selection.audioPath)));return false;}
        hr=p.graph->AddFilter(audioFilter.Get(),L"Capture audio");
        if(FAILED(hr)){log::warn("capture-audio",std::format("binding=separate AddFilter hr=0x{:08X}",uint32_t(hr)));return false;}
        const std::wstring deviceName=p.pendingAudioName.empty()?filterName(audioFilter.Get()):p.pendingAudioName;
        p.audioFilter=audioFilter;log::info("capture-audio",std::format("binding=separate embedded=0 audioIndex={} device=\"{}\" pathTag={}",audio,narrowForLog(deviceName),pathTag(selection.audioPath)));
    }
    // GC573 pin 2 carries raw HDMI PCM. The default capture pin is a stereo mixer.
    ComPtr<IPin> audioPin;
    hr=gc573Lpcm?audioFilter->FindPin(L"2",&audioPin):audioPinFor(p.builder.Get(),audioFilter.Get(),audioPin);
    if(FAILED(hr)&&!selection.audioChannels){
        if(embedded)p.embeddedAudioUnavailable=true;
        log::warn("capture-audio",std::format("audio output pin not found embedded={} hr=0x{:08X}{}",embedded?1:0,uint32_t(hr),
            embedded?" (this video filter exposes no audio pin; select the separate audio device)":""));
        return false;
    }
    if(audioPin)log::info("capture-audio",std::format("audio pin=\"{}\" maxChannels={}",narrowForLog(pinName(audioPin.Get())),maxAudioChannels(audioPin.Get())));
    // Preserve the device's actual speaker layout. Enumeration order is
    // commonly stereo first even when native 5.1 is available.
    std::vector<AudioType> candidates;
    std::vector<std::pair<ComPtr<IPin>,std::vector<AudioType>>> surroundPins;
    const auto preferFormat=[](const AudioType& a,const AudioType& b){
        sink::WavePcmFormat lhs{},rhs{};
        return audioPcm(*a,lhs)&&audioPcm(*b,rhs)&&sink::preferCaptureAudioFormat(lhs,rhs);
    };
    if(gc573Lpcm){
        ComPtr<IAMStreamConfig> audioConfig;
        audioPin.As(&audioConfig);
        auto surround=gc573LpcmFormat(audioConfig.Get());
        if(!surround){log::warn("capture-audio","GC573 HDMI pin has no 7.1 LPCM capability");return false;}
        const auto formatHr=audioConfig->SetFormat(surround.get());
        log::info("capture-audio",std::format("GC573 HDMI LPCM pin 2 SetFormat hr=0x{:08X}",uint32_t(formatHr)));
        if(FAILED(formatHr))return false;
        candidates.push_back(std::move(surround));
    }else if(selection.audioChannels){
        for(auto& pin:audioOutputPins(audioFilter.Get(),audioPin.Get())){
            auto formats=surroundAudioFormats(pin.Get());
            std::erase_if(formats,[&](const auto& type){return pcmSurroundChannels(*type)!=selection.audioChannels;});
            if(formats.empty())continue;
            std::stable_sort(formats.begin(),formats.end(),preferFormat);
            surroundPins.emplace_back(std::move(pin),std::move(formats));
        }
        if(surroundPins.empty()){
            if(embedded)p.embeddedAudioUnavailable=true;
            log::warn("capture-audio",std::format("capture pin has no {}-channel surround PCM type",selection.audioChannels));
            return false;
        }
    }else{
        ComPtr<IAMStreamConfig> audioConfig;
        audioPin.As(&audioConfig);
        candidates=audioPinFormats(audioPin.Get(),audioConfig.Get());
    }
std::vector<AudioType> audioTypes;std::vector<AudioType> bitstreamTypes;unsigned typeIndex=0;
// Dolby/DTS bitstream capability probe: the capture card may expose AC-3 /
// E-AC-3 (Dolby Digital Plus, includes Atmos over DD+) / TrueHD / DTS instead
// of PCM. Veyra currently consumes PCM only, so a compressed stream is reported
// here (and then ignored) instead of being silently mis-parsed. Dolby passthrough
// work builds on this inventory.
unsigned bitstreamTypeCount=0;std::string bitstreamSummary;
auto bitstreamName=[](const GUID& subtype)->const char*{
    switch(subtype.Data1){
    case 0x00000092u:return "AC-3(SPDIF)";
    case 0x00002000u:return "AC-3";
    case 0x0000000Au:return "E-AC-3/DD+";
    case 0x0000010Au:return "E-AC-3/DD+ Atmos";
    case 0x0000000Cu:return "TrueHD/MLP";
    case 0x00000008u:return "DTS";
    case 0x0000000Bu:return "DTS-HD";
    case 0x0000010Bu:return "DTS:X(E1)";
    case 0x0000030Bu:return "DTS:X(E2)";
    default:return nullptr;
    }
};
for(auto& owned:candidates){AM_MEDIA_TYPE* type=owned.get();if(type->majortype!=MEDIATYPE_Audio)continue;
sink::WavePcmFormat pcm;bool supported=false;
if(type->formattype==FORMAT_WaveFormatEx&&type->pbFormat)supported=sink::parseWavePcm(type->pbFormat,type->cbFormat,pcm);
if(!supported){
    const char* name=bitstreamName(type->subtype);
if(name){
    ++bitstreamTypeCount;if(!bitstreamSummary.empty())bitstreamSummary+=",";bitstreamSummary+=name;
    log::info("capture-audio-bitstream",std::string("mediaType=")+std::to_string(typeIndex)+" subtype=0x"+std::format("{:08X}",unsigned(type->subtype.Data1))+" kind="+name+" (passthrough candidate)");
}
}
        if(type->formattype==FORMAT_WaveFormatEx&&type->pbFormat&&type->cbFormat>=sizeof(WAVEFORMATEX)){
            const auto* wave=reinterpret_cast<const WAVEFORMATEX*>(type->pbFormat);
            log::info("capture-audio",std::format("mediaType={} major=0x{:08X} subtype=0x{:08X} tag={} channels={} mask=0x{:X} rate={} containerBits={} validBits={} floating={} pcm={}",typeIndex++,type->majortype.Data1,type->subtype.Data1,wave->wFormatTag,wave->nChannels,supported?pcm.layout.mask:0,wave->nSamplesPerSec,wave->wBitsPerSample,supported?pcm.validBits:0,supported&&pcm.floating?1:0,supported?1:0));
        }else log::info("capture-audio",std::format("mediaType={} major=0x{:08X} subtype=0x{:08X} format=0x{:08X} pcm=0",typeIndex++,type->majortype.Data1,type->subtype.Data1,type->formattype.Data1));
        if(supported)audioTypes.push_back(std::move(owned));
        else if(bitstreamName(type->subtype))bitstreamTypes.push_back(std::move(owned));
    }
log::info("capture-audio-bitstream",std::format("device bitstream types={} [{}] pcmTypes={}",bitstreamTypeCount,bitstreamSummary.empty()?"none":bitstreamSummary,audioTypes.size()));
const bool wantBitstreamFirst=!gc573Lpcm&&!selection.audioChannels&&p.audioIngressMode==2;
const bool allowBitstream=!gc573Lpcm&&!selection.audioChannels&&p.audioIngressMode!=1;
if(p.audioIngressMode==1&&bitstreamTypeCount>0)log::info("capture-audio-ingress","manual PCM-only selected: bitstream types are ignored even though the device offers them");
if(surroundPins.empty()&&audioTypes.empty()&&(!allowBitstream||bitstreamTypes.empty())){log::warn("capture-audio","audio pin has no usable media type for the selected ingress mode");return false;}
    std::stable_sort(audioTypes.begin(),audioTypes.end(),preferFormat);
    bool connectedAudio=false;
    // PCM attempt as a lambda so the bitstream-preferred mode can try it after
    // the compressed types instead of before them.
    auto connectPcm=[&](IPin* pin,const std::vector<AudioType>& formats)->bool{
    ComPtr<IAMStreamConfig> config;
    if(selection.audioChannels)pin->QueryInterface(IID_PPV_ARGS(&config));
    for(const auto& owned:formats){
        auto* type=owned.get();
        if(config){
            const auto formatHr=config->SetFormat(type);
            log::info("capture-audio",std::format("explicit PCM channels={} SetFormat hr=0x{:08X}",selection.audioChannels,uint32_t(formatHr)));
        }
        auto session=std::make_unique<sink::CaptureAudioSession>();ComPtr<IBaseFilter> candidate;ComPtr<IPin> terminal;
        sink::WavePcmFormat parsed{};
        if(type->formattype==FORMAT_WaveFormatEx&&type->pbFormat&&type->cbFormat>=sizeof(WAVEFORMATEX)&&sink::parseWavePcm(type->pbFormat,type->cbFormat,parsed)&&session->configure(parsed)){
            auto* target=session.get();
            auto probe=std::make_shared<sink::Iec61937Probe>();
            // A 16-bit stereo pin can carry Dolby/DTS as IEC 61937: a PS5 set to
            // Bitstream behind a card whose USB audio has two channels only. That
            // used to be played as noise; decode it (5.1 keeps the centre, where
            // dialogue lives). PCM-only mode leaves every byte as it is.
            struct DecodedFormat {unsigned channels=0;uint32_t rate=0,mask=0;CaptureAudioClock clock;uint64_t rejected=0;};
            auto decodedFormat=std::make_shared<DecodedFormat>();
            std::shared_ptr<PcmCarrierRouter> router;
            if(allowBitstream&&parsed.layout.channels==2&&parsed.wave.wBitsPerSample==16&&!parsed.floating)
                router=std::make_shared<PcmCarrierRouter>(parsed.wave.nSamplesPerSec,[target,decodedFormat](const VendorPcmBlock& block){
                    auto& format=*decodedFormat;
                    const bool changed=format.channels!=block.channels||format.rate!=block.rate||format.mask!=block.mask;
                    if(changed){
                        target->stop();
                        WAVEFORMATEXTENSIBLE wfx{};
                        wfx.Format.wFormatTag=WAVE_FORMAT_EXTENSIBLE;wfx.Format.nChannels=WORD(block.channels);
                        wfx.Format.nSamplesPerSec=block.rate;wfx.Format.wBitsPerSample=32;
                        wfx.Format.nBlockAlign=WORD(block.channels*sizeof(float));
                        wfx.Format.nAvgBytesPerSec=block.rate*wfx.Format.nBlockAlign;
                        wfx.Format.cbSize=sizeof(wfx)-sizeof(WAVEFORMATEX);wfx.Samples.wValidBitsPerSample=32;
                        wfx.dwChannelMask=block.mask;wfx.SubFormat=KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
                        const bool ok=target->configure(wfx.Format,sizeof(wfx))&&target->start();
                        log::info("capture-audio-carrier",std::format("decoding {} carried in PCM: channels={} mask=0x{:X} rate={} ok={}",block.codec,block.channels,block.mask,block.rate,ok));
                        if(!ok){format.channels=0;return false;}
                        format.channels=block.channels;format.rate=block.rate;format.mask=block.mask;
                    }
                    target->setInputBitstream(std::wstring(block.codec.begin(),block.codec.end()));
                    const double arrival=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
                    const bool discontinuity=changed||block.discontinuity;
                    const double pts=format.clock.observe(std::nullopt,arrival,1000.0*double(block.frames)/block.rate,discontinuity);
                    if(target->push(block.samples,block.frames*block.channels*sizeof(float),pts,discontinuity))return true;
                    if((++format.rejected&(format.rejected-1))==0)log::warn("capture-audio-carrier",std::format("audio session rejected decoded block channels={} rejected={}",block.channels,format.rejected));
                    return false;
                },p.hdmiTap());
            hr=createNativeAudioSink(*type,[&p,target,probe,router,decodedFormat,pcm=parsed,clock=CaptureAudioClock{},rate=parsed.wave.nAvgBytesPerSec,warned=false](IMediaSample* sample) mutable {
                if(!p.acceptingSamples())return S_OK;
                BYTE* bytes=nullptr;REFERENCE_TIME begin=0,end=0;
                const auto pointerHr=sample->GetPointer(&bytes);if(FAILED(pointerHr))return pointerHr;
                const auto timeHr=sample->GetTime(&begin,&end);const bool timed=SUCCEEDED(timeHr);
                if(!timed&&!warned){log::warn("capture-audio",std::format("PCM timestamp missing hr=0x{:X}; using sample-count clock",unsigned(timeHr)));warned=true;}
                const double arrival=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
                const double pts=clock.observe(timed?std::optional<double>(double(begin)/10000):std::nullopt,arrival,1000.0*sample->GetActualDataLength()/rate,sample->IsDiscontinuity()==S_OK);
                probe->feed(bytes,size_t(sample->GetActualDataLength()));
                if(router){
                    const auto routed=router->feed(std::span<const uint8_t>(bytes,size_t(sample->GetActualDataLength())),arrival/1000);
                    if(routed.restorePcm){
                        target->stop();decodedFormat->channels=0;target->setInputBitstream({});
                        const bool ok=target->configure(pcm)&&target->start();
                        log::info("capture-audio-carrier",std::format("carried bitstream ended; session back on PCM ok={}",ok));
                        if(!ok)return E_FAIL;
                    }
                    if(routed.route==PcmCarrierRouter::Route::Withheld)return S_OK;
                }
                return target->push(bytes,size_t(sample->GetActualDataLength()),pts,sample->IsDiscontinuity()==S_OK)?S_OK:E_FAIL;
            },candidate,terminal);
            if(SUCCEEDED(hr))hr=p.graph->AddFilter(candidate.Get(),L"Veyra audio PCM");
            // Request small input blocks before connection; downstream
            // playback cannot undo time spent filling a driver buffer.
            // Some devices reject this advisory API, so do not fail capture.
            if(SUCCEEDED(hr))suggestCaptureAudioBuffering(pin,*reinterpret_cast<const WAVEFORMATEX*>(type->pbFormat));
            if(SUCCEEDED(hr))hr=p.graph->ConnectDirect(pin,terminal.Get(),type);
            if(SUCCEEDED(hr)){p.audioSink=candidate;p.audioSession=std::move(session);p.carrierProbe=probe;connectedAudio=true;log::info("capture-audio",std::format("selected media type channels={} mask=0x{:X} rate={} containerBits={} validBits={} floating={}",parsed.layout.channels,parsed.layout.mask,parsed.wave.nSamplesPerSec,parsed.wave.wBitsPerSample,parsed.validBits,parsed.floating?1:0));}
            else if(candidate)p.graph->RemoveFilter(candidate.Get());
            log::info("capture-audio",std::format("PCM ConnectDirect hr=0x{:X}",unsigned(hr)));
        }
        if(connectedAudio)return true;
    }
    return false;
    };
    if(selection.audioChannels){
        return std::ranges::any_of(surroundPins,[&](const auto& entry){return connectPcm(entry.first.Get(),entry.second);});
    }
    if(!wantBitstreamFirst)connectedAudio=connectPcm(audioPin.Get(),audioTypes);
    // Dolby/DTS passthrough fallback: no PCM type connected, so take the best
    // compressed type the device offers and decode it back to PCM. This is the
    // path a PS5 feeding Dolby Atmos / Dolby Audio / DTS needs.
    if(!connectedAudio&&allowBitstream&&!bitstreamTypes.empty()){
        std::stable_sort(bitstreamTypes.begin(),bitstreamTypes.end(),[](const auto& a,const auto& b){
            return sink::bitstreamPreferenceOrder(sink::classifyBitstreamSubtype(a->subtype.Data1))>
                   sink::bitstreamPreferenceOrder(sink::classifyBitstreamSubtype(b->subtype.Data1));
        });
        for(const auto& owned:bitstreamTypes){
            auto* type=owned.get();
            const auto kind=sink::classifyBitstreamSubtype(type->subtype.Data1);
            const bool iec=sink::bitstreamIsIec61937(type->subtype.Data1);
            // Bitstream-first mode with an IEC 61937 framed input: forward the
            // compressed stream unchanged to a receiver that accepts the
            // matching carrier (exclusive WASAPI). Only the receiver can
            // decode Dolby Atmos / DTS:X object audio; the in-player decode
            // below would reduce it to plain 5.1 PCM. Falls back silently when
            // no endpoint advertises the format.
            if(wantBitstreamFirst&&iec&&!p.hdmiBitstream){
                const GUID* carrier=nullptr;
                switch(kind){
                case sink::BitstreamKind::Ac3:carrier=&KSDATAFORMAT_SUBTYPE_IEC61937_DOLBY_DIGITAL;break;
                case sink::BitstreamKind::Eac3:carrier=&KSDATAFORMAT_SUBTYPE_IEC61937_DOLBY_DIGITAL_PLUS;break;
                case sink::BitstreamKind::TrueHd:carrier=&KSDATAFORMAT_SUBTYPE_IEC61937_DOLBY_MLP;break;
                case sink::BitstreamKind::Dts:carrier=&KSDATAFORMAT_SUBTYPE_IEC61937_DTS;break;
                // DTS-HD has no standard IEC 61937 subtype on Windows; it
                // stays on the decode path.
                default:break;
                }
                uint32_t rate=48000;
                if(type->pbFormat!=nullptr&&type->cbFormat>=sizeof(WAVEFORMATEX)){
                    const auto* wave=reinterpret_cast<const WAVEFORMATEX*>(type->pbFormat);
                    if(wave->nSamplesPerSec==44100||wave->nSamplesPerSec==48000||wave->nSamplesPerSec==96000||wave->nSamplesPerSec==192000)rate=wave->nSamplesPerSec;
                }
                if(carrier!=nullptr){
                    auto passthrough=std::make_shared<sink::BitstreamAudioSink>();
                    if(passthrough->open(*carrier,rate)){
                        ComPtr<IBaseFilter> candidate;ComPtr<IPin> terminal;
                        auto sink=passthrough;
                        hr=createBitstreamAudioSink(*type,[&p,sink](IMediaSample* sample){
                            if(!p.acceptingSamples())return S_OK;
                            BYTE* bytes=nullptr;
                            if(FAILED(sample->GetPointer(&bytes)))return VFW_E_SAMPLE_TIME_NOT_SET;
                            return sink->write(bytes,size_t(sample->GetActualDataLength()))?S_OK:E_FAIL;
                        },candidate,terminal);
                        if(SUCCEEDED(hr))hr=p.graph->AddFilter(candidate.Get(),L"Veyra audio bitstream passthrough");
                        if(SUCCEEDED(hr))hr=p.graph->ConnectDirect(audioPin.Get(),terminal.Get(),type);
                        if(SUCCEEDED(hr)){
                            p.audioSink=candidate;p.audioPassthrough=passthrough;
                            {const std::string name=sink::bitstreamKindName(kind);p.audioBitstreamKind.assign(name.begin(),name.end());}
                            const auto& sinkState=passthrough->state();
                            log::info("capture-audio-bitstream",std::string("passthrough to receiver kind=")+sink::bitstreamKindName(kind)+
                                std::format(" rate={} endpoint=\"{}\" (no in-player decode)",rate,
                                    std::string(sinkState.endpointName.begin(),sinkState.endpointName.end())));
                            connectedAudio=true;
                        }else if(candidate)p.graph->RemoveFilter(candidate.Get());
                    }else{
                        log::info("capture-audio-bitstream",std::string("receiver passthrough unavailable for ")+sink::bitstreamKindName(kind)+"; decoding to PCM");
                    }
                    if(connectedAudio)break;
                }
            }
            auto decoder=std::make_shared<sink::BitstreamDecoder>();
            if(!decoder->open(kind,iec)){
                log::warn("capture-audio-bitstream",std::string("decoder unavailable for ")+sink::bitstreamKindName(kind)+": "+decoder->lastError());
                continue;
            }
            auto session=std::make_unique<sink::CaptureAudioSession>();
            ComPtr<IBaseFilter> candidate;ComPtr<IPin> terminal;
            auto* target=session.get();
            auto pcmBuffer=std::make_shared<std::vector<float>>();
            auto started=std::make_shared<bool>(false);
            const std::string kindName=sink::bitstreamKindName(kind);
            const std::wstring kindWide(kindName.begin(),kindName.end());
            uint32_t carrierRate=48000;
            if(type->pbFormat&&type->cbFormat>=sizeof(WAVEFORMATEX)){
                const auto* wave=reinterpret_cast<const WAVEFORMATEX*>(type->pbFormat);
                if(wave->nSamplesPerSec)carrierRate=wave->nSamplesPerSec;
            }
            auto tap=iec&&p.hdmiBitstream
                ?std::make_shared<AverMediaAudioCarrier>(AverMediaAudioCarrier::Callback{},p.hdmiTap()):nullptr;
            hr=createBitstreamAudioSink(*type,[&p,target,decoder,pcmBuffer,started,kindWide,tap,carrierRate,clock=CaptureAudioClock{},warned=false](IMediaSample* sample) mutable {
                if(!p.acceptingSamples())return S_OK;
                BYTE* bytes=nullptr;REFERENCE_TIME begin=0,end=0;
                const auto pointerHr=sample->GetPointer(&bytes);if(FAILED(pointerHr))return pointerHr;
                const auto timeHr=sample->GetTime(&begin,&end);const bool timed=SUCCEEDED(timeHr);
                if(!timed&&!warned){log::warn("capture-audio",std::format("bitstream timestamp missing hr=0x{:X}; using decoded sample-count clock",unsigned(timeHr)));warned=true;}
                if(tap){
                    const double now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
                    if(sample->IsDiscontinuity()==S_OK)tap->reset();
                    if(!tap->feed({bytes,size_t(sample->GetActualDataLength())},{2,16,carrierRate},now))tap->reset();
                }
                pcmBuffer->clear();
                if(!decoder->push(bytes,size_t(sample->GetActualDataLength()),*pcmBuffer))return S_OK;
                if(pcmBuffer->empty())return S_OK;
                const unsigned channels=decoder->channels();
                const unsigned rate=decoder->sampleRate();
                if(channels==0||rate==0)return S_OK;
                if(!*started){
                    WAVEFORMATEXTENSIBLE wfx{};
                    wfx.Format.wFormatTag=WAVE_FORMAT_EXTENSIBLE;
                    wfx.Format.nChannels=WORD(channels);
                    wfx.Format.nSamplesPerSec=rate;
                    wfx.Format.wBitsPerSample=32;
                    wfx.Format.nBlockAlign=WORD(channels*4);
                    wfx.Format.nAvgBytesPerSec=rate*channels*4;
                    wfx.Format.cbSize=sizeof(WAVEFORMATEXTENSIBLE)-sizeof(WAVEFORMATEX);
                    wfx.Samples.wValidBitsPerSample=32;
                    // Standard layouts: 6 = 5.1, 8 = 7.1, otherwise 5.1 as the safe default.
                    wfx.dwChannelMask=channels==8?0x63Fu:channels==6?0x3Fu:channels==2?0x3u:0x3Fu;
                    wfx.SubFormat=KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
                    if(!target->configure(wfx.Format,sizeof(wfx))||!target->start())return E_FAIL;
                    target->setInputBitstream(kindWide);
                    *started=true;
                }
                const double arrival=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
                const double pts=clock.observe(timed?std::optional<double>(double(begin)/10000):std::nullopt,arrival,1000.0*pcmBuffer->size()/channels/rate,sample->IsDiscontinuity()==S_OK);
                return target->push(pcmBuffer->data(),pcmBuffer->size()*sizeof(float),pts,sample->IsDiscontinuity()==S_OK)?S_OK:E_FAIL;
            },candidate,terminal);
            if(SUCCEEDED(hr))hr=p.graph->AddFilter(candidate.Get(),L"Veyra audio bitstream");
            if(SUCCEEDED(hr))hr=p.graph->ConnectDirect(audioPin.Get(),terminal.Get(),type);
            if(SUCCEEDED(hr)){
                p.audioSink=candidate;p.audioSession=std::move(session);p.audioBitstream=decoder;
                p.audioSessionDeferred=true;
                {const std::string name=sink::bitstreamKindName(kind);p.audioBitstreamKind.assign(name.begin(),name.end());}
                connectedAudio=true;
                log::info("capture-audio-bitstream",std::string("passthrough selected kind=")+sink::bitstreamKindName(kind)+(iec?" (IEC 61937)":"")+" -> decoded to PCM on the first frame");
            }else if(candidate)p.graph->RemoveFilter(candidate.Get());
            log::info("capture-audio-bitstream",std::string("ConnectDirect hr=0x")+std::format("{:X}",unsigned(hr)));
            if(connectedAudio)break;
        }
    }
    if(!connectedAudio&&wantBitstreamFirst)connectedAudio=connectPcm(audioPin.Get(),audioTypes);
    return connectedAudio;
}
bool CaptureCardSource::start(){
    auto& p=*p_;if(p.info.opened)return true;if(!p.configured||(!p.control&&!p.decklink))return false;
    if(p.cancelled&&p.cancelled->load())return false;
    DriverCall driver(*this, CaptureDriverStage::Run);
    p.deliveryPaused=false;
    if(p.vendorAudio)log::info("capture-audio-vendor","audio session is fed by the AVerMedia graph; no DirectShow audio start");
    else if(p.audioSession&&p.audioSessionDeferred)log::info("capture-audio-bitstream","audio session starts with the first decoded bitstream frame");
    else if(p.audioSession&&!p.audioSession->start())log::warn("capture-audio","audio start failed; retaining video capture");
    p.audioRecovery.reset(GetTickCount64());
    // Never poll DirectShow PCM recovery when no DirectShow PCM session was
    // established (e.g. initial audio bind failed or HDMI bitstream passthrough).
    if(!p.audioSession)p.audioRecovery.disable();
    if(p.decklink){
        if(p.control){const HRESULT hr=p.control->Run();log::info("decklink-audio",std::format("Run separate audio hr=0x{:08X}",uint32_t(hr)));}
        p.info.opened=p.decklink->start([&p](const decklink::Frame& frame){p.deliverExternal(frame.data,frame.bytes,double(frame.pts100ns)/1e7,false,frame.duration100ns,frame.pts100ns);},
            [&p](const void* data,size_t bytes,int64_t pts){if(p.acceptingSamples()&&p.audioSession)p.audioSession->push(data,bytes,double(pts)/10000,false);});
        if(!p.info.opened){error_=p.decklink->error();return false;}
        p.lastFrame=Impl::Clock::now();
        if(p.wasapi&&!p.wasapi->start())p.audioError=L"WASAPI 音频启动失败；视频继续运行";
        return true;
    }
    auto refreshClock=[&]{
        const bool graphAudio=p.audioSink||(p.audioFilter&&p.audioFilter.Get()!=p.device.Get());
        // Issue #389: keep driver cadence watchdog active even when DirectShow
        // graph audio or MJPEG is used, so 0.74 FPS (1.35 s/frame) stalls auto-recover.
        p.watchDriverCadence=!p.compressedPath||p.codec==CaptureCodec::Mjpeg;
        ComPtr<IFilterGraph> graphFilter;
        ComPtr<IMediaFilter> mediaFilter;
        if(FAILED(p.graph.As(&graphFilter))||FAILED(p.graph.As(&mediaFilter)))return;
        // Native/encoded inputs already terminate at our immediate mailbox.
        // Only the RGB compatibility graph has a scheduled Null Renderer.
        if(p.nullFilter&&!graphAudio){
            const auto rc=mediaFilter->SetSyncSource(nullptr);
            log::info("capture-clock",std::format("video-only compatibility clock=none hr=0x{:08X}",uint32_t(rc)));
            if(SUCCEEDED(rc))return;
        }
        if(!p.referenceClock)graphFilter->SetDefaultSyncSource();
    };
    refreshClock();
    p.magewellDeferredGraph=false;
    if(p.magewellWanted){
        p.externalTimeAnchored=false;
        p.magewell=std::make_unique<magewell::LowLatencyVideo>();
        std::wstring why;
        if(!p.magewell->start(p.magewellRequest,[&p](const uint8_t* data,size_t bytes,double t,bool d){p.deliverExternal(data,bytes,t,d);},why)){
            log::warn("magewell",std::format("low latency not started; DirectShow video continues ({})",narrowForLog(why)));
            p.magewell.reset();
        }else{
            p.magewellDelivering=true;
            // Starting both paths at 4K can saturate the card's DMA before
            // the SDK produces a single frame. Run the graph only for shared audio.
            p.magewellDeferredGraph=!p.audioSink&&!p.audioFilter&&!p.audioPassthrough;
            if(p.magewellDeferredGraph)log::info("magewell","DirectShow video deferred while the SDK owns capture");
            else log::warn("magewell","audio comes from a DirectShow device in the capture graph, so DirectShow video keeps running beside the SDK; "
                "choose the card's WASAPI audio endpoint for the full frame rate at 4K");
        }
    }
    const bool separateAudioFilter=p.audioFilter&&p.audioFilter.Get()!=p.device.Get();
    const auto started=startCaptureGraph(bool(p.audioSink)||separateAudioFilter,
        [&]{
            if(p.magewellDeferredGraph)return HRESULT(S_OK);
            p.markDriverRun();
            return p.control->Run();
        },
        [&] {
            DriverCall stop(*this,CaptureDriverStage::Stop);
            const HRESULT stopped=p.control->Stop();
            log::warn("capture-audio-fallback",std::format("initial graph Stop hr=0x{:08X}",uint32_t(stopped)));
            if(FAILED(stopped))return false;
            const auto remove=[&](ComPtr<IBaseFilter>& filter) {
                if(!filter)return true;
                const HRESULT result=p.graph->RemoveFilter(filter.Get());
                if(FAILED(result)){
                    log::warn("capture-audio-fallback",std::format("RemoveFilter hr=0x{:08X}",uint32_t(result)));
                    return false;
                }
                filter.Reset();
                return true;
            };
            if(!remove(p.audioSink)||(separateAudioFilter&&!remove(p.audioFilter)))return false;
            if(p.audioSession)p.audioSession->stop();
            p.audioSession.reset();
            p.audioSessionDeferred=false;
            if(p.audioPassthrough)p.audioPassthrough->close();
            p.audioPassthrough.reset();
            p.audioBitstream.reset();
            p.audioBitstreamKind.clear();
            if(p.hdmiBitstream)p.hdmiBitstream->reset();
            p.averMediaSwitch.stop();
            p.audioRecovery.disable();
            refreshClock();
            return true;
        });
    const auto hr=started.result;
    if(started.retried){
        log::warn("capture-audio-fallback",std::format("withAudio=0x{:08X} videoOnly=0x{:08X} recoveryDisabled=1",uint32_t(started.initial),uint32_t(hr)));
        if(SUCCEEDED(hr))
            p.audioError=std::format(L"采集卡音频启动失败（0x{:08X}），画面继续。请改用该采集卡的 WASAPI 音频端点。",uint32_t(started.initial));
    }
    p.info.opened=SUCCEEDED(hr);
    p.lastFrame=Impl::Clock::now();
    if (!p.info.opened) setFailure(L"DirectShow Run", hr);
    if(!p.info.opened&&p.magewell){p.magewell->stop();p.magewellDelivering=false;}
    if(p.vendorDelivering)p.vendorDelivering->store(p.info.opened);
    if(p.info.opened&&p.wasapi&&!p.wasapi->start())p.audioError=L"WASAPI 音频启动失败；视频继续运行";
    veyra::log::info("capture",std::format("Run hr=0x{:08X} actual={}x{} nominalFps={:.3f} mailbox=1 ownedBuffers=2",unsigned(hr),p.info.width,p.info.height,p.info.averageFps));return p.info.opened;
}
bool CaptureCardSource::audioRecoveryNeeded(){
    auto& p=*p_;
    if(!p.info.opened||!p.control||p.wasapi||p.magewellDeferredGraph)return false;
    if(p.vendorAudio)return p.vendorAudio->state().failed; // Its watchdog owns this graph.
    if(p.audioRecovery.disabled()||!p.audioSession)return false;
    CaptureSelection selection;
    if(!parseCapturePath(reconnectDesc_.path,selection)||!selection.stable
       ||selection.audio==kCaptureAudioDisabled||captureAudioIsWasapi(selection.audio))return false;
    // This filter has no embedded audio pin for recovery to reconnect.
    if(captureAudioIsEmbedded(selection.audio)&&p.embeddedAudioUnavailable){
        static std::atomic<bool> reported=false;
        if(!reported.exchange(true))log::warn("capture-audio-reconnect","embedded audio pin is absent on this device; recovery disabled, select a separate audio device");
        return false;
    }
    {
        // PCM-only recovery stops the shared DirectShow graph. If video also
        // stopped, leave that graph to video reconnect and let startup get a frame.
        std::lock_guard lock(p.mutex);
        if(p.received==0||Impl::Clock::now()-p.latestArrival>=Impl::videoGapTimeout)return false;
    }
    const auto state=p.audioSession->snapshot();
    const bool due=p.audioRecovery.due(state.inputBlocks,GetTickCount64());
    if(!due&&p.audioRecovery.exhausted()&&!p.audioRecovery.disabled()){
        p.audioRecovery.disable();
        p.audioError=L"采集音频设备或 PCM 格式不可用；视频继续运行";
        log::warn("capture-audio-reconnect","DirectShow PCM recovery exhausted without progress; disabling further retries to keep video uninterrupted");
    }
    return due;
}

void CaptureCardSource::recoverAudio(float gain,unsigned syncMode,int offsetMs,bool due){
    if(!due&&!audioRecoveryNeeded())return;
    auto& p=*p_;
    DriverCall recovery(*this,CaptureDriverStage::Configure);
    const bool fromVendor=bool(p.vendorAudio);
    if(p.vendorAudio){
        if(p.vendorDelivering)p.vendorDelivering->store(false);
        p.vendorAudio->stop();p.vendorAudio.reset();p.vendorDelivering.reset();
        p.audioError=L"圆刚独立音频链路异常，正在尝试切换回默认 DirectShow 音频输入";
        log::warn("capture-audio-vendor","vendor recovery exhausted; reconnecting the original DirectShow audio input");
    }
    CaptureSelection selection;
    if(!parseCapturePath(reconnectDesc_.path,selection)||!selection.stable
       ||selection.audio==kCaptureAudioDisabled||captureAudioIsWasapi(selection.audio)
       ||(captureAudioIsEmbedded(selection.audio)&&p.embeddedAudioUnavailable))return;
    auto refreshClock=[&]{
        const bool graphAudio=p.audioSink||(p.audioFilter&&p.audioFilter.Get()!=p.device.Get());
        p.watchDriverCadence=!p.compressedPath||p.codec==CaptureCodec::Mjpeg;
        ComPtr<IFilterGraph> graphFilter;
        ComPtr<IMediaFilter> mediaFilter;
        if(FAILED(p.graph.As(&graphFilter))||FAILED(p.graph.As(&mediaFilter)))return;
        if(p.nullFilter&&!graphAudio){
            const auto rc=mediaFilter->SetSyncSource(nullptr);
            log::info("capture-clock",std::format("video-only compatibility clock=none hr=0x{:08X}",uint32_t(rc)));
            if(SUCCEEDED(rc))return;
        }
        if(!p.referenceClock)graphFilter->SetDefaultSyncSource();
    };
    auto detachAudio=[&](bool stopGraph)->bool{
        if(stopGraph){
            DriverCall stop(*this,CaptureDriverStage::Stop);
            const HRESULT stopped=p.control->Stop();
            log::warn("capture-audio-reconnect",std::format("fallback graph Stop hr=0x{:08X}",uint32_t(stopped)));
            if(FAILED(stopped))return false;
        }
        const bool separateFilter=p.audioFilter&&p.audioFilter.Get()!=p.device.Get();
        const auto remove=[&](ComPtr<IBaseFilter>& filter){
            if(!filter)return true;
            const HRESULT result=p.graph->RemoveFilter(filter.Get());
            if(FAILED(result)){
                log::warn("capture-audio-reconnect",std::format("RemoveFilter hr=0x{:08X}",uint32_t(result)));
                return false;
            }
            filter.Reset();
            return true;
        };
        if(!remove(p.audioSink)||(separateFilter&&!remove(p.audioFilter)))return false;
        if(p.audioSession)p.audioSession->stop();
        p.audioSession.reset();
        p.audioSessionDeferred=false;
        if(p.audioPassthrough)p.audioPassthrough->close();
        p.audioPassthrough.reset();
        p.audioBitstream.reset();
        p.audioBitstreamKind.clear();
        if(p.hdmiBitstream)p.hdmiBitstream->reset();
        p.averMediaSwitch.stop();
        refreshClock();
        return true;
    };
    // DirectShow audio/video pins share one graph. Retain the video filter.
    HRESULT stopped;
    {
        DriverCall driver(*this,CaptureDriverStage::Stop);
        stopped=p.control->Stop();
    }
    log::warn("capture-audio-reconnect",std::format("PCM stalled; Stop hr=0x{:08X} videoFilterRetained=1",uint32_t(stopped)));
    if(FAILED(stopped)){p.audioError=L"音频恢复等待采集驱动停止；稍后重试";return;}
    if(p.cancelled&&p.cancelled->load())return;
    if(p.hdmiBitstream)p.hdmiBitstream->reset();
    const bool connected=[&]{
        if(p.audioSink){const HRESULT hr=p.graph->RemoveFilter(p.audioSink.Get());log::info("capture-audio-reconnect",std::format("Remove PCM sink hr=0x{:08X}",uint32_t(hr)));if(FAILED(hr))return false;p.audioSink.Reset();}
        if(p.audioSession)p.audioSession->stop();
        p.audioSession.reset();
        if(p.audioFilter){const HRESULT hr=p.graph->RemoveFilter(p.audioFilter.Get());log::info("capture-audio-reconnect",std::format("Remove audio device hr=0x{:08X}",uint32_t(hr)));if(FAILED(hr))return false;p.audioFilter.Reset();}
        if(!connectDirectShowAudio(reconnectDesc_))return false;
        if(p.audioPassthrough)return true;
        if(!p.audioSession)return false;
        p.audioSession->setGain(gain);p.audioSession->setSync(syncMode,offsetMs);
        return p.audioSessionDeferred||p.audioSession->start();
    }();
    if(!connected){
        detachAudio(false);
        p.audioRecovery.disable();
    }else if(fromVendor){
        p.audioRecovery.reset(GetTickCount64());
        if(!p.audioSession)p.audioRecovery.disable();
    }
    {std::lock_guard lock(p.mutex);p.pending=false;p.pendingRetained=false;p.forceDiscontinuity=true;}
    ++epoch_;p.lastFrame=Impl::Clock::now();
    if(p.cancelled&&p.cancelled->load())return;
    const bool hasDirectShowAudio=connected&&(bool(p.audioSink)||(p.audioFilter&&p.audioFilter.Get()!=p.device.Get()));
    const auto started=startCaptureGraph(hasDirectShowAudio,
        [&]{
            p.markDriverRun();
            DriverCall driver(*this,CaptureDriverStage::Run);
            return p.control->Run();
        },
        [&]{
            if(!detachAudio(true))return false;
            p.audioRecovery.disable();
            return true;
        });
    const HRESULT resumed=started.result;
    p.info.opened=SUCCEEDED(resumed);
    if(!p.info.opened)setFailure(L"DirectShow Run",resumed);
    if(started.retried){
        log::warn("capture-audio-reconnect",std::format("withAudio=0x{:08X} videoOnly=0x{:08X} epoch={} recoveryDisabled=1",
            uint32_t(started.initial),uint32_t(resumed),epoch_));
        if(p.info.opened)
            p.audioError=std::format(L"采集卡音频启动失败（0x{:08X}），画面继续。请改用该采集卡的 WASAPI 音频端点。",uint32_t(started.initial));
    }else if(!connected){
        p.audioError=L"采集音频设备或 PCM 格式不可用；视频继续运行";
        log::warn("capture-audio-reconnect",std::format("connected=false Run hr=0x{:08X} epoch={} recoveryDisabled=1",uint32_t(resumed),epoch_));
    }else{
        p.audioError=p.info.opened?L"":L"采集音频暂不可用，正在重试原音频设备";
        log::info("capture-audio-reconnect",std::format("connected=true Run hr=0x{:08X} epoch={} awaitingActualPCM=1",uint32_t(resumed),epoch_));
    }
}
void CaptureCardSource::releaseForRetry() {
    {
        std::lock_guard lock(p_->mutex);
        receivedOffset_+=p_->received;deliveredOffset_+=p_->sequence;droppedOffset_+=p_->dropped;
    }
    close();
}

bool CaptureCardSource::reconnect(float gain,unsigned syncMode,int offsetMs){
    clearFailure();
    CaptureSelection selection;
    if(!parseCapturePath(reconnectDesc_.path,selection)||!selection.stable||reconnectFormat_.empty()){
        log::warn("capture-reconnect","Stable device and format identity unavailable; manual selection required");return false;
    }
    const auto desc=reconnectDesc_;const auto key=reconnectFormat_;const auto expected=reconnectInfo_;
    const auto cancelled = [&] { return desc.cancelled && desc.cancelled->load(); };
    if (cancelled()) return false;
    // Audio from the video filter's pin kept arriving while no video frame ever
    // did: the other graph-clock mode gets the next attempt (see configure()).
    if(captureAudioIsEmbedded(selection.audio)&&p_->audioSession){
        const auto audioBlocks=p_->audioSession->snapshot().inputBlocks;
        std::lock_guard lock(p_->mutex);
        if(p_->received==0&&audioBlocks>0){
            embeddedAudioDeviceClock_=!embeddedAudioDeviceClock_;
            log::warn("capture-reconnect",std::format("embedded audio delivered {} blocks but no video; next graph clock={}",audioBlocks,embeddedAudioDeviceClock_?"directshow-default":"system"));
        }
    }
    p_->pauseDelivery();
    // Stop callbacks before carrying counters into the next device session.
    // Never hold the mailbox lock while DirectShow Stop waits for a callback.
    if (p_->decklink || p_->magewell || p_->control) {
        DriverCall driver(*this, CaptureDriverStage::Stop);
        if (p_->decklink) p_->decklink->stop();
        if (p_->magewell) p_->magewell->stop();
        if (p_->control) {
            const HRESULT hr = p_->control->Stop();
            log::info("capture-reconnect", std::format("Stop hr=0x{:08X}", uint32_t(hr)));
            if (FAILED(hr) && !isCaptureDisconnect(hr) && hr != HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED)) {
                setFailure(L"DirectShow Stop", hr);
                return false;
            }
        }
    }
    {std::lock_guard lock(p_->mutex);
        receivedOffset_+=p_->received;deliveredOffset_+=p_->sequence;droppedOffset_+=p_->dropped;}
    closeGraph(true);
    if (cancelled()) return false;
    CaptureFormatQueryInfo query;
    int format = -1;
    bool hasFormats = false;
    {
        DriverCall driver(*this, CaptureDriverStage::Enumerate);
        const auto formats = formatsByPath(selection.videoPath, &query, key);
        hasFormats = !formats.empty();
        for (const auto& candidate : formats) {
            if (candidate.key == key) { format = candidate.index; break; }
        }
    }
    if (cancelled()) return false;
    if (format < 0) {
        setFailure(L"Capture device / format", FAILED(query.code) ? query.code :
            hasFormats ? VFW_E_INVALIDMEDIATYPE : VFW_E_NOT_FOUND);
        return false;
    }
    auto reopen=desc;reopen.path=std::format(L"capture2:{}:{}:{}:{}:{}",encodePath(selection.videoPath),format,selection.audio,encodePath(selection.audioPath),selection.colorOverride);
    reopen.path+=capturePathOptions(selection.requestedFps,encodePath(key),selection.audioChannels,selection.decoder);
    bool ok=configure(reopen);
    if(ok&&!decklink::isPath(selection.videoPath)){const auto& current=p_->info;
        ok=current.width==expected.width&&current.height==expected.height&&captureFrameRateMatches(expected.averageFps,p_->layout.duration)&&current.color.pixelFormat==expected.color.pixelFormat&&
           current.color.transfer==expected.color.transfer&&current.color.matrix==expected.color.matrix&&current.color.primaries==expected.color.primaries&&
           current.color.range==expected.color.range&&current.color.displayReferred709==expected.color.displayReferred709&&current.color.preserveSdrCodeValues==expected.color.preserveSdrCodeValues;
        if(!ok){
            log::warn("capture-reconnect","Negotiated input contract changed; explicit reselection required");
            setFailure(L"DirectShow negotiated layout",VFW_E_INVALIDMEDIATYPE);
        }
    }
    if(ok&&!cancelled()){setAudioGain(gain);setAudioSync(syncMode,offsetMs);ok=start();}
    else ok=false;
    if(ok){++epoch_;log::info("capture-reconnect",std::format("reconnected epoch={} formatIndex={} history reset required",epoch_,format));return true;}
    close();reconnectDesc_=desc;reconnectFormat_=key;reconnectInfo_=expected;return false;
}
CaptureMetrics CaptureCardSource::metrics()const{
    auto& p=*p_;std::lock_guard lock(p.mutex);CaptureMetrics m;
    m.received=receivedOffset_+p.received;m.delivered=deliveredOffset_+p.sequence;m.dropped=droppedOffset_+p.dropped;m.readAgeMs=p.readAgeMs;
    m.sampledBlack=p.signalProbe.persistentBlack();
    m.mjpegTiming = p.mjpegWindow.read(Impl::Clock::now());
    if(p.recentArrivals.size()>1&&Impl::Clock::now()-p.latestArrival<std::chrono::seconds(1)){const double elapsed=std::chrono::duration<double>(p.recentArrivals.back()-p.recentArrivals.front()).count();if(elapsed>0)m.callbackFps=(p.recentArrivals.size()-1)/elapsed;}
    if(p.sequence)m.frameAgeMs=std::chrono::duration<double,std::milli>(Impl::Clock::now()-p.readArrival).count();return m;
}
bool CaptureCardSource::videoFallbackNeeded() const {
    return p_->magewellDelivering.load()&&!p_->magewell->running();
}

bool CaptureCardSource::resumeDirectShowVideo() {
    auto& p=*p_;
    if(p.cancelled&&p.cancelled->load())return false;
    // The SDK has released its DMA buffers and channel. Preserve the audio
    // route and mark the first DirectShow frame as a clock boundary.
    {
        std::lock_guard lock(p.mutex);
        if(p.pending){p.pending=false;p.pendingRetained=false;++p.dropped;}
        p.recentArrivals.clear();
        p.driverDiscontinuity.reset();
        p.forceDiscontinuity=true;
    }
    p.magewellDelivering=false;
    HRESULT hr = S_OK;
    if(p.magewellDeferredGraph){
        DriverCall driver(*this,CaptureDriverStage::Run);
        p.markDriverRun();
        hr=p.control->Run();
    }
    p.lastFrame=Impl::Clock::now();
    p.magewellDeferredGraph=false;
    log::warn("magewell",std::format("SDK capture ended; DirectShow video resumed hr=0x{:08X}",uint32_t(hr)));
    if(FAILED(hr)){setFailure(L"DirectShow Run",hr);return false;}
    return true;
}

SourceReadStatus CaptureCardSource::read(pipeline::FramePacket& packet,const AVFrame** frame){return readWithWait(packet,frame,30,true);}
SourceReadStatus CaptureCardSource::tryRead(pipeline::FramePacket& packet,const AVFrame** frame){return readWithWait(packet,frame,0,false);}
SourceReadStatus CaptureCardSource::readWithWait(pipeline::FramePacket& packet,const AVFrame** frame,unsigned milliseconds,bool allowDriverFallback){auto& p=*p_;*frame=nullptr;if(!p.info.opened)return SourceReadStatus::Error;
    p.interfaceMonitor.flush();
    if(p.decklink&&p.decklink->needsReopen()){error_=p.decklink->error();log::warn("decklink-reconnect",narrowForLog(error_));return SourceReadStatus::Error;}
    if(videoFallbackNeeded()){
        // The player sees Waiting and dispatches the fallback to its driver
        // owner. Synchronous capture probes retain their existing contract.
        if(!allowDriverFallback)return SourceReadStatus::Waiting;
        if(!resumeDirectShowVideo())return SourceReadStatus::Error;
    }
    long event = 0;
    LONG_PTR param1 = 0, param2 = 0;
    while (p.events && p.events->GetEvent(&event, &param1, &param2, 0) == S_OK) {
        p.events->FreeEventParams(event, param1, param2);
        if (event == EC_DEVICE_LOST) {
            // param1 is an IUnknown*, not an HRESULT. Reappearance also
            // invalidates the filter, but only removal counts against the USB budget.
            deviceRemoved_ = param2 == 0;
            log::warn("capture-reconnect", std::format("DirectShow event={} deviceState={} removed={}", event, param2, deviceRemoved_));
            if (deviceRemoved_) setFailure(L"DirectShow EC_DEVICE_LOST", HRESULT_FROM_WIN32(ERROR_NO_SUCH_DEVICE));
            else error_ = captureFailureAdvice(HRESULT_FROM_WIN32(ERROR_NO_SUCH_DEVICE));
            return SourceReadStatus::Error;
        }
        if (event == EC_ERRORABORT) {
            const auto code = static_cast<HRESULT>(param1);
            log::warn("capture-reconnect", std::format("DirectShow event={} hr=0x{:08X}", event, uint32_t(code)));
            setFailure(L"DirectShow EC_ERRORABORT", code);
            return SourceReadStatus::Error;
        }
        if(log::verboseFrameLogs())
            log::info("capture-event",std::format("DirectShow event={} param1=0x{:X} param2=0x{:X}",
                                                   event,uint64_t(param1),uint64_t(param2)));
    }
    double time=0;int64_t nativeTime100ns=0;uint32_t flags=0;uint64_t sequence=0;pipeline::Rational duration;AVFrame* delivered=nullptr;AVFrame* expiredHardware=nullptr;bool feedDecode=false;
    {
        std::unique_lock lock(p.mutex);if(milliseconds)p.wake.wait_for(lock,std::chrono::milliseconds(milliseconds),[&]{return p.pending||p.callbackError||p.driverCadenceLost;});
        if(p.callbackError)return SourceReadStatus::Error;
        if(p.driverCadenceLost){
            p.driverCadenceLost=false;
            const auto now=Impl::Clock::now();
            if(now>=nextCadenceReconnect_){
                nextCadenceReconnect_=now+std::chrono::minutes(1);
                error_=L"采集卡回调帧率持续偏低，正在自动重连原设备";
                return SourceReadStatus::Error;
            }
        }
        if(!p.pending){
            if(p.frameEvent)ResetEvent(p.frameEvent);
            if(Impl::Clock::now()-p.lastFrame<=Impl::videoGapTimeout)return SourceReadStatus::Waiting;
            noVideoAfterRun_=p.sequence==0;
            log::warn("capture-video-gap",std::format("received={} delivered={} dropped={} nominalFps={:.3f} extent={}x{} format={} compressed={} (no new frame for 3 seconds)",
                p.received,p.sequence,p.dropped,p.info.averageFps,p.info.width,p.info.height,int(p.layout.format),p.compressedPath));
            return SourceReadStatus::Error;
        }
        if(p.pendingIsHardware){
            // D3D12VA surfaces cannot be copied into the preallocated NV12
            // buffer; the read slot owns the cloned frame and the previous one
            // is released after the lock is dropped.
            expiredHardware=p.hardwareRead;p.hardwareRead=p.pendingHardware;p.pendingHardware=nullptr;delivered=p.hardwareRead;
        }else if(p.compressedPath){
            // The caller's ownership of the previous frame ends with this read,
            // so it goes back into the decode pool and the worker continues.
            if(p.frame)p.compressedFree.push_back(p.frame);
            p.frame=p.pendingFrame;p.pendingFrame=nullptr;delivered=p.frame;
            if(p.mjpegParallel)feedDecode=true; // the released frame is a decode target again
            else if(p.workerFrame==nullptr&&!p.compressedFree.empty()){p.workerFrame=p.compressedFree.back();p.compressedFree.pop_back();feedDecode=true;}
        }else{
            // Native path keeps the original mailbox rotation: the frame the
            // caller releases becomes the next ingest target, and pendingFrame
            // must never be null here (SampleCB rejects that as an error).
            std::swap(p.frame,p.pendingFrame);delivered=p.frame;
        }
        p.pending=false;p.pendingRetained=false;
        if(p.frameEvent)ResetEvent(p.frameEvent);
        time=p.pendingTime;nativeTime100ns=p.pendingNativePts100ns;p.readArrival=p.pendingArrival;
        duration=p.pendingDuration;
        p.readAgeMs=std::chrono::duration<double,std::milli>(Impl::Clock::now()-p.readArrival).count();
        if(!p.sequence)flags|=static_cast<uint32_t>(pipeline::FrameFlagBits::Open);
        if(p.dropped!=p.lastDrop)flags|=static_cast<uint32_t>(pipeline::FrameFlagBits::Drop);
        if(p.pendingDiscontinuity)flags|=static_cast<uint32_t>(pipeline::FrameFlagBits::Discontinuity);
        if(p.forceDiscontinuity){flags|=static_cast<uint32_t>(pipeline::FrameFlagBits::Discontinuity);p.forceDiscontinuity=false;}
        p.lastDrop=p.dropped;p.lastPts=time;++p.sequence;sequence=p.compressedPath?(p.pendingOrder?p.pendingOrder:p.compressedDecoded):p.pendingSequence;
    }
    if(feedDecode)p.decodeWake.notify_all();
    if(expiredHardware)av_frame_free(&expiredHardware);
    if(delivered==nullptr)return SourceReadStatus::Error;
    auto colorInfo=p.info.color;
    if(p.compressedPath){
        // Compressed video carries its own VUI metadata; the negotiated layout
        // stays the declared fallback. D3D12VA surfaces report NV12 by
        // contract (the capture ingress contract is 8-bit for this path).
        colorInfo=resolveCompressedCaptureColor(*delivered,p.layout.color,p.compressedRangeOverride);
        if(delivered->format==AV_PIX_FMT_D3D12&&colorInfo.pixelFormat==pipeline::SourcePixelFormat::Unknown)colorInfo.pixelFormat=pipeline::SourcePixelFormat::NV12;
    }
    delivered->pts=p.decklink?nativeTime100ns:static_cast<int64_t>(time*10000000);delivered->duration=duration.isUnknown()?0:duration.to100ns();delivered->time_base={1,10000000};packet={};packet.pts={delivered->pts,10000000};packet.duration=duration;packet.colorInfo=colorInfo;packet.sourceKind=pipeline::SourceKind::CaptureCard;packet.sequence=sequence;packet.flags=flags;packet.sourceEpoch=1;
    packet.sequence+=receivedOffset_;packet.sourceEpoch=epoch_;
    packet.arrivalHost100ns=std::chrono::duration_cast<std::chrono::nanoseconds>(p.readArrival.time_since_epoch()).count()/100;
    if(log::verboseFrameLogs())log::info("capture-read-sample",std::format("source={} arrival={} read={} width={} height={} format={}",packet.sequence,packet.arrivalHost100ns,std::chrono::duration_cast<std::chrono::nanoseconds>(Impl::Clock::now().time_since_epoch()).count()/100,delivered->width,delivered->height,delivered->format));
    *frame=delivered;p.lastFrame=Impl::Clock::now();return SourceReadStatus::Frame;
}
void CaptureCardSource::close()noexcept{closeGraph();}

void CaptureCardSource::closeGraph(bool stopped)noexcept{
    auto& p=*p_;
    p.pauseDelivery();
    // Native stop detaches and joins callbacks before freeing mailbox/audio.
    if (!stopped && (p.decklink || p.magewell || p.control)) {
        DriverCall driver(*this, CaptureDriverStage::Stop);
        if (p.decklink) p.decklink->stop();
        if (p.magewell) p.magewell->stop();
        if (p.control) {
            const HRESULT hr = p.control->Stop();
            if (FAILED(hr)) log::error("capture-close", std::format("Stop failed hr=0x{:08X}; releasing graph", uint32_t(hr)));
        }
    }
    DriverCall release(*this, (p.graph || p.decklink || p.magewell) ? CaptureDriverStage::Release : driverStage_);
    if(p.info.opened){
        std::lock_guard lock(p.mutex);
        const double lastFrameAge=p.sequence?std::chrono::duration<double,std::milli>(Impl::Clock::now()-p.lastFrame).count():-1.0;
        log::info("capture-session",std::format("end received={} delivered={} dropped={} lastFrameAgeMs={:.2f}",
                                                p.received,p.sequence,p.dropped,lastFrameAge));
    }
    p.decklink.reset();
    p.magewell.reset();
    if(p.grab){const HRESULT hr=p.grab->SetCallback(nullptr,0);if(FAILED(hr))log::error("capture-close",std::format("detach callback hr=0x{:08X}",uint32_t(hr)));}
    p.magewellDelivering=false;p.magewellDeferredGraph=false;
    if(p.wasapi)p.wasapi->stop();p.wasapi.reset();
    p.elgatoHdr.reset();
    if(p.vendorDelivering)p.vendorDelivering->store(false);
    if(p.vendorAudio){p.vendorAudio->stop();p.vendorAudio.reset();}p.vendorDelivering.reset();
    p.averMediaSwitch.stop();p.embeddedAudioUnavailable=false;
    if(p.audioSession)p.audioSession->stop();p.audioError.clear();
    if(p.audioPassthrough)p.audioPassthrough->close();
    p.events.Reset();p.control.Reset();p.grab.Reset();p.nullFilter.Reset();p.grabFilter.Reset();p.audioSink.Reset();p.audioFilter.Reset();p.config.Reset();p.device.Reset();p.builder.Reset();p.graph.Reset();p.referenceClock.Reset();p.driverRunAt={};p.driverAgeAnchored=false;p.driverAgeOrigin100ns=0;p.driverCadence.reset();p.driverCadenceLost=false;p.watchDriverCadence=false;p.audioSession.reset();p.audioPassthrough.reset();
    p.audioSessionDeferred=false;p.audioBitstream.reset();p.audioBitstreamKind.clear();
    if(p.decodeThread.joinable()){{std::lock_guard lock(p.mutex);p.decodeStop=true;p.compressedQueue.clear();p.payloadPool.clear();}p.decodeWake.notify_all();p.decodeThread.join();}
    for(auto& thread:p.extraDecodeThreads)if(thread.joinable())thread.join();
    p.extraDecodeThreads.clear();p.extraDecoders.clear();p.mjpegParallel=false;
    if(p.workerFrame)av_frame_free(&p.workerFrame);
    for(auto*& frame:p.compressedFree)if(frame)av_frame_free(&frame);
    p.compressedFree.clear();
    av_frame_free(&p.frame);av_frame_free(&p.pendingFrame);av_frame_free(&p.stagingFrame);p.stagingBusy=false;
    if(p.pendingHardware)av_frame_free(&p.pendingHardware);if(p.hardwareRead)av_frame_free(&p.hardwareRead);
    p.compressedDecoder.close();
    if(p.decodeDevice){p.decodeDevice->Release();p.decodeDevice=nullptr;}if(p.decodeQueue){p.decodeQueue->Release();p.decodeQueue=nullptr;}
    p.mjpegWindow = {};
    p.pendingIsHardware=false;p.compressedPath=false;p.codec=CaptureCodec::None;p.compressedDecoded=p.compressedErrors=0;
    p.info={};
    p.sequence=p.received=p.dropped=p.lastDrop=p.pendingSequence=p.retainedRepeats=0;p.pending=p.pendingRetained=p.callbackError=p.configured=p.forceDiscontinuity=false;p.lastPts=p.readAgeMs=0;
    p.recentArrivals.clear();
    p.signalProbeEnabled=false;p.signalProbe={};p.nextSignalProbe={};
    p.driverDiscontinuity.reset();p.suppressedDriverDiscontinuities=p.discontinuitySamples=0;
    p.interfaceMonitor.flush();
    if (p.deviceLease) {
        CloseHandle(p.deviceLease);
        p.deviceLease = nullptr;
    }
}
}
