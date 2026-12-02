// Slate settings window, Qt 6 Widgets.
//
// Nothing here is themed by hand: Qt takes the style, colours, fonts and icons
// from the desktop, so under Plasma this is a Breeze window like any other KDE
// settings page. The window talks to the daemon only through its own commands
// (`slate start|stop|check-encoder`) and the config file.

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QProcess>
#include <QScrollArea>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QPainter>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QScreen>
#include <cmath>
#include <QPaintEvent>
#include <QRadioButton>
#include <QToolTip>
#include <QCursor>
#include <QGridLayout>
#include <algorithm>
#include <QSlider>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>
#include <QPointer>
#include <QDateTime>
#include <QToolButton>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QVariantMap>
#include <QVersionNumber>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QMenu>
#include <QAction>
#include <QCloseEvent>
#include <QSettings>
#include <QImage>
#include <QPixmap>
#include <QRadioButton>
#include <QButtonGroup>
#include <functional>

namespace {


const int kMinBitrate = 1000, kMaxBitrate = 60000;
const int kMinFps = 10, kMaxFps = 90;
const int kMinQuality = 12, kMaxQuality = 32;

QString homeDir() { return QDir::homePath(); }
// Slate was called UScreen. The first time it runs, the old config folder is copied across, so settings and the
// tablet pairing survive the rename. The old folder is left where it was.
void migrateLegacyConfig() {
    const QDir oldDir(QDir::homePath() + "/.config/uscreen");
    const QString newPath = QDir::homePath() + "/.config/slate";
    if (QDir(newPath).exists() || !oldDir.exists()) return;
    QDir().mkpath(newPath);
    const QStringList names = oldDir.entryList(QDir::Files);
    for (const QString& name : names) QFile::copy(oldDir.filePath(name), newPath + "/" + name);
}

QString configPath() { return homeDir() + "/.config/slate/config.toml"; }
QString pidPath() { return homeDir() + "/.local/share/slate/slate.pid"; }
QString logPath() { return homeDir() + "/.local/share/slate/daemon.log"; }

// The daemon binary: the copy in ~/.local/bin first (what `make install` puts
// there), then the one next to this window, then PATH.
QString findDaemon() {
    const QString local = homeDir() + "/.local/bin/slate";
    if (QFile::exists(local)) return local;
    const QString sibling = QCoreApplication::applicationDirPath() + "/slate";
    if (QFile::exists(sibling)) return sibling;
    return QStandardPaths::findExecutable("slate");
}

// ----- config.toml -----
//
// The file is edited line by line: only the keys this window knows are
// rewritten, and everything else (the per-tablet [tablets.*] profiles, keys
// added by newer versions) is kept exactly as it was.

QVariantMap defaultConfig() {
    QVariantMap m;
    m["encoder"] = QString("h264_nvenc");
    m["fps"] = 60;
    m["bitrate"] = 20000;
    m["width"] = 2960;
    m["height"] = 1848;
    m["quality"] = 18;
    m["stream_scale"] = 1;
    m["pen_only"] = false;
    m["tray_icon"] = QString("system");
    m["position"] = QString("right");
    m["display_rotation"] = QString("landscape");
    m["ten_bit"] = false;
    m["require_token"] = true;
    m["max_tablets"] = 1;
    m["vaapi_device"] = QString();
    m["pointer_handoff"] = true;
    m["auto_resolution"] = true;
    m["video_port"] = 8890;
    m["input_port"] = 8891;
    m["auto_launch_app"] = true;
    return m;
}

QStringList readLines(const QString& path, bool* ok = nullptr) {
    QFile f(path);
    if (ok) *ok = f.exists();
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    QTextStream in(&f);
    in.setEncoding(QStringConverter::Utf8);
    return in.readAll().split('\n');
}

QVariant parseLiteral(QString v) {
    v = v.trimmed();
    if (v == "true") return true;
    if (v == "false") return false;
    if (v.startsWith('"') && v.endsWith('"') && v.size() >= 2) {
        QString s = v.mid(1, v.size() - 2);
        s.replace("\\\"", "\"").replace("\\\\", "\\");
        return s;
    }
    bool ok = false;
    const int n = v.toInt(&ok);
    if (ok) return n;
    return v;
}

QString tomlLiteral(const QVariant& v) {
    if (v.typeId() == QMetaType::Bool) return v.toBool() ? "true" : "false";
    if (v.typeId() == QMetaType::Int) return QString::number(v.toInt());
    QString s = v.toString();
    s.replace("\\", "\\\\").replace("\"", "\\\"");
    return "\"" + s + "\"";
}

QVariantMap loadConfig() {
    QVariantMap cfg = defaultConfig();
    const QVariantMap defaults = cfg;
    bool top = true;
    for (const QString& raw : readLines(configPath())) {
        const QString line = raw.trimmed();
        if (line.startsWith('[')) top = false;
        if (!top || line.isEmpty() || line.startsWith('#')) continue;
        const int eq = line.indexOf('=');
        if (eq < 0) continue;
        const QString key = line.left(eq).trimmed();
        if (!defaults.contains(key)) continue;
        const QVariant v = parseLiteral(line.mid(eq + 1));
        // TOML writes 0 and 1 without a point, so a whole number is a fine double.
        if (defaults[key].typeId() == QMetaType::Double && v.canConvert<double>()) {
            cfg[key] = v.toDouble();
        } else if (v.typeId() == defaults[key].typeId()) {
            // A value of the wrong type is ignored, as the daemon does.
            cfg[key] = v;
        }
    }
    cfg["bitrate"] = qBound(kMinBitrate, cfg["bitrate"].toInt(), kMaxBitrate);
    cfg["fps"] = qBound(kMinFps, cfg["fps"].toInt(), kMaxFps);
    cfg["quality"] = qBound(kMinQuality, cfg["quality"].toInt(), kMaxQuality);
    cfg["stream_scale"] = qBound(1, cfg["stream_scale"].toInt(), 4);
    return cfg;
}

// Keys older versions wrote and this one no longer uses.
const QSet<QString>& retiredKeys() {
    static const QSet<QString> keys = {"wifi_address", "adb_transport", "check_updates"};
    return keys;
}

bool saveConfig(const QVariantMap& cfg, QString* error) {
    QDir().mkpath(QFileInfo(configPath()).absolutePath());
    QStringList lines = readLines(configPath());

    // Top-level keys live above the first [table] header.
    int firstTable = lines.size();
    for (int i = 0; i < lines.size(); ++i) {
        if (lines[i].trimmed().startsWith('[')) {
            firstTable = i;
            break;
        }
    }

    QSet<QString> written;
    int lastTop = -1;
    for (int i = 0; i < firstTable; ++i) {
        const QString t = lines[i].trimmed();
        const int eq = t.indexOf('=');
        if (t.isEmpty() || t.startsWith('#') || eq < 0) continue;
        lastTop = i;
        const QString key = t.left(eq).trimmed();
        if (retiredKeys().contains(key)) {
            lines[i].clear();  // removed in a later version; drop the line
            continue;
        }
        if (cfg.contains(key)) {
            lines[i] = key + " = " + tomlLiteral(cfg[key]);
            written.insert(key);
        }
    }

    QStringList missing;
    for (auto it = cfg.cbegin(); it != cfg.cend(); ++it) {
        if (!written.contains(it.key())) missing << it.key() + " = " + tomlLiteral(it.value());
    }
    if (!missing.isEmpty()) {
        for (int i = 0; i < missing.size(); ++i) lines.insert(lastTop + 1 + i, missing[i]);
    }

    // QSaveFile writes beside the target and renames it into place, so a
    // crash mid-write never leaves a half-written config behind.
    QSaveFile f(configPath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (error) *error = "Cannot write " + configPath() + ": " + f.errorString();
        return false;
    }
    QTextStream out(&f);
    out.setEncoding(QStringConverter::Utf8);
    out << lines.join('\n');
    if (!lines.isEmpty() && !lines.last().isEmpty()) out << '\n';
    if (!f.commit()) {
        if (error) *error = "Cannot replace " + configPath() + ": " + f.errorString();
        return false;
    }
    return true;
}

// ----- daemon status -----

struct Status {
    bool daemonRunning = false;
    qint64 daemonPid = 0;
    bool tabletConnected = false;
    QString tabletModel;
    int evdiCount = -1;  // -1: the evdi module is not loaded
    bool ffmpegOk = false;
    bool adbOk = false;
    bool autostart = false;
    QString tabletSerial;
    int tabletWidth = 0;   // the tablet's own screen, when it is connected
    int tabletHeight = 0;
};

QString runCapture(const QString& program, const QStringList& args, int msecs = 3000);

// The tablet's own screen size, from `adb shell wm size`. Read once per
// tablet; an empty size is not remembered, so a later poll tries again.
QSize tabletSize(const QString& serial) {
    static QHash<QString, QSize> known;
    static QHash<QString, qint64> lastTry;
    if (known.contains(serial)) return known.value(serial);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (lastTry.contains(serial) && now - lastTry.value(serial) < 30000) return {};
    lastTry.insert(serial, now);
    const QString out = runCapture("adb", {"-s", serial, "shell", "wm", "size"});
    const QRegularExpression re(QStringLiteral("(\\d+)x(\\d+)"));
    const QRegularExpressionMatch m = re.match(out);
    if (!m.hasMatch()) return {};
    const QSize size(m.captured(1).toInt(), m.captured(2).toInt());
    known.insert(serial, size);
    return size;
}

// The reason in plain words, with what to do next, instead of raw output.
QString friendlyError(const QString& reason) {
    if (reason.contains("Unknown encoder")) {
        return "This ffmpeg does not have that encoder. Choose another one.";
    }
    if (reason.contains("No such file") || reason.contains("not found")) {
        return "ffmpeg was not found. Install it, then try again.";
    }
    if (reason.contains("Permission denied") || reason.contains("/dev/dri")) {
        return "The graphics device is not accessible to this user. Check that you are in the video and render groups.";
    }
    return reason.section('\n', 0, 0).trimmed();
}

QString runCapture(const QString& program, const QStringList& args, int msecs) {
    QProcess p;
    p.start(program, args);
    if (!p.waitForFinished(msecs)) {
        p.kill();
        return {};
    }
    return QString::fromUtf8(p.readAllStandardOutput());
}

Status pollStatus() {
    Status s;
    bool ok = false;
    const QStringList evdi = readLines("/sys/devices/evdi/count", &ok);
    if (ok && !evdi.isEmpty()) s.evdiCount = evdi.first().trimmed().toInt();

    s.ffmpegOk = !QStandardPaths::findExecutable("ffmpeg").isEmpty();
    s.adbOk = !QStandardPaths::findExecutable("adb").isEmpty();
    s.autostart = runCapture("systemctl", {"--user", "is-enabled", "slate.service"}).trimmed() == "enabled";

    const QStringList pidLines = readLines(pidPath());
    if (!pidLines.isEmpty()) {
        const qint64 pid = pidLines.first().trimmed().toLongLong();
        if (pid > 0 && QFile::exists(QString("/proc/%1").arg(pid))) {
            s.daemonRunning = true;
            s.daemonPid = pid;
        }
    }

    // `adb devices` rather than `adb get-state`: the latter fails once two
    // devices are reachable, which is normal with adb tcpip in use.
    const QStringList rows = runCapture("adb", {"devices", "-l"}).split('\n');
    QString chosen;
    for (int i = 1; i < rows.size(); ++i) {
        const QStringList cols = rows[i].simplified().split(' ');
        if (cols.size() < 2 || cols[1] != "device") continue;
        // Prefer the USB entry (no colon in the serial), like the daemon does.
        if (chosen.isEmpty() || !cols[0].contains(':')) chosen = rows[i];
    }
    if (!chosen.isEmpty()) {
        s.tabletConnected = true;
        for (const QString& tok : chosen.simplified().split(' ')) {
            if (tok.startsWith("model:")) s.tabletModel = tok.mid(6).replace('_', ' ');
        }
        s.tabletSerial = chosen.simplified().split(' ').first();
        const QSize size = tabletSize(s.tabletSerial);
        s.tabletWidth = size.width();
        s.tabletHeight = size.height();
    }
    return s;
}

// Starts the daemon detached, its output going to the log file.
void startDaemon(QString* error) {
    const QString bin = findDaemon();
    if (bin.isEmpty()) {
        *error = "slate binary not found — run `make install`";
        return;
    }
    QDir().mkpath(QFileInfo(logPath()).absolutePath());
    QProcess::startDetached("/bin/sh", {"-c", "exec \"$0\" start >> \"$1\" 2>&1", bin, logPath()});
}

void stopDaemon() {
    const QString bin = findDaemon();
    if (!bin.isEmpty()) QProcess::execute(bin, {"stop"});
}


const QStringList kEncoders = {"h264_nvenc", "hevc_nvenc", "h264_vaapi", "hevc_vaapi", "libx264", "libopenh264"};

QString encoderLabel(const QString& e) {
    if (e == "h264_nvenc") return "NVIDIA H.264 (NVENC)";
    if (e == "hevc_nvenc") return "NVIDIA HEVC (NVENC)";
    if (e == "h264_vaapi" || e == "vaapih264enc") return "Intel / AMD H.264 (VAAPI)";
    if (e == "hevc_vaapi") return "Intel / AMD HEVC (VAAPI)";
    if (e == "libx264") return "CPU H.264 (libx264)";
    if (e == "libopenh264") return "CPU H.264 (OpenH264)";
    return e;
}

// One line on what each encoder is. It is the tooltip of its entry and of the hint beside the list.
QString encoderNote(const QString& e) {
    if (e == "h264_nvenc") return "NVIDIA graphics card. H.264 works on every tablet.";
    if (e == "hevc_nvenc") return "NVIDIA graphics card. HEVC gives smaller streams at the same quality, and can do 10-bit.";
    if (e == "h264_vaapi" || e == "vaapih264enc") return "Intel or AMD graphics. H.264 works on every tablet.";
    if (e == "hevc_vaapi") return "Intel or AMD graphics. HEVC gives smaller streams at the same quality, and can do 10-bit.";
    if (e == "libx264") return "Processor only, no graphics card needed. Uses much more processor time.";
    if (e == "libopenh264") return "Processor only, no graphics card needed. A fallback when no other encoder works.";
    return QString();
}

// The environment the daemon runs in (its systemd unit), so a probe sees the
// same ffmpeg the daemon uses. Falls back to this program's environment.
QProcessEnvironment daemonEnvironment() {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString unit = runCapture("systemctl", {"--user", "show", "slate.service", "-p", "Environment", "--value"});
    for (const QString& pair : unit.simplified().split(' ')) {
        const int eq = pair.indexOf('=');
        if (eq > 0) env.insert(pair.left(eq), pair.mid(eq + 1));
    }
    return env;
}

// Runs the daemon's own encoder probe. `done` gets the verdict and the reason.
void probeEncoder(QObject* parent, const QString& encoder, const QString& vaapi,
                  std::function<void(bool, QString)> done) {
    const QString bin = findDaemon();
    if (bin.isEmpty()) {
        done(false, "slate binary not found — run `make install`");
        return;
    }
    auto* probe = new QProcess(parent);
    probe->setProcessEnvironment(daemonEnvironment());
    QObject::connect(probe, &QProcess::finished, parent,
                     [probe, done](int code, QProcess::ExitStatus) {
                         const QString reason = QString::fromUtf8(probe->readAllStandardError()).trimmed();
                         probe->deleteLater();
                         done(code == 0, reason.isEmpty() ? QString("the check failed") : friendlyError(reason));
                     });
    probe->start(bin, {"check-encoder", "--vaapi-device", vaapi, "--", encoder});
    QTimer::singleShot(45000, probe, [probe] {
        if (probe->state() != QProcess::NotRunning) probe->kill();
    });
}

// Tray pictures, built into the program (see CMakeLists.txt).
QImage embeddedIcon(const char* name) {
    QFile f(QStringLiteral(":/icons/") + QLatin1String(name));
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray data = f.readAll();
    return QImage(reinterpret_cast<const uchar*>(data.constData()), 64, 64, 64 * 4, QImage::Format_RGBA8888).copy();
}

// The tray icon for a style. System uses the themed symbolic icon, which the
// desktop recolours to match its panel; the others are fixed pictures.
QIcon trayIconFor(const QString& style) {
    auto picture = [](const char* name) { return QIcon(QPixmap::fromImage(embeddedIcon(name))); };
    if (style == "dark") return picture("slate-mono-dark-64.rgba");
    if (style == "light") return picture("slate-mono-light-64.rgba");
    if (style == "original") return QIcon::fromTheme("slate", picture("slate-64.rgba"));
    const QIcon themed = QIcon::fromTheme("slate-symbolic");
    return themed.isNull() ? picture("slate-mono-dark-64.rgba") : themed;
}

// The program's icon: the installed theme icon, or the built-in picture.
QIcon appIcon() {
    const QIcon themed = QIcon::fromTheme("slate");
    return themed.isNull() ? QIcon(QPixmap::fromImage(embeddedIcon("slate-64.rgba"))) : themed;
}

// The view colour of the active KDE colour scheme (white in light, dark in dark).
QColor kdeViewColor(const QPalette& fallback) {
    // Read the [Colors:View] section by hand: its name has a colon in it.
    bool inView = false;
    for (const QString& raw : readLines(homeDir() + "/.config/kdeglobals")) {
        const QString line = raw.trimmed();
        if (line.startsWith('[')) {
            inView = line == "[Colors:View]";
        } else if (inView && line.startsWith("BackgroundNormal=")) {
            const QStringList rgb = line.mid(17).split(',');
            if (rgb.size() == 3) return QColor(rgb[0].toInt(), rgb[1].toInt(), rgb[2].toInt());
        }
    }
    return fallback.color(QPalette::Base);
}

// Window and tray preferences belong to this program, not to the daemon, which
// rewrites the config file without knowing about them.
QSettings uiSettings() { return QSettings(QStringLiteral("slate"), QStringLiteral("slate-gui")); }

}  // namespace

