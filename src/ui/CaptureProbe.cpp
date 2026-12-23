#include "veyra/ui/CaptureProbe.h"
#include "veyra/source/WasapiAudioInput.h"
#include <windows.h>
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QUuid>
#include <thread>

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

struct TempFileGuard {
    QString path;
    ~TempFileGuard() {
        if (!path.isEmpty()) QFile::remove(path);
    }
};
} // namespace

bool writeCaptureProbeFile(const QString& path, const CaptureProbeResult& result) {
    CaptureProbeResult copy = result;
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    if (!ProbeStream(stream, false).transfer(copy)) return false;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return file.write(bytes) == bytes.size() && file.flush();
}

int captureProbeMain(int argc, char** argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    QString outPath;
    if (args.size() == 8 && args[6] == QLatin1String("--out") && !args[7].isEmpty()) {
        outPath = args[7];
    } else if (args.size() != 6) {
        return 2;
    }
    bool ok = false;
    const auto kind = args[2].toInt(&ok);
    if (!ok || kind < 0 || kind > probeSeparateAudio) return 2;
    const auto device = args[3].toStdWString();
    const auto preferred = args[4].toStdWString();
    const auto requested = args[5].toStdWString();

    CaptureProbeResult result;
    // Run DirectShow/WASAPI enumeration on a fresh dedicated thread so any COM
    // apartment initialized by Qt or injected shell/hook DLLs on the main thread
    // cannot cause RPC_E_CHANGED_MODE to abort the probe (#695/#721/#725).
    std::thread worker([&] {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool initializedCom = SUCCEEDED(hr);
        if (!initializedCom && hr != RPC_E_CHANGED_MODE) {
            result.info.code = hr;
            result.info.stage = L"Capture probe CoInitializeEx";
            return;
        }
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
                    result.formats = source::CaptureCardSource::formatsByPath(device, &result.info, preferred, requested);
            }
        } catch (...) {
            result = {};
            result.info.code = E_FAIL;
            result.info.stage = L"Capture capability exception";
        }
        if (initializedCom) CoUninitialize();
    });
    worker.join();

    if (!outPath.isEmpty()) {
        return writeCaptureProbeFile(outPath, result) ? 0 : 5;
    }
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    if (!ProbeStream(stream, false).transfer(result)) return 4;
    DWORD written = 0;
    return WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), bytes.constData(), DWORD(bytes.size()), &written, nullptr)
        && written == DWORD(bytes.size()) ? 0 : 5;
}

CaptureProbeResult runCaptureProbe(const QString& executable, int kind, const std::wstring& device,
                                    const std::wstring& preferred, const std::wstring& requested) {
    auto failed = [](HRESULT code, std::wstring stage, int exitCode = 0) {
        CaptureProbeResult r;
        r.info.code = code;
        r.info.stage = std::move(stage);
        r.exitCode = exitCode;
        return r;
    };
    const QString outPath = QDir::temp().filePath(
        QStringLiteral("veyra-capprobe-%1-%2.bin")
            .arg(QCoreApplication::applicationPid())
            .arg(QUuid::createUuid().toString(QUuid::Id128)));
    TempFileGuard cleanup{outPath};

    QProcess child;
    // Discard child stdout/stderr completely: noisy DirectShow driver DLLs write
    // to stdout/stderr, and binary IPC goes through --out <tempFilePath> to avoid
    // both stdout corruption and 4 KB pipe deadlocks on 600+ capture formats.
    child.setStandardOutputFile(QProcess::nullDevice());
    child.setStandardErrorFile(QProcess::nullDevice());
    child.start(executable, {QStringLiteral("--capture-query-worker"), QString::number(kind),
                             QString::fromStdWString(device), QString::fromStdWString(preferred),
                             QString::fromStdWString(requested), QStringLiteral("--out"), outPath},
                QIODevice::ReadOnly);
    if (!child.waitForStarted(2000)) return failed(E_FAIL, L"Capture probe launch");
    if (!child.waitForFinished(11000)) {
        child.kill();
        child.waitForFinished(500);
        return failed(HRESULT_FROM_WIN32(ERROR_TIMEOUT), L"Capture probe timeout");
    }
    const int code = child.exitCode();
    if (child.exitStatus() != QProcess::NormalExit || code != 0) {
        return failed(code < 0 ? HRESULT(code) : E_FAIL, L"Capture probe exit " + std::to_wstring(code), code);
    }
    QFile file(outPath);
    if (!file.open(QIODevice::ReadOnly))
        return failed(E_FAIL, L"Capture probe missing output", code);
    const auto data = file.readAll();
    file.close();
    QDataStream stream(data);
    CaptureProbeResult r;
    if (!ProbeStream(stream, true).transfer(r) || !stream.atEnd())
        return failed(E_FAIL, L"Capture probe response", code);
    r.exitCode = code;
    return r;
}
} // namespace veyra::ui
