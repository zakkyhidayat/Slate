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
#include <QDialog>
#include <QShortcut>
#include <QDesktopServices>
#include <QUrl>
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

// The logo with its name, in the version that suits the palette (white name on dark ones). The pictures are 3x the
// size they are shown at and are scaled to the screen's pixel density.
QPixmap logoPixmap(const QPalette& palette, qreal ratio, int height) {
    const bool dark = palette.window().color().lightness() < 128;
    const QPixmap source(dark ? ":/icons/slate-logo-dark.png" : ":/icons/slate-logo.png");
    QPixmap pixmap = source.scaledToHeight(qRound(height * ratio), Qt::SmoothTransformation);
    pixmap.setDevicePixelRatio(ratio);
    return pixmap;
}

// The GitHub mark, a white shape on transparent, in the palette's text colour.
QIcon githubIcon(const QPalette& palette) {
    QImage mark(":/icons/github-mark.png");
    QPainter tint(&mark);
    tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
    tint.fillRect(mark.rect(), palette.text().color());
    tint.end();
    return QIcon(QPixmap::fromImage(mark));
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

// Whether the desktop draws this window with rounded corners. The program cannot see that itself: the compositor
// or the window manager rounds the corners, so the answer comes from the desktop's own settings. Unknown desktops
// count as square, which is the safe answer: square content never looks clipped.
enum class WindowCorners { Square, Rounded };

WindowCorners windowCorners() {
    const QStringList desktops =
        QString::fromLocal8Bit(qgetenv("XDG_CURRENT_DESKTOP")).toUpper().split(':', Qt::SkipEmptyParts);

    // KDE Plasma: the Shape Corners effect rounds every window. Its switch is in kwinrc under [Plugins]; Plasma's
    // default is on, so a missing key counts as rounded.
    if (desktops.contains("KDE")) {
        QString section;
        for (const QString& raw : readLines(homeDir() + "/.config/kwinrc")) {
            const QString line = raw.trimmed();
            if (line.startsWith('[')) {
                section = line;
            } else if (section == "[Plugins]" && line.startsWith("kwin4_effect_shapecornersEnabled=")) {
                return line.endsWith("true") ? WindowCorners::Rounded : WindowCorners::Square;
            }
        }
        return WindowCorners::Rounded;
    }

    // Hyprland: the decoration's rounding is a number of pixels, zero for square corners.
    if (qEnvironmentVariableIsSet("HYPRLAND_INSTANCE_SIGNATURE")) {
        const QJsonObject option =
            QJsonDocument::fromJson(runCapture("hyprctl", {"-j", "getoption", "decoration:rounding"}).toUtf8())
                .object();
        return option.value("int").toInt() > 0 ? WindowCorners::Rounded : WindowCorners::Square;
    }

    // GNOME's Mutter rounds the corners of every app window (there is no switch for it).
    if (desktops.contains("GNOME")) return WindowCorners::Rounded;

    // Sway, i3, Xfce, Cinnamon, X11 without a compositor, and anything else: square.
    return WindowCorners::Square;
}

// Window and tray preferences belong to this program, not to the daemon, which
// rewrites the config file without knowing about them.
QSettings uiSettings() { return QSettings(QStringLiteral("slate"), QStringLiteral("slate-gui")); }

}  // namespace

// ----- window -----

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
        // The window is as tall as its content needs, at a fixed width: no empty space under the settings.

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