// ----- window -----

// One enabled screen as KScreen reports it: its own pixel size, its scale, and whether it is the built-in panel.
struct ScreenGeometry {
    QString name;      // the output's name, such as eDP-1
    QSizeF size;
    double scale = 0;  // 0 when unknown
    QSizeF mm;         // the physical size, empty when unknown
    QPointF pos;       // where KDE has the screen, in logical pixels
    bool panel = false;

    // The screen's size on the desktop, in logical pixels.
    QSizeF logicalSize() const {
        const double s = scale > 0 ? scale : 1.0;
        return QSizeF(size.width() / s, size.height() / s);
    }

    // The part of the desktop the screen covers, in logical pixels.
    QRectF logicalRect() const { return QRectF(pos, logicalSize()); }

    // The screen's real size in millimetres. Without KScreen's figure, its logical size at 96 dpi.
    QSizeF physicalMM() const {
        if (!mm.isEmpty()) return mm;
        const QSizeF logical = logicalSize();
        return QSizeF(logical.width() / 96 * 25.4, logical.height() / 96 * 25.4);
    }
};

// The enabled screens, from kscreen-doctor's JSON. The built-in panel is the eDP, LVDS or DSI output.
QList<ScreenGeometry> parseScreens(const QByteArray& json) {
    QList<ScreenGeometry> screens;
    const QJsonArray outputs = QJsonDocument::fromJson(json).object().value("outputs").toArray();
    for (const QJsonValue& value : outputs) {
        const QJsonObject output = value.toObject();
        const QString name = output.value("name").toString();
        const QJsonObject size = output.value("size").toObject();
        if (!output.value("enabled").toBool() || size.value("width").toInt() <= 0) continue;
        ScreenGeometry screen;
        screen.size = QSizeF(size.value("width").toInt(), size.value("height").toInt());
        screen.scale = output.value("scale").toDouble(0);
        const QJsonObject mm = output.value("sizeMM").toObject();
        screen.mm = QSizeF(mm.value("width").toInt(), mm.value("height").toInt());
        screen.name = name;
        const QJsonObject where = output.value("pos").toObject();
        screen.pos = QPointF(where.value("x").toDouble(), where.value("y").toDouble());
        screen.panel = name.startsWith("eDP") || name.startsWith("LVDS") || name.startsWith("DSI");
        screens << screen;
    }
    return screens;
}

