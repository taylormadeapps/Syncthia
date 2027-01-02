#include "Clock.h"
#include "PlaybackJump.h"
#include "Platform.h"
#include <QCoreApplication>
#include <QDir>
#include <QMetaProperty>
#include <QPointer>
#include <QQmlExtensionPlugin>
#include <QQmlParserStatus>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QtQml/qqml.h>
#include <algorithm>
#include <atomic>
#include <cmath>

namespace syncthia {
namespace {
struct Settings {
    QString id;
    QString name;
    int tenths = 0;
};
QString settingsPath() {
    // Host-independent path. The override isolates automated host tests.
    auto dir = qEnvironmentVariable("SYNCTHIA_SETTINGS_DIR");
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/Syncthia";
    return QDir(dir).filePath("Syncthia.ini");
}
enum class Mode { Idle, Playing, Paused, Recording, RecordPaused };
bool paused(Mode m) { return m == Mode::Paused || m == Mode::RecordPaused; }
bool recording(Mode m) { return m == Mode::Recording || m == Mode::RecordPaused; }
}

// One QML singleton per Audacity extension engine. Only this object owns
// transport connections. Opening or hiding a form cannot duplicate them.
class ClockService : public QObject, public QQmlParserStatus {
    Q_OBJECT
    Q_INTERFACES(QQmlParserStatus)
    Q_PROPERTY(QObject* transport READ transport WRITE setTransport REQUIRED)
    Q_PROPERTY(QObject* toolbar READ toolbar WRITE setToolbar REQUIRED)
    Q_PROPERTY(QObject* leadIn READ leadIn WRITE setLeadIn REQUIRED)
    Q_PROPERTY(QStringList ports READ portNames NOTIFY portsChanged)
    Q_PROPERTY(QStringList ids READ portIds NOTIFY portsChanged)
    Q_PROPERTY(QString portId READ portId NOTIFY settingsChanged)
    Q_PROPERTY(QString portName READ portName NOTIFY settingsChanged)
    Q_PROPERTY(int delayTenths READ delayTenths NOTIFY settingsChanged)
    Q_PROPERTY(bool armed READ armed NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY statusChanged)
    Q_PROPERTY(QString transportText READ transportText NOTIFY statusChanged)
    Q_PROPERTY(QString outputText READ outputText NOTIFY statusChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY statusChanged)
    Q_PROPERTY(double bpm READ bpm NOTIFY statusChanged)
public:
    QObject* transport() const { return model; }
    QObject* toolbar() const { return bar; }
    QObject* leadIn() const { return lead; }
    void setTransport(QObject* o) { if (!ready) model = o; }
    void setToolbar(QObject* o) { if (!ready) bar = o; }
    void setLeadIn(QObject* o) { if (!ready) lead = o; }
    QStringList portNames() const { return names; }
    QStringList portIds() const { return ids; }
    QString portId() const { return saved.id; }
    QString portName() const { return saved.name; }
    int delayTenths() const { return saved.tenths; }
    bool armed() const { return bool(clock); }
    bool busy() const { return mode != Mode::Idle || (clock && (clock->pending() || clock->transmitting())); }
    QString problem() const {
        if (!error.isEmpty()) return error;
        if (!discoveryProblem.isEmpty()) return discoveryProblem;
        if (!saved.id.isEmpty() && !ids.contains(saved.id))
            return "Saved output is offline. Reconnect it or select another port.";
        return {};
    }
    double bpm() const { return tempo; }
    QString transportText() const {
        if (!available()) return "No project clock";
        if (paused(mode)) return "Paused";
        if (recording(mode)) return "Recording";
        return mode == Mode::Playing ? "Playing" : "Stopped";
    }
    QString outputText() const {
        if (!clock) return "Off";
        if (sending) return "Sending";
        if (!available()) return "Waiting";
        return mode != Mode::Idle && !paused(mode) ? "Starting" : "Idle";
    }
    ~ClockService() override { release(); }
    void classBegin() override {}
    void componentComplete() override {
        if (!model || !bar || !lead || thread() != model->thread() || thread() != bar->thread()
            || thread() != lead->thread()
            || !QMetaObject::invokeMethod(model, "init", Qt::DirectConnection)
            || !QMetaObject::invokeMethod(bar, "load", Qt::DirectConnection)
            || !bind(model, "isPlaying", playProp) || !bind(model, "isPaused", pauseProp)
            || !bind(model, "lastPlaybackSeekTime", seekProp)
            || !bind(model, "isRecording", recProp) || !bind(lead, "visible", leadProp)
            || !connect(model, SIGNAL(isPlayingChanged()), this, SLOT(playChanged()), Qt::DirectConnection)
            || !connect(model, SIGNAL(isRecordingChanged()), this, SLOT(recordChanged()), Qt::DirectConnection)
            || !connect(model, SIGNAL(lastPlaybackSeekTimeChanged()), this, SLOT(cursorChanged()), Qt::DirectConnection)
            || !connect(bar, SIGNAL(itemsChanged()), this, SLOT(bindClock()))
            || !connect(bar, SIGNAL(isEnabledChanged()), this, SLOT(bindClock()))) {
            reject("Incompatible Audacity transport models.");
            return;
        }
        ready = true;
        connect(this, &ClockService::statusChanged, this, [this]{ reportedBusy = busy(); });
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this]{ release(); });
        // Device health and UI status only. This timer never drives MIDI.
        health.setInterval(200);
        connect(&health, &QTimer::timeout, this, &ClockService::checkHealth);
        bindClock();
        reload();
        refresh();
    }

    Q_INVOKABLE void refresh() {
        std::string message;
        auto ports = midiPorts(message);
        ids.clear();
        names.clear();
        for (const auto& p : ports) {
            const auto key = QString::fromStdString(p.id);
            if (key.isEmpty() || ids.contains(key)) continue;
            ids.append(key);
            names.append(QString::fromStdString(p.name));
        }
        for (int i = 0; i < names.size(); ++i) {
            if (std::count_if(ports.begin(), ports.end(), [&](const Port& p) {
                    return QString::fromStdString(p.name) == names[i]; }) > 1)
                names[i] += "  [" + ids[i] + "]";
        }
        // A successful rescan must clear the previous discovery warning
        // without discarding a settings, transport or startup error.
        discoveryProblem = QString::fromStdString(message);
        emit portsChanged();
        emit statusChanged();
    }

    Q_INVOKABLE bool apply(const QString& id, int tenths) {
        if (!ready || !configValid) return false;
        if (busy()) return reject("Stop transport and wait for MIDI Stop before applying.");
        const int index = ids.indexOf(id);
        if (index < 0 || tenths < 0 || tenths > 2500) return reject("Choose a valid port and a delay from 0 to 250 ms.");
        const Settings next{id, names[index], tenths};
        const bool running = armed();
        if (running) {
            release();
            if (!arm(next)) return false;
        }
        QSettings settings(settingsPath(), QSettings::IniFormat);
        settings.setValue("General/ConfigVersion", 1);
        settings.setValue("MIDI/DeviceID", next.id);
        settings.setValue("MIDI/DeviceName", next.name);
        settings.setValue("MIDI/DelayTenthsMs", next.tenths);
        settings.sync();
        if (settings.status() != QSettings::NoError) {
            release();
            return reject("Could not save Syncthia.ini. Service stopped.");
        }
        saved = next;
        error.clear();
        emit settingsChanged();
        emit statusChanged();
        return true;
    }
    Q_INVOKABLE bool start() {
        if (armed()) return true;
        if (!ready || !configValid) return false;
        if (busy()) return reject("Stop Audacity before arming the clock.");
        if (saved.id.isEmpty()) return reject("Choose a MIDI output and click Apply first.");
        if (!available()) return reject("Open a project with the time display on the toolbar.");
        return arm(saved);
    }
    Q_INVOKABLE void stop() {
        release();
        if (ready && configValid) error.clear();
        emit statusChanged();
    }
    Q_INVOKABLE bool restart() {
        if (busy()) return reject("Stop Audacity before restarting the service.");
        stop();
        return start();
    }
