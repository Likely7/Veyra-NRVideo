#include "veyra/ui/NvidiaVrrProfileController.h"
#include <windows.h>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <map>
#include <mutex>

using namespace veyra;
namespace {
struct FakeDriver {
    std::mutex mutex;
    gfx::VrrProfileSnapshot state;
    std::map<std::wstring, gfx::VrrProfileSnapshot> older; // Other program paths; state is this one's.
    int inspections = 0, repairs = 0, restores = 0, repairStatus = 0, restoreStatus = 0, inspectStatus = 0;
    gfx::VrrProfileSnapshot& of(const std::wstring& executable) {
        const auto found = older.find(executable);
        return found == older.end() ? state : found->second;
    }
    void reset() {
        const std::lock_guard lock(mutex);
        state = {}; state.exists = state.isolated = true;
        state.profileName = L"Veyra isolated test"; state.settingCount = 2;
        state.settings = {gfx::VrrProfileValue{1, true}, gfx::VrrProfileValue{1, true}};
        state.global = {gfx::VrrProfileValue{2, true}, gfx::VrrProfileValue{2, true}};
        older.clear();
        inspections = repairs = restores = repairStatus = restoreStatus = inspectStatus = 0;
    }
} driver;
// On the drive of this program: records of other drives are never cleaned up.
struct TestDirectory : QTemporaryDir {
    TestDirectory() : QTemporaryDir(QCoreApplication::applicationDirPath() + "/vrr-test-XXXXXX") {}
};
std::filesystem::path path(const QString& value) { return std::filesystem::path(value.toStdWString()); }
QString record(const QTemporaryDir& directory) {
    QDir folder(directory.filePath("driver-profiles"));
    const auto names = folder.entryList({QStringLiteral("vrr-*.json")}, QDir::Files);
    return names.size() == 1 ? folder.filePath(names.front()) : QString();
}
int recordCount(const QTemporaryDir& directory) {
    return int(QDir(directory.filePath("driver-profiles")).entryList({QStringLiteral("vrr-*.json")}, QDir::Files).size());
}
// An older version after a repair: its driver setup and its record, with or without its program.
QString addOlderVersion(const QTemporaryDir& directory, bool programExists, const QString& name = "older",
    const QString& root = {}) {
    const auto folder = (root.isEmpty() ? directory.path() : root) + "/versions/" + name;
    const auto program = QDir::toNativeSeparators(folder + "/veyra_qml_ui.exe").toLower();
    if (programExists) {
        QFile file(program);
        if (!QDir().mkpath(folder) || !file.open(QIODevice::WriteOnly)) return {};
    }
    const auto value = [](int number) { return QJsonObject{{"value", number}, {"local", true}}; };
    QFile file(directory.filePath("driver-profiles/vrr-" + name + ".json"));
    if (!QDir().mkpath(directory.filePath("driver-profiles")) || !file.open(QIODevice::WriteOnly)) return {};
    file.write(QJsonDocument(QJsonObject{{"version", 1}, {"executable", program}, {"profile", "Veyra isolated test"},
        {"exists", true}, {"settingCount", 2}, {"settings", QJsonArray{value(1), value(1)}},
        {"global", QJsonArray{value(2), value(2)}}}).toJson());
    const std::lock_guard lock(driver.mutex);
    auto& setup = driver.older[program.toStdWString()];
    setup = driver.state; setup.executable = program.toStdWString();
    setup.settings = {gfx::VrrProfileValue{2, true}, gfx::VrrProfileValue{2, true}};
    return file.fileName();
}
struct HeldFile {
    HANDLE handle = INVALID_HANDLE_VALUE;
    void close() { if (handle != INVALID_HANDLE_VALUE) { CloseHandle(handle); handle = INVALID_HANDLE_VALUE; } }
    ~HeldFile() { close(); }
};
} // namespace