// The scale that suits a screen's density, in percent: its dpi over 96, in steps of 25%. 0 when unknown.
int recommendedPercent(const QSizeF& pixels, const QSizeF& mm) {
    if (mm.width() <= 0 || pixels.width() <= 0) return 0;
    const double dpi = pixels.width() / (mm.width() / 25.4);
    return std::max(100, qRound(dpi / 96.0 * 4) * 25);
}

// The name KDE shows for the tablet: its EDID maker and model.
const char* const kTabletName = "SLE Slate";

// The three facts a screen is known by: its diagonal in inches, its resolution and its scale.
QString screenInfo(const ScreenGeometry& screen) {
    const QSizeF mm = screen.physicalMM();
    const double inches = std::hypot(mm.width(), mm.height()) / 25.4;
    const int percent = screen.scale > 0 ? qRound(screen.scale * 100) : 100;
    return QString::fromUtf8("%1″ · %2 × %3 · %4%")
        .arg(inches, 0, 'f', 1)
        .arg(qRound(screen.size.width()))
        .arg(qRound(screen.size.height()))
        .arg(percent);
}

// Where each enabled screen sits now, as KDE has placed it, each at its real size. Read only: moving screens is
// KDE's job, so this shows the result and nothing else. It is read again when the settings open or change.
class ScreenPreview : public QWidget {
    Q_OBJECT

public:
    explicit ScreenPreview(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumWidth(200);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFixedHeight(kHeight);
        setToolTip("Where the screens sit in KDE's display settings. Change them there.");
        refresh(QSize());
    }

    // Reads the screens again, in the background, so the window never waits on kscreen-doctor. The tablet is the
    // screen whose size is the tablet's pixel size. A request that comes during a read is run when that read ends.
    void refresh(const QSize& tablet) {
        tabletPixels_ = tablet;
        if (probe_) {
            again_ = true;
            return;
        }
        QProcess* run = new QProcess(this);
        probe_ = run;
        // A failed start can be followed by finished, so the first of the two ends the read and the second is ignored.
        auto done = [this](QProcess* ended, const QByteArray& json) {
            if (probe_ != ended) return;
            probe_ = nullptr;
            screens_ = parseScreens(json);
            ended->deleteLater();
            update();
            if (again_) {
                again_ = false;
                refresh(tabletPixels_);
            }
        };
        connect(run, &QProcess::finished, this, [run, done](int, QProcess::ExitStatus) {
            done(run, run->readAllStandardOutput());
        });
        connect(run, &QProcess::errorOccurred, this, [run, done](QProcess::ProcessError) {
            done(run, QByteArray());
        });
        run->start("kscreen-doctor", {"-j"});
        // A hung kscreen-doctor is stopped after 3 s, which ends the read through the finished signal.
        QPointer<QProcess> guard(run);
        QTimer::singleShot(3000, this, [guard] {
            if (guard && guard->state() != QProcess::NotRunning) guard->kill();
        });
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().alternateBase());
        painter.drawRect(rect());

        if (screens_.isEmpty()) {
            painter.setPen(palette().placeholderText().color());
            painter.drawText(rect(), Qt::AlignCenter, "No screens found.");
            return;
        }