signals:
    void statusChanged();
    void settingsChanged();
    void portsChanged();

private slots:
    void playChanged() { const auto now = hostNowNs(); transition(now, false); }
    void recordChanged() { const auto now = hostNowNs(); transition(now, true); }
    void cursorChanged() {
        const auto now = hostNowNs();
        if (!onThread() || !clock || mode != Mode::Playing || !model) return;
        const double target = seekProp.read(model).toDouble();
        if (jump.cursor(now, target)) enqueue(EventType::Seek, jump.positionTime(), target);
    }
    void positionChanged() {
        const auto now = hostNowNs();
        if (!onThread() || !clock || mode != Mode::Playing || !timeItem) return;
        const double pos = posProp.read(timeItem).toDouble();
        if (jump.position(now, pos)) enqueue(EventType::Seek, now, pos);
    }
    void tempoChanged() {
        if (!onThread() || !timeItem) return;
        tempo = tempoProp.read(timeItem).toDouble();
        emit statusChanged();
    }
    void bindClock() {
        if (!ready || !bar || !model) return;
        QObject* found = nullptr;
        if (bar->property("isEnabled").toBool()) {
            const auto items = bar->property("items").toList();
            for (const auto& entry : items) {
                auto* item = entry.value<QObject*>();
                if (item && item->metaObject()->indexOfProperty("currentValue") >= 0 &&
                    item->metaObject()->indexOfProperty("tempo") >= 0) {
                    found = item;
                    break;
                }
            }
        }
        if (timeItem && timeItem == found) return;
        if (timeItem) disconnect(timeItem, nullptr, this, nullptr);
        timeItem = nullptr;
        if (found && found->thread() == thread() && bind(found,"currentValue",posProp)
            && bind(found,"tempo",tempoProp)
            && connect(found,SIGNAL(currentValueChanged()),this,SLOT(positionChanged()),Qt::DirectConnection)
            && connect(found,SIGNAL(timeSignatureChanged()),this,SLOT(tempoChanged()),Qt::DirectConnection))
            timeItem = found;
        if (!timeItem && clock && mode != Mode::Idle) post(EventType::Stop, hostNowNs());
        tempo = timeItem ? tempoProp.read(timeItem).toDouble() : 0.0;
        if (!timeItem) mode = Mode::Idle;
        else if (mode == Mode::Idle && !clock) mode = readMode(false);
        emit statusChanged();
    }