// No production driver adapter is linked into this test executable.
namespace veyra::gfx {
// The controller logs this once from a worker thread; the fake touches no driver.
std::string nvidiaVsyncProfileDiagnostic(const std::wstring&) { return {}; }
VrrProfileResult inspectVrrProfile(const std::wstring& executable) {
    const std::lock_guard lock(driver.mutex);
    ++driver.inspections;
    VrrProfileResult result;
    if (driver.inspectStatus) { result.error = VrrProfileError::Unavailable; result.driverStatus = driver.inspectStatus; return result; }
    auto& state = driver.of(executable); state.executable = executable;
    result.snapshot = state; return result;
}
VrrProfileResult repairVrrProfile(const VrrProfileSnapshot& expected) {
    const std::lock_guard lock(driver.mutex);
    ++driver.repairs;
    VrrProfileResult result;
    if (driver.repairStatus) { result.error = VrrProfileError::Driver; result.driverStatus = driver.repairStatus; return result; }
    auto& state = driver.of(expected.executable);
    if (state != expected) { result.error = VrrProfileError::Changed; return result; }
    state.settings = {VrrProfileValue{2, true}, VrrProfileValue{2, true}};
    result.snapshot = state; result.changed = true; return result;
}
VrrProfileResult restoreVrrProfile(const VrrProfileSnapshot& original, const VrrProfileSnapshot& expected) {
    const std::lock_guard lock(driver.mutex);
    ++driver.restores;
    VrrProfileResult result;
    if (driver.restoreStatus) { result.error = VrrProfileError::Driver; result.driverStatus = driver.restoreStatus; return result; }
    auto& state = driver.of(expected.executable);
    const auto plan = planVrrProfileRestore(original, state);
    if (state != expected || !plan.allowed) { result.error = VrrProfileError::Changed; return result; }
    state.settings = original.settings;
    result.snapshot = state; result.changed = plan.changes(); return result;
}
} // namespace veyra::gfx