        // Each screen at its real size, in millimetres. KDE's places are logical pixels, so they become millimetres
        // with the built-in screen's density, the desktop's own reference. Two screens that touch in logical pixels
        // can differ in density, so the converted places may leave a gap between them. A screen that touches a placed
        // one is set flush against that edge instead, and its offset along the edge is taken in its own density.
        const double lpm = logicalPerMM();
        QList<QRectF> real;
        QRectF bounds;
        for (int i = 0; i < screens_.size(); ++i) {
            const ScreenGeometry& screen = screens_[i];
            QRectF r(screen.pos / lpm, screen.physicalMM());
            const QRectF logical = screen.logicalRect();
            for (int j = 0; j < i; ++j) {
                const ScreenGeometry& other = screens_[j];
                const QRectF otherLogical = other.logicalRect();
                const QRectF& p = real[j];
                const double otherMM = other.physicalMM().width() / std::max(1.0, otherLogical.width());
                bool horizontal = false;
                if (std::abs(logical.right() - otherLogical.left()) < 1) {
                    r.moveLeft(p.left() - r.width());
                    horizontal = true;
                } else if (std::abs(logical.left() - otherLogical.right()) < 1) {
                    r.moveLeft(p.right());
                    horizontal = true;
                } else if (std::abs(logical.bottom() - otherLogical.top()) < 1) {
                    r.moveTop(p.top() - r.height());
                } else if (std::abs(logical.top() - otherLogical.bottom()) < 1) {
                    r.moveTop(p.bottom());
                } else {
                    continue;
                }
                // Along the shared edge, the offset is measured in the other screen's density.
                if (horizontal) {
                    r.moveTop(p.top() + (logical.top() - otherLogical.top()) * otherMM);
                } else {
                    r.moveLeft(p.left() + (logical.left() - otherLogical.left()) * otherMM);
                }
                break;
            }
            real << r;
            bounds = bounds.isNull() ? r : bounds.united(r);
        }

        // All of them fitted to the widget and centred.
        // Edge to edge sideways, so the screens can use the full width; a small margin above and below.
        const QRectF area = rect().adjusted(0, 8, 0, -8);
        const double fit = std::min(area.width() / std::max(1.0, bounds.width()),
                                    area.height() / std::max(1.0, bounds.height()));
        const QPointF origin = area.center() - fit * bounds.center();

        int tabletNumber = 0;
        for (int i = 0; i < screens_.size(); ++i) {
            const ScreenGeometry& screen = screens_[i];
            const QRectF r(origin + fit * real[i].topLeft(), fit * real[i].size());
            const bool tablet = !screen.panel && tabletPixels_.isValid() && screen.size == QSizeF(tabletPixels_);
            // The tablets are named as the host names them in their EDID: "SLE Slate 1", "SLE Slate 2", ...
            if (tablet) ++tabletNumber;
            const QString name = screen.panel ? "Built-in Screen"
                                 : tablet     ? QString("%1 %2").arg(kTabletName).arg(tabletNumber)
                                              : screen.name;
            drawMonitor(painter, r, tablet, screen.panel ? 1 : 2, name, screenInfo(screen));
        }
    }

private:
    static constexpr int kHeight = 120;

    QList<ScreenGeometry> screens_;
    QSize tabletPixels_;
    QProcess* probe_ = nullptr;  // the read in progress, if any
    bool again_ = false;         // a refresh came in during a read

    // Logical pixels per millimetre on the built-in screen; 96 dpi when there is no built-in screen.
    double logicalPerMM() const {
        for (const ScreenGeometry& screen : screens_) {
            if (screen.panel) return screen.logicalSize().width() / screen.physicalMM().width();
        }
        return 96.0 / 25.4;
    }

    // One monitor: a tinted face (the tablet is blue), a coloured bar along the bottom, a numbered badge, its name,
    // and its info line.
    void drawMonitor(QPainter& p, const QRectF& r, bool selected, int number, const QString& name,
                     const QString& info) const {
        const QPalette pal = palette();
        const QColor accent = QColor("#3daee9");
        QColor face = selected ? accent : pal.base().color();
        if (selected) face.setAlpha(45);
        p.setPen(QPen(selected ? accent : pal.mid().color(), selected ? 1.5 : 1));
        p.setBrush(face);
        p.drawRect(r);

        p.setPen(Qt::NoPen);
        p.setBrush(selected ? accent : QColor("#7f8c8d"));
        p.drawRect(QRectF(r.left() + 1, r.bottom() - 5, r.width() - 2, 4));

        const QRectF badge(r.left() + 7, r.top() + 7, 20, 20);
        p.setBrush(number == 1 ? QColor("#3daee9") : QColor("#8e44ad"));
        p.drawEllipse(badge);
        QFont bold = p.font();
        bold.setBold(true);
        p.setFont(bold);
        p.setPen(Qt::white);
        p.drawText(badge, Qt::AlignCenter, QString::number(number));

        // The name and the info line, centred. When the info does not fit the box it breaks at its separators,
        // so a narrow screen shows size, resolution and scale on their own lines instead of cutting them off.
        p.setPen(pal.text().color());
        QFont plain = p.font();
        plain.setBold(false);
        const QFontMetrics plainMetrics(plain);
        const QStringList lines = plainMetrics.horizontalAdvance(info) <= r.width() - 8 ? QStringList{info}
                                                                                       : info.split(" · ");
        const double lineHeight = 16;
        const double total = 18 + lineHeight * lines.size();
        double y = r.center().y() - total / 2;
        p.drawText(QRectF(r.left() + 4, y, r.width() - 8, 18), Qt::AlignHCenter | Qt::AlignVCenter | Qt::TextWordWrap,
                   name);
        p.setFont(plain);
        y += 18;
        for (const QString& line : lines) {
            p.drawText(QRectF(r.left() + 4, y, r.width() - 8, lineHeight), Qt::AlignHCenter | Qt::AlignVCenter, line);
            y += lineHeight;
        }
    }
};

// A tooltip text that wraps at a set width, like KDE's tooltips.
QString wrappedTip(const QString& text) {
    return QString("<table width=\"260\"><tr><td>%1</td></tr></table>").arg(text.toHtmlEscaped().replace(QLatin1Char('\n'), QLatin1String("<br>")));
}


class SettingsWindow : public QWidget {
    Q_OBJECT

public:
    SettingsWindow() {
        setWindowTitle("Slate");
        // The window is sized for its content; it does not maximize.
        setWindowFlag(Qt::WindowMaximizeButtonHint, false);
        setWindowIcon(appIcon());
        // Small, like the original window: about 400 px wide, and not forced larger.
        // A fixed size: the window does not resize. Its content scrolls instead.
        setFixedSize(640, 700);

        migrateLegacyConfig();
        cfg_ = loadConfig();
        saved_ = cfg_;
        buildUi();
        // Graphics-tablet mode has no control any more, so a pen_only left in the file would hold the daemon in it
        // with nothing here to change that. Clear it on disk.
        if (cfg_["pen_only"].toBool()) {
            cfg_["pen_only"] = false;
            saved_["pen_only"] = false;
            QString err;
            if (!saveConfig(saved_, &err)) setMessage(err);
        }
        setupTray();
        findRecommendedEncoder();
        syncWidgets();
        refreshStatus();
        updateDirty();

        pollTimer_ = new QTimer(this);
        connect(pollTimer_, &QTimer::timeout, this, &SettingsWindow::refreshStatus);
        pollTimer_->start(2000);

    }

private:
    QVariantMap cfg_, saved_;
    Status status_;
    bool busy_ = false;
    QString recommended_;  // filled in by findRecommendedEncoder()
    QTimer* pollTimer_ = nullptr;

