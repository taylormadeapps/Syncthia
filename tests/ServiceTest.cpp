#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <CoreAudio/HostTime.h>
#endif
#include <QProcess>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QPointer>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QTest>
#include <memory>

// These are the properties and notifications on the Audacity models. Keep
// the record state signal separate from its value: pause also emits it.
class Model : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool isPlaying MEMBER playing NOTIFY isPlayingChanged)
    Q_PROPERTY(bool isPaused MEMBER paused NOTIFY isPlayingChanged)
    Q_PROPERTY(bool isRecording MEMBER recording NOTIFY isRecordingChanged)
    Q_PROPERTY(double lastPlaybackSeekTime MEMBER lastPlaybackSeekTime NOTIFY lastPlaybackSeekTimeChanged)
    Q_PROPERTY(bool visible MEMBER visible)
    Q_PROPERTY(bool isEnabled MEMBER enabled NOTIFY isEnabledChanged)
    Q_PROPERTY(QVariantList items MEMBER items NOTIFY itemsChanged)
    Q_PROPERTY(double currentValue MEMBER position NOTIFY currentValueChanged)
    Q_PROPERTY(double tempo MEMBER tempo NOTIFY timeSignatureChanged)
public:
    bool playing = false, paused = false, recording = false, visible = false, enabled = true;
    QVariantList items;
    double position = 0, tempo = 120, lastPlaybackSeekTime = 0;
    Q_INVOKABLE void init() {}
    Q_INVOKABLE void load() {}
signals:
    void isPlayingChanged();
    void isRecordingChanged();
    void lastPlaybackSeekTimeChanged();
    void isEnabledChanged();
    void itemsChanged();
    void currentValueChanged();
    void timeSignatureChanged();
};

class ServiceTest : public QObject {
    Q_OBJECT
    QQmlEngine engine;
    Model transport, toolbar, lead, time;
    std::unique_ptr<QObject> service;
    std::unique_ptr<QTemporaryDir> settings;
#ifdef Q_OS_MACOS
    QProcess monitor;
    QString port;
#endif

    static QUrl fixtureUrl(const QString& name) {
        // A cross-built test bundle can move to the Windows test machine.
        return QUrl::fromLocalFile(QCoreApplication::applicationDirPath()
                                   + "/test-extensions/Syncthia/" + name);
    }