public:
    // For the documentation pictures: opens the About overlay and saves a picture of the whole window with it.
    void screenshotAbout(const QString& file) {
        showAbout();
        QTimer::singleShot(600, this, [this, file] { grab().save(file); });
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
    // Step 4: screen.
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
    // The About overlay, its card, and whether the desktop rounds this window's corners.
    QWidget* aboutOverlay_ = nullptr;
    QFrame* aboutCard_ = nullptr;
    QLabel* aboutLogo_ = nullptr;
    bool aboutRounded_ = false;
    QList<QFrame*> sectionRules_;
    // Groups that only apply when streaming (not in graphics-tablet mode).
    // Footer and toggles.
    bool toolsMissing_ = false;       // something Slate needs is not installed
    bool startAfterApply_ = false;    // the click that applied the settings was a Start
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
        root->setSizeConstraint(QLayout::SetFixedSize);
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
        scroll->setSizeAdjustPolicy(QAbstractScrollArea::AdjustToContents);
        auto* content = new QWidget;
        content_ = content;
        scroll_ = scroll;
        // The settings sit on the base colour, a step lighter than the header.
        content->setAutoFillBackground(true);
        scroll->viewport()->setAutoFillBackground(true);
        applyThemeColours();
        // The window has a fixed width, so the content fills it and the screen preview reaches both edges.
        content->setMinimumWidth(640);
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


        // ----- Screen (streaming only) -----
        QFormLayout* screen;
        auto* screenBox = section(screen);
        // KDE's display settings, where the screens are placed and scaled.
        auto* displayButton = new QPushButton("Display Configuration");
        displayButton->setToolTip("Opens KDE's display settings, where the virtual screen can be scaled and placed.");
        connect(displayButton, &QPushButton::clicked, this, &SettingsWindow::openDisplaySettings);
        screen->addRow(fieldLabel("More settings:"), row(displayButton));

        sections_ << screenBox;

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
        video->addRow(fieldLabel("Colour depth:"), row(tenBit_, infoButton(
            "The desktop itself is 8-bit, so 10-bit adds no colour. The encoder works with more precision, which smooths "
            "gradients and reduces banding.\n\n"
            "Needs an HEVC encoder and a device that decodes Main10 in hardware. It costs a little more encoding time, "
            "and in a first test on an Intel laptop the live stream stalled, so try it before relying on it.\n\n"
            "Needs a restart.")));
        sections_ << videoBox;

        // ----- Start -----
        QFormLayout* start;
        auto* startBox = section(start);
        startStop_ = new QPushButton;
        connect(startStop_, &QPushButton::clicked, this, &SettingsWindow::onMainButton);
        // Wide enough for the longer label, so the button keeps its size when it switches.
        {
            const QFontMetrics fm(startStop_->font());
            const int text = std::max({fm.horizontalAdvance("Start"), fm.horizontalAdvance("Stop"), fm.horizontalAdvance("Restart")});
            startStop_->setMinimumWidth(text + 48);
        }
        autoLaunch_ = new QCheckBox("Open app when plugged in");
        pointer_ = new QCheckBox("Leave cursor where pen lifts");
        autostart_ = new QCheckBox("Start when I log in");
        connect(autoLaunch_, &QCheckBox::toggled, this, [this](bool on) { saveAutoLaunch(on); });
        connect(pointer_, &QCheckBox::toggled, this, [this](bool on) { cfg_["pointer_handoff"] = on; updateDirty(); });
        connect(autostart_, &QCheckBox::clicked, this, &SettingsWindow::setAutostart);
        auto* behaviour = new QWidget;
        auto* bv = new QVBoxLayout(behaviour);
        bv->setContentsMargins(0, 0, 0, 0);
        bv->addWidget(row(autoLaunch_, infoButton(
            "Slate opens its Android app on a device as soon as it is connected.")));
        bv->addWidget(row(pointer_, infoButton(
            "On: an ordinary mouse cursor stays where the pen was lifted.\n"
            "Off: the pen and touch only drive the device's screen, and the mouse stays where it was.\n\n"
            "Needs a restart.")));
        bv->addWidget(row(autostart_, infoButton(
            "Slate starts when you log in, so plugging in a device is enough.")));
        start->addRow(fieldLabel("Behaviour:"), behaviour);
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
            "Closing the window keeps Slate running in the tray; quit from the tray menu. "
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
        fv->setContentsMargins(14, 10, 14, 10);
        fv->setSpacing(4);
        message_ = hint("");
        message_->hide();
        // The program's logo and name on the left, then messages and the unsaved note. On the right: the tool
        // warning (only when something is missing), Apply, then the daemon's Start/Stop.
        auto* actions = new QHBoxLayout;
        auto* about = new QPushButton("About");
        about->setIcon(QIcon::fromTheme("help-about"));
        about->setToolTip("About Slate");
        connect(about, &QPushButton::clicked, this, &SettingsWindow::showAbout);
        actions->addWidget(about);
        actions->addSpacing(8);
        message_->setWordWrap(false);
        actions->addWidget(message_);
        actions->addStretch(1);
        toolWarning_ = new QLabel;
        toolWarning_->setFixedSize(32, 32);
        toolWarning_->setAlignment(Qt::AlignCenter);
        toolWarning_->setCursor(Qt::WhatsThisCursor);
        actions->addWidget(toolWarning_);
        // Ctrl+S does what the main button would do when there are changes: apply them and start or restart.
        auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
        connect(escape, &QShortcut::activated, this, [this] { if (aboutOverlay_) aboutOverlay_->hide(); });
        auto* save = new QShortcut(QKeySequence::Save, this);
        connect(save, &QShortcut::activated, this, [this] { if (cfg_ != saved_) onMainButton(); });
        actions->addWidget(startStop_);
        fv->addLayout(actions);
        root->addWidget(footer);

        for (QWidget* w : sections_) {
            if (auto* box = qobject_cast<QGroupBox*>(w)) {
                if (box->layout()) {
                    box->layout()->setContentsMargins(18, 8, 18, 8);
                    box->layout()->setSpacing(4);
                }
            }
        }
        layoutColumns();
        buildAbout();
    }

    // The About overlay always covers the whole settings window.
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        if (aboutOverlay_) aboutOverlay_->setGeometry(rect());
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
        applyAboutTheme();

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
                    encoder_->setItemText(i, encoderLabel(e));
                }
                updateDirty();
                return;
            }
            findRecommendedEncoder(index + 1);
        });
    }

    // Writes only open-on-connect, on top of what is already saved on disk. The daemon reads it at each plug-in, so
    // it is saved at once, like the tray icon. Unsaved edits to the other settings stay unsaved.
    void saveAutoLaunch(bool on) {
        QVariantMap onDisk = saved_;
        onDisk["auto_launch_app"] = on;
        QString err;
        if (!saveConfig(onDisk, &err)) {
            setMessage(err);
            return;
        }
        saved_["auto_launch_app"] = on;
        cfg_["auto_launch_app"] = on;
        updateDirty();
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
            t(tenBit_), al(autoLaunch_), po(pointer_), tr(trayStyle_);




        set(encoder_, cfg_["encoder"]);
        tenBit_->setChecked(cfg_["ten_bit"].toBool());

        autoLaunch_->setChecked(cfg_["auto_launch_app"].toBool());
        pointer_->setChecked(cfg_["pointer_handoff"].toBool());
        set(trayStyle_, cfg_["tray_icon"]);

    }

    void updateDirty() {
        refreshTray();
        const bool dirty = cfg_ != saved_;
        updateMainButton();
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

        toolsMissing_ = !missing.isEmpty();
        updateMainButton();
        autostart_->setChecked(status_.autostart);
        updateDirty();
    }

    // About is an overlay over the whole settings window, not a window of its own: a dimmed layer with a card in the
    // middle. The card's corners follow the desktop's window corners (see windowCorners).
    void buildAbout() {
        aboutRounded_ = windowCorners() == WindowCorners::Rounded;
        aboutOverlay_ = new QWidget(this);
        aboutOverlay_->setObjectName("aboutOverlay");
        aboutOverlay_->setStyleSheet("#aboutOverlay { background: rgba(0, 0, 0, 120); }");
        aboutOverlay_->hide();
        auto* centre = new QHBoxLayout(aboutOverlay_);
        centre->setContentsMargins(0, 0, 0, 0);
        auto* column = new QVBoxLayout;
        column->setContentsMargins(0, 0, 0, 0);
        centre->addStretch(1);
        centre->addLayout(column);
        centre->addStretch(1);
        column->addStretch(1);

        aboutCard_ = new QFrame;
        aboutCard_->setObjectName("aboutCard");
        aboutCard_->setFixedWidth(420);
        // A rounded window clips its corners, so the card's content keeps clear of them.
        const int inset = aboutRounded_ ? 28 : 22;
        auto* layout = new QVBoxLayout(aboutCard_);
        layout->setContentsMargins(inset, inset, inset, inset - 6);
        layout->setSpacing(10);
        aboutLogo_ = new QLabel;
        aboutLogo_->setAlignment(Qt::AlignCenter);
        layout->addWidget(aboutLogo_);
        auto* version = new QLabel(QString("Version %1").arg(SLATE_VERSION));
        version->setAlignment(Qt::AlignCenter);
        version->setForegroundRole(QPalette::PlaceholderText);
        layout->addWidget(version);
        auto* about = new QLabel(
            "Slate turns an Android tablet or phone into a USB second screen and a graphics tablet for Linux.<br><br>"
            "Slate is a fork of <a href=\"https://github.com/majmichu1/UScreen\">UScreen</a> by majmichu1, used under "
            "the MIT license. Slate's own changes are free software under the GPL, version 3 or later.<br><br>"
            "Built by Zakky Hidayat.");
        about->setWordWrap(true);
        about->setOpenExternalLinks(true);
        about->setTextFormat(Qt::RichText);
        layout->addWidget(about);
        auto* buttons = new QHBoxLayout;
        auto* github = new QPushButton("GitHub");
        github->setToolTip("https://github.com/zakkyhidayat/Slate");
        github->setIcon(githubIcon(palette()));
        connect(github, &QPushButton::clicked, this,
                [] { QDesktopServices::openUrl(QUrl("https://github.com/zakkyhidayat/Slate")); });
        auto* close = new QPushButton("Close");
        close->setDefault(true);
        connect(close, &QPushButton::clicked, this, [this] { aboutOverlay_->hide(); });
        buttons->addWidget(github);
        buttons->addStretch(1);
        buttons->addWidget(close);
        layout->addLayout(buttons);

        column->addWidget(aboutCard_, 0, Qt::AlignCenter);
        column->addStretch(1);
        applyAboutTheme();
    }

    // The card's colour, its corners and the logo follow the palette in use right now, and the corner radius the
    // desktop uses for windows.
    void applyAboutTheme() {
        if (!aboutCard_) return;
        aboutCard_->setStyleSheet(QString("#aboutCard { background: palette(window); border-radius: %1px; }")
                                      .arg(aboutRounded_ ? 12 : 0));
        aboutLogo_->setPixmap(logoPixmap(palette(), devicePixelRatioF(), 44));
    }

    // Shows the About overlay over the settings window; Close, or Escape, hides it.
    void showAbout() {
        if (!aboutOverlay_) return;
        aboutOverlay_->setGeometry(rect());
        aboutOverlay_->raise();
        aboutOverlay_->show();
        aboutOverlay_->setFocus();
    }

    // The one button: Start, Stop, or Restart when there are changes to apply to a running daemon. It is greyed out
    // while a tool is missing. Several devices can connect at once, so there is no "waiting" state.
    void updateMainButton() {
        if (!startStop_) return;
        const bool dirty = cfg_ != saved_;
        QString label, iconName, tip;
        if (status_.daemonRunning) {
            if (dirty) {
                label = "Restart";
                iconName = "view-refresh";
                tip = "Checks the encoder, saves the settings and restarts Slate. Connected devices reconnect. (Ctrl+S)";
            } else {
                label = "Stop";
                iconName = "media-playback-stop";
                tip = "Stops Slate. Connected devices disconnect.";
            }
        } else {
            label = "Start";
            iconName = "media-playback-start";
            if (toolsMissing_) tip = "Install the missing tools first. Hover the status icon for details.";
            else if (dirty) tip = "Checks the encoder, saves the settings and starts Slate. Devices connect when plugged in. (Ctrl+S)";
            else tip = "Starts Slate. Devices connect when plugged in.";
        }
        startStop_->setText(label);
        startStop_->setIcon(QIcon::fromTheme(iconName));
        startStop_->setToolTip(tip);
        // Starting needs every tool; stopping is always possible.
        startStop_->setEnabled(!busy_ && (status_.daemonRunning || !toolsMissing_));
    }

    void onMainButton() {
        if (busy_) return;
        const bool dirty = cfg_ != saved_;
        if (dirty) {
            startAfterApply_ = !status_.daemonRunning;  // Start with changes: save them, then start
            apply();                                      // Restart with changes: save them, then restart
            return;
        }
        toggleDaemon();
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
            startAfterApply_ = false;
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
        } else if (startAfterApply_) {
            QString startErr;
            startDaemon(&startErr);
            setMessage(startErr.isEmpty() ? "Settings saved — starting" : startErr);
            QTimer::singleShot(700, this, &SettingsWindow::refreshStatus);
        } else {
            setMessage("Settings saved");
        }
        startAfterApply_ = false;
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
    // `slate-gui --screenshot FILE` saves a picture of the window once it has settled, then quits. Used for the
    // pictures in the documentation.
    const QStringList args = app.arguments();
    const int shotAbout = args.indexOf("--screenshot-about");
    if (shotAbout >= 0 && shotAbout + 1 < args.size()) {
        const QString file = args.at(shotAbout + 1);
        QTimer::singleShot(1500, &w, [&w, file] { w.screenshotAbout(file); });
    }
    const int shot = args.indexOf("--screenshot");
    if (shot >= 0 && shot + 1 < args.size()) {
        const QString file = args.at(shot + 1);
        QTimer::singleShot(4000, &w, [&w, &app, file] {
            w.grab().save(file);
            app.quit();
        });
    }
    return app.exec();
}

#include "main.moc"