    // Step 1: setup checklist.
    QPushButton* setupButton_ = nullptr;
    // Header and messages.
    QLabel* message_ = nullptr;
    // Step 2: mode.
    // Step 3: connection.
    QSpinBox* tablets_ = nullptr;
    // Step 4: screen.
    ScreenPreview* position_ = nullptr;
    // Step 5: video.
    QComboBox* encoder_ = nullptr;
    QToolButton* encoderHint_ = nullptr;
    QCheckBox* tenBit_ = nullptr;
    // Step 6: start and behaviour.
    QPushButton* startStop_ = nullptr;
    QCheckBox* autostart_ = nullptr;
    QCheckBox* autoLaunch_ = nullptr;
    QCheckBox* pointer_ = nullptr;
    // Appearance.
    QComboBox* trayStyle_ = nullptr;
    QSystemTrayIcon* trayIcon_ = nullptr;
    QMenu* trayMenu_ = nullptr;
    QAction* trayStart_ = nullptr;
    // Advanced.
    QFormLayout* videoForm_ = nullptr;
    QCheckBox* token_ = nullptr;
    // Responsive layout: sections in order, placed in one or two columns.
    QList<QWidget*> sections_;
    QWidget* leftHost_ = nullptr;
    QWidget* rightHost_ = nullptr;
    QVBoxLayout* leftCol_ = nullptr;
    QVBoxLayout* rightCol_ = nullptr;
    QWidget* setupDetails_ = nullptr;
    // Theme-dependent surfaces, reapplied by applyThemeColours().
    QScrollArea* scroll_ = nullptr;
    QWidget* content_ = nullptr;
    QFrame* headerRule_ = nullptr;
    QList<QFrame*> sectionRules_;
    // Groups that only apply when streaming (not in graphics-tablet mode).
    // Footer and toggles.
    QPushButton* apply_ = nullptr;
    QLabel* toolWarning_ = nullptr;

    static QLabel* hint(const QString& text) {
        auto* l = new QLabel(text);
        l->setWordWrap(true);
        // The palette's placeholder role is the secondary text colour on
        // every Plasma scheme, which is what a hint should look like.
        QFont f = l->font();
        f.setPointSizeF(f.pointSizeF() * 0.9);
        l->setFont(f);
        l->setForegroundRole(QPalette::Text);
        return l;
    }

    // A row of controls. Info buttons go to the far right, so they line up in
    // one column down the form, as KDE's ⓘ buttons do.
    static QWidget* row(QWidget* a, QWidget* b = nullptr, QWidget* c = nullptr, QWidget* d = nullptr) {
        auto* w = new QWidget;
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(10);
        QList<QWidget*> infos;
        for (QWidget* item : {a, b, c, d}) {
            if (!item) continue;
            if (qobject_cast<QToolButton*>(item)) {
                infos << item;
            } else {
                h->addWidget(item);
            }
        }
        h->addStretch(1);
        for (QWidget* info : infos) h->addWidget(info);
        // The field keeps its width and the ⓘ sits just after it, not at the
        // edge of the window, as in KDE.
        w->setFixedWidth(kFieldWidth + (infos.isEmpty() ? 0 : 32));
        return w;
    }

    // ⓘ: the explanation is its tooltip, and a click shows it too.
    static QToolButton* infoButton(const QString& text) {
        auto* button = new QToolButton;
        button->setAutoRaise(true);
        // help-about is the rounded, outlined "i" that KDE uses for information.
        button->setIcon(QIcon::fromTheme("help-about", QIcon::fromTheme("dialog-information")));
        if (button->icon().isNull()) button->setText(QStringLiteral("\u24D8"));
        // The circled i at a readable size, with no frame around it.
        button->setIconSize(QSize(18, 18));
        button->setFixedSize(24, 24);
        button->setToolTip(wrappedTip(text));
        button->setAccessibleName("More information");
        QObject::connect(button, &QToolButton::clicked, button,
                         [button] { QToolTip::showText(QCursor::pos(), button->toolTip(), button); });
        return button;
    }

    // A flat section: no frame and no title of its own. The heading is a
    // left-aligned label, bold on its own so nothing inside inherits the bold.
    static QGroupBox* flatSection() {
        auto* box = new QGroupBox;
        box->setFlat(true);
        return box;
    }

    static QLabel* sectionHeading(const QString& title) {
        auto* heading = new QLabel(title);
        QFont f = heading->font();
        f.setBold(true);
        heading->setFont(f);
        heading->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        return heading;
    }

    // Every row uses the same label and field widths, so the labels, the
    // controls and the ⓘ buttons line up down the whole window, as in KDE.
    static constexpr int kLabelWidth = 190;
    static constexpr int kFieldWidth = 245;

    static QLabel* fieldLabel(const QString& text) {
        auto* label = new QLabel(text);
        label->setFixedWidth(kLabelWidth);
        label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        return label;
    }

    static void styleForm(QFormLayout* form) {
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
        form->setVerticalSpacing(8);
        form->setHorizontalSpacing(14);
    }

    QGroupBox* section(QFormLayout*& form) {
        auto* box = flatSection();
        form = new QFormLayout(box);
        styleForm(form);
        return box;
    }

    void buildUi() {
        auto* root = new QVBoxLayout(this);
        // No side margin here: the settings area runs edge to edge. The header,
        // checklist and footer take their own side margins.
        root->setContentsMargins(0, 8, 0, 0);
        root->setSpacing(6);

        // Everything above the footer scrolls, so a short window squeezes
        // nothing; Apply and Start stay in view.
        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* content = new QWidget;
        content_ = content;
        scroll_ = scroll;
        // The settings sit on the base colour, a step lighter than the header.
        content->setAutoFillBackground(true);
        scroll->viewport()->setAutoFillBackground(true);
        applyThemeColours();
        // The window has a fixed width, so the content fills it and the screen preview reaches both edges.
        scroll->setWidget(content);
        auto* body = new QVBoxLayout(content);
        // No side margin here: each section pads itself, so the screen preview can run edge to edge.
        body->setContentsMargins(0, 8, 0, 8);
        body->setSpacing(6);

        auto* columns = new QWidget;
        auto* hb = new QHBoxLayout(columns);
        hb->setContentsMargins(0, 0, 0, 0);
        leftHost_ = new QWidget;
        leftCol_ = new QVBoxLayout(leftHost_);
        leftCol_->setContentsMargins(0, 0, 0, 0);
        rightHost_ = new QWidget;
        rightCol_ = new QVBoxLayout(rightHost_);
        rightCol_->setContentsMargins(0, 0, 0, 0);
        hb->addWidget(leftHost_, 1);
        hb->addWidget(rightHost_, 1);
        columns->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);

        // ----- Checklist: what must be in place before streaming -----
        setupDetails_ = new QWidget;
        // Only the virtual-display setup action lives here, and only while it is needed. The state of every
        // requirement is on the Start button.
        auto* detailsV = new QHBoxLayout(setupDetails_);
        detailsV->setContentsMargins(10, 0, 10, 0);
        detailsV->setSpacing(8);
        detailsV->addStretch(1);
        setupButton_ = new QPushButton("Set up virtual display…");
        setupButton_->setIcon(QIcon::fromTheme("system-run"));
        detailsV->addWidget(setupButton_);
        connect(setupButton_, &QPushButton::clicked, this, &SettingsWindow::runSystemSetup);
        // The header and the checklist stay in view; only what is below them scrolls.
        root->addWidget(setupDetails_);
        auto* headerRule = new QFrame;
        headerRule->setFrameShape(QFrame::HLine);
        headerRule->setFrameShadow(QFrame::Plain);
        headerRule_ = headerRule;
        applyThemeColours();
        root->addWidget(headerRule);
        root->addWidget(scroll, 1);
        body->addWidget(columns);


        // ----- Tablets -----
        QFormLayout* conn;
        auto* connBox = section(conn);
        tablets_ = new QSpinBox;
        tablets_->setRange(1, 4);
        tablets_->setFixedWidth(kFieldWidth);
        connect(tablets_, &QSpinBox::valueChanged, this, [this](int v) {
            cfg_["max_tablets"] = v;
            updateDirty();
        });
        conn->addRow(fieldLabel("Android device(s) at once:"), row(tablets_, infoButton(
                         "Each tablet becomes its own screen. More than one needs that many EVDI devices "
                         "(see slate doctor).")));
        sections_ << connBox;

