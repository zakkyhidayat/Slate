// UScreen settings window, Qt 6 Widgets.
//
// Nothing here is themed by hand: Qt takes the style, colours, fonts and icons
// from the desktop, so under Plasma this is a Breeze window like any other KDE
// settings page. The window talks to the daemon only through its own commands
// (`uscreen start|stop|check-encoder`) and the config file.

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
#include <QDateTime>
#include <QToolButton>
#include <QUrlQuery>
#include <QVBoxLayout>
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
QString configPath() { return homeDir() + "/.config/uscreen/config.toml"; }
QString pidPath() { return homeDir() + "/.local/share/uscreen/uscreen.pid"; }
QString logPath() { return homeDir() + "/.local/share/uscreen/daemon.log"; }

// The daemon binary: the copy in ~/.local/bin first (what `make install` puts
// there), then the one next to this window, then PATH.
QString findDaemon() {
    const QString local = homeDir() + "/.local/bin/uscreen";
    if (QFile::exists(local)) return local;
    const QString sibling = QCoreApplication::applicationDirPath() + "/uscreen";
    if (QFile::exists(sibling)) return sibling;
    return QStandardPaths::findExecutable("uscreen");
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
        // A value of the wrong type is ignored, as the daemon does.
        if (v.typeId() == defaults[key].typeId()) cfg[key] = v;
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
    s.autostart = runCapture("systemctl", {"--user", "is-enabled", "uscreen.service"}).trimmed() == "enabled";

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
        *error = "uscreen binary not found — run `make install`";
        return;
    }
    QDir().mkpath(QFileInfo(logPath()).absolutePath());
    QProcess::startDetached("/bin/sh", {"-c", "exec \"$0\" start >> \"$1\" 2>&1", bin, logPath()});
}

void stopDaemon() {
    const QString bin = findDaemon();
    if (!bin.isEmpty()) QProcess::execute(bin, {"stop"});
}


const QStringList kEncoders = {"h264_nvenc", "hevc_nvenc", "h264_vaapi", "libx264", "libopenh264"};

QString encoderLabel(const QString& e) {
    if (e == "h264_nvenc") return "NVIDIA H.264 (NVENC)";
    if (e == "hevc_nvenc") return "NVIDIA HEVC (NVENC)";
    if (e == "h264_vaapi" || e == "vaapih264enc") return "Intel / AMD H.264 (VAAPI)";
    if (e == "libx264") return "CPU H.264 (libx264)";
    if (e == "libopenh264") return "CPU H.264 (OpenH264)";
    return e;
}

// The environment the daemon runs in (its systemd unit), so a probe sees the
// same ffmpeg the daemon uses. Falls back to this program's environment.
QProcessEnvironment daemonEnvironment() {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString unit = runCapture("systemctl", {"--user", "show", "uscreen.service", "-p", "Environment", "--value"});
    for (const QString& pair : unit.simplified().split(' ')) {
        const int eq = pair.indexOf('=');
        if (eq > 0) env.insert(pair.left(eq), pair.mid(eq + 1));
    }
    return env;
}

struct CheckRow {
    QLabel* icon;
    QLabel* text;
    QWidget* widget;
};

CheckRow makeCheckRow() {
    auto* w = new QFrame;
    w->setFrameShape(QFrame::StyledPanel);
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(10, 6, 10, 6);
    auto* icon = new QLabel;
    auto* text = new QLabel;
    text->setWordWrap(true);
    h->addWidget(icon);
    h->addWidget(text, 1);
    return {icon, text, w};
}

void setCheck(const CheckRow& row, bool ok, const QString& text, const QString& reason) {
    row.icon->setPixmap(QIcon::fromTheme(ok ? "dialog-ok-apply" : "dialog-warning").pixmap(16, 16));
    row.text->setText(text);
    row.widget->setToolTip(reason);
}

