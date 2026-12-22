#include "veyra/ui/CaptureProbe.h"
#include "veyra/ReplyOutput.h"
#include "veyra/source/WasapiAudioInput.h"
#include <windows.h>
#include <QCoreApplication>
#include <QDataStream>
#include <QProcess>

namespace veyra::ui {
namespace {
constexpr quint32 magic = 0x56435131; // VCQ1

// Use one field order in both directions. The helper and player are the same
// executable, so the protocol need only cover a single invocation.
class ProbeStream {
    QDataStream& stream;
    const bool reading;
public:
    explicit ProbeStream(QDataStream& s, bool read) : stream(s), reading(read) {}
    template<class T> void field(T& value) {
        if (reading) stream >> value;
        else stream << value;
    }
    void field(std::wstring& value) {
        QString text;
        if (!reading) text = QString::fromStdWString(value);
        field(text);
        if (reading) value = text.toStdWString();
    }
    template<class T, class Fn> void rows(std::vector<T>& values, Fn each) {
        quint32 count = static_cast<quint32>(values.size());
        field(count);
        if (count > 65536) { stream.setStatus(QDataStream::ReadCorruptData); return; }
        if (reading) values.resize(count);
        for (auto& v : values) each(v);
    }
    bool transfer(CaptureProbeResult& r) {
        quint32 header = magic;
        field(header);
        if (header != magic) return false;
        auto device = [this](source::CaptureDevice& d) {
            field(d.name); field(d.path); field(d.hasEmbeddedAudio);
            field(d.wasapi); field(d.virtualSpeaker); field(d.pcmSurroundLayouts);
        };
        rows(r.video, device);
        rows(r.audio, device);
        rows(r.formats, [this](source::CaptureFormat& f) {
            field(f.index); field(f.width); field(f.height); field(f.fps); field(f.label);
            field(f.key); field(f.rank); field(f.tier); field(f.driverCurrent); field(f.pixel);
            field(f.scan); field(f.interlaced); field(f.interval100ns); field(f.supported);
            field(f.automatic); field(f.capability); field(f.rangeCandidate);
        });
        qint32 code = r.info.code;
        field(code);
        r.info.code = code;
        field(r.info.stage); field(r.info.advertised); field(r.info.rejected);
        field(r.info.partial); field(r.info.fallback);
        field(r.virtualAudioInstalled); field(r.surroundMask);
        return stream.status() == QDataStream::Ok;
    }
};
} // namespace

int captureProbeMain(int argc, char** argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    const HANDLE output = takeReplyOutput();
    if (!output) return 5;
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 6) return 2;
    bool ok = false;
    const auto kind = args[2].toInt(&ok);
    if (!ok || kind < 0 || kind > probeSeparateAudio) return 2;
    const auto device = args[3].toStdWString();
    const auto hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) return 3;
    CaptureProbeResult result;
    try {
        if (kind == probeEmbeddedAudio || kind == probeSeparateAudio) {
            for (auto ch : source::CaptureCardSource::probeSurroundPcmLayouts(device, kind == probeSeparateAudio))
                if (ch < 32) result.surroundMask |= 1u << ch;
        } else {
            if (kind == 0 || kind == 2 || kind == 5) {
                result.video = source::CaptureCardSource::deviceDetails(false, false);
                result.audio = source::CaptureCardSource::deviceDetails(true, false);
                for (auto& endpoint : source::WasapiAudioInput::devices(true))
                    result.audio.push_back({std::move(endpoint.name), std::move(endpoint.id), false, true, true});
                if (kind == 0) result.virtualAudioInstalled = !source::WasapiAudioInput::devices(true, true).empty();
            }
            if (kind != 0)
                result.formats = source::CaptureCardSource::formatsByPath(device, &result.info,
                                                                          args[4].toStdWString(), args[5].toStdWString());
        }
    } catch (...) {
        result = {};
        result.info.code = E_FAIL;
        result.info.stage = L"Capture capability exception";
    }
    CoUninitialize();
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    if (!ProbeStream(stream, false).transfer(result)) return 4;
    DWORD written = 0;
    return WriteFile(output, bytes.constData(), DWORD(bytes.size()), &written, nullptr)
        && written == DWORD(bytes.size()) ? 0 : 5;
}

CaptureProbeResult runCaptureProbe(const QString& executable, int kind, const std::wstring& device,
                                    const std::wstring& preferred, const std::wstring& requested) {
    auto failed = [](HRESULT code, std::wstring stage) {
        CaptureProbeResult r;
        r.info.code = code;
        r.info.stage = std::move(stage);
        return r;
    };
    QProcess child;
    child.setStandardErrorFile(QProcess::nullDevice());
    child.start(executable, {QStringLiteral("--capture-query-worker"), QString::number(kind),
                             QString::fromStdWString(device), QString::fromStdWString(preferred),
                             QString::fromStdWString(requested)}, QIODevice::ReadOnly);
    if (!child.waitForStarted(2000)) return failed(E_FAIL, L"Capture probe launch");
    if (!child.waitForFinished(11000)) {
        child.kill();
        child.waitForFinished(500);
        return failed(HRESULT_FROM_WIN32(ERROR_TIMEOUT), L"Capture probe timeout");
    }
    if (child.exitStatus() != QProcess::NormalExit || child.exitCode() != 0) {
        const int code = child.exitCode();
        return failed(code < 0 ? HRESULT(code) : E_FAIL, L"Capture probe exit " + std::to_wstring(code));
    }
    const auto data = child.readAllStandardOutput();
    QDataStream stream(data);
    CaptureProbeResult r;
    if (!ProbeStream(stream, true).transfer(r) || !stream.atEnd())
        return failed(E_FAIL, L"Capture probe response");
    return r;
}
} // namespace veyra::ui