        // ----- Screen (streaming only) -----
        QFormLayout* screen;
        auto* screenBox = section(screen);
        position_ = new ScreenPreview;
        // The preview spans the section's width, as KDE's panel does.
        screen->addRow(position_);

        // KDE's display settings, where the screens are placed and scaled.
        auto* displayButton = new QPushButton("Display Configuration");
        displayButton->setToolTip("Opens KDE's display settings, where the virtual screen can be scaled and placed.");
        connect(displayButton, &QPushButton::clicked, this, &SettingsWindow::openDisplaySettings);
        // This section has no side padding, so its label is widened by the padding the others have: the colons line up.
        auto* moreLabel = fieldLabel("More settings:");
        moreLabel->setFixedWidth(kLabelWidth + 18);
        screen->addRow(moreLabel, row(displayButton));

        sections_ << screenBox;
        // The screens come first, then how many devices at once.
        sections_.removeOne(screenBox);
        sections_.insert(sections_.indexOf(connBox), screenBox);

        // ----- Video (streaming only) -----
        QFormLayout* video;
        auto* videoBox = section(video);
        videoForm_ = video;
        encoder_ = new QComboBox;
        encoder_->setFixedWidth(kFieldWidth);
        for (const QString& e : kEncoders) {
            encoder_->addItem(encoderLabel(e), e);
            encoder_->setItemData(encoder_->count() - 1, encoderNote(e), Qt::ToolTipRole);
        }
        connect(encoder_, &QComboBox::currentIndexChanged, this, [this](int) {
            cfg_["encoder"] = encoder_->currentData().toString();
            updateDirty();
        });
        encoderHint_ = infoButton("");
        video->addRow(fieldLabel("Encoder:"), row(encoder_, encoderHint_));

        tenBit_ = new QCheckBox("10-bit (HEVC Main10)");
        connect(tenBit_, &QCheckBox::toggled, this, [this](bool on) { cfg_["ten_bit"] = on; updateDirty(); });
        video->addRow(fieldLabel("Colour depth:"), tenBit_);
        sections_ << videoBox;

        // ----- Start -----
        QFormLayout* start;
        auto* startBox = section(start);
        startStop_ = new QPushButton;
        connect(startStop_, &QPushButton::clicked, this, &SettingsWindow::toggleDaemon);
        // Wide enough for the longer label, so the button keeps its size when it switches.
        {
            const QFontMetrics fm(startStop_->font());
            const int text = std::max({fm.horizontalAdvance("Start streaming"), fm.horizontalAdvance("Stop streaming"),
                                       fm.horizontalAdvance("Waiting for connection"), fm.horizontalAdvance("Tools missing")});
            startStop_->setMinimumWidth(text + 48);
        }
        autoLaunch_ = new QCheckBox("Open app on the tablet");
        pointer_ = new QCheckBox("Keep cursor where pen lifted");
        pointer_->setToolTip("Off: the pen and touch only drive the tablet's screen, and the mouse cursor "
                             "stays wherever it was.");
        autostart_ = new QCheckBox("Start with the desktop");
        autostart_->setToolTip("Plugging in the tablet is then enough to start streaming.");
        connect(autoLaunch_, &QCheckBox::toggled, this, [this](bool on) { cfg_["auto_launch_app"] = on; updateDirty(); });
        connect(pointer_, &QCheckBox::toggled, this, [this](bool on) { cfg_["pointer_handoff"] = on; updateDirty(); });
        connect(autostart_, &QCheckBox::clicked, this, &SettingsWindow::setAutostart);
        token_ = new QCheckBox("Require session token");
        connect(token_, &QCheckBox::toggled, this, [this](bool on) { cfg_["require_token"] = on; updateDirty(); });
        auto* behaviour = new QWidget;
        auto* bv = new QVBoxLayout(behaviour);
        bv->setContentsMargins(0, 0, 0, 0);
        bv->addWidget(autoLaunch_);
        bv->addWidget(pointer_);
        bv->addWidget(autostart_);
        bv->addWidget(row(token_, infoButton(
            "Off only for an app older than 1.1.0. Without it any local process can read the "
            "screen and inject input.")));
        start->addRow(fieldLabel("When streaming:"), behaviour);
        sections_ << startBox;

        // ----- Appearance -----
        QFormLayout* look;
        auto* lookBox = section(look);
        trayStyle_ = new QComboBox;
        trayStyle_->setFixedWidth(kFieldWidth);
        trayStyle_->addItem("Match the desktop", "system");
        trayStyle_->addItem("Dark monochrome (light panels)", "dark");
        trayStyle_->addItem("Light monochrome (dark panels)", "light");
        trayStyle_->addItem("Original colour logo", "original");
        trayStyle_->addItem("No tray icon", "none");
        if (!QSystemTrayIcon::isSystemTrayAvailable()) {
            trayStyle_->setToolTip("This desktop has no system tray.");
        }
        // The tray icon is saved on its own, at once: it does not wait for
        // Apply, is not checked by the encoder probe, and does not restart the
        // daemon. Other unsaved edits stay unsaved.
        connect(trayStyle_, &QComboBox::currentIndexChanged, this, [this](int) { saveTrayIcon(); });
        look->addRow(fieldLabel("Tray icon:"), row(trayStyle_, infoButton(
            "Applies at once. Closing the window keeps Slate running in the tray; quit from the tray menu. "
            "With no tray icon, closing the window quits Slate.")));
        sections_ << lookBox;

        // Spare height goes below the content, not between the header and the sections.
        body->addStretch(1);

        // Every combo box sizes to its content but may shrink to a narrow window.
        for (QComboBox* combo : findChildren<QComboBox*>()) {
            combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            combo->setMinimumContentsLength(10);
            combo->setFixedWidth(kFieldWidth);
        }

        // ----- Footer: logo and messages on the left, status, Apply and Start on the right. -----
        auto* rule = new QFrame;
        rule->setFrameShape(QFrame::HLine);
        root->addWidget(rule);
        auto* footer = new QWidget;
        auto* fv = new QVBoxLayout(footer);
        fv->setContentsMargins(10, 6, 10, 8);
        fv->setSpacing(4);
        message_ = hint("");
        message_->hide();
        // The program's logo and name on the left, then messages and the unsaved note. On the right: the tool
        // warning (only when something is missing), Apply, then the daemon's Start/Stop.
        auto* actions = new QHBoxLayout;
        auto* logo = new QLabel;
        logo->setPixmap(appIcon().pixmap(36, 36));
        auto* name = new QLabel("<b>Slate</b>");
        actions->addWidget(logo);
        actions->addWidget(name);
        actions->addSpacing(8);
        message_->setWordWrap(false);
        actions->addWidget(message_);
        actions->addStretch(1);
        toolWarning_ = new QLabel;
        toolWarning_->setFixedSize(32, 32);
        toolWarning_->setAlignment(Qt::AlignCenter);
        toolWarning_->setCursor(Qt::WhatsThisCursor);
        actions->addWidget(toolWarning_);
        apply_ = new QPushButton("Apply");
        apply_->setIcon(QIcon::fromTheme("dialog-ok-apply"));
        apply_->setShortcut(QKeySequence::Save);
        connect(apply_, &QPushButton::clicked, this, &SettingsWindow::apply);
        actions->addWidget(apply_);
        actions->addWidget(startStop_);
        fv->addLayout(actions);
        root->addWidget(footer);