// Runs the daemon's own encoder probe. `done` gets the verdict and the reason.
void probeEncoder(QObject* parent, const QString& encoder, const QString& vaapi,
                  std::function<void(bool, QString)> done) {
    const QString bin = findDaemon();
    if (bin.isEmpty()) {
        done(false, "uscreen binary not found — run `make install`");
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
QIcon trayIconFor(const QString& style, bool pen) {
    auto picture = [](const char* name) { return QIcon(QPixmap::fromImage(embeddedIcon(name))); };
    if (style == "dark") return picture(pen ? "uscreen-pen-mono-dark-64.rgba" : "uscreen-mono-dark-64.rgba");
    if (style == "light") return picture(pen ? "uscreen-pen-mono-light-64.rgba" : "uscreen-mono-light-64.rgba");
    if (style == "original") {
        return QIcon::fromTheme(pen ? "uscreen-pen" : "uscreen", picture(pen ? "uscreen-pen-64.rgba" : "uscreen-64.rgba"));
    }
    const QIcon themed = QIcon::fromTheme(pen ? "uscreen-pen-symbolic" : "uscreen-symbolic");
    return themed.isNull() ? picture(pen ? "uscreen-pen-mono-dark-64.rgba" : "uscreen-mono-dark-64.rgba") : themed;
}

// The program's icon: the installed theme icon, or the built-in picture.
QIcon appIcon() {
    const QIcon themed = QIcon::fromTheme("uscreen");
    return themed.isNull() ? QIcon(QPixmap::fromImage(embeddedIcon("uscreen-64.rgba"))) : themed;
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
QSettings uiSettings() { return QSettings(QStringLiteral("uscreen"), QStringLiteral("uscreen-gui")); }

}  // namespace

// ----- window -----

// Where UScreen sits: a desktop icon in the middle, with a radio button on each
// side for the place UScreen goes: above, below, left or right.
class PositionPicker : public QWidget {
    Q_OBJECT

public:
    explicit PositionPicker(QWidget* parent = nullptr) : QWidget(parent) {
        auto* grid = new QGridLayout(this);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(6);

        auto* desktop = new QLabel;
        desktop->setPixmap(QIcon::fromTheme("video-display", QIcon::fromTheme("computer")).pixmap(48, 48));
        desktop->setAlignment(Qt::AlignCenter);
        grid->addWidget(desktop, 1, 1);

        grid->addWidget(makeRadio("Above", "above", "UScreen goes above the other screens."), 0, 1, Qt::AlignHCenter);
        grid->addWidget(makeRadio("Left", "left", "UScreen goes left of the other screens."), 1, 0, Qt::AlignRight | Qt::AlignVCenter);
        grid->addWidget(makeRadio("Right", "right", "UScreen goes right of the other screens."), 1, 2, Qt::AlignLeft | Qt::AlignVCenter);
        grid->addWidget(makeRadio("Below", "below", "UScreen goes below the other screens."), 2, 1, Qt::AlignHCenter);
        grid->setColumnStretch(0, 1);
        grid->setColumnStretch(1, 0);
        grid->setColumnStretch(2, 1);
        grid->setRowStretch(1, 1);
        setPlacement("right");
    }

    QString placement() const { return placement_; }

    // Shows the given place without announcing it as a user choice.
    void setPlacement(const QString& placement) {
        placement_ = placement;
        for (QRadioButton* button : buttons_) {
            const QSignalBlocker blocker(button);
            button->setChecked(button->property("placement").toString() == placement);
        }
    }

signals:
    void placementChanged(const QString& placement);

private:
    QList<QRadioButton*> buttons_;
    QString placement_ = "right";

    QRadioButton* makeRadio(const QString& text, const QString& value, const QString& tip) {
        auto* button = new QRadioButton(text);
        button->setProperty("placement", value);
        button->setToolTip(tip);
        buttons_ << button;
        connect(button, &QRadioButton::toggled, this, [this, value](bool on) {
            if (!on || value == placement_) return;
            placement_ = value;
            emit placementChanged(value);
        });
        return button;
    }
};

// A tooltip text that wraps at a set width, like KDE's tooltips.
QString wrappedTip(const QString& text) {
    return QString("<table width=\"260\"><tr><td>%1</td></tr></table>").arg(text.toHtmlEscaped().replace(QLatin1Char('\n'), QLatin1String("<br>")));
}

// Typical sizes for tablets and screens, as "WxH".
QStringList kSizePresets() {
    return {"2960x1848", "2880x1800", "2560x1600", "2800x1752", "2732x2048",
            "2560x1440", "2048x1536", "1920x1200", "1920x1080"};
}

static int gcdOf(int a, int b) { return b == 0 ? a : gcdOf(b, a % b); }

// "2960 × 1848 (16:10)": the common aspect ratio by name, otherwise the
// ratio in its simplest form.
QString sizeLabel(int w, int h) {
    const double r = h > 0 ? double(w) / h : 0;
    QString ratio;
    if (qAbs(r - 16.0 / 10.0) < 0.02) {
        ratio = "16:10";
    } else if (qAbs(r - 16.0 / 9.0) < 0.02) {
        ratio = "16:9";
    } else if (qAbs(r - 4.0 / 3.0) < 0.02) {
        ratio = "4:3";
    } else {
        const int g = gcdOf(w, h);
        ratio = QString("%1:%2").arg(w / g).arg(h / g);
    }
    return QString("%1 × %2 (%3)").arg(w).arg(h).arg(ratio);
}

class SettingsWindow : public QWidget {
    Q_OBJECT

public:
    SettingsWindow() {
        setWindowTitle("UScreen");
        // The window is sized for its content; it does not maximize.
        setWindowFlag(Qt::WindowMaximizeButtonHint, false);
        setWindowIcon(appIcon());
        // Small, like the original window: about 400 px wide, and not forced larger.
        // A fixed size: the window does not resize. Its content scrolls instead.
        setFixedSize(640, 700);

        cfg_ = loadConfig();
        saved_ = cfg_;
        buildUi();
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
    CheckRow checkFfmpeg_, checkAdb_, checkEvdi_, checkTablet_;
    QPushButton* setupButton_ = nullptr;
    // Header and messages.
    QLabel* message_ = nullptr;
    // Step 2: mode.
    QToolButton* radioSecond_ = nullptr;
    QToolButton* radioPen_ = nullptr;
    // Step 3: connection.
    QSpinBox* tablets_ = nullptr;
    // Step 4: screen.
    PositionPicker* position_ = nullptr;
    QCheckBox* autoRes_ = nullptr;
    QToolButton* resCurrent_ = nullptr;
    QWidget* resManual_ = nullptr;
    QComboBox* size_ = nullptr;
    QComboBox* fps_ = nullptr;
    QComboBox* rotation_ = nullptr;
    // Step 5: video.
    QComboBox* encoder_ = nullptr;
    QPushButton* testButton_ = nullptr;
    QToolButton* encoderHint_ = nullptr;
    QLabel* testResult_ = nullptr;
    QPushButton* useRecommended_ = nullptr;
    QLabel* penNote_ = nullptr;
    QSlider* quality_ = nullptr;
    QComboBox* streamScale_ = nullptr;
    QCheckBox* tenBit_ = nullptr;
    // Step 6: start and behaviour.
    QLabel* daemonLabel_ = nullptr;
    QPushButton* startStop_ = nullptr;
    QCheckBox* autostart_ = nullptr;
    QCheckBox* autoLaunch_ = nullptr;
    QCheckBox* pointer_ = nullptr;
    // Appearance.
    QComboBox* trayStyle_ = nullptr;
    QSystemTrayIcon* trayIcon_ = nullptr;
    QMenu* trayMenu_ = nullptr;
    QAction* trayStart_ = nullptr;
    QAction* trayPen_ = nullptr;
    QCheckBox* showTray_ = nullptr;
    QCheckBox* closeToTray_ = nullptr;
    QToolButton* closeHint_ = nullptr;
    // Advanced.
    QSlider* bitrate_ = nullptr;
    QSpinBox* bitrateValue_ = nullptr;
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
    QList<QWidget*> streamOnly_;
    // Footer and toggles.
    QPushButton* apply_ = nullptr;
    QPushButton* reset_ = nullptr;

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

    QGroupBox* section(const QString& title, QFormLayout*& form) {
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
        // nothing; Apply and Reset stay in view.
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
        // Like KDE's pages: the form has a natural width and stays left-aligned
        // instead of stretching across the whole window.
        content->setMaximumWidth(620);
        scroll->setWidget(content);
        auto* body = new QVBoxLayout(content);
        body->setContentsMargins(10, 8, 10, 8);
        body->setSpacing(6);

        // Title row.
        auto* head = new QHBoxLayout;
        head->setContentsMargins(10, 0, 10, 0);
        auto* icon = new QLabel;
        icon->setPixmap(appIcon().pixmap(40, 40));
        icon->setAlignment(Qt::AlignTop);
        head->addWidget(icon);
        auto* titles = new QVBoxLayout;
        auto* title = new QLabel("<b>UScreen</b>");
        QFont tf = title->font();
        tf.setPointSizeF(tf.pointSizeF() * 1.25);
        title->setFont(tf);
        auto* titleRow = new QHBoxLayout;
        titleRow->addWidget(title);
        titleRow->addStretch(1);
        titles->addLayout(titleRow);
        auto* subtitle = new QLabel("USB second display for your tablet");
        subtitle->setForegroundRole(QPalette::Text);
        titles->addWidget(subtitle);
        titles->setSpacing(0);
        head->addLayout(titles, 1);
        root->addLayout(head);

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
        // The four checks in one row, under the title.
        auto* detailsV = new QHBoxLayout(setupDetails_);
        detailsV->setContentsMargins(10, 0, 10, 0);
        detailsV->setSpacing(8);
        checkFfmpeg_ = makeCheckRow();
        checkAdb_ = makeCheckRow();
        checkEvdi_ = makeCheckRow();
        checkTablet_ = makeCheckRow();
        // Equal stretch: the four checks split the row into four equal boxes.
        detailsV->addWidget(checkFfmpeg_.widget, 1);
        detailsV->addWidget(checkAdb_.widget, 1);
        detailsV->addWidget(checkEvdi_.widget, 1);
        detailsV->addWidget(checkTablet_.widget, 1);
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

        // ----- Mode: the choice that shapes everything below -----
        // Mode: two large cards side by side, each with its icon centred above
        // its name and a short description.
        auto* modeBox = flatSection();
        auto* modeV = new QVBoxLayout(modeBox);
        auto* modeRow = new QHBoxLayout;
        // One ⓘ for both cards, at the right edge above them.
        auto* modeInfo = new QHBoxLayout;
        modeInfo->addStretch(1);
        modeInfo->addWidget(infoButton(
            "Second screen: streams this desktop to the tablet as an extra screen.\n"
            "Graphics tablet: the pen drives this screen. Nothing is streamed, so there is no display delay."));
        modeV->addLayout(modeInfo);
        modeV->addLayout(modeRow);
        // Always two lines tall, so the controls below never move when the mode changes.
        // The note shares the row of the ⓘ, so it takes no extra space.
        penNote_ = hint("");
        penNote_->setWordWrap(false);
        modeInfo->insertWidget(0, penNote_);
        auto makeCard = [&](const QString& title, const QString& iconName, const QString& fallback,
                            const QString& description) {
            auto* column = new QVBoxLayout;
            auto* card = new QToolButton;
            card->setCheckable(true);
            card->setAutoExclusive(true);
            card->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            card->setIcon(QIcon::fromTheme(iconName, QIcon::fromTheme(fallback)));
            card->setIconSize(QSize(48, 48));
            card->setAccessibleName(title);
            card->setText(title);
            card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
            card->setMinimumHeight(88);
            column->addWidget(card);
            modeRow->addLayout(column, 1);
            return card;
        };
        radioSecond_ = makeCard("Second screen", "video-display", "computer",
                                "Streams this desktop to the tablet as an extra screen.");
        radioPen_ = makeCard("Graphics tablet", "input-tablet", "tablet",
                             "The pen drives this screen. Nothing is streamed, so there is no display delay.");
        connect(radioPen_, &QToolButton::toggled, this, [this](bool on) {
            cfg_["pen_only"] = on;
            updateDirty();
        });
        sections_ << modeBox;

        // ----- Tablets -----
        QFormLayout* conn;
        auto* connBox = section("Tablets", conn);
        tablets_ = new QSpinBox;
        tablets_->setRange(1, 4);
        tablets_->setFixedWidth(kFieldWidth);
        connect(tablets_, &QSpinBox::valueChanged, this, [this](int v) {
            cfg_["max_tablets"] = v;
            updateDirty();
        });
        conn->addRow(fieldLabel("Tablets at once:"), row(tablets_, infoButton(
                         "Each tablet becomes its own screen. More than one needs that many EVDI devices "
                         "(see uscreen doctor).")));
        sections_ << connBox;

        // ----- Screen (streaming only) -----
        QFormLayout* screen;
        auto* screenBox = section("Screen", screen);
        position_ = new PositionPicker;
        connect(position_, &PositionPicker::placementChanged, this, [this](const QString& p) {
            cfg_["position"] = p;
            updateDirty();
        });
        auto* positionTitle = new QLabel("Tablet Position");
        positionTitle->setAlignment(Qt::AlignCenter);
        auto* positionRow = new QHBoxLayout;
        positionRow->addStretch(1);
        positionRow->addWidget(position_);
        positionRow->addStretch(1);
        screen->addRow(positionTitle);
        screen->addRow(positionRow);

        autoRes_ = new QCheckBox("Match the tablet's size");
        resCurrent_ = infoButton("");
        // Typical sizes for tablets and screens, with their aspect ratios. The
        // list is a dropdown, so no width and height need typing in.
        resManual_ = new QWidget;
        auto* sizeRow = new QHBoxLayout(resManual_);
        sizeRow->setContentsMargins(0, 0, 0, 0);
        size_ = new QComboBox;
        size_->setFixedWidth(kFieldWidth);
        size_->setFixedWidth(kFieldWidth);
        for (const QString& preset : kSizePresets()) {
            const QStringList parts = preset.split('x');
            size_->addItem(sizeLabel(parts[0].toInt(), parts[1].toInt()), preset);
        }
        connect(size_, &QComboBox::currentIndexChanged, this, [this](int) {
            const QStringList parts = size_->currentData().toString().split('x');
            if (parts.size() != 2) return;
            cfg_["width"] = parts[0].toInt();
            cfg_["height"] = parts[1].toInt();
            updateDirty();
        });
        sizeRow->addWidget(size_);
        sizeRow->addStretch(1);
        connect(autoRes_, &QCheckBox::toggled, this, [this](bool on) {
            cfg_["auto_resolution"] = on;
            resManual_->setVisible(!on);
            resCurrent_->setVisible(on);
            updateDirty();
        });
        screen->addRow(fieldLabel("Resolution:"), row(autoRes_, resCurrent_));
        screen->addRow(fieldLabel("Size:"), resManual_);

        fps_ = new QComboBox;

        fps_->setFixedWidth(kFieldWidth);
        fps_->setFixedWidth(kFieldWidth);
        connect(fps_, &QComboBox::currentIndexChanged, this, [this](int) {
            cfg_["fps"] = fps_->currentData().toInt();
            updateDirty();
        });
        screen->addRow(fieldLabel("Refresh rate:"), fps_);

        // How the virtual display is turned on the PC (KDE only).
        rotation_ = new QComboBox;
        rotation_->setFixedWidth(kFieldWidth);
        rotation_->addItem("Landscape", QString("landscape"));
        rotation_->addItem("Upside down (180°)", QString("inverted"));
        rotation_->addItem("Auto (follow the tablet, upside down only)", QString("auto"));
        connect(rotation_, &QComboBox::currentIndexChanged, this, [this](int) {
            cfg_["display_rotation"] = rotation_->currentData().toString();
            updateDirty();
        });
        screen->addRow(fieldLabel("Rotation:"), rotation_);
        sections_ << screenBox;
        streamOnly_ << screenBox;

        // ----- Video (streaming only) -----
        QFormLayout* video;
        auto* videoBox = section("Video", video);
        videoForm_ = video;
        encoder_ = new QComboBox;
        encoder_->setFixedWidth(kFieldWidth);
        for (const QString& e : kEncoders) {
            encoder_->addItem(encoderLabel(e), e);
        }
        connect(encoder_, &QComboBox::currentIndexChanged, this, [this](int) {
            cfg_["encoder"] = encoder_->currentData().toString();
            testResult_->clear();
            updateDirty();
        });
        testButton_ = new QPushButton("Test");
        testButton_->setToolTip("Checks that ffmpeg can encode with this encoder on this machine.");
        testResult_ = new QLabel;
        useRecommended_ = new QPushButton("Use recommended");
        useRecommended_->setVisible(false);
        connect(useRecommended_, &QPushButton::clicked, this, [this] {
            if (recommended_.isEmpty()) return;
            const int i = encoder_->findData(recommended_);
            if (i >= 0) encoder_->setCurrentIndex(i);
        });
        connect(testButton_, &QPushButton::clicked, this, &SettingsWindow::testEncoder);
        encoderHint_ = infoButton("");
        video->addRow(fieldLabel("Encoder:"), row(encoder_, encoderHint_));
        video->addRow(fieldLabel(""), row(testButton_, testResult_));
        video->addRow(fieldLabel(""), row(useRecommended_));

        quality_ = new QSlider(Qt::Horizontal);
        // The field's width, with tick marks; the ⓘ explains the direction.
        quality_->setFixedWidth(kFieldWidth);
        quality_->setTickPosition(QSlider::TicksBelow);
        quality_->setTickInterval(2);
        quality_->setRange(0, kMaxQuality - kMinQuality);
        connect(quality_, &QSlider::valueChanged, this, [this](int v) {
            cfg_["quality"] = kMaxQuality - v;
            updateDirty();
        });
        video->addRow(fieldLabel("Quality:"), row(quality_,
                                      infoButton("Quality sets how sharp text looks, not the bitrate. Drag right for sharper, left for smaller and faster.")));

        streamScale_ = new QComboBox;

        streamScale_->setFixedWidth(kFieldWidth);
        streamScale_->addItem("Full — sharpest", 1);
        streamScale_->addItem("Half — lowest latency", 2);
        connect(streamScale_, &QComboBox::currentIndexChanged, this, [this](int) {
            cfg_["stream_scale"] = streamScale_->currentData().toInt();
            updateDirty();
        });
        video->addRow(fieldLabel("Stream detail:"), row(streamScale_, infoButton(
                          "The desktop keeps its full resolution either way. Half sends a quarter of the "
                          "pixels, which the tablet decodes sooner — good for games, softer for text.")));

        tenBit_ = new QCheckBox("10-bit (HEVC Main10)");
        connect(tenBit_, &QCheckBox::toggled, this, [this](bool on) { cfg_["ten_bit"] = on; updateDirty(); });
        video->addRow(fieldLabel("Colour depth:"), tenBit_);
        sections_ << videoBox;
        streamOnly_ << videoBox;

        // ----- Start -----
        QFormLayout* start;
        auto* startBox = section("Start", start);
        daemonLabel_ = new QLabel;
        startStop_ = new QPushButton;
        connect(startStop_, &QPushButton::clicked, this, &SettingsWindow::toggleDaemon);
        // Wide enough for the longer label, so the button keeps its size when it switches.
        {
            const QFontMetrics fm(startStop_->font());
            const int text = std::max(fm.horizontalAdvance("Start streaming"), fm.horizontalAdvance("Stop streaming"));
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
        auto* lookBox = section("Appearance", look);
        trayStyle_ = new QComboBox;
        trayStyle_->setFixedWidth(kFieldWidth);
        trayStyle_->addItem("Match the desktop", "system");
        trayStyle_->addItem("Dark monochrome (light panels)", "dark");
        trayStyle_->addItem("Light monochrome (dark panels)", "light");
        trayStyle_->addItem("Original colour logo", "original");
        // The tray icon is saved on its own, at once: it does not wait for
        // Apply, is not checked by the encoder probe, and does not restart the
        // daemon. Other unsaved edits stay unsaved.
        connect(trayStyle_, &QComboBox::currentIndexChanged, this, [this](int) { saveTrayIcon(); });
        look->addRow(fieldLabel("Tray icon:"), row(trayStyle_, infoButton("Applies at once.")));
        showTray_ = new QCheckBox("Show tray icon");
        closeToTray_ = new QCheckBox("Close window to tray");
        closeHint_ = infoButton("");
        if (!QSystemTrayIcon::isSystemTrayAvailable()) {
            showTray_->setEnabled(false);
            showTray_->setToolTip("This desktop has no system tray.");
        }
        showTray_->setChecked(uiSettings().value("tray/show", true).toBool());
        closeToTray_->setChecked(uiSettings().value("tray/closeToWindow", false).toBool());
        connect(showTray_, &QCheckBox::toggled, this, [this](bool on) {
            uiSettings().setValue("tray/show", on);
            applyTraySettings();
        });
        connect(closeToTray_, &QCheckBox::toggled, this, [this](bool on) {
            uiSettings().setValue("tray/closeToWindow", on);
            setMessage(on ? "Closing the window now keeps UScreen in the tray."
                          : "Closing the window now quits UScreen.");
            applyTraySettings();
        });
        look->addRow(fieldLabel(""), showTray_);
        look->addRow(fieldLabel(""), row(closeToTray_, closeHint_));
        sections_ << lookBox;

        bitrate_ = new QSlider(Qt::Horizontal);
        bitrate_->setFixedWidth(130);
        bitrate_->setTickPosition(QSlider::TicksBelow);
        bitrate_->setTickInterval(5);
        bitrate_->setRange(kMinBitrate / 1000, kMaxBitrate / 1000);
        bitrateValue_ = new QSpinBox;
        bitrateValue_->setRange(kMinBitrate / 1000, kMaxBitrate / 1000);
        bitrateValue_->setSuffix(" Mbps");
        bitrateValue_->setFixedWidth(100);
        connect(bitrate_, &QSlider::valueChanged, this, [this](int v) {
            const QSignalBlocker b(bitrateValue_);
            bitrateValue_->setValue(v);
            cfg_["bitrate"] = v * 1000;
            updateDirty();
        });
        connect(bitrateValue_, &QSpinBox::valueChanged, this, [this](int v) {
            const QSignalBlocker b(bitrate_);
            bitrate_->setValue(v);
            cfg_["bitrate"] = v * 1000;
            updateDirty();
        });
        videoForm_->addRow(fieldLabel("Bitrate ceiling:"), row(bitrate_, bitrateValue_, infoButton(
            "Only a cap for bursts — a desktop streams well below it.")));
        // Spare height goes below the content, not between the header and the sections.
        body->addStretch(1);

        // Every combo box sizes to its content but may shrink to a narrow window.
        for (QComboBox* combo : findChildren<QComboBox*>()) {
            combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            combo->setMinimumContentsLength(10);
            combo->setFixedWidth(kFieldWidth);
        }

        // ----- Footer: Reset on the left, Apply on the right, as the desktop does. -----
        auto* rule = new QFrame;
        rule->setFrameShape(QFrame::HLine);
        root->addWidget(rule);
        auto* footer = new QWidget;
        auto* fv = new QVBoxLayout(footer);
        fv->setContentsMargins(10, 6, 10, 8);
        fv->setSpacing(4);
        message_ = hint("");
        message_->hide();
        // Reset, Apply, then the daemon's Start/Stop, to the right of Apply.
        auto* actions = new QHBoxLayout;
        // Messages and the unsaved marker share the left of the button row.
        message_->setWordWrap(false);
        actions->addWidget(message_);
        actions->addStretch(1);
        reset_ = new QPushButton("Reset");
        reset_->setIcon(QIcon::fromTheme("edit-undo"));
        reset_->setToolTip("Reverts the changes you have not applied.");
        reset_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_R));
        connect(reset_, &QPushButton::clicked, this, [this] {
            cfg_ = saved_;
            syncWidgets();
            updateDirty();
        });
        apply_ = new QPushButton("Apply");
        apply_->setIcon(QIcon::fromTheme("dialog-ok-apply"));
        apply_->setShortcut(QKeySequence::Save);
        connect(apply_, &QPushButton::clicked, this, &SettingsWindow::apply);
        actions->addWidget(reset_);
        actions->addWidget(apply_);
        actions->addWidget(startStop_);
        fv->addLayout(actions);
        root->addWidget(footer);

        connect(radioSecond_, &QToolButton::toggled, this, [this](bool) { updateDirty(); });
        for (QWidget* w : sections_) {
            if (auto* box = qobject_cast<QGroupBox*>(w)) {
                if (box->layout()) {
                    box->layout()->setContentsMargins(8, 8, 8, 8);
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
        trayMenu_->addAction("Show UScreen", this, &SettingsWindow::showWindow);
        trayMenu_->addSeparator();
        trayStart_ = trayMenu_->addAction("Start streaming", this, &SettingsWindow::toggleDaemon);
        trayPen_ = trayMenu_->addAction("Graphics tablet");
        trayPen_->setCheckable(true);
        connect(trayPen_, &QAction::toggled, this, &SettingsWindow::setPenOnlyFromTray);
        trayMenu_->addSeparator();
        trayMenu_->addAction("Quit UScreen", qApp, &QCoreApplication::quit);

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

    // Shows or hides the tray icon, as the Appearance switch says.
    void applyTraySettings() {
        const bool show = showTray_->isChecked() && QSystemTrayIcon::isSystemTrayAvailable();
        closeToTray_->setEnabled(show);
        closeHint_->setToolTip(show && closeToTray_->isChecked()
                                ? "Closing the window hides UScreen to the tray. Quit from the tray menu."
                                : "Closing the window quits UScreen.");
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
        if (trayIcon_->isVisible() && closeToTray_->isChecked()) {
            hide();
            event->ignore();
            return;
        }
        event->accept();
        QCoreApplication::quit();
    }

    QString trayStateLine() const {
        if (status_.daemonRunning) {
            return status_.tabletConnected ? "Streaming to the tablet" : "Streaming — waiting for a tablet";
        }
        return status_.tabletConnected ? "Not streaming — tablet connected" : "Not streaming — no tablet";
    }

    // Brings the tray picture, tooltip and menu in step with what is saved.
    void refreshTray() {
        if (!trayIcon_) return;
        const bool pen = saved_["pen_only"].toBool();
        trayIcon_->setIcon(trayIconFor(saved_["tray_icon"].toString(), pen));
        trayIcon_->setToolTip("UScreen — " + trayStateLine());
        trayStart_->setText(status_.daemonRunning ? "Stop streaming" : "Start streaming");
        const QSignalBlocker b(trayPen_);
        trayPen_->setChecked(pen);
    }

    // The tray's Graphics tablet entry: saves the mode and restarts a running
    // daemon so it takes effect, the same as Apply does.
    void setPenOnlyFromTray(bool want) {
        if (want == saved_["pen_only"].toBool()) {
            refreshTray();
            return;
        }
        QVariantMap onDisk = saved_;
        onDisk["pen_only"] = want;
        QString err;
        if (!saveConfig(onDisk, &err)) {
            setMessage(err);
            refreshTray();
            return;
        }
        saved_["pen_only"] = want;
        cfg_["pen_only"] = want;
        syncWidgets();
        updateDirty();
        if (status_.daemonRunning) {
            stopDaemon();
            QTimer::singleShot(500, this, [this] {
                QString startErr;
                startDaemon(&startErr);
                setMessage(startErr.isEmpty() ? "Graphics tablet mode changed — daemon restarted" : startErr);
                refreshStatus();
            });
        }
        refreshTray();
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
        const QSignalBlocker e(encoder_), q(quality_), f(fps_), a(autoRes_), s(streamScale_),
            t(tenBit_), n(tablets_), al(autoLaunch_), po(pointer_), tr(trayStyle_),
            bi(bitrate_), bv(bitrateValue_), tk(token_), rs(radioSecond_), rp(radioPen_);

        const bool pen = cfg_["pen_only"].toBool();
        radioPen_->setChecked(pen);
        radioSecond_->setChecked(!pen);

        tablets_->setValue(cfg_["max_tablets"].toInt());
        position_->setPlacement(cfg_["position"].toString());

        autoRes_->setChecked(cfg_["auto_resolution"].toBool());
        {
            const QString key = QString("%1x%2").arg(cfg_["width"].toInt()).arg(cfg_["height"].toInt());
            const QSignalBlocker sb(size_);
            int i = size_->findData(key);
            if (i < 0) {
                size_->addItem(sizeLabel(cfg_["width"].toInt(), cfg_["height"].toInt()), key);
                i = size_->count() - 1;
            }
            size_->setCurrentIndex(i);
        }
        resManual_->setVisible(!autoRes_->isChecked());
        resCurrent_->setVisible(autoRes_->isChecked());
        updateSizeNote();

        set(fps_, cfg_["fps"]);
        if (fps_->findData(cfg_["fps"]) < 0) {
            fps_->clear();
            for (int v : {30, 60, 90}) fps_->addItem(QString("%1 Hz").arg(v), v);
            fps_->addItem(QString("%1 Hz").arg(cfg_["fps"].toInt()), cfg_["fps"]);
            set(fps_, cfg_["fps"]);
        }

        set(encoder_, cfg_["encoder"]);
        set(rotation_, cfg_["display_rotation"]);
        quality_->setValue(kMaxQuality - cfg_["quality"].toInt());
        set(streamScale_, cfg_["stream_scale"]);
        if (streamScale_->findData(cfg_["stream_scale"]) < 0) {
            streamScale_->addItem(cfg_["stream_scale"].toInt() == 3 ? "Third — very soft" : "Quarter — very soft",
                                  cfg_["stream_scale"]);
            set(streamScale_, cfg_["stream_scale"]);
        }
        tenBit_->setChecked(cfg_["ten_bit"].toBool());

        autoLaunch_->setChecked(cfg_["auto_launch_app"].toBool());
        pointer_->setChecked(cfg_["pointer_handoff"].toBool());
        set(trayStyle_, cfg_["tray_icon"]);

        bitrate_->setValue(cfg_["bitrate"].toInt() / 1000);
        bitrateValue_->setValue(cfg_["bitrate"].toInt() / 1000);
        token_->setChecked(cfg_["require_token"].toBool());
    }

    // The note on the size: the tablet's own screen when it is connected.
    void updateSizeNote() {
        if (status_.tabletWidth > 0) {
            resCurrent_->setToolTip(wrappedTip(QString("Matches the tablet: %1 × %2")
                                                   .arg(status_.tabletWidth).arg(status_.tabletHeight)));
        } else {
            resCurrent_->setToolTip(wrappedTip(QString("No tablet connected. Last seen: %1 × %2")
                                                   .arg(cfg_["width"].toInt()).arg(cfg_["height"].toInt())));
        }
    }

    void updateDirty() {
        useRecommended_->setVisible(!recommended_.isEmpty() && cfg_["encoder"].toString() != recommended_);
        refreshTray();
        const bool dirty = cfg_ != saved_;
        const bool pen = cfg_["pen_only"].toBool();
        apply_->setEnabled(dirty && !busy_);
        reset_->setEnabled(dirty && !busy_);
        for (QWidget* w : streamOnly_) w->setEnabled(!pen);
        penNote_->setText(pen ? "Screen and Video settings don't apply." : "");
        tenBit_->setEnabled(cfg_["encoder"].toString().contains("hevc"));
        if (recommended_.isEmpty()) {
            encoderHint_->setToolTip("Checking which encoder works on this machine…");
        } else if (cfg_["encoder"].toString() == recommended_) {
            encoderHint_->setToolTip("This is the recommended encoder for this machine.");
        } else {
            encoderHint_->setToolTip("Recommended here: " + encoderLabel(recommended_) + ".");
        }
    }

    void refreshStatus() {
        status_ = pollStatus();
        updateSizeNote();

        const bool evdiOk = status_.evdiCount > 0;
        setCheck(checkFfmpeg_, status_.ffmpegOk, "ffmpeg",
                 status_.ffmpegOk ? "ffmpeg is installed" : "ffmpeg is missing. Install it with your package manager.");
        setCheck(checkAdb_, status_.adbOk, "adb",
                 status_.adbOk ? "adb is installed" : "adb (android-tools) is missing. Install it.");
        setCheck(checkEvdi_, evdiOk, "Virtual display",
                 evdiOk ? "The virtual display is ready"
                        : (status_.evdiCount < 0 ? "The EVDI kernel module is not loaded (install evdi/evdi-dkms)"
                                                 : "The virtual display is not set up yet"));
        setCheck(checkTablet_, status_.tabletConnected, "Tablet",
                 status_.tabletConnected ? "Tablet connected: " + status_.tabletModel
                                         : "No tablet. Plug it in with USB debugging on.");
        setupButton_->setVisible(!evdiOk);
        const bool allReady = status_.ffmpegOk && status_.adbOk && evdiOk && status_.tabletConnected;
        setupDetails_->setVisible(true);

        daemonLabel_->setText(status_.daemonRunning ? QString("Running")
                                                    : "Stopped");
        startStop_->setText(status_.daemonRunning ? "Stop streaming" : "Start streaming");
        startStop_->setIcon(QIcon::fromTheme(status_.daemonRunning ? "media-playback-stop" : "media-playback-start"));
        startStop_->setEnabled(!busy_);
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

    void runSystemSetup() {
        const QString script =
            "set -e; "
            "echo 'options evdi initial_device_count=2' > /etc/modprobe.d/uscreen-evdi.conf; "
            "printf 'evdi\\nuinput\\n' > /etc/modules-load.d/uscreen.conf; "
            "modprobe evdi || true; modprobe uinput || true; "
            "if [ \"$(cat /sys/devices/evdi/count 2>/dev/null || echo 0)\" = \"0\" ]; then echo 1 > /sys/devices/evdi/add; fi";
        // pkexec asks for the password through the desktop's own dialog.
        const int code = QProcess::execute("pkexec", {"sh", "-c", script});
        setMessage(code == 0 ? "Virtual display set up" : "Setup was not completed");
        refreshStatus();
    }

    void setAutostart() {
        const bool on = autostart_->isChecked();
        const int code = QProcess::execute("systemctl", {"--user", on ? "enable" : "disable", "--now", "uscreen.service"});
        setMessage(code == 0 ? (on ? "Autostart on." : "Autostart off.")
                                    : "Could not change autostart");
        refreshStatus();
    }

    void testEncoder() {
        const QString encoder = cfg_["encoder"].toString();
        testButton_->setEnabled(false);
        setMessage("Testing " + encoder + "…");
        probeEncoder(this, encoder, cfg_["vaapi_device"].toString(), [this, encoder](bool ok, QString reason) {
            testButton_->setEnabled(true);
            if (ok) {
                testResult_->setText("Works");
                setMessage(encoder + " works on this machine");
            } else {
                testResult_->setText("Failed");
                setMessage("Encoder check failed");
                QMessageBox::warning(this, "Encoder unavailable", reason);
            }
        });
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
    app.setApplicationName("uscreen-gui");
    app.setApplicationDisplayName("UScreen");
    app.setDesktopFileName("uscreen");
    // The window decides when the program ends: see closeEvent.
    app.setQuitOnLastWindowClosed(false);
    SettingsWindow w;
    w.show();
    return app.exec();
}

#include "main.moc"