    QVariant get(const char* key) const { return service->property(key); }
    QString state() const { return get("transportText").toString(); }
    bool apply(const QString& id, int delay) {
        bool saved = false;
        return QMetaObject::invokeMethod(service.get(), "apply", qReturnArg(saved), id, delay) && saved;
    }
    bool run(const char* action) {
        bool ok = false;
        return QMetaObject::invokeMethod(service.get(), action, qReturnArg(ok)) && ok;
    }
    bool load() {
        service.reset();
        QQmlComponent component(&engine);
        component.setData("import QtQml\nimport \"SyncthiaNative\" as Native\nNative.ClockService {}",
                          fixtureUrl("Test.qml"));
        if (component.isReady())
            service.reset(component.createWithInitialProperties({
                {"transport", QVariant::fromValue(&transport)}, {"toolbar", QVariant::fromValue(&toolbar)},
                {"leadIn", QVariant::fromValue(&lead)}
            }));
        if (!service) qWarning().noquote() << component.errorString();
        return bool(service);
    }
#ifdef Q_OS_MACOS
    void openMonitor() {
        // Only ever address the UID created by this child. The test is safe
        // to run on machines with other destinations, including physical ones.
        monitor.setReadChannel(QProcess::StandardError);
        monitor.start(QCoreApplication::applicationDirPath() + "/midi_monitor", {});
        QVERIFY(monitor.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(monitor.canReadLine(), 3000);
        const auto ready = monitor.readLine().trimmed();
        QVERIFY2(ready.startsWith("READY ") && ready.endsWith(" Syncthia Test"), ready.constData());
        port = QString::fromLatin1(ready.split(' ').at(1));
        QVERIFY(port.toInt() != 0);
        monitor.setReadChannel(QProcess::StandardOutput);
        QTRY_VERIFY_WITH_TIMEOUT(monitor.canReadLine(), 1500);
        QCOMPARE(monitor.readLine().trimmed(), "host_ns,arrival_ns,bytes");
        QTRY_VERIFY_WITH_TIMEOUT(hasPort(), 1500);
    }
    bool hasPort() {
        // QCoreApplication's non-GUI event loop doesn't drain the main
        // CFRunLoop, where CoreMIDI delivers topology changes on macOS.
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, false);
        return QMetaObject::invokeMethod(service.get(), "refresh") && get("ids").toStringList().contains(port);
    }
    void closeMonitor() {
        monitor.terminate();
        QVERIFY(monitor.waitForFinished(3000));
        QCOMPARE(monitor.exitStatus(), QProcess::NormalExit);
        QCOMPARE(monitor.exitCode(), 0);
    }
    QByteArray nextMessage(bool includeClock = false) {
        // Drop extra running clocks while checking each transport transition.
        QDeadlineTimer deadline(2000);
        while (!deadline.hasExpired()) {
            if (!monitor.canReadLine() && !monitor.waitForReadyRead(deadline.remainingTime())) break;
            while (monitor.canReadLine()) {
                const auto bytes = monitor.readLine().trimmed().split(',').last();
                if (includeClock || bytes != "F8") return bytes;
            }
        }
        return {};
    }
#endif
private slots:
    void initTestCase() {
        qmlRegisterType<Model>("Audacity.ProjectScene", 1, 0, "PlaybackStateModel");
        qmlRegisterType<Model>("Audacity.Playback", 1, 0, "PlaybackToolBarModel");
        qmlRegisterType<Model>("Audacity.Record", 1, 0, "LeadInRecordingIndicatorModel");
    }
    void init() {
        settings = std::make_unique<QTemporaryDir>();
        QVERIFY(settings->isValid());
        QVERIFY(qputenv("SYNCTHIA_SETTINGS_DIR", settings->path().toUtf8()));
        toolbar.enabled = true;
        toolbar.items = {QVariant::fromValue(&time)};
        time.position = 0;
        time.tempo = 120;
        transport.lastPlaybackSeekTime = 0;
        transport.playing = transport.recording = transport.paused = lead.visible = false;
        QVERIFY(load());
        QCOMPARE(state(), "Stopped");
        QVERIFY(get("problem").toString().isEmpty());
        QVERIFY(!get("armed").toBool());
    }
    void cleanup() {
        service.reset();
#ifdef Q_OS_MACOS
        if (monitor.state() != QProcess::NotRunning) closeMonitor();
#endif
        settings.reset();
        qunsetenv("SYNCTHIA_SETTINGS_DIR");
    }
    void serviceOutlivesViewer() {
        QQmlEngine host;
        QQmlComponent viewer(&host);
        viewer.setData("import QtQml\nimport \"SyncthiaNative\" as Sync\n"
                       "QtObject { readonly property QtObject service: Sync.Daemon }",
                       fixtureUrl("Viewer.qml"));
        QVERIFY2(viewer.isReady(), qPrintable(viewer.errorString()));
        std::unique_ptr<QObject> form(viewer.create());
        QVERIFY(form);
        QPointer<QObject> daemon = form->property("service").value<QObject*>();
        QVERIFY(daemon);
        QVERIFY(daemon->property("problem").toString().isEmpty());
        form.reset();
        host.collectGarbage();
        QVERIFY(daemon);
        form.reset(viewer.create());
        QVERIFY(form);
        QCOMPARE(form->property("service").value<QObject*>(), daemon.data());
    }
#ifdef Q_OS_WIN
    // Exercise the production DLL without opening any of the user's ports.
    // The WinMM driver contract has its own isolated test executable.
    void disarmedTransport() {
        transport.playing = true;
        emit transport.isPlayingChanged();
        QCOMPARE(state(), "Playing");
        QVERIFY(!run("start"));
        transport.paused = true;
        emit transport.isPlayingChanged();
        QCOMPARE(state(), "Paused");
        transport.paused = transport.playing = false;
        emit transport.isPlayingChanged();
        QCOMPARE(state(), "Stopped");
        transport.recording = lead.visible = true;
        emit transport.isRecordingChanged();
        QCOMPARE(state(), "Recording");
        lead.visible = false;
        emit transport.isRecordingChanged();
        QCOMPARE(state(), "Recording");
        emit transport.isRecordingChanged();
        QCOMPARE(state(), "Paused");
        emit transport.isRecordingChanged();
        QCOMPARE(state(), "Recording");
        transport.recording = false;
        emit transport.isRecordingChanged();
        QCOMPARE(state(), "Stopped");
        QVERIFY(!get("armed").toBool());
    }
    void configureWindow() {
        QQmlEngine host;
        QQmlComponent action(&host);
        action.setData("import QtQuick\nimport \".\"\n"
                       "Window { visible: true; width: 452; height: 446; "
                       "Item { signal closeRequested(); Configure {} } }", fixtureUrl("Harness.qml"));
        std::unique_ptr<QObject> form(action.create());
        QVERIFY2(form, qPrintable(action.errorString()));
        QCoreApplication::processEvents();
        QVERIFY(form->property("visible").toBool());
        // A visible window can still be empty if the editor failed to load.
        const auto hasLabel = [&form](const QString& text) {
            const auto children = form->findChildren<QObject*>();
            for (auto* child : children) {
                if (child->property("text").toString() == text && child->property("visible").toBool())
                    return true;
            }
            return false;
        };
        QTRY_VERIFY(hasLabel(QStringLiteral("MIDI output")));
        QTRY_VERIFY(hasLabel(QStringLiteral("Clock delay")));
    }
#else
    void menuLifecycle() {
        openMonitor();
        if (QTest::currentTestFailed()) return;
        QVERIFY(apply(port, 0));
        QQmlEngine host;
        QQmlComponent context(&host);
        const auto base = fixtureUrl("Harness.qml");
        context.setData("import QtQml\nimport \"SyncthiaNative\" as Sync\n"
                        "QtObject { readonly property QtObject service: Sync.Daemon }", base);
        std::unique_ptr<QObject> root(context.create());
        QVERIFY2(root, qPrintable(context.errorString()));
        auto* daemon = root->property("service").value<QObject*>();
        QVERIFY(daemon);
        auto* model = qobject_cast<Model*>(daemon->property("transport").value<QObject*>());
        auto* bar = qobject_cast<Model*>(daemon->property("toolbar").value<QObject*>());
        QVERIFY(model && bar);
        bar->items = {QVariant::fromValue(&time)};
        emit bar->itemsChanged();
        QCOMPARE(daemon->property("portId").toString(), port);
        for (const QByteArray entry : {"Start", "Configure", "Stop"}) {
            QQmlComponent action(&host);
            action.setData("import QtQuick\nimport \".\"\n"
                           "Window { visible: true; width: 452; height: 446; "
                           "Item { signal closeRequested(); onCloseRequested: parent.Window.window.close(); "
                           + entry + " {} } }", base);
            std::unique_ptr<QObject> form(action.create());
            QVERIFY2(form, qPrintable(action.errorString()));
            if (entry == "Configure") {
                QCoreApplication::processEvents();
                QVERIFY(form->property("visible").toBool());
                QVERIFY(daemon->property("armed").toBool());
                model->playing = true;
                emit model->isPlayingChanged();
                QCOMPARE(nextMessage(), "FA");
                QCOMPARE(nextMessage(true), "F8");
                form.reset();
                QVERIFY(daemon->property("armed").toBool());
                model->playing = false;
                emit model->isPlayingChanged();
                QCOMPARE(nextMessage(), "FC");
            } else {
                QTRY_VERIFY_WITH_TIMEOUT(!form->property("visible").toBool(), 1200);
                QCOMPARE(daemon->property("armed").toBool(), entry == "Start");
            }
        }
    }
#endif
    void modelChanges() {
        time.tempo = 97.5;
        emit time.timeSignatureChanged();
        QCOMPARE(get("bpm").toDouble(), 97.5);
        toolbar.enabled = false;
        emit toolbar.isEnabledChanged();
        QCOMPARE(state(), "No project clock");
        QCOMPARE(get("bpm").toDouble(), 0.);
        toolbar.enabled = true;
        emit toolbar.isEnabledChanged();
        QCOMPARE(get("bpm").toDouble(), 97.5);
        toolbar.items.clear();
        emit toolbar.itemsChanged();
        QCOMPARE(state(), "No project clock");
        toolbar.items = {QVariant::fromValue(&time)};
        emit toolbar.itemsChanged();
        QCOMPARE(state(), "Stopped");
    }
    void invalidSettings() {
        QVERIFY(!run("start"));
        QVERIFY(!apply("unknown", 0));
        QVERIFY(!get("problem").toString().isEmpty());
        const auto path = settings->filePath("Syncthia.ini");
        QVERIFY(!QFile::exists(path));
        QSettings ini(path, QSettings::IniFormat);
        ini.setValue("MIDI/DelayTenthsMs", -10);
        ini.sync();
        QVERIFY(load());
        QVERIFY(!run("start"));
        QVERIFY(get("problem").toString().contains("Syncthia.ini"));
    }
#ifdef Q_OS_MACOS
    void persistenceAndDisconnect() {
        openMonitor();
        if (QTest::currentTestFailed()) return;
        QVERIFY(!apply(port, -1));
        QVERIFY(!apply(port, 2501));
        QVERIFY(apply(port, 2500));
        QVERIFY(run("start"));
        QVERIFY(run("restart"));
        QVERIFY(load());
        QCOMPARE(get("portId").toString(), port);
        QCOMPARE(get("delayTenths").toInt(), 2500);
        QVERIFY(!get("armed").toBool());
        QVERIFY(run("start"));
        QVERIFY(apply(port, 1255));
        QVERIFY(get("armed").toBool());
        closeMonitor();
        QTRY_VERIFY_WITH_TIMEOUT(!hasPort(), 1500);
        QTRY_VERIFY_WITH_TIMEOUT(!get("armed").toBool(), 2000);
        QVERIFY(!get("problem").toString().isEmpty());
        QVERIFY(!run("start"));
        QCOMPARE(get("portId").toString(), port);
        QVERIFY(load());
        QCOMPARE(get("delayTenths").toInt(), 1255);
        QVERIFY(!run("start"));
    }
    void takeShorterThanDelay() {
        openMonitor();
        if (QTest::currentTestFailed()) return;
        QVERIFY(apply(port, 2500));
        QVERIFY(run("start"));
        transport.playing = true;
        emit transport.isPlayingChanged();
        transport.playing = false;
        emit transport.isPlayingChanged();
        QCOMPARE(state(), "Stopped");
        QVERIFY(get("busy").toBool());
        QVERIFY(!apply(port, 0));
        // No GUI events run while this short take goes past. The editor
        // still needs to re-enable Apply as soon as the pending Stop drains.
        QSignalSpy status(service.get(), SIGNAL(statusChanged()));
        QVERIFY(status.isValid());
        QCOMPARE(nextMessage(), "FA");
        QCOMPARE(nextMessage(true), "F8");
        QCOMPARE(nextMessage(), "FC");
        QTRY_VERIFY_WITH_TIMEOUT(!status.isEmpty() && !get("busy").toBool(), 900);
        QVERIFY(apply(port, 0));
    }
    void blockedHostThread() {
        openMonitor();
        if (QTest::currentTestFailed()) return;
        QVERIFY(apply(port, 0));
        QVERIFY(run("start"));
        for (int i = 0; i < 5; ++i) {
            transport.recording = true;
            const auto before = AudioConvertHostTimeToNanos(AudioGetCurrentHostTime());
            emit transport.isRecordingChanged();
            // Don't process Qt events or send position updates. The first
            // seven F8s at 120 BPM must arrive during the simulated stall.
            QTest::qSleep(140);
            const auto after = AudioConvertHostTimeToNanos(AudioGetCurrentHostTime());
            transport.recording = false;
            emit transport.isRecordingChanged();
            int clocks = 0;
            quint64 start = 0, received = 0;
            QDeadlineTimer deadline(2000);
            for (;;) {
                QVERIFY(!deadline.hasExpired());
                if (!monitor.canReadLine()) QVERIFY(monitor.waitForReadyRead(deadline.remainingTime()));
                if (!monitor.canReadLine()) continue;
                const auto fields = monitor.readLine().trimmed().split(',');
                QCOMPARE(fields.size(), 3);
                const auto timestamp = fields[0].toULongLong();
                const auto arrival = fields[1].toULongLong();
                if (fields[2] == "FC") break;
                if (fields[2] == "FA") {
                    QVERIFY(!start && timestamp >= before && timestamp < after);
                    start = timestamp;
                    received = arrival;
                    continue;
                }
                QCOMPARE(fields[2], "F8");
                QVERIFY(start != 0);
                if (!clocks) QCOMPARE(timestamp, start);
                if (arrival < after) ++clocks;
            }
            QVERIFY(clocks >= 7);
            QVERIFY(received >= before && received < after);
            qInfo("Take %d, record signal to first timestamp %.3f ms, to receiver %.3f ms, %d pulses before unblock",
                  i+1, (start-before)/1e6, (received-before)/1e6, clocks);
        }
    }
    void playback() {
        openMonitor();
        if (QTest::currentTestFailed()) return;
        QVERIFY(apply(port, 0));
        QVERIFY(run("start"));
        QVERIFY(run("start"));
        transport.playing = true;
        emit transport.isPlayingChanged();
        QCOMPARE(state(), "Playing");
        QVERIFY(!apply(port, 100));
        QVERIFY(!run("restart"));
        QCOMPARE(nextMessage(), "FA");
        QCOMPARE(nextMessage(true), "F8");

        // A tempo notification affects the next take, including its SPP.
        time.tempo = 60;
        emit time.timeSignatureChanged();

        // A track click changes the saved cursor while playback continues.
        transport.lastPlaybackSeekTime = 8.03;
        emit transport.lastPlaybackSeekTimeChanged();
        time.position = 0.03;
        emit time.currentValueChanged();
        QCOMPARE(nextMessage(true), "F8");

        // An actual seek updates both models. At 120 BPM the next sixteenth
        // after 2.030 s is 2.125 s (SPP 17), whichever signal arrives first.
        time.position = 2.03;
        emit time.currentValueChanged();
        transport.lastPlaybackSeekTime = 2.03;
        emit transport.lastPlaybackSeekTimeChanged();
        QCOMPARE(nextMessage(), "FC");
        QCOMPARE(nextMessage(true), "F2 11 00");
        QCOMPARE(nextMessage(true), "FB");
        QCOMPARE(nextMessage(true), "F8");

        transport.lastPlaybackSeekTime = 4.03;
        emit transport.lastPlaybackSeekTimeChanged();
        time.position = 4.03;
        emit time.currentValueChanged();
        QCOMPARE(nextMessage(), "FC");
        QCOMPARE(nextMessage(true), "F2 21 00");
        QCOMPARE(nextMessage(true), "FB");
        QCOMPARE(nextMessage(true), "F8");

        transport.paused = true;
        emit transport.isPlayingChanged();
        QCOMPARE(state(), "Paused");
        QCOMPARE(nextMessage(), "FC");
        transport.paused = false;
        emit transport.isPlayingChanged();
        QCOMPARE(nextMessage(), "FB");
        transport.playing = false;
        emit transport.isPlayingChanged();
        QCOMPARE(nextMessage(), "FC");
        QCOMPARE(state(), "Stopped");
        time.position = 2;
        transport.playing = true;
        emit transport.isPlayingChanged();
        QCOMPARE(nextMessage(), "F2 08 00");
        QCOMPARE(nextMessage(), "FB");
        QVERIFY(QMetaObject::invokeMethod(service.get(), "stop"));
        QCOMPARE(nextMessage(), "FC");
        QVERIFY(!get("armed").toBool());
        QVERIFY(!run("start"));
    }
    void recordingWithLeadIn() {
        openMonitor();
        if (QTest::currentTestFailed()) return;
        QVERIFY(apply(port, 0));
        QVERIFY(run("start"));
        transport.recording = lead.visible = true;
        emit transport.isRecordingChanged();
        QCOMPARE(state(), "Recording");
        QCOMPARE(nextMessage(), "FA");
        QCOMPARE(nextMessage(true), "F8");
        lead.visible = false;
        emit transport.isRecordingChanged();
        QCOMPARE(state(), "Recording");

        // Recording must keep clocking through position discontinuities,
        // even when the saved playback cursor matches the displayed time.
        time.position = 3.03;
        emit time.currentValueChanged();
        transport.lastPlaybackSeekTime = 3.03;
        emit transport.lastPlaybackSeekTimeChanged();
        QCOMPARE(nextMessage(true), "F8");
        time.position = 0.04;
        emit time.currentValueChanged();
        QCOMPARE(nextMessage(true), "F8");

        emit transport.isRecordingChanged();
        QCOMPARE(state(), "Paused");
        QCOMPARE(nextMessage(), "FC");
        emit transport.isRecordingChanged();
        QCOMPARE(state(), "Recording");
        QCOMPARE(nextMessage(), "FB");
        transport.recording = false;
        emit transport.isRecordingChanged();
        QCOMPARE(state(), "Stopped");
        QCOMPARE(nextMessage(), "FC");
    }
#endif
};

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    ServiceTest suite;
    return QTest::qExec(&suite, argc, argv);
}
#include "ServiceTest.moc"