        for (QWidget* w : sections_) {
            if (auto* box = qobject_cast<QGroupBox*>(w)) {
                if (box->layout()) {
                    // The screen preview runs edge to edge; the other sections keep a side padding.
                    const int side = box == screenBox ? 0 : 18;
                    box->layout()->setContentsMargins(side, 8, side, 8);
                    box->layout()->setSpacing(4);
                }
            }
        }
        layoutColumns();
    }

    // One column, in the order the sections are set up: mode, tablets, screen,
    // video, start, appearance.
    void layoutColumns() {
        while (QLayoutItem* item = leftCol_->takeAt(0)) delete item;
        for (QFrame* old : sectionRules_) delete old;
        sectionRules_.clear();
        // Sections are separated by a thin rule, not by titles.
        for (int i = 0; i < sections_.size(); ++i) {
            if (i > 0) {
                auto* rule = new QFrame;
                rule->setFrameShape(QFrame::HLine);
                rule->setFrameShadow(QFrame::Plain);
                sectionRules_.append(rule);
                applyThemeColours();
                leftCol_->addWidget(rule);
            }
            leftCol_->addWidget(sections_[i]);
        }
        leftCol_->setSpacing(4);
        leftCol_->addStretch(1);
        rightHost_->hide();
    }

    void setMessage(const QString& text) {
        message_->setText(text);
        message_->setVisible(!text.isEmpty());
    }

    // The tray icon: its menu, its picture and the live state line.
    void setupTray() {
        trayMenu_ = new QMenu(this);
        trayMenu_->addAction("Show Slate", this, &SettingsWindow::showWindow);
        trayMenu_->addSeparator();
        trayStart_ = trayMenu_->addAction("Start streaming", this, &SettingsWindow::toggleDaemon);
        trayMenu_->addSeparator();
        trayMenu_->addAction("Quit Slate", qApp, &QCoreApplication::quit);

        trayIcon_ = new QSystemTrayIcon(this);
        trayIcon_->setContextMenu(trayMenu_);
        connect(trayIcon_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason != QSystemTrayIcon::Trigger) return;
            if (isVisible()) {
                hide();
            } else {
                showWindow();
            }
        });
        applyTraySettings();
    }

    // Shows or hides the tray icon, as the Tray icon choice says.
    void applyTraySettings() {
        const bool show = saved_["tray_icon"].toString() != "none" && QSystemTrayIcon::isSystemTrayAvailable();
        // The picture must be set before the icon is shown, or Qt warns "No Icon set".
        refreshTray();
        trayIcon_->setVisible(show);
        // With no tray and no window the program could not be reached again.
        if (!show && !isVisible()) QCoreApplication::quit();
    }

    void showWindow() {
        show();
        raise();
        activateWindow();
    }

    // Closing the window keeps the program in the tray if that is set up,
    // and otherwise quits. The daemon is a separate program and keeps running.
    // The surfaces that cannot inherit the app palette on their own (the
    // settings background and the rules) take their colours from the palette
    // in use right now. Set once at build time they kept the old scheme's
    // colours, so they are applied again whenever the palette changes.
    void applyThemeColours() {
        if (!content_ || !scroll_) return;
        const QColor view = kdeViewColor(palette());
        QPalette surface = palette();
        surface.setColor(QPalette::Window, view);
        surface.setColor(QPalette::Base, view);
        content_->setPalette(surface);
        scroll_->setPalette(surface);
        scroll_->viewport()->setPalette(surface);

        const QColor mid = palette().color(QPalette::Mid);
        auto tintRule = [&mid, this](QFrame* rule) {
            if (!rule) return;
            QPalette p = palette();
            p.setColor(QPalette::WindowText, mid);
            rule->setPalette(p);
        };
        tintRule(headerRule_);
        for (QFrame* rule : sectionRules_) tintRule(rule);
    }

    void changeEvent(QEvent* event) override {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange) {
            applyThemeColours();
        }
    }

    void closeEvent(QCloseEvent* event) override {
        if (trayIcon_->isVisible()) {
            hide();
            event->ignore();
            return;
        }
        event->accept();
        QCoreApplication::quit();
    }

    QString trayStateLine() const {
        if (status_.daemonRunning) {
            return status_.tabletConnected ? "Streaming to the device" : "Streaming — waiting for a tablet or phone";
        }
        return status_.tabletConnected ? "Not streaming — tablet or phone connected" : "Not streaming — no tablet or phone";
    }

    // Brings the tray picture, tooltip and menu in step with what is saved.
    void refreshTray() {
        if (!trayIcon_) return;
        trayIcon_->setIcon(trayIconFor(saved_["tray_icon"].toString()));
        trayIcon_->setToolTip("Slate — " + trayStateLine());
        trayStart_->setText(status_.daemonRunning ? "Stop streaming" : "Start streaming");
    }

    // Probes the encoders in order of preference with the daemon's own check,
    // and marks the first one that works. Runs in the background.
    void findRecommendedEncoder(int index = 0) {
        static const QStringList order = {"h264_vaapi", "h264_nvenc", "libopenh264", "libx264"};
        if (index >= order.size()) {
            updateDirty();
            return;
        }
        const QString candidate = order[index];
        probeEncoder(this, candidate, QString(), [this, index, candidate](bool ok, QString) {
            if (ok && recommended_.isEmpty()) {
                recommended_ = candidate;
                for (int i = 0; i < encoder_->count(); ++i) {
                    const QString e = encoder_->itemData(i).toString();
                    encoder_->setItemText(i, encoderLabel(e) + (e == recommended_ ? "  (recommended)" : QString()));
                }
                updateDirty();
                return;
            }
            findRecommendedEncoder(index + 1);
        });
    }

    // Writes only the tray icon, on top of what is already saved on disk.
    void saveTrayIcon() {
        const QString value = trayStyle_->currentData().toString();
        QVariantMap onDisk = saved_;
        onDisk["tray_icon"] = value;
        QString err;
        if (!saveConfig(onDisk, &err)) {
            setMessage(err);
            return;
        }
        saved_["tray_icon"] = value;
        cfg_["tray_icon"] = value;
        setMessage("Tray icon saved.");
        applyTraySettings();
        updateDirty();
    }

    // Puts the saved values into the controls without firing their signals.
    void syncWidgets() {
        auto set = [](QComboBox* c, const QVariant& v) {
            const QSignalBlocker b(c);
            const int i = c->findData(v);
            if (i >= 0) {
                c->setCurrentIndex(i);
            } else if (!v.isNull()) {
                c->addItem(v.toString(), v);
                c->setCurrentIndex(c->count() - 1);
            }
        };
        const QSignalBlocker e(encoder_),
            t(tenBit_), n(tablets_), al(autoLaunch_), po(pointer_), tr(trayStyle_),
            tk(token_);


        tablets_->setValue(cfg_["max_tablets"].toInt());
        position_->refresh(QSize(cfg_["width"].toInt(), cfg_["height"].toInt()));


        set(encoder_, cfg_["encoder"]);
        tenBit_->setChecked(cfg_["ten_bit"].toBool());

        autoLaunch_->setChecked(cfg_["auto_launch_app"].toBool());
        pointer_->setChecked(cfg_["pointer_handoff"].toBool());
        set(trayStyle_, cfg_["tray_icon"]);

        token_->setChecked(cfg_["require_token"].toBool());
    }

    void updateDirty() {
        refreshTray();
        const bool dirty = cfg_ != saved_;
        apply_->setEnabled(dirty && !busy_);
        apply_->setToolTip(dirty ? "Checks the encoder, saves the settings, and restarts streaming if it is running. (Ctrl+S)"
                                 : "Nothing to apply.");
        // Say when there are changes to apply, and clear that note once there are none. Other messages win.
        if (message_) {
            const QString unsaved = "Unsaved changes. Apply to use them.";
            if (dirty && !busy_ && (message_->text().isEmpty() || message_->text() == unsaved)) {
                setMessage(unsaved);
            } else if (message_->text() == unsaved) {
                setMessage(QString());
            }
        }
        // Colour depth needs an HEVC encoder; the tooltip says so while it is greyed out.
        const bool hevc = cfg_["encoder"].toString().contains("hevc");
        tenBit_->setEnabled(hevc);
        tenBit_->setToolTip(hevc
                                ? "Encodes in 10 bits. The desktop is 8-bit, so this smooths gradients rather than adding colour."
                                : "Needs an HEVC encoder. Choose Intel / AMD HEVC (VAAPI) or NVIDIA HEVC under Encoder.");
        QString tip;
        if (recommended_.isEmpty()) {
            tip = "Checking which encoder works on this machine…";
        } else if (cfg_["encoder"].toString() == recommended_) {
            tip = "This is the recommended encoder for this machine.";
        } else {
            tip = "Recommended here: " + encoderLabel(recommended_) + ".";
        }
        const QString note = encoderNote(cfg_["encoder"].toString());
        encoderHint_->setToolTip(note.isEmpty() ? tip : note + "\n" + tip);
    }

    void refreshStatus() {
        status_ = pollStatus();

        const bool evdiOk = status_.evdiCount > 0;
        // Requirements first, then the connection. Hovering the state line or the Start button lists them all.
        QStringList missing;
        if (!status_.ffmpegOk) missing << "ffmpeg";
        if (!status_.adbOk) missing << "adb";
        if (!evdiOk) missing << "virtual display";
        auto mark = [](bool ok, const QString& line) { return QString(ok ? "✔ " : "✘ ") + line; };
        const QString checklist = QStringList{
            mark(status_.ffmpegOk, status_.ffmpegOk ? "ffmpeg is installed"
                                                    : "ffmpeg is missing. Install it with your package manager."),
            mark(status_.adbOk, status_.adbOk ? "adb is installed"
                                              : "adb (android-tools) is missing. Install it."),
            mark(evdiOk, evdiOk ? "The virtual display is ready"
                                : (status_.evdiCount < 0 ? "The EVDI kernel module is not loaded (install evdi/evdi-dkms)"
                                                         : "The virtual display is not set up yet")),
        }.join("\n");
        // Beside Apply, always shown: the desktop's warning icon while a tool is missing, its tick when all is
        // in place. Hovering it lists every requirement.
        // The desktop's own icons, with room around them: a tick when ready, a warning when a tool is missing.
        toolWarning_->setPixmap(QIcon::fromTheme(missing.isEmpty() ? "emblem-checked" : "dialog-warning").pixmap(22, 22));
        toolWarning_->setToolTip(checklist);
        setupButton_->setVisible(!evdiOk);
        setupDetails_->setVisible(!evdiOk);

        // The button carries the state: tools missing, waiting for a tablet, or the plain action.
        QString label;
        QString iconName;
        if (status_.daemonRunning) {
            label = status_.tabletConnected ? "Stop streaming" : "Waiting for connection";
            iconName = "media-playback-stop";
        } else if (!missing.isEmpty()) {
            label = "Tools missing";
            iconName = "dialog-warning";
        } else {
            // Without a tablet there is nothing to stream yet, so the button says it is waiting. Clicking still
            // starts the daemon, which then waits for the tablet.
            label = status_.tabletConnected ? "Start streaming" : "Waiting for connection";
            iconName = "media-playback-start";
        }
        startStop_->setText(label);
        startStop_->setIcon(QIcon::fromTheme(iconName));
        // What a click does. The requirements are listed by the icon beside Apply.
        QString action;
        if (status_.daemonRunning) {
            action = "Stops streaming.";
        } else if (!missing.isEmpty()) {
            action = "Install the missing tools first. Hover the icon beside Apply for details.";
        } else if (status_.tabletConnected) {
            action = "Starts streaming to the connected device.";
        } else {
            action = "Starts Slate, which then waits for a tablet or phone.";
        }
        startStop_->setToolTip(action);
        // Starting needs every tool; stopping is always possible.
        startStop_->setEnabled(!busy_ && (status_.daemonRunning || missing.isEmpty()));
        autostart_->setChecked(status_.autostart);
        updateDirty();
    }

    void toggleDaemon() {
        if (status_.daemonRunning) {
            stopDaemon();
            setMessage("Daemon stopped");
        } else {
            QString err;
            startDaemon(&err);
            setMessage(err.isEmpty() ? "Daemon starting…" : err);
        }
        QTimer::singleShot(700, this, &SettingsWindow::refreshStatus);
    }

    // KDE's display settings. The older tool name is the fallback.
    void openDisplaySettings() {
        if (!QProcess::startDetached("kcmshell6", {"kcm_kscreen"})) {
            QProcess::startDetached("systemsettings", {"kcm_kscreen"});
        }
    }

    void runSystemSetup() {
        const QString script =
            "set -e; "
            "echo 'options evdi initial_device_count=2' > /etc/modprobe.d/slate-evdi.conf; "
            "printf 'evdi\\nuinput\\n' > /etc/modules-load.d/slate.conf; "
            "modprobe evdi || true; modprobe uinput || true; "
            "if [ \"$(cat /sys/devices/evdi/count 2>/dev/null || echo 0)\" = \"0\" ]; then echo 1 > /sys/devices/evdi/add; fi";
        // pkexec asks for the password through the desktop's own dialog.
        const int code = QProcess::execute("pkexec", {"sh", "-c", script});
        setMessage(code == 0 ? "Virtual display set up" : "Setup was not completed");
        refreshStatus();
    }

    void setAutostart() {
        const bool on = autostart_->isChecked();
        const int code = QProcess::execute("systemctl", {"--user", on ? "enable" : "disable", "--now", "slate.service"});
        setMessage(code == 0 ? (on ? "Autostart on." : "Autostart off.")
                                    : "Could not change autostart");
        refreshStatus();
    }

    // Checks the encoder with the daemon's own probe, then saves. A bad
    // encoder never reaches the config file or a restart.
    void apply() {
        if (busy_) return;
        busy_ = true;
        updateDirty();
        setMessage("Checking encoder…");
        const QString encoder = cfg_["encoder"].toString();
        probeEncoder(this, encoder, cfg_["vaapi_device"].toString(), [this, encoder](bool ok, QString reason) {
            if (ok) {
                finishApply(true, encoder);
            } else {
                finishApply(false, QString("Cannot use %1: %2\n\nSettings were not saved. The running daemon was "
                                           "left unchanged.")
                                       .arg(encoder, reason));
            }
        });
    }

    void finishApply(bool ok, const QString& detail) {
        busy_ = false;
        if (!ok) {
            setMessage("Encoder check failed — settings were not saved");
            QMessageBox::warning(this, "Encoder unavailable", detail);
            updateDirty();
            return;
        }
        // The tablet sets these and the daemon saves them, so the file's copy is the one to keep.
        const QVariantMap onDisk = loadConfig();
        for (const char* key : {"width", "height", "fps", "bitrate", "display_rotation", "quality", "stream_scale", "auto_resolution"}) {
            cfg_[key] = onDisk.value(key, cfg_.value(key));
        }
        QString err;
        if (!saveConfig(cfg_, &err)) {
            setMessage(err);
            updateDirty();
            return;
        }
        saved_ = cfg_;
        if (status_.daemonRunning) {
            stopDaemon();
            QTimer::singleShot(500, this, [this] {
                QString startErr;
                startDaemon(&startErr);
                setMessage(startErr.isEmpty() ? "Settings saved — daemon restarted" : startErr);
                refreshStatus();
            });
        } else {
            setMessage("Settings saved");
        }
        updateDirty();
    }
};

int main(int argc, char* argv[]) {
    // The tray and window pictures (icons.qrc) are registered before any use.
    Q_INIT_RESOURCE(icons);
    QApplication app(argc, argv);
    app.setApplicationName("slate-gui");
    app.setApplicationDisplayName("Slate");
    app.setDesktopFileName("slate");
    // The window decides when the program ends: see closeEvent.
    app.setQuitOnLastWindowClosed(false);
    SettingsWindow w;
    w.show();
    return app.exec();
}

#include "main.moc"