private:
    Settings saved;
    QStringList ids, names;
    QString error, discoveryProblem;
    QPointer<QObject> model, bar, lead, timeItem;
    QMetaProperty playProp, pauseProp, recProp, leadProp, posProp, tempoProp, seekProp;
    PlaybackJump jump;
    QTimer health;
    std::unique_ptr<MidiOutput> output;
    std::unique_ptr<Clock> clock;
    double tempo = 0;
    Mode mode = Mode::Idle;
    bool ready = false, sending = false, configValid = false, previousLead = false;
    bool reportedBusy = false;
    std::atomic_bool badSignal{false};
    static bool bind(QObject* obj, const char* key, QMetaProperty& prop) {
        const auto* meta = obj->metaObject();
        prop = meta->property(meta->indexOfProperty(key));
        return prop.isReadable();
    }
    bool available() const { return model && timeItem && tempo > 0 && std::isfinite(tempo); }
    bool onThread() {
        if (QThread::currentThread() == thread()) return true;
        badSignal.store(true);
        return false;
    }
    bool reject(const QString& reason) {
        error = reason;
        emit statusChanged();
        return false;
    }
    void reload() {
        QSettings cfg(settingsPath(), QSettings::IniFormat);
        bool valid = false;
        const int version = cfg.value("General/ConfigVersion",1).toInt();
        const int delay = cfg.value("MIDI/DelayTenthsMs",0).toInt(&valid);
        if (cfg.status() != QSettings::NoError || version != 1 || !valid || delay < 0 || delay > 2500) {
            reject("Invalid Syncthia.ini. Check the file before starting.");
            return;
        }
        saved = {cfg.value("MIDI/DeviceID").toString(), cfg.value("MIDI/DeviceName").toString(), delay};
        configValid = true;
    }
    bool arm(const Settings& config) {
        std::string message;
        auto port = openMidi(config.id.toStdString(), message);
        if (!port) return reject(message.empty() ? QStringLiteral("MIDI output unavailable.") : QString::fromStdString(message));
        auto engine = std::make_unique<Clock>(*port);
        if (!engine->start(config.tenths)) return reject("Could not start the MIDI clock thread.");
        output = std::move(port);
        clock = std::move(engine);
        error.clear();
        health.start();
        emit statusChanged();
        return true;
    }
    void release() {
        health.stop();
        if (clock) clock->shutdown();
        clock.reset();
        output.reset();
        sending = false;
    }
    void checkHealth() {
        if (!clock) return;
        if (badSignal.exchange(false) || clock->failed() || !model || !bar || !lead || (!timeItem && mode != Mode::Idle)) {
            release();
            reject("Clock stopped. Check the project position and MIDI port.");
        } else if (!output->connected()) {
            release();
            refresh();
            reject("MIDI port disconnected. Reconnect and restart.");
        } else if (sending != clock->transmitting() || reportedBusy != busy()) {
            sending = clock->transmitting();
            emit statusChanged();
        }
    }
    Mode readMode(bool recordSignal) {
        const bool rec = recProp.read(model).toBool();
        const bool isPaused = pauseProp.read(model).toBool();
        const bool inLead = rec && lead && leadProp.read(lead).toBool();
        const bool wasLead = previousLead;
        previousLead = inLead;
        if (!rec) return isPaused ? Mode::Paused : playProp.read(model).toBool() ? Mode::Playing : Mode::Idle;
        if (inLead) return isPaused ? Mode::RecordPaused : Mode::Recording;
        // 4.0.2 emits isRecordingChanged for Running <-> Paused even
        // though isRecording stays true. LeadIn -> Running is a separate edge.
        if (wasLead || !recording(mode)) return Mode::Recording;
        if (!recordSignal) return mode;
        return mode == Mode::Recording ? Mode::RecordPaused : Mode::Recording;
    }
    void transition(uint64_t now, bool recordSignal) {
        if (!onThread() || !ready || !model) return;
        const auto before = mode;
        mode = readMode(recordSignal);
        if (before == mode) return;
        if (clock) {
            if (mode == Mode::Idle) post(EventType::Stop, now);
            else if (paused(mode)) post(EventType::Pause, now);
            else if (paused(before)) post(EventType::Resume, now);
            else if (before == Mode::Idle) post(EventType::Start, now);
        }
        emit statusChanged();
    }
    void post(EventType type, uint64_t now) {
        if (type == EventType::Start && !available()) { badSignal.store(true); return; }
        const double pos = timeItem ? posProp.read(timeItem).toDouble() : 0.0;
        if (type == EventType::Start || type == EventType::Resume) jump.start(now, pos);
        enqueue(type, now, pos);
    }
    void enqueue(EventType type, uint64_t now, double pos) {
        if (!clock->push({type, now, pos, tempo})) badSignal.store(true);
    }
};
}
class SyncthiaPlugin final : public QQmlExtensionPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QQmlExtensionInterface_iid)
public:
    void registerTypes(const char* uri) override {
        qmlRegisterType<syncthia::ClockService>(uri, 1, 0, "ClockService");
    }
};

#include "Service.moc"