class ControllerTests final : public QObject {
    Q_OBJECT
private slots:
    void init() { driver.reset(); }
    void constructionDoesNotQueryOrWrite() {
        TestDirectory directory;
        QVERIFY(!addOlderVersion(directory, false).isEmpty());
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        QVERIFY(!controller.busy()); QVERIFY(!controller.canRepair()); QVERIFY(!controller.canRestore());
        QTest::qWait(200); // Nothing may start on its own.
        const std::lock_guard lock(driver.mutex);
        QCOMPARE(driver.inspections, 0); QCOMPARE(driver.repairs, 0); QCOMPARE(driver.restores, 0);
    }
    void explicitRepairAndRestore() {
        TestDirectory directory;
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        controller.check(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(controller.canRepair()); QVERIFY(!controller.canRestore());
        controller.repair(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(!controller.canRepair()); QVERIFY(controller.canRestore());
        QVERIFY(!record(directory).isEmpty());
        controller.repair(); // Guard rejects a repeat without writing.
        { const std::lock_guard lock(driver.mutex); QCOMPARE(driver.repairs, 1); }
        controller.restore(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(controller.canRepair()); QVERIFY(!controller.canRestore()); QVERIFY(record(directory).isEmpty());
        const std::lock_guard lock(driver.mutex);
        QCOMPARE(driver.state.settings[0].value, 1u); QCOMPARE(driver.state.settings[1].value, 1u);
        QCOMPARE(driver.state.global[0].value, 2u); QCOMPARE(driver.state.global[1].value, 2u);
    }
    void invalidDataDirectoryNeverReportsASharedProfile() {
        TestDirectory directory;
        QFile obstruction(directory.filePath("not-a-directory"));
        QVERIFY(obstruction.open(QIODevice::WriteOnly)); obstruction.close();
        ui::NvidiaVrrProfileController controller(path(obstruction.fileName()));
        controller.check(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(controller.canRepair());
        controller.repair(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(!controller.canRepair()); QVERIFY(controller.detail().contains(QStringLiteral("数据目录")));
        const std::lock_guard lock(driver.mutex);
        QCOMPARE(driver.inspections, 1); QCOMPARE(driver.repairs, 0);
    }
    void deniedWriteRetainsOriginalAndAllowsRecordCleanup() {
        TestDirectory directory;
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        controller.check(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        { const std::lock_guard lock(driver.mutex); driver.repairStatus = -175; }
        QSignalSpy notices(&controller, &ui::NvidiaVrrProfileController::notice);
        controller.repair(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(controller.summary().contains(QStringLiteral("管理员"))); QVERIFY(controller.canRestore());
        QCOMPARE(notices.count(), 1); QVERIFY(notices.front()[1].toBool());
        QVERIFY(!record(directory).isEmpty());
        controller.restore(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(record(directory).isEmpty()); QVERIFY(!controller.canRestore());
        const std::lock_guard lock(driver.mutex);
        QCOMPARE(driver.state.settings[0].value, 1u); QCOMPARE(driver.state.global[0].value, 2u);
    }
    void failedRecordRemovalCanBeRetried() {
        TestDirectory directory;
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        controller.check(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        controller.repair(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        const auto filename = record(directory); QVERIFY(!filename.isEmpty());
        HeldFile held;
        held.handle = CreateFileW(reinterpret_cast<LPCWSTR>(filename.utf16()), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(held.handle != INVALID_HANDLE_VALUE);
        controller.restore(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(QFile::exists(filename)); QVERIFY(controller.canRestore());
        held.close();
        controller.restore(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(!QFile::exists(filename)); QVERIFY(!controller.canRestore());
        const std::lock_guard lock(driver.mutex);
        QCOMPARE(driver.state.settings[0].value, 1u); QCOMPARE(driver.state.global[0].value, 2u);
    }
    void setupIsCarriedOverFromAnOlderVersion() {
        TestDirectory directory;
        QVERIFY(!addOlderVersion(directory, true).isEmpty());
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        controller.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(recordCount(directory), 2);
        controller.check(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(!controller.canRepair()); QVERIFY(controller.canRestore());
        // The next start finds this version's own record.
        ui::NvidiaVrrProfileController next(path(directory.path()));
        next.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!next.busy(), 5000);
        { const std::lock_guard lock(driver.mutex); QCOMPARE(driver.repairs, 1); QVERIFY(driver.state.configured()); }
        QVERIFY(controller.detail().contains(QStringLiteral("关闭“可变刷新”不会撤销")));
    }
    void restoredSetupIsNotCarriedOverAgain() {
        TestDirectory directory;
        QVERIFY(!addOlderVersion(directory, true).isEmpty());
        {
            ui::NvidiaVrrProfileController controller(path(directory.path()));
            controller.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
            controller.check(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
            controller.restore(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
            QCOMPARE(recordCount(directory), 1);
        }
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        controller.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        {
            const std::lock_guard lock(driver.mutex);
            QCOMPARE(driver.repairs, 1); QCOMPARE(driver.state.settings[0].value, 1u); QCOMPARE(driver.state.settings[1].value, 1u);
        }
        QCOMPARE(recordCount(directory), 1);
        // An explicit repair ends that: a later version (no record of its own yet) follows it.
        controller.check(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        controller.repair(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(recordCount(directory), 2);
        QDir records(directory.filePath("driver-profiles"));
        for (const auto& name : records.entryList({QStringLiteral("vrr-*.json")}, QDir::Files))
            if (name != QLatin1String("vrr-older.json")) QVERIFY(records.remove(name));
        driver.reset(); QVERIFY(!addOlderVersion(directory, true).isEmpty());
        controller.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        const std::lock_guard lock(driver.mutex); QCOMPARE(driver.repairs, 1); QVERIFY(driver.state.configured());
    }
    void setupUndoneElsewhereIsNotCarriedOver() {
        TestDirectory directory;
        const auto older = addOlderVersion(directory, false); QVERIFY(!older.isEmpty());
        { const std::lock_guard lock(driver.mutex); driver.older.begin()->second.settings[1] = {0, true}; }
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        controller.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        {
            const std::lock_guard lock(driver.mutex);
            QCOMPARE(driver.repairs, 0); QCOMPARE(driver.restores, 0);
            QCOMPARE(driver.older.begin()->second.settings[1].value, 0u);
        }
        // Its program is gone and its setup is no longer ours: only the record goes.
        QVERIFY(!QFile::exists(older));
    }
    void failedDriverReadKeepsTheOlderRecord() {
        TestDirectory directory;
        const auto older = addOlderVersion(directory, false); QVERIFY(!older.isEmpty());
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        { const std::lock_guard lock(driver.mutex); driver.inspectStatus = -1; }
        controller.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(QFile::exists(older));
        { const std::lock_guard lock(driver.mutex); QCOMPARE(driver.repairs, 0); driver.inspectStatus = 0; }
        controller.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        const std::lock_guard lock(driver.mutex); QCOMPARE(driver.repairs, 1); QVERIFY(driver.state.configured());
    }
    void undoneSetupIsNotReplacedByAnEvenOlderOne() {
        TestDirectory directory;
        const auto older = addOlderVersion(directory, true); QVERIFY(!older.isEmpty());
        const auto recent = addOlderVersion(directory, false, "recent"); QVERIFY(!recent.isEmpty());
        {
            QFile file(older); QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(QDateTime::currentDateTime().addDays(-1), QFileDevice::FileModificationTime));
            const std::lock_guard lock(driver.mutex);
            for (auto& [program, setup] : driver.older)
                if (program.find(L"recent") != std::wstring::npos) setup.settings[1] = {0, true};
        }
        for (int start = 0; start < 2; ++start) {
            ui::NvidiaVrrProfileController controller(path(directory.path()));
            controller.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
            const std::lock_guard lock(driver.mutex); QCOMPARE(driver.repairs, 0); QVERIFY(!driver.state.configured());
        }
        QVERIFY(!QFile::exists(recent)); QVERIFY(QFile::exists(older));
    }
    void failedCarryOverKeepsTheOlderSetup() {
        TestDirectory directory;
        const auto older = addOlderVersion(directory, false); QVERIFY(!older.isEmpty());
        { const std::lock_guard lock(driver.mutex); driver.repairStatus = -1; }
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        controller.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(QFile::exists(older));
        const std::lock_guard lock(driver.mutex);
        QCOMPARE(driver.repairs, 1); QCOMPARE(driver.restores, 0); QVERIFY(driver.older.begin()->second.configured());
    }
    void sharedCurrentProfileKeepsTheOlderSetup() {
        TestDirectory directory;
        const auto older = addOlderVersion(directory, false); QVERIFY(!older.isEmpty());
        { const std::lock_guard lock(driver.mutex); driver.state.isolated = false; }
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        controller.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(QFile::exists(older)); QCOMPARE(recordCount(directory), 1);
        const std::lock_guard lock(driver.mutex);
        QCOMPARE(driver.repairs, 0); QCOMPARE(driver.restores, 0); QVERIFY(driver.older.begin()->second.configured());
    }
    void failedCleanupKeepsTheOlderRecord() {
        TestDirectory directory;
        const auto older = addOlderVersion(directory, false); QVERIFY(!older.isEmpty());
        { const std::lock_guard lock(driver.mutex); driver.restoreStatus = -1; }
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        controller.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(QFile::exists(older));
        const std::lock_guard lock(driver.mutex); QCOMPARE(driver.repairs, 1); QCOMPARE(driver.restores, 1);
    }
    void olderRecordOnAnotherDriveStays_data() {
        QTest::addColumn<bool>("assigned");
        QTest::newRow("letter not assigned") << false;
        QTest::newRow("letter assigned") << true;
    }
    void olderRecordOnAnotherDriveStays() {
        QFETCH(bool, assigned);
        const auto own = QCoreApplication::applicationFilePath().at(0).toLower();
        QString root;
        for (char letter = 'c'; letter <= 'z' && root.isEmpty(); ++letter)
            if (own != QLatin1Char(letter) && bool(GetLogicalDrives() & (1u << (letter - 'a'))) == assigned)
                root = QString(QLatin1Char(letter)) + ":/veyra-test-missing";
        if (root.isEmpty()) QSKIP("No such drive letter");
        TestDirectory directory;
        const auto older = addOlderVersion(directory, false, "older", root); QVERIFY(!older.isEmpty());
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        controller.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(QFile::exists(older));
        const std::lock_guard lock(driver.mutex);
        QCOMPARE(driver.repairs, 1); QCOMPARE(driver.restores, 0); QVERIFY(driver.older.begin()->second.configured());
    }
    void restoredSetupStillCleansUpARemovedVersion() {
        TestDirectory directory;
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        controller.check(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        controller.repair(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        controller.restore(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        const auto older = addOlderVersion(directory, false); QVERIFY(!older.isEmpty());
        controller.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(!QFile::exists(older));
        const std::lock_guard lock(driver.mutex);
        QCOMPARE(driver.repairs, 1); QVERIFY(!driver.state.configured());
        QCOMPARE(driver.older.begin()->second.settings[0].value, 1u);
    }
    void nothingIsCarriedOverWithVariableRefreshOff() {
        TestDirectory directory;
        const auto older = addOlderVersion(directory, false); QVERIFY(!older.isEmpty());
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        controller.carryOver(false); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        {
            const std::lock_guard lock(driver.mutex);
            QCOMPARE(driver.inspections, 0); QCOMPARE(driver.repairs, 0); QCOMPARE(driver.restores, 0);
        }
        // The older record stays, so switching variable refresh on later still finds it.
        QVERIFY(QFile::exists(older));
        controller.carryOver(true); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(!QFile::exists(older));
        const std::lock_guard lock(driver.mutex);
        QCOMPARE(driver.repairs, 1); QVERIFY(driver.state.configured());
        QCOMPARE(driver.older.begin()->second.settings[0].value, 1u);
    }
    void unsavedRestoreChoiceKeepsTheRecord() {
        TestDirectory directory;
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        controller.check(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        controller.repair(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        // A folder in the place of the marker file: the choice cannot be saved.
        const auto marker = directory.filePath("driver-profiles/restored-by-user");
        QVERIFY(QDir().mkpath(marker + "/occupied"));
        controller.restore(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(recordCount(directory), 1); QVERIFY(controller.canRestore());
        QVERIFY(QDir(marker).removeRecursively());
        controller.restore(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QCOMPARE(recordCount(directory), 0); QVERIFY(QFile::exists(marker));
    }
    void subsequentUserEditsAndSharedProfilesArePreserved() {
        TestDirectory directory;
        ui::NvidiaVrrProfileController controller(path(directory.path()));
        controller.check(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        controller.repair(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        { const std::lock_guard lock(driver.mutex); driver.state.settings[1] = {0, true}; }
        controller.check(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(!controller.canRepair()); QVERIFY(!controller.canRestore());
        controller.restore();
        { const std::lock_guard lock(driver.mutex); QCOMPARE(driver.restores, 0); QCOMPARE(driver.state.settings[1].value, 0u); }
        { const std::lock_guard lock(driver.mutex); driver.state.isolated = false; }
        controller.check(); QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 5000);
        QVERIFY(!controller.canRepair()); QVERIFY(!controller.canRestore());
        controller.repair();
        const std::lock_guard lock(driver.mutex); QCOMPARE(driver.repairs, 1);
    }
};
QTEST_GUILESS_MAIN(ControllerTests)
#include "ControllerTests.moc"
