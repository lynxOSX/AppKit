/* AppKit — lynxOS application framework (implementation).
   See AppKit.h; the naming follows the macOS 10.6 SDK on Qt 6 Widgets. */

#include "AppKit.h"

#include <QApplication>
#include <QCalendarWidget>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDial>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFontDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressBar>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <cstring>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStyleFactory>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextEdit>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QtMath>
#include <QDialog>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QAbstractNativeEventFilter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QShortcut>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariant>
#include <QtGui/qguiapplication_platform.h>

#include <xcb/xcb.h>

#include <unistd.h>
#include <limits.h>

#include <X11/Xlib.h>
#include <X11/Xatom.h>
#undef KeyPress
#undef KeyRelease

/* ------------------------------------------------------------------ */
/* NSBundle                                                           */

NSBundle *NSBundle::mainBundle()
{
    static NSBundle *b = nullptr;
    if (!b) b = new NSBundle();
    return b;
}

NSBundle::NSBundle()
{
    char exe[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) return;
    exe[n] = '\0';
    QString exePath = QString::fromLocal8Bit(exe);
    QFileInfo fi(exePath);
    /* a bundle binary lives at <root>/Contents/lynxOS/<exe>; when run
       from a build tree, fall back to the executable's directory */
    QDir dir = fi.dir();                    /* …/Contents/lynxOS */
    if (dir.dirName() == "lynxOS" && dir.cdUp() &&
        dir.dirName() == "Contents" && dir.cdUp())
        bundlePath_ = dir.absolutePath();   /* the bundle root */
    else
        bundlePath_ = fi.absolutePath();
}

QVariant NSBundle::objectForInfoDictionaryKey(const QString &key) const
{
    QFile f(bundlePath_ + "/Contents/Info.json");
    if (!f.open(QIODevice::ReadOnly)) return QVariant();
    QJsonDocument d = QJsonDocument::fromJson(f.readAll());
    return d.object().value(key).toVariant();
}

QString NSBundle::pathForResource(const QString &name,
                                  const QString &ext) const
{
    QString p = bundlePath_ + "/Contents/Resources/" + name;
    if (!ext.isEmpty()) p += "." + ext;
    return QFileInfo::exists(p) ? p : QString();
}

/* ------------------------------------------------------------------ */
/* System icons — the freedesktop layout, resolved by path (never     */
/* through QIcon):                                                    */
/*   /usr/share/icons/<theme>/<size>x<size>/<category>/<name>.png     */
/* The installed themes are discovered from the directory itself, so  */
/* any icon theme on the system works, not just hicolor.              */

static QPixmap systemDialogIcon(const char *name)
{
    static QStringList themes;
    if (themes.isEmpty()) {
        QDir icons("/usr/share/icons");
        themes = icons.entryList(QDir::Dirs | QDir::NoDotAndDotDot,
                                 QDir::Name);
        themes.removeAll("hicolor");
        themes.append("hicolor");   /* the freedesktop fallback, last */
    }
    static const int sizes[] = { 48, 32, 64, 24, 16 };
    static const char *cats[] = { "status", "apps", "actions",
                                  "devices", "places", "mimetypes" };
    for (const QString &theme : themes)
        for (int size : sizes)
            for (const char *cat : cats) {
                const QString p = QString("/usr/share/icons/%1/%2x%2/%3/%4.png")
                                      .arg(theme).arg(size).arg(cat).arg(name);
                if (QFileInfo::exists(p))
                    return QPixmap(p);
            }
    return QPixmap();
}

/* The bundle's app icon (used by alerts and the about panel). */
static QPixmap bundleAppIcon()
{
    NSBundle *b = NSBundle::mainBundle();
    return QPixmap(b->pathForResource(
        b->objectForInfoDictionaryKey("CFBundleIconFile")
            .toString().replace(".png", ""), "png"));
}

/* ------------------------------------------------------------------ */
/* WindowServerWM caption protocol                                    */

void NSSetWindowCompactTitlebar(QWidget *widget, bool compact)
{
    /* the WM reads this property when it first manages the window, so
       it must be set before the window is shown; a private display
       connection keeps AppKit free of Qt platform-plugin internals */
    Display *d = XOpenDisplay(nullptr);
    if (!d || !widget) return;
    const Atom a = XInternAtom(d, "_LYNX_WM_COMPACT_CAPTION", False);
    const unsigned long v = compact ? 1 : 0;
    XChangeProperty(d, widget->winId(), a, XA_CARDINAL, 32,
                    PropModeReplace, (unsigned char *)&v, 1);
    XCloseDisplay(d);
}

void NSSetWindowUnifiedToolbar(QWidget *widget, bool unified)
{
    Display *d = XOpenDisplay(nullptr);
    if (!d || !widget) return;
    const Atom a = XInternAtom(d, "_LYNX_WM_UNIFIED_TOOLBAR", False);
    const unsigned long v = unified ? 1 : 0;
    XChangeProperty(d, widget->winId(), a, XA_CARDINAL, 32,
                    PropModeReplace, (unsigned char *)&v, 1);
    XCloseDisplay(d);
}

void NSSetWindowTextured(QWidget *widget, bool textured)
{
    Display *d = XOpenDisplay(nullptr);
    if (!d || !widget) return;
    const Atom a = XInternAtom(d, "_LYNX_WM_UNIFIED_TOOLBAR", False);
    const unsigned long v = textured ? 2 : 0;
    XChangeProperty(d, widget->winId(), a, XA_CARDINAL, 32,
                    PropModeReplace, (unsigned char *)&v, 1);
    XCloseDisplay(d);
}

/* ------------------------------------------------------------------ */
/* The system menu bar (SystemUIServer)                               */
/*                                                                    */
/* Apps PUBLISH their menus; the bar renders whatever the frontmost   */
/* app published — nothing is hardcoded in the bar. Two channels:     */
/*                                                                    */
/*   _LYNX_GLOBAL_MENU  UTF8_STRING on every app window that has a    */
/*                      main menu; the active window wins.            */
/*   _LYNX_DEFAULT_MENU UTF8_STRING on the root window — the default  */
/*                      app's menus (the Finder-clone fallback), what */
/*                      the bar shows when no window is active.       */
/*                                                                    */
/* Both hold JSON:                                                    */
/*   { "appName": "Finder",                                           */
/*     "appMenu": [ { "id": 1, "title": "About Finder" } ],           */
/*     "menus":  [ { "title": "File", "items": [ ... ] } ] }          */
/* Items: { "id": n, "title": t, "key": "Ctrl+Q", "enabled": false,   */
/*          "submenu": [...] } or { "sep": true }.                    */
/*                                                                    */
/* Activation goes back the same way: SystemUIServer sends a          */
/* ClientMessage of type _LYNX_MENU_ACTION (format 32, data.l[0] =    */
/* the item id) to the window — or to the root for the default app,   */
/* which must XSelectInput(root, StructureNotifyMask) to receive it.  */
/* The dispatch map below triggers the matching QAction.              */

static QHash<int, QAction *> g_menuItemsById;
static int g_nextMenuItemId = 1;
static QByteArray g_lastGlobalMenuJson;

static QString lynxAppName()
{
    QString name = NSApplication::sharedApplication()->applicationName();
    if (name.isEmpty())
        name = QCoreApplication::applicationName();
    if (name.isEmpty())
        name = QFileInfo(QCoreApplication::applicationFilePath())
                   .completeBaseName();
    return name;
}

static QJsonObject lynxSerializeAction(QAction *a)
{
    QJsonObject o;
    const int id = g_nextMenuItemId++;
    g_menuItemsById.insert(id, a);
    o["id"] = id;
    o["title"] = a->text();
    if (!a->shortcut().isEmpty())
        o["key"] = a->shortcut().toString();
    if (!a->isEnabled())
        o["enabled"] = false;
    return o;
}

static QJsonArray lynxSerializeItems(const QList<QAction *> &actions)
{
    QJsonArray items;
    for (QAction *a : actions) {
        if (a->isSeparator()) {
            items.append(QJsonObject{ {"sep", true} });
        } else if (QMenu *sub = a->menu()) {
            QJsonObject o;
            o["title"] = a->text();
            o["submenu"] = lynxSerializeItems(sub->actions());
            items.append(o);
        } else {
            items.append(lynxSerializeAction(a));
        }
    }
    return items;
}

/* Hide all visible top-level windows of this application (⌘H). */
static void lynxHideApp()
{
    for (QWidget *w : QApplication::topLevelWidgets()) {
        const Qt::WindowType wt = w->windowType();
        if (w->isVisible() && wt != Qt::Popup && wt != Qt::ToolTip &&
            wt != Qt::SplashScreen &&
            !(w->windowFlags() & Qt::X11BypassWindowManagerHint)) {
            w->showMinimized();
        }
    }
}

/* Iconify all other normal X11 windows on the display (⌥⌘H). */
static void lynxHideOthers()
{
    Display *d = XOpenDisplay(nullptr);
    if (!d) return;
    const Window root = DefaultRootWindow(d);
    const int screen = DefaultScreen(d);
    const Atom listAtom = XInternAtom(d, "_NET_CLIENT_LIST", False);
    const Atom typeAtom = XInternAtom(d, "_NET_WM_WINDOW_TYPE", False);
    const Atom dockAtom = XInternAtom(d, "_NET_WM_WINDOW_TYPE_DOCK", False);
    const Atom deskAtom = XInternAtom(d, "_NET_WM_WINDOW_TYPE_DESKTOP", False);

    QSet<Window> ownWins;
    for (QWidget *w : QApplication::topLevelWidgets()) {
        if (w->testAttribute(Qt::WA_WState_Created))
            ownWins.insert(static_cast<Window>(w->winId()));
    }

    Atom actualType = None;
    int fmt = 0;
    unsigned long n = 0, left = 0;
    unsigned char *data = nullptr;
    if (XGetWindowProperty(d, root, listAtom, 0, 1024, False, XA_WINDOW,
                           &actualType, &fmt, &n, &left, &data) == Success && data) {
        auto *wins = reinterpret_cast<Window *>(data);
        for (unsigned long i = 0; i < n; ++i) {
            if (ownWins.contains(wins[i])) continue;
            Atom wtType = None;
            int wtFmt = 0;
            unsigned long wtN = 0, wtLeft = 0;
            unsigned char *wtData = nullptr;
            bool skip = false;
            if (XGetWindowProperty(d, wins[i], typeAtom, 0, 8, False, XA_ATOM,
                                   &wtType, &wtFmt, &wtN, &wtLeft, &wtData) == Success && wtData) {
                auto *atoms = reinterpret_cast<Atom *>(wtData);
                for (unsigned long j = 0; j < wtN; ++j) {
                    if (atoms[j] == dockAtom || atoms[j] == deskAtom) skip = true;
                }
                XFree(wtData);
            }
            if (!skip)
                XIconifyWindow(d, wins[i], screen);
        }
        XFree(data);
    }
    XFlush(d);
    XCloseDisplay(d);
}

/* Restore all hidden/minimized windows (Show All). */
static void lynxShowAllApps()
{
    for (QWidget *w : QApplication::topLevelWidgets()) {
        if (w->isMinimized())
            w->showNormal();
    }
    Display *d = XOpenDisplay(nullptr);
    if (!d) return;
    const Window root = DefaultRootWindow(d);
    const Atom listAtom = XInternAtom(d, "_NET_CLIENT_LIST", False);
    const Atom stateAtom = XInternAtom(d, "_NET_WM_STATE", False);
    const Atom hiddenAtom = XInternAtom(d, "_NET_WM_STATE_HIDDEN", False);
    Atom actualType = None;
    int fmt = 0;
    unsigned long n = 0, left = 0;
    unsigned char *data = nullptr;
    if (XGetWindowProperty(d, root, listAtom, 0, 1024, False, XA_WINDOW,
                           &actualType, &fmt, &n, &left, &data) == Success && data) {
        auto *wins = reinterpret_cast<Window *>(data);
        for (unsigned long i = 0; i < n; ++i) {
            Atom stType = None;
            int stFmt = 0;
            unsigned long stN = 0, stLeft = 0;
            unsigned char *stData = nullptr;
            bool isHidden = false;
            if (XGetWindowProperty(d, wins[i], stateAtom, 0, 16, False, XA_ATOM,
                                   &stType, &stFmt, &stN, &stLeft, &stData) == Success && stData) {
                auto *atoms = reinterpret_cast<Atom *>(stData);
                for (unsigned long j = 0; j < stN; ++j)
                    if (atoms[j] == hiddenAtom) isHidden = true;
                XFree(stData);
            }
            if (isHidden)
                XMapWindow(d, wins[i]);
        }
        XFree(data);
    }
    XFlush(d);
    XCloseDisplay(d);
}

/* Invoke a standard editing slot ("undo", "redo", "cut", "copy", "paste",
   "selectAll", "del") on whichever widget currently holds keyboard focus. */
static void lynxInvokeFocusEdit(const char *slotName)
{
    if (QWidget *fw = QApplication::focusWidget()) {
        if (!QMetaObject::invokeMethod(fw, slotName)) {
            if (strcmp(slotName, "del") == 0) {
                QKeyEvent ev(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
                QApplication::sendEvent(fw, &ev);
            }
        }
    }
}

/* The standard Mac OS X 10.6 app menu every app gets until it replaces one:
   About / sep / Hide <App> / Hide Others / Show All / sep / Quit <App>. */
static NSMenu *lynxDefaultAppMenu()
{
    static NSMenu *cached = nullptr;
    if (cached) return cached;
    NSApplication *app = NSApplication::sharedApplication();
    const QString name = lynxAppName();
    NSMenu *m = new NSMenu(name);
    m->addItem(new NSMenuItem(QObject::tr("About %1").arg(name),
        [app] { app->orderFrontStandardAboutPanel(); }));
    m->addSeparator();
    m->addItem(new NSMenuItem(QObject::tr("Hide %1").arg(name),
        [] { lynxHideApp(); }, "Ctrl+H"));
    m->addItem(new NSMenuItem(QObject::tr("Hide Others"),
        [] { lynxHideOthers(); }, "Alt+Ctrl+H"));
    m->addItem(new NSMenuItem(QObject::tr("Show All"),
        [] { lynxShowAllApps(); }));
    m->addSeparator();
    m->addItem(new NSMenuItem(QObject::tr("Quit %1").arg(name),
        [] { QApplication::quit(); }, "Ctrl+Q"));
    cached = m;
    return cached;
}

/* Default Mac OS X 10.6 Edit menu (included automatically unless the app adds its own). */
static NSMenu *lynxDefaultEditMenu()
{
    static NSMenu *cached = nullptr;
    if (cached) return cached;
    NSMenu *m = new NSMenu(QObject::tr("Edit"));
    m->addItem(new NSMenuItem(QObject::tr("Undo"), [] { lynxInvokeFocusEdit("undo"); }, "Ctrl+Z"));
    m->addItem(new NSMenuItem(QObject::tr("Redo"), [] { lynxInvokeFocusEdit("redo"); }, "Ctrl+Shift+Z"));
    m->addSeparator();
    m->addItem(new NSMenuItem(QObject::tr("Cut"), [] { lynxInvokeFocusEdit("cut"); }, "Ctrl+X"));
    m->addItem(new NSMenuItem(QObject::tr("Copy"), [] { lynxInvokeFocusEdit("copy"); }, "Ctrl+C"));
    m->addItem(new NSMenuItem(QObject::tr("Paste"), [] { lynxInvokeFocusEdit("paste"); }, "Ctrl+V"));
    m->addItem(new NSMenuItem(QObject::tr("Delete"), [] { lynxInvokeFocusEdit("del"); }));
    m->addItem(new NSMenuItem(QObject::tr("Select All"), [] { lynxInvokeFocusEdit("selectAll"); }, "Ctrl+A"));
    m->addSeparator();

    NSMenu *findSub = new NSMenu(QObject::tr("Find"));
    auto *f1 = new NSMenuItem(QObject::tr("Find…"), nullptr, "Ctrl+F"); f1->setEnabled(false); findSub->addItem(f1);
    auto *f2 = new NSMenuItem(QObject::tr("Find Next"), nullptr, "Ctrl+G"); f2->setEnabled(false); findSub->addItem(f2);
    auto *f3 = new NSMenuItem(QObject::tr("Find Previous"), nullptr, "Ctrl+Shift+G"); f3->setEnabled(false); findSub->addItem(f3);
    auto *f4 = new NSMenuItem(QObject::tr("Use Selection for Find"), nullptr, "Ctrl+E"); f4->setEnabled(false); findSub->addItem(f4);
    auto *findItem = new NSMenuItem(QObject::tr("Find"));
    findItem->setSubmenu(findSub);
    m->addItem(findItem);

    NSMenu *speechSub = new NSMenu(QObject::tr("Speech"));
    auto *s1 = new NSMenuItem(QObject::tr("Start Speaking")); s1->setEnabled(false); speechSub->addItem(s1);
    auto *s2 = new NSMenuItem(QObject::tr("Stop Speaking")); s2->setEnabled(false); speechSub->addItem(s2);
    auto *speechItem = new NSMenuItem(QObject::tr("Speech"));
    speechItem->setSubmenu(speechSub);
    m->addItem(speechItem);

    m->addSeparator();
    auto *spec = new NSMenuItem(QObject::tr("Special Characters…"), nullptr, "Alt+Ctrl+T");
    spec->setEnabled(false);
    m->addItem(spec);

    cached = m;
    return cached;
}

/* Default Mac OS X 10.6 Window menu (included automatically unless the app adds its own). */
static NSMenu *lynxDefaultWindowMenu()
{
    static NSMenu *cached = nullptr;
    if (cached) return cached;
    NSMenu *m = new NSMenu(QObject::tr("Window"));
    m->addItem(new NSMenuItem(QObject::tr("Minimize"), [] {
        if (QWidget *w = QApplication::activeWindow()) w->showMinimized();
    }, "Ctrl+M"));
    m->addItem(new NSMenuItem(QObject::tr("Zoom"), [] {
        if (QWidget *w = QApplication::activeWindow()) {
            if (w->isMaximized()) w->showNormal();
            else w->showMaximized();
        }
    }));
    m->addSeparator();
    m->addItem(new NSMenuItem(QObject::tr("Bring All to Front"), [] {
        for (QWidget *w : QApplication::topLevelWidgets()) {
            const Qt::WindowType wt = w->windowType();
            if (w->isVisible() && wt != Qt::Popup && wt != Qt::ToolTip &&
                wt != Qt::SplashScreen &&
                !(w->windowFlags() & Qt::X11BypassWindowManagerHint)) {
                if (w->isMinimized()) w->showNormal();
                w->raise();
            }
        }
    }));
    cached = m;
    return cached;
}

/* menus: (title, items) pairs — a window bar's titled menus, or the
   single default-application menu */
static QByteArray
lynxSerializeMenu(const QList<QAction *> &appMenuItems,
                  const QVector<QPair<QString, QList<QAction *>>> &menus)
{
    QJsonObject root;
    root["appName"] = lynxAppName();

    QJsonArray appMenu;
    for (QAction *a : appMenuItems)
        appMenu.append(a->isSeparator() ? QJsonObject{ {"sep", true} }
                                        : lynxSerializeAction(a));
    root["appMenu"] = appMenu;

    QJsonArray jsonMenus;
    for (const auto &menu : menus) {
        QJsonObject m;
        m["title"] = menu.first;
        m["items"] = lynxSerializeItems(menu.second);
        jsonMenus.append(m);
    }
    root["menus"] = jsonMenus;

    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

static Display *lynxXDisplay()
{
    /* a private Xlib connection for the property writes; the atoms are
       server-side, so they match the numbers Qt's xcb events carry */
    return XOpenDisplay(nullptr);
}

static Atom lynxAtom(const char *name)
{
    static QHash<QString, Atom> cache;
    if (!cache.contains(name)) {
        if (Display *d = XOpenDisplay(nullptr)) {
            cache.insert(name, XInternAtom(d, name, False));
            XCloseDisplay(d);
        }
    }
    return cache.value(name);
}

static void lynxPublish(const Atom atom, const Window win,
                        const QByteArray &json)
{
    if (Display *d = lynxXDisplay()) {
        const Atom utf8 = XInternAtom(d, "UTF8_STRING", False);
        XChangeProperty(d, win, atom, utf8, 8, PropModeReplace,
                        (const unsigned char *)json.constData(),
                        json.size());
        XCloseDisplay(d);
    }
}

/* ---- dispatch: SystemUIServer's _LYNX_MENU_ACTION ClientMessages --- */

class LynxMenuActionFilter : public QAbstractNativeEventFilter {
public:
    bool nativeEventFilter(const QByteArray &type, void *message,
                           qintptr *) override
    {
        if (type != "xcb_generic_event_t") return false;
        auto *ev = static_cast<xcb_generic_event_t *>(message);
        if ((ev->response_type & 0x7f) != XCB_CLIENT_MESSAGE) return false;
        auto *cm = reinterpret_cast<xcb_client_message_event_t *>(ev);
        if (cm->format != 32 || cm->type != lynxAtom("_LYNX_MENU_ACTION"))
            return false;
        if (QAction *a = g_menuItemsById.value(cm->data.data32[0])) {
            a->trigger();
            return true;
        }
        return false;
    }
};

/* Automatically inherit the app's main window menu onto secondary windows & dialogs
   (panels, alerts, About box, file/color/font pickers) so SystemUIServer stays populated. */
class LynxInheritMenuFilter : public QObject {
public:
    bool eventFilter(QObject *obj, QEvent *ev) override
    {
        if ((ev->type() == QEvent::Show || ev->type() == QEvent::WinIdChange) &&
            !g_lastGlobalMenuJson.isEmpty()) {
            if (auto *w = qobject_cast<QWidget *>(obj)) {
                const Qt::WindowType wt = w->windowType();
                if (w->isWindow() &&
                    wt != Qt::Popup && wt != Qt::ToolTip &&
                    wt != Qt::SplashScreen &&
                    !(w->windowFlags() & Qt::X11BypassWindowManagerHint) &&
                    !w->property("lynxHasOwnMenu").toBool()) {
                    lynxPublish(lynxAtom("_LYNX_GLOBAL_MENU"), w->winId(), g_lastGlobalMenuJson);
                }
            }
        }
        return QObject::eventFilter(obj, ev);
    }
};

/* ------------------------------------------------------------------ */
/* NSApplication                                                      */

NSApplication *NSApplication::shared_ = nullptr;

NSApplication::NSApplication(int &argc, char **argv)
{
    (void)argc;
    (void)argv;
    /* QApplication is created in sharedApplication(). */
}

NSApplication *NSApplication::sharedApplication()
{
    if (!shared_) {
        static int dummy_argc = 1;
        static char dummy_argv0[] = "app";
        static char *dummy_argv[1] = { dummy_argv0 };
        (void)new QApplication(dummy_argc, dummy_argv);
        if (qEnvironmentVariableIsEmpty("QT_STYLE_OVERRIDE") &&
            QStyleFactory::keys().contains(QStringLiteral("aqua"), Qt::CaseInsensitive)) {
            QApplication::setStyle(QStringLiteral("aqua"));
        }
        QApplication::setQuitOnLastWindowClosed(true);
        shared_ = new NSApplication(dummy_argc, dummy_argv);
        static LynxMenuActionFilter menuFilter;
        qApp->installNativeEventFilter(&menuFilter);
        static LynxInheritMenuFilter inheritMenuFilter;
        qApp->installEventFilter(&inheritMenuFilter);
        shared_->setApplicationName(
            NSBundle::mainBundle()
                ->objectForInfoDictionaryKey("CFBundleDisplayName")
                .toString());
    }
    return shared_;
}

void NSApplication::run()
{
    QApplication::exec();
}

void NSApplication::setApplicationName(const QString &name)
{
    name_ = name;
    QApplication::setApplicationName(name);
}

QString NSApplication::applicationName() const
{
    return name_;
}

void NSApplication::activateIgnoringOtherApps()
{
    /* Qt raises all windows by default; nothing to do on lynxOS. */
}

void NSApplication::setApplicationMenu(NSMenu *menu)
{
    appMenu_ = menu;
}

void NSApplication::setDefaultApplicationMenu(NSMenu *menu)
{
    Display *d = lynxXDisplay();
    if (!d) return;
    const Window root = DefaultRootWindow(d);
    if (!menu) {
        XDeleteProperty(d, root, lynxAtom("_LYNX_DEFAULT_MENU"));
        XCloseDisplay(d);
        return;
    }
    const QByteArray json = lynxSerializeMenu(
        appMenu_ ? appMenu_->qtActions()
                 : lynxDefaultAppMenu()->qtActions(),
        { qMakePair(menu->title(), menu->qtActions()) });
    lynxPublish(lynxAtom("_LYNX_DEFAULT_MENU"), root, json);
    /* stamp our PID so SystemUIServer can drop the fallback when this
       app dies without cleaning up (a crash leaves the property) */
    const unsigned long pid = static_cast<unsigned long>(getpid());
    XChangeProperty(d, root, lynxAtom("_LYNX_DEFAULT_MENU_PID"),
                    XA_CARDINAL, 32, PropModeReplace,
                    (const unsigned char *)&pid, 1);
    /* receive the activation ClientMessages on the root (SystemUIServer
       sends with event_mask = StructureNotifyMask) */
    XSelectInput(d, root, StructureNotifyMask);
    XCloseDisplay(d);
}

void NSApplication::orderFrontStandardAboutPanel()
{
    NSBundle *b = NSBundle::mainBundle();
    const QString disp = b->objectForInfoDictionaryKey("CFBundleDisplayName").toString();
    const QString name = b->objectForInfoDictionaryKey("CFBundleName").toString();
    const QString ver = b->objectForInfoDictionaryKey("CFBundleShortVersionString").toString();
    const QString build = b->objectForInfoDictionaryKey("CFBundleVersion").toString();
    const QString cr = b->objectForInfoDictionaryKey("NSHumanReadableCopyright").toString();
    const QString desc = b->objectForInfoDictionaryKey("NSApplicationDescription").toString();

    QString appTitle = !disp.isEmpty() ? disp : (!name.isEmpty() ? name : lynxAppName());
    if (appTitle.isEmpty()) appTitle = QStringLiteral("Application");

    QDialog *panel = new QDialog(nullptr,
                                 Qt::Dialog | Qt::WindowTitleHint |
                                 Qt::WindowMinimizeButtonHint |
                                 Qt::WindowCloseButtonHint |
                                 Qt::CustomizeWindowHint);
    panel->setAttribute(Qt::WA_DeleteOnClose);
    /* Mac OS X 10.6 About windows have a clean blank titlebar (no title text). */
    panel->setWindowTitle(QStringLiteral(" "));
    panel->setMinimumWidth(285);

    auto *lay = new QVBoxLayout(panel);
    lay->setContentsMargins(24, 20, 24, 20);
    lay->setSpacing(4);

    /* App icon from bundle, falling back to authentic 10.6 system app icon */
    QPixmap iconPm;
    const QString iconKey = b->objectForInfoDictionaryKey("CFBundleIconFile").toString();
    if (!iconKey.isEmpty()) {
        QString key = iconKey;
        key.replace(".png", "");
        const QString iconPath = b->pathForResource(key, "png");
        if (!iconPath.isEmpty())
            iconPm = QPixmap(iconPath);
    }
    if (iconPm.isNull()) iconPm = systemDialogIcon("application-x-executable");
    if (iconPm.isNull()) iconPm = systemDialogIcon("finder");
    if (!iconPm.isNull()) {
        QLabel *icon = new QLabel(panel);
        icon->setPixmap(iconPm.scaled(
            64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        icon->setAlignment(Qt::AlignCenter);
        lay->addWidget(icon);
        lay->addSpacing(10);
    }

    /* App name, 14px bold Lucida Grande (exact 10.6 standard About panel) */
    auto *title = new QLabel(appTitle, panel);
    QFont bold = title->font();
    bold.setPixelSize(14);
    bold.setBold(true);
    title->setFont(bold);
    title->setAlignment(Qt::AlignCenter);
    lay->addWidget(title);

    /* Version line */
    QString verText = !ver.isEmpty()
        ? QObject::tr("Version %1").arg(ver)
        : QStringLiteral("Version 1.0");
    if (!build.isEmpty())
        verText += QObject::tr(" (%1)").arg(build);
    auto *lv = new QLabel(verText, panel);
    QFont verFont = lv->font();
    verFont.setPixelSize(11);
    lv->setFont(verFont);
    lv->setAlignment(Qt::AlignCenter);
    lay->addWidget(lv);

    /* Optional one-line description */
    if (!desc.isEmpty()) {
        lay->addSpacing(6);
        auto *dv = new QLabel(desc, panel);
        dv->setFont(verFont);
        dv->setAlignment(Qt::AlignCenter);
        dv->setWordWrap(true);
        lay->addWidget(dv);
    }

    /* Copyright line */
    lay->addSpacing(12);
    auto *c = new QLabel(!cr.isEmpty() ? cr : QStringLiteral("Copyright © lynxOS"), panel);
    QFont small = c->font();
    small.setPixelSize(10);
    c->setFont(small);
    c->setStyleSheet("QLabel { color: #555555; }");
    c->setAlignment(Qt::AlignCenter);
    c->setWordWrap(true);
    lay->addWidget(c);

    panel->adjustSize();
    panel->setFixedSize(panel->sizeHint().expandedTo(QSize(285, 185)));
    panel->show();
    panel->raise();
    panel->activateWindow();
}

/* ------------------------------------------------------------------ */
/* NSWindow                                                           */

namespace {

static void lynxSetCustomWindowAtom(QWidget *w)
{
    Display *d = lynxXDisplay();
    if (!d || !w) return;
    const Atom a = XInternAtom(d, "_LYNX_WM_CUSTOM_WINDOW", False);
    if (a == None) return;
    unsigned long one = 1;
    XChangeProperty(d, static_cast<Window>(w->winId()), a, XA_CARDINAL,
                    32, PropModeReplace,
                    reinterpret_cast<const unsigned char *>(&one), 1);
    XFlush(d);
}

/* Authentic Mac OS X 10.6 bottom-right corner resize grabber (sart_021.png).
   Dragging initiates _NET_WM_MOVERESIZE_SIZE_BOTTOMRIGHT (direction = 4)
   while WindowServerWM blocks frame edge/other-corner resizing for custom
   lynxOS NSWindows. */
class NSWindowResizeGrabber : public QWidget {
public:
    explicit NSWindowResizeGrabber(QMainWindow *win) : QWidget(win), win_(win)
    {
        setFixedSize(15, 15);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setCursor(Qt::SizeFDiagCursor);
        win_->installEventFilter(this);
        reposition();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (!win_ || (win_->minimumSize() == win_->maximumSize()))
            return;
        QPainter p(this);
        static QPixmap s_grab;
        if (s_grab.isNull())
            s_grab = QPixmap(QStringLiteral(":/aqua/resize_grabber.png"));
        if (!s_grab.isNull()) {
            p.drawPixmap(width() - s_grab.width(), height() - s_grab.height(), s_grab);
        } else {
            p.setPen(QColor(0x6E, 0x6E, 0x6E));
            for (int i = 0; i < 3; ++i) {
                int off = 3 + i * 4;
                p.drawLine(off, height() - 2, width() - 2, off);
            }
        }
    }

    void mousePressEvent(QMouseEvent *ev) override
    {
        if (ev->button() != Qt::LeftButton || !win_) return;
        if (win_->minimumSize() == win_->maximumSize()) return;
        Display *d = lynxXDisplay();
        if (!d) return;
        const QPoint gp = ev->globalPosition().toPoint();
        XUngrabPointer(d, CurrentTime);
        XEvent xev;
        std::memset(&xev, 0, sizeof(xev));
        xev.xclient.type = ClientMessage;
        xev.xclient.window = static_cast<Window>(win_->winId());
        xev.xclient.message_type = XInternAtom(d, "_NET_WM_MOVERESIZE", False);
        xev.xclient.format = 32;
        xev.xclient.data.l[0] = gp.x();
        xev.xclient.data.l[1] = gp.y();
        xev.xclient.data.l[2] = 4; /* _NET_WM_MOVERESIZE_SIZE_BOTTOMRIGHT */
        xev.xclient.data.l[3] = 1; /* Left button */
        xev.xclient.data.l[4] = 1; /* Normal application source */
        XSendEvent(d, DefaultRootWindow(d), False,
                   SubstructureRedirectMask | SubstructureNotifyMask, &xev);
        XFlush(d);
        ev->accept();
    }

    bool eventFilter(QObject *obj, QEvent *ev) override
    {
        if (obj == win_ && (ev->type() == QEvent::Resize || ev->type() == QEvent::Show ||
                            ev->type() == QEvent::LayoutRequest)) {
            reposition();
        }
        return QWidget::eventFilter(obj, ev);
    }

private:
    void reposition()
    {
        if (!win_) return;
        if (win_->minimumSize() == win_->maximumSize()) {
            hide();
            return;
        }
        show();
        move(win_->width() - width(), win_->height() - height());
        raise();
    }

    QMainWindow *win_;
};

} // namespace

NSWindow::NSWindow(const QString &title, int w, int h)
{
    win_ = new QMainWindow;
    win_->setWindowTitle(title);
    win_->resize(w, h);
    /* center like -[NSWindow center]-ish default placement */
    const QRect desk = QGuiApplication::primaryScreen()->geometry();
    win_->move(desk.x() + desk.width() / 2 - w / 2,
               desk.y() + desk.height() / 2 - h / 2);
    auto *central = new QWidget(win_);
    auto *lay = new QVBoxLayout(central);
    lay->setContentsMargins(16, 16, 16, 16);
    win_->setCentralWidget(central);
    lynxSetCustomWindowAtom(win_);
    new NSWindowResizeGrabber(win_);
}

NSWindow *NSWindow::windowWithTitle(const QString &title, int w, int h)
{
    return new NSWindow(title, w, h);
}

QWidget *NSWindow::contentView() const
{
    return win_->centralWidget();
}

QLayout *NSWindow::contentLayout() const
{
    return win_->centralWidget()->layout();
}

void NSWindow::setTitle(const QString &title)
{
    win_->setWindowTitle(title);
}

static void lynxPublishWindowMenus(QMainWindow *win)
{
    QMenuBar *bar = win->menuBar();
    NSApplication *app = NSApplication::sharedApplication();
    QVector<QPair<QString, QList<QAction *>>> menus;
    bool hasEdit = false, hasWindow = false;
    for (QAction *a : bar->actions()) {
        if (a->menu() && !a->isSeparator()) {
            const QString t = a->text();
            if (t.compare(QLatin1String("Edit"), Qt::CaseInsensitive) == 0) hasEdit = true;
            if (t.compare(QLatin1String("Window"), Qt::CaseInsensitive) == 0) hasWindow = true;
            menus.append(qMakePair(t, a->menu()->actions()));
        }
    }
    if (!hasEdit) {
        NSMenu *edit = lynxDefaultEditMenu();
        menus.append(qMakePair(edit->title(), edit->qtActions()));
    }
    if (!hasWindow) {
        NSMenu *winMenu = lynxDefaultWindowMenu();
        menus.append(qMakePair(winMenu->title(), winMenu->qtActions()));
        for (QAction *a : winMenu->qtActions()) {
            if (!a->shortcut().isEmpty() && !win->actions().contains(a)) {
                a->setShortcutContext(Qt::WindowShortcut);
                win->addAction(a);
            }
        }
    }
    NSMenu *appMenu = app->applicationMenu();
    if (!appMenu) appMenu = lynxDefaultAppMenu(); /* About / Hide / Hide Others / Show All / Quit */
    for (QAction *a : appMenu->qtActions()) {
        if (!a->shortcut().isEmpty() && !win->actions().contains(a)) {
            a->setShortcutContext(Qt::ApplicationShortcut);
            win->addAction(a);
        }
    }
    const QByteArray json = lynxSerializeMenu(appMenu->qtActions(), menus);
    g_lastGlobalMenuJson = json;
    win->setProperty("lynxHasOwnMenu", true);
    lynxPublish(lynxAtom("_LYNX_GLOBAL_MENU"), win->winId(), json);
    /* Also refresh any already-open secondary windows/dialogs that inherit this menu */
    for (QWidget *tw : QApplication::topLevelWidgets()) {
        const Qt::WindowType wt = tw->windowType();
        if (tw != win && tw->isVisible() &&
            wt != Qt::Popup && wt != Qt::ToolTip && wt != Qt::SplashScreen &&
            !(tw->windowFlags() & Qt::X11BypassWindowManagerHint) &&
            !tw->property("lynxHasOwnMenu").toBool()) {
            lynxPublish(lynxAtom("_LYNX_GLOBAL_MENU"), tw->winId(), json);
        }
    }
    /* Global menu lives in SystemUIServer's top bar — hide the in-window
       Qt menu bar so unified toolbars sit seamlessly beneath the WM titlebar. */
    bar->hide();
}

void NSWindow::setMainMenu(NSMenu *menu)
{
    /* like macOS: each NSMenu becomes one titled menu in the bar
       ("File", ...) whose items are the dropdown; the item that opens
       the about panel is conventionally "About <AppName>". */
    QMenuBar *bar = win_->menuBar();
    QMenu *m = new QMenu(menu->title(), win_);
    for (QAction *a : menu->qtActions()) {
        m->addAction(a);
        if (!a->shortcut().isEmpty() && !win_->actions().contains(a)) {
            a->setShortcutContext(Qt::WindowShortcut);
            win_->addAction(a);
        }
    }
    /* a popup that maps while the pointer is grabbed (button held on
       the menubar) loses its first paint; force a queued repaint right
       after it shows */
    QObject::connect(m, &QMenu::aboutToShow, m, [m] {
        QTimer::singleShot(0, m, [m] { m->update(); });
    });
    bar->addMenu(m);

    lynxPublishWindowMenus(win_);
}

namespace {

/* Keeps a textured NSWindow's metallic gradient seamlessly matched to
   WindowServerWM's active (#E2E2E2->#C4C4C4) vs inactive (#F4F4F4->#E6E6E6)
   caption-unified strip whenever the window gains or loses focus. */
class TexturedWindowFilter : public QObject {
public:
    explicit TexturedWindowFilter(QMainWindow *win) : QObject(win), win_(win) {
        apply(win_->isActiveWindow());
    }

    void apply(bool active)
    {
        if (active) {
            win_->setStyleSheet(
                "QMainWindow { background: qlineargradient(x1:0, y1:0, x2:0, y2:1,"
                "  stop:0 #c4c4c4, stop:1 #939393); }"
                "QMainWindow > QWidget { background: transparent; }"
                "QLabel, QCheckBox, QRadioButton { background: transparent; }");
        } else {
            win_->setStyleSheet(
                "QMainWindow { background: qlineargradient(x1:0, y1:0, x2:0, y2:1,"
                "  stop:0 #e6e6e6, stop:1 #cfcfcf); }"
                "QMainWindow > QWidget { background: transparent; }"
                "QLabel, QCheckBox, QRadioButton { background: transparent; }");
        }
    }

    bool eventFilter(QObject *obj, QEvent *ev) override
    {
        if (obj == win_) {
            if (ev->type() == QEvent::WindowActivate) apply(true);
            else if (ev->type() == QEvent::WindowDeactivate) apply(false);
            else if (ev->type() == QEvent::Show) apply(win_->isActiveWindow());
        }
        return QObject::eventFilter(obj, ev);
    }

private:
    QMainWindow *win_;
};

} // namespace

void NSWindow::setTextured(bool textured)
{
    NSSetWindowTextured(win_, textured);
    if (QObject *old = win_->findChild<QObject *>(QStringLiteral("lynxTexturedFilter"))) {
        win_->removeEventFilter(old);
        delete old;
    }
    if (textured) {
        auto *flt = new TexturedWindowFilter(win_);
        flt->setObjectName(QStringLiteral("lynxTexturedFilter"));
        win_->installEventFilter(flt);
    } else {
        win_->setStyleSheet(QString());
    }
}

void NSWindow::makeKeyAndOrderFront()
{
    lynxSetCustomWindowAtom(win_);
    if (!win_->property("lynxHasOwnMenu").toBool())
        lynxPublishWindowMenus(win_);
    win_->show();
    win_->raise();
    win_->activateWindow();
}

void NSWindow::close()
{
    win_->close();
}

/* ------------------------------------------------------------------ */
/* NSMenu / NSMenuItem                                                */

NSMenuItem::NSMenuItem(const QString &title, std::function<void()> action,
                       const QString &keyEquivalent)
    : title_(title), action_(std::move(action)), key_(keyEquivalent),
      submenu_(nullptr)
{
}

void NSMenuItem::setSubmenu(NSMenu *submenu)
{
    submenu_ = submenu;
}

void NSMenuItem::setEnabled(bool enabled)
{
    enabled_ = enabled;
}

void NSMenuItem::setState(NSInteger state)
{
    state_ = state;
}

void NSMenuItem::setIcon(const QIcon &icon)
{
    icon_ = icon;
}

NSMenu::NSMenu(const QString &title) : title_(title), bar_(nullptr)
{
}

void NSMenu::addItem(NSMenuItem *item)
{
    if (item->submenu_) {
        QMenu *m = new QMenu(item->title_);
        for (QAction *a : item->submenu_->qtActions())
            m->addAction(a);
        QAction *a = m->menuAction();
        a->setText(item->title_);
        actions_.append(a);
        return;
    }
    QAction *a = new QAction(item->title_);
    if (!item->key_.isEmpty())
        a->setShortcut(QKeySequence(item->key_));
    a->setEnabled(item->enabled_);
    if (!item->icon_.isNull())
        a->setIcon(item->icon_);
    if (item->state_ == NSOnState) {
        a->setCheckable(true);
        a->setChecked(true);
    } else if (item->state_ == NSMixedState) {
        a->setText(QStringLiteral("−  ") + item->title_);
    }
    if (item->action_) {
        std::function<void()> fn = item->action_;
        QObject::connect(a, &QAction::triggered, [fn] { fn(); });
    }
    actions_.append(a);
}

void NSMenu::addSeparator()
{
    actions_.append(new QAction(nullptr)); /* filled in by setAsMainMenu */
    actions_.last()->setSeparator(true);
}

void NSMenu::setAsMainMenu()
{
    /* the actions carry into whichever window is frontmost; NSWindow
       applies them through setMainMenu() */
}

void NSMenu::popUpContextMenu(const QPoint &globalPos, QWidget *parent)
{
    QMenu menu(title_, parent);
    for (QAction *a : actions_)
        menu.addAction(a);
    menu.exec(globalPos);
}

/* ------------------------------------------------------------------ */
/* NSAlert                                                            */

NSAlert::NSAlert() : style_(NSInformationalAlertStyle)
{
}

void NSAlert::setMessageText(const QString &message)
{
    message_ = message;
}

void NSAlert::setInformativeText(const QString &informativeText)
{
    info_ = informativeText;
}

void NSAlert::setAlertStyle(NSAlertStyle style)
{
    style_ = style;
}

void NSAlert::addButtonWithTitle(const QString &title)
{
    buttons_.append(title);
}

namespace {

/* Keeps a window-attached Snow Leopard sheet anchored directly beneath its
   parent window's titlebar whenever the parent moves or resizes. */
class SheetAnchorFilter : public QObject {
public:
    SheetAnchorFilter(QDialog *sheet, QWidget *parentWin)
        : QObject(sheet), sheet_(sheet), parent_(parentWin)
    {
        if (parent_) parent_->installEventFilter(this);
        reposition();
    }

    void reposition()
    {
        if (!sheet_ || !parent_ || !parent_->isVisible()) return;
        const QPoint topLeft = parent_->mapToGlobal(QPoint(0, 0));
        const int x = topLeft.x() + (parent_->width() - sheet_->width()) / 2;
        const int y = topLeft.y();
        sheet_->move(x, y);
    }

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override
    {
        if (obj == parent_ && (ev->type() == QEvent::Move ||
                               ev->type() == QEvent::Resize ||
                               ev->type() == QEvent::WindowActivate)) {
            reposition();
            if (sheet_->isVisible()) sheet_->raise();
        }
        return QObject::eventFilter(obj, ev);
    }

private:
    QDialog *sheet_;
    QWidget *parent_;
};

static NSModalResponse runAlertImpl(const QString &message, const QString &info,
                                    NSAlertStyle style, QStringList buttons,
                                    QWidget *sheetParent, bool asSheet)
{
    QWidget *parent = sheetParent ? sheetParent : QApplication::activeWindow();
    if (!parent) {
        for (QWidget *tw : QApplication::topLevelWidgets()) {
            if (tw->isVisible() && qobject_cast<QMainWindow *>(tw)) {
                parent = tw;
                break;
            }
        }
    }

    const Qt::WindowFlags flags = asSheet
        ? (Qt::Dialog | Qt::FramelessWindowHint)
        : (Qt::Dialog | Qt::WindowTitleHint | Qt::CustomizeWindowHint);
    QDialog box(parent, flags);
    box.setWindowModality(asSheet ? Qt::WindowModal : Qt::ApplicationModal);
    box.setWindowTitle(QStringLiteral(" "));
    if (asSheet) {
        /* Authentic 10.6 attached sheet chrome: subtle top shadow directly under
           parent titlebar, light #ECECEC body, crisp 1px grey sides & bottom. */
        box.setStyleSheet(
            "QDialog { background: qlineargradient(x1:0,y1:0,x2:0,y2:1,"
            "  stop:0 #cfcfcf, stop:0.04 #e8e8e8, stop:0.10 #eeeeee, stop:1 #ececec);"
            "  border-left: 1px solid #9e9e9e; border-right: 1px solid #9e9e9e;"
            "  border-bottom: 1px solid #8c8c8c; border-top: none; }");
    }

    /* Compact Mac OS X 10.6 NSAlert measurements (matching dialog_alert_info.png
       and dialog_sheet_attached.png): ~114-122px tall, tight 14px vertical padding. */
    auto *rootLay = new QHBoxLayout(&box);
    rootLay->setContentsMargins(24, 14, 20, 14);
    rootLay->setSpacing(16);

    QPixmap appIcon = bundleAppIcon();
    if (appIcon.isNull()) appIcon = systemDialogIcon("application-x-executable");
    if (appIcon.isNull()) appIcon = systemDialogIcon("finder");

    QPixmap alertIcon;
    if (style == NSCriticalAlertStyle) {
        QPixmap warn = systemDialogIcon("dialog-warning");
        if (!warn.isNull()) {
            alertIcon = QPixmap(64, 64);
            alertIcon.fill(Qt::transparent);
            QPainter p(&alertIcon);
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            p.drawPixmap(0, 0, warn.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            if (!appIcon.isNull())
                p.drawPixmap(34, 34, appIcon.scaled(30, 30, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        } else {
            alertIcon = appIcon;
        }
    } else {
        alertIcon = appIcon;
    }

    auto *iconLbl = new QLabel(&box);
    iconLbl->setFixedSize(64, 64);
    if (!alertIcon.isNull())
        iconLbl->setPixmap(alertIcon.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    rootLay->addWidget(iconLbl, 0, Qt::AlignTop | Qt::AlignLeft);

    auto *rightCol = new QVBoxLayout();
    rightCol->setContentsMargins(0, 0, 0, 0);
    rightCol->setSpacing(0);

    auto *msgLbl = new QLabel(message, &box);
    QFont msgFont = msgLbl->font();
    msgFont.setPixelSize(13);
    msgFont.setBold(true);
    msgLbl->setFont(msgFont);
    msgLbl->setWordWrap(true);
    rightCol->addWidget(msgLbl);

    if (!info.isEmpty()) {
        rightCol->addSpacing(6);
        auto *infoLbl = new QLabel(info, &box);
        QFont infoFont = infoLbl->font();
        infoFont.setPixelSize(11);
        infoFont.setBold(false);
        infoLbl->setFont(infoFont);
        infoLbl->setWordWrap(true);
        rightCol->addWidget(infoLbl);
    }

    rightCol->addSpacing(14);

    if (buttons.isEmpty())
        buttons.append(QObject::tr("OK"));

    int chosen = 0;
    auto *btnRow = new QHBoxLayout();
    btnRow->setContentsMargins(0, 0, 0, 0);
    btnRow->setSpacing(12);

    auto makeBtn = [&](int idx) -> QPushButton * {
        auto *b = new QPushButton(buttons[idx], &box);
        b->setMinimumWidth(82);
        if (idx == 0) {
            b->setDefault(true);
            b->setAutoDefault(true);
        }
        QObject::connect(b, &QPushButton::clicked, &box, [&box, &chosen, idx] {
            chosen = idx;
            box.accept();
        });
        return b;
    };

    if (buttons.size() >= 3) {
        btnRow->addWidget(makeBtn(2));
        btnRow->addStretch(1);
        btnRow->addWidget(makeBtn(1));
        btnRow->addWidget(makeBtn(0));
    } else if (buttons.size() == 2) {
        btnRow->addStretch(1);
        btnRow->addWidget(makeBtn(1));
        btnRow->addWidget(makeBtn(0));
    } else {
        btnRow->addStretch(1);
        btnRow->addWidget(makeBtn(0));
    }
    rightCol->addLayout(btnRow);
    rootLay->addLayout(rightCol, 1);

    const int targetW = (buttons.size() >= 3) ? 450 : 420;
    box.setFixedWidth(targetW);
    box.adjustSize();
    box.setFixedSize(targetW, qMax(114, box.sizeHint().height()));

    SheetAnchorFilter *anchor = nullptr;
    if (asSheet && parent && parent->isVisible()) {
        anchor = new SheetAnchorFilter(&box, parent);
        anchor->reposition();
    } else if (parent && parent->isVisible()) {
        const QRect pg = parent->frameGeometry();
        box.move(pg.center().x() - box.width() / 2,
                 pg.top() + qMax(40, (pg.height() - box.height()) / 3));
    }

    box.show();
    if (anchor) anchor->reposition();
    box.raise();
    box.activateWindow();
    box.exec();
    return NSAlertFirstButtonReturn + chosen;
}

} // namespace

NSModalResponse NSAlert::runModal()
{
    return runAlertImpl(message_, info_, style_, buttons_, nullptr, false);
}

NSModalResponse NSAlert::runSheetModalForWindow(QWidget *parentWindow)
{
    return runAlertImpl(message_, info_, style_, buttons_, parentWindow, true);
}

NSAlert *NSAlert::alertWithMessageText(const QString &messageText,
                                       NSAlertStyle style,
                                       const QString &defaultButton,
                                       const QString &alternateButton,
                                       const QString &otherButton,
                                       const QString &informativeText)
{
    NSAlert *a = new NSAlert();
    a->setMessageText(messageText);
    a->setInformativeText(informativeText);
    a->setAlertStyle(style);
    if (!defaultButton.isEmpty()) a->addButtonWithTitle(defaultButton);
    if (!alternateButton.isEmpty()) a->addButtonWithTitle(alternateButton);
    if (!otherButton.isEmpty()) a->addButtonWithTitle(otherButton);
    return a;
}

NSInteger NSRunAlertPanel(const QString &title, const QString &msg,
                          const QString &defaultButton,
                          const QString &alternateButton,
                          const QString &otherButton)
{
    NSAlert *a = NSAlert::alertWithMessageText(
        title, NSWarningAlertStyle,
        defaultButton.isEmpty() ? "OK" : defaultButton,
        alternateButton, otherButton, msg);
    return a->runModal();
}

NSInteger NSRunInformationalAlertPanel(const QString &title,
                                       const QString &msg,
                                       const QString &defaultButton,
                                       const QString &alternateButton,
                                       const QString &otherButton)
{
    NSAlert *a = NSAlert::alertWithMessageText(
        title, NSInformationalAlertStyle,
        defaultButton.isEmpty() ? "OK" : defaultButton,
        alternateButton, otherButton, msg);
    return a->runModal();
}

/* ================================================================== */
/* Mac OS X 10.6 SDK UI Widgets Implementation                        */
/* ================================================================== */

static void applyControlFontSize(QWidget *w, NSControlSize sz)
{
    if (!w) return;
    QFont f = w->font();
    f.setPixelSize(sz == NSMiniControlSize ? 9 : (sz == NSSmallControlSize ? 11 : 13));
    w->setFont(f);
    w->setProperty("aquaControlSize",
                   sz == NSMiniControlSize ? QStringLiteral("mini")
                 : (sz == NSSmallControlSize ? QStringLiteral("small")
                                             : QStringLiteral("regular")));
}

/* ---- NSButton ---------------------------------------------------- */

NSButton::NSButton(const QString &title, QWidget *parent)
    : QWidget(parent), title_(title)
{
    lay_ = new QHBoxLayout(this);
    lay_->setContentsMargins(0, 0, 0, 0);
    rebuildButton(NSMomentaryPushInButton);
}

NSButton *NSButton::buttonWithTitle(const QString &title,
                                    std::function<void()> action,
                                    QWidget *parent)
{
    auto *b = new NSButton(title, parent);
    if (action) b->setAction(std::move(action));
    return b;
}

NSButton *NSButton::checkboxWithTitle(const QString &title,
                                      NSInteger state,
                                      QWidget *parent)
{
    auto *b = new NSButton(title, parent);
    b->setButtonType(NSSwitchButton);
    b->setAllowsMixedState(state == NSMixedState);
    b->setState(state);
    return b;
}

NSButton *NSButton::radioButtonWithTitle(const QString &title,
                                         bool selected,
                                         QWidget *parent)
{
    auto *b = new NSButton(title, parent);
    b->setButtonType(NSRadioButton);
    b->setState(selected ? NSOnState : NSOffState);
    return b;
}

void NSButton::rebuildButton(NSButtonType type)
{
    type_ = type;
    if (btn_) {
        lay_->removeWidget(btn_);
        delete btn_;
        btn_ = nullptr;
    }
    if (type == NSSwitchButton) {
        auto *cb = new QCheckBox(title_, this);
        cb->setTristate(mixedAllowed_);
        btn_ = cb;
    } else if (type == NSRadioButton) {
        auto *rb = new QRadioButton(title_, this);
        btn_ = rb;
    } else {
        auto *pb = new QPushButton(title_, this);
        pb->setCheckable(type == NSPushOnPushOffButton || type == NSToggleButton || type == NSOnOffButton);
        pb->setDefault(isDefault_);
        btn_ = pb;
    }
    applyControlFontSize(btn_, size_);
    lay_->addWidget(btn_);
    if (action_) {
        std::function<void()> fn = action_;
        QObject::connect(btn_, &QAbstractButton::clicked, this, [fn] { fn(); });
    }
    setBezelStyle(bezel_);
}

void NSButton::setTitle(const QString &title)
{
    title_ = title;
    if (btn_) btn_->setText(title);
}

QString NSButton::title() const
{
    return btn_ ? btn_->text() : title_;
}

void NSButton::setButtonType(NSButtonType type)
{
    if (type == type_ && btn_) return;
    rebuildButton(type);
}

void NSButton::setBezelStyle(NSBezelStyle style)
{
    bezel_ = style;
    auto *pb = qobject_cast<QPushButton *>(btn_);
    if (!pb) return;
    pb->setProperty("aquaRecessed", style == NSRecessedBezelStyle);
    pb->setProperty("aquaBezelStyle", QString());
    if (style == NSTexturedRoundedBezelStyle || style == NSTexturedSquareBezelStyle) {
        pb->setProperty("aquaBezelStyle",
                        style == NSTexturedSquareBezelStyle ? QStringLiteral("textured_square")
                                                            : QStringLiteral("textured"));
        pb->setFixedHeight(size_ == NSMiniControlSize ? 18 : (size_ == NSSmallControlSize ? 20 : 24));
        pb->setStyleSheet(QString());
    } else if (style == NSRecessedBezelStyle) {
        pb->setStyleSheet(
            "QPushButton { background: #a8a8a8; color: white; border: 1px solid #828282;"
            "  border-radius: 9px; padding: 1px 10px; font-weight: bold; }"
            "QPushButton:checked, QPushButton:pressed { background: #767676; border-color: #555555; }");
    } else if (style == NSRoundRectBezelStyle) {
        pb->setProperty("aquaBezelStyle", QStringLiteral("roundrect"));
        pb->setFixedHeight(size_ == NSMiniControlSize ? 16 : (size_ == NSSmallControlSize ? 19 : 22));
        pb->setStyleSheet(QString());
    } else if (style == NSHelpButtonBezelStyle) {
        pb->setProperty("aquaBezelStyle", QStringLiteral("help"));
        if (pb->text().isEmpty()) pb->setText("?");
        pb->setFixedSize(25, 25);
        pb->setStyleSheet(QString());
    } else if (style == NSCircularBezelStyle) {
        pb->setProperty("aquaBezelStyle", QStringLiteral("circular"));
        pb->setFixedSize(24, 24);
        pb->setStyleSheet(QString());
    } else if (style == NSRegularSquareBezelStyle) {
        pb->setProperty("aquaBezelStyle", QStringLiteral("regular_square"));
        pb->setMinimumHeight(28);
        pb->setStyleSheet(QString());
    } else if (style == NSSmallSquareBezelStyle) {
        pb->setProperty("aquaBezelStyle", QStringLiteral("square_action"));
        pb->setMinimumHeight(24);
        pb->setStyleSheet(QString());
    } else if (style == NSShadowlessSquareBezelStyle) {
        pb->setProperty("aquaBezelStyle", QStringLiteral("shadowless"));
        pb->setMinimumHeight(24);
        pb->setStyleSheet(QString());
    } else {
        pb->setStyleSheet(QString());
    }
    pb->style()->unpolish(pb);
    pb->style()->polish(pb);
    pb->update();
}

void NSButton::setControlSize(NSControlSize size)
{
    size_ = size;
    applyControlFontSize(btn_, size);
    if (auto *pb = qobject_cast<QPushButton *>(btn_)) {
        if (bezel_ == NSRoundedBezelStyle) {
            pb->setFixedHeight(size == NSMiniControlSize ? 16 :
                               (size == NSSmallControlSize ? 22 : 28));
        }
    }
    if (btn_) {
        btn_->style()->unpolish(btn_);
        btn_->style()->polish(btn_);
        btn_->updateGeometry();
        btn_->update();
    }
}

void NSButton::setState(NSInteger state)
{
    if (auto *cb = qobject_cast<QCheckBox *>(btn_)) {
        if (state == NSMixedState) {
            cb->setTristate(true);
            cb->setCheckState(Qt::PartiallyChecked);
        } else {
            cb->setCheckState(state == NSOnState ? Qt::Checked : Qt::Unchecked);
        }
    } else if (btn_) {
        btn_->setChecked(state == NSOnState);
    }
}

NSInteger NSButton::state() const
{
    if (auto *cb = qobject_cast<QCheckBox *>(btn_)) {
        if (cb->checkState() == Qt::PartiallyChecked) return NSMixedState;
        return cb->checkState() == Qt::Checked ? NSOnState : NSOffState;
    }
    return (btn_ && btn_->isChecked()) ? NSOnState : NSOffState;
}

void NSButton::setAllowsMixedState(bool flag)
{
    mixedAllowed_ = flag;
    if (auto *cb = qobject_cast<QCheckBox *>(btn_))
        cb->setTristate(flag);
}

void NSButton::setKeyEquivalent(const QString &key)
{
    isDefault_ = (key == "\r" || key == "\n");
    if (auto *pb = qobject_cast<QPushButton *>(btn_))
        pb->setDefault(isDefault_);
}

void NSButton::setAction(std::function<void()> action)
{
    action_ = std::move(action);
    if (btn_ && action_) {
        std::function<void()> fn = action_;
        QObject::connect(btn_, &QAbstractButton::clicked, this, [fn] { fn(); });
    }
}

/* ---- NSSegmentedControl ------------------------------------------ */

NSSegmentedControl::NSSegmentedControl(QWidget *parent) : QWidget(parent)
{
    lay_ = new QHBoxLayout(this);
    lay_->setContentsMargins(0, 0, 0, 0);
    lay_->setSpacing(0);
}

void NSSegmentedControl::setSegmentCount(int count)
{
    for (QPushButton *b : buttons_) {
        lay_->removeWidget(b);
        delete b;
    }
    buttons_.clear();
    for (int i = 0; i < count; ++i) {
        auto *b = new QPushButton(this);
        b->setCheckable(tracking_ != NSSegmentSwitchTrackingMomentary);
        applyControlFontSize(b, size_);
        QObject::connect(b, &QPushButton::clicked, this, [this, i] {
            if (tracking_ == NSSegmentSwitchTrackingSelectOne) {
                for (int k = 0; k < buttons_.size(); ++k)
                    buttons_[k]->setChecked(k == i);
            }
            if (action_) action_(i);
        });
        lay_->addWidget(b);
        buttons_.append(b);
    }
    updateSegmentStyles();
}

int NSSegmentedControl::segmentCount() const { return buttons_.size(); }

void NSSegmentedControl::setLabel(const QString &label, int segment)
{
    if (segment >= 0 && segment < buttons_.size())
        buttons_[segment]->setText(label);
}

void NSSegmentedControl::setIcon(const QIcon &icon, int segment)
{
    if (segment >= 0 && segment < buttons_.size()) {
        buttons_[segment]->setIcon(icon);
        buttons_[segment]->setIconSize(QSize(13, 13));
    }
}

void NSSegmentedControl::setWidth(int width, int segment)
{
    if (segment >= 0 && segment < buttons_.size() && width > 0)
        buttons_[segment]->setFixedWidth(width);
}

void NSSegmentedControl::setSelectedSegment(int segment)
{
    for (int i = 0; i < buttons_.size(); ++i)
        buttons_[i]->setChecked(i == segment);
}

int NSSegmentedControl::selectedSegment() const
{
    for (int i = 0; i < buttons_.size(); ++i)
        if (buttons_[i]->isChecked()) return i;
    return -1;
}

void NSSegmentedControl::setSelected(bool selected, int segment)
{
    if (segment >= 0 && segment < buttons_.size())
        buttons_[segment]->setChecked(selected);
}

bool NSSegmentedControl::isSelectedForSegment(int segment) const
{
    return (segment >= 0 && segment < buttons_.size()) ? buttons_[segment]->isChecked() : false;
}

void NSSegmentedControl::setSegmentStyle(NSSegmentStyle style)
{
    style_ = style;
    updateSegmentStyles();
}

void NSSegmentedControl::setTrackingMode(NSSegmentSwitchTracking mode)
{
    tracking_ = mode;
    for (QPushButton *b : buttons_)
        b->setCheckable(mode != NSSegmentSwitchTrackingMomentary);
}

void NSSegmentedControl::setControlSize(NSControlSize size)
{
    size_ = size;
    for (QPushButton *b : buttons_)
        applyControlFontSize(b, size);
    updateSegmentStyles();
}

void NSSegmentedControl::setAction(std::function<void(int)> action)
{
    action_ = std::move(action);
}

void NSSegmentedControl::updateSegmentStyles()
{
    /* Delegate painting to AquaStyle's authentic CoreUI ArtFile assets:
       rounded -> segment, textured -> plasticscurvesegs,
       roundrect -> plasticround, capsule & smallsquare -> plasticcapsules */
    QString segStyle = QStringLiteral("rounded");
    if (style_ == NSSegmentStyleTexturedRounded || style_ == NSSegmentStyleTexturedSquare)
        segStyle = QStringLiteral("textured");
    else if (style_ == NSSegmentStyleRoundRect)
        segStyle = QStringLiteral("roundrect");
    else if (style_ == NSSegmentStyleCapsule)
        segStyle = QStringLiteral("capsule");
    else if (style_ == NSSegmentStyleSmallSquare)
        segStyle = QStringLiteral("smallsquare");

    const QString segSize = (size_ == NSMiniControlSize) ? QStringLiteral("mini")
                          : (size_ == NSSmallControlSize ? QStringLiteral("small")
                                                         : QStringLiteral("regular"));
    const int h = (size_ == NSMiniControlSize ? 16 : (size_ == NSSmallControlSize ? 20 : 24));

    for (int i = 0; i < buttons_.size(); ++i) {
        const QString segPos = (buttons_.size() == 1) ? QStringLiteral("only")
                             : (i == 0 ? QStringLiteral("first")
                                       : (i == buttons_.size() - 1 ? QStringLiteral("last")
                                                                   : QStringLiteral("middle")));
        buttons_[i]->setStyleSheet(QString());
        buttons_[i]->setProperty("aquaSegmentStyle", segStyle);
        buttons_[i]->setProperty("aquaSegmentSize", segSize);
        buttons_[i]->setProperty("aquaSegmentPos", segPos);
        buttons_[i]->setFixedHeight(h);
        buttons_[i]->update();
    }
}

/* ---- NSPopUpButton & NSComboBox ---------------------------------- */

NSPopUpButton::NSPopUpButton(bool pullsDown, QWidget *parent)
    : QWidget(parent), pullsDown_(pullsDown)
{
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    combo_ = new QComboBox(this);
    combo_->setEditable(false);
    combo_->setProperty("aquaPullDown", pullsDown);
    lay->addWidget(combo_);
    QObject::connect(combo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
                     this, [this](int idx) { if (action_) action_(idx); });
}

void NSPopUpButton::addItemsWithTitles(const QStringList &titles) { combo_->addItems(titles); }
void NSPopUpButton::selectItemAtIndex(int idx) { combo_->setCurrentIndex(idx); }
int NSPopUpButton::indexOfSelectedItem() const { return combo_->currentIndex(); }
QString NSPopUpButton::titleOfSelectedItem() const { return combo_->currentText(); }
void NSPopUpButton::setControlSize(NSControlSize size)
{
    applyControlFontSize(combo_, size);
    combo_->setFixedHeight(size == NSMiniControlSize ? 16 :
                           (size == NSSmallControlSize ? 20 : 25));
}

void NSPopUpButton::setBezelStyle(NSBezelStyle style)
{
    if (style == NSTexturedRoundedBezelStyle || style == NSTexturedSquareBezelStyle)
        combo_->setProperty("aquaBezelStyle", QStringLiteral("textured"));
    else if (style == NSRoundRectBezelStyle)
        combo_->setProperty("aquaBezelStyle", QStringLiteral("roundrect"));
    else if (style == NSRegularSquareBezelStyle || style == NSSmallSquareBezelStyle ||
             style == NSShadowlessSquareBezelStyle)
        combo_->setProperty("aquaBezelStyle", QStringLiteral("square"));
    else
        combo_->setProperty("aquaBezelStyle", QString());
    combo_->style()->unpolish(combo_);
    combo_->style()->polish(combo_);
    combo_->update();
}
void NSPopUpButton::setAction(std::function<void(int)> action) { action_ = std::move(action); }

NSComboBox::NSComboBox(QWidget *parent) : QWidget(parent)
{
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    combo_ = new QComboBox(this);
    combo_->setEditable(true);
    lay->addWidget(combo_);
}

void NSComboBox::addItemsWithObjectValues(const QStringList &values) { combo_->addItems(values); }
void NSComboBox::selectItemAtIndex(int idx) { combo_->setCurrentIndex(idx); }
void NSComboBox::setStringValue(const QString &text) { combo_->setCurrentText(text); }
QString NSComboBox::stringValue() const { return combo_->currentText(); }
void NSComboBox::setControlSize(NSControlSize size)
{
    applyControlFontSize(combo_, size);
    combo_->setFixedHeight(size == NSMiniControlSize ? 15 :
                           (size == NSSmallControlSize ? 19 : 22));
}

/* ---- NSTextField, NSSecureTextField, NSSearchField --------------- */

NSTextField::NSTextField(const QString &text, QWidget *parent) : QWidget(parent)
{
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    edit_ = new QLineEdit(text, this);
    lay->addWidget(edit_);
}

NSTextField *NSTextField::labelWithString(const QString &text, QWidget *parent)
{
    auto *tf = new NSTextField(text, parent);
    tf->setBezeled(false);
    tf->setEditable(false);
    return tf;
}

NSTextField *NSTextField::boldLabelWithString(const QString &text, QWidget *parent)
{
    auto *tf = labelWithString(text, parent);
    tf->setBold(true);
    return tf;
}

NSTextField *NSTextField::secondaryLabelWithString(const QString &text, QWidget *parent)
{
    auto *tf = labelWithString(text, parent);
    tf->setControlSize(NSSmallControlSize);
    tf->setTextColor(QColor(0x52, 0x52, 0x52));
    return tf;
}

void NSTextField::setStringValue(const QString &text)
{
    if (label_) label_->setText(text);
    if (edit_) edit_->setText(text);
}

QString NSTextField::stringValue() const
{
    if (label_) return label_->text();
    return edit_ ? edit_->text() : QString();
}

void NSTextField::setPlaceholderString(const QString &placeholder)
{
    if (edit_) edit_->setPlaceholderText(placeholder);
}

void NSTextField::setEditable(bool editable)
{
    if (edit_) edit_->setReadOnly(!editable);
}

void NSTextField::setBezeled(bool bezeled)
{
    if (!bezeled && !isLabelMode_) {
        isLabelMode_ = true;
        QString txt = edit_ ? edit_->text() : QString();
        if (edit_) {
            layout()->removeWidget(edit_);
            delete edit_;
            edit_ = nullptr;
        }
        label_ = new QLabel(txt, this);
        layout()->addWidget(label_);
    }
}

void NSTextField::setRounded(bool rounded)
{
    if (!edit_) return;
    edit_->setProperty("aquaRoundedBezel", rounded);
    edit_->setTextMargins(rounded ? 7 : 0, 0, rounded ? 7 : 0, 0);
    edit_->style()->unpolish(edit_);
    edit_->style()->polish(edit_);
    edit_->update();
}

void NSTextField::setControlSize(NSControlSize size)
{
    QWidget *t = label_ ? static_cast<QWidget *>(label_) : static_cast<QWidget *>(edit_);
    applyControlFontSize(t, size);
    if (edit_) {
        edit_->setFixedHeight(size == NSMiniControlSize ? 15 :
                              (size == NSSmallControlSize ? 19 : 22));
    }
}

void NSTextField::setBold(bool bold)
{
    QWidget *t = label_ ? static_cast<QWidget *>(label_) : static_cast<QWidget *>(edit_);
    if (!t) return;
    QFont f = t->font();
    f.setBold(bold);
    t->setFont(f);
}

void NSTextField::setTextColor(const QColor &color)
{
    QWidget *t = label_ ? static_cast<QWidget *>(label_) : static_cast<QWidget *>(edit_);
    if (!t) return;
    QPalette p = t->palette();
    p.setColor(QPalette::WindowText, color);
    p.setColor(QPalette::Text, color);
    t->setPalette(p);
}

NSSecureTextField::NSSecureTextField(const QString &text, QWidget *parent)
    : NSTextField(text, parent)
{
    if (edit_) edit_->setEchoMode(QLineEdit::Password);
}

NSSearchField::NSSearchField(const QString &placeholder, QWidget *parent) : QWidget(parent)
{
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    edit_ = new QLineEdit(this);
    edit_->setPlaceholderText(placeholder);
    edit_->setClearButtonEnabled(false);
    edit_->setProperty("aquaRoundedBezel", true);
    edit_->installEventFilter(this);

    /* Render 1:1 unscaled native CoreUI SArtFile magnifying glass & clear (×)
       assets (sart_037..059) directly as child overlays — avoids QLineEdit::addAction
       downscaling them to 16x16 and causing double-pixel artifacts! */
    searchLbl_ = new QLabel(edit_);
    searchLbl_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    searchLbl_->setStyleSheet("background: transparent; border: none;");

    clearBtn_ = new QToolButton(edit_);
    clearBtn_->setAutoRaise(true);
    clearBtn_->setCursor(Qt::ArrowCursor);
    clearBtn_->setFocusPolicy(Qt::NoFocus);
    clearBtn_->setStyleSheet("QToolButton { background: transparent; border: none; padding: 0px; margin: 0px; }");
    clearBtn_->hide();
    QObject::connect(clearBtn_, &QToolButton::clicked, edit_, &QLineEdit::clear);
    QObject::connect(edit_, &QLineEdit::textChanged, this, [this](const QString &s) {
        if (clearBtn_) clearBtn_->setVisible(!s.isEmpty());
        layoutIcons();
    });

    lay->addWidget(edit_);
    setControlSize(NSRegularControlSize);
}

void NSSearchField::refreshIcons()
{
    if (!edit_ || !searchLbl_ || !clearBtn_) return;
    const bool en = edit_->isEnabled();
    const QString sKey = (size_ == NSMiniControlSize)
        ? (en ? QStringLiteral(":/aqua/search_mini.png") : QStringLiteral(":/aqua/search_mini_dis.png"))
        : (size_ == NSSmallControlSize
            ? (en ? QStringLiteral(":/aqua/search_sm.png") : QStringLiteral(":/aqua/search_sm_dis.png"))
            : (en ? QStringLiteral(":/aqua/search_reg.png") : QStringLiteral(":/aqua/search_reg_dis.png")));
    const QString cKey = (size_ == NSMiniControlSize)
        ? (en ? QStringLiteral(":/aqua/clear_mini.png") : QStringLiteral(":/aqua/clear_mini_dis.png"))
        : (size_ == NSSmallControlSize
            ? (en ? QStringLiteral(":/aqua/clear_sm.png") : QStringLiteral(":/aqua/clear_sm_dis.png"))
            : (en ? QStringLiteral(":/aqua/clear_reg.png") : QStringLiteral(":/aqua/clear_reg_dis.png")));

    QPixmap sp(sKey);
    if (!sp.isNull()) {
        searchLbl_->setPixmap(sp);
        searchLbl_->setFixedSize(sp.size());
    }
    QPixmap cp(cKey);
    if (!cp.isNull()) {
        clearBtn_->setIcon(QIcon(cp));
        clearBtn_->setIconSize(cp.size());
        clearBtn_->setFixedSize(cp.size());
    }
    layoutIcons();
}

void NSSearchField::layoutIcons()
{
    if (!edit_ || !searchLbl_ || !clearBtn_) return;
    const int sw = searchLbl_->width();
    const int sh = searchLbl_->height();
    searchLbl_->move(0, (edit_->height() - sh) / 2);

    const int cw = clearBtn_->width();
    const int ch = clearBtn_->height();
    clearBtn_->move(edit_->width() - cw, (edit_->height() - ch) / 2);

    const int leftM = qMax(14, sw - 4);
    const int rightM = clearBtn_->isVisible() ? qMax(14, cw - 2) : 6;
    edit_->setTextMargins(leftM, 0, rightM, 0);
}

bool NSSearchField::eventFilter(QObject *obj, QEvent *ev)
{
    if (obj == edit_) {
        if (ev->type() == QEvent::Resize || ev->type() == QEvent::Show)
            layoutIcons();
        else if (ev->type() == QEvent::EnabledChange)
            refreshIcons();
    }
    return QWidget::eventFilter(obj, ev);
}

void NSSearchField::setStringValue(const QString &text) { edit_->setText(text); }
QString NSSearchField::stringValue() const { return edit_->text(); }
void NSSearchField::setPlaceholderString(const QString &placeholder) { edit_->setPlaceholderText(placeholder); }
void NSSearchField::setControlSize(NSControlSize size)
{
    size_ = size;
    applyControlFontSize(edit_, size);
    const int h = (size == NSMiniControlSize) ? 15 : (size == NSSmallControlSize ? 19 : 22);
    edit_->setFixedHeight(h);
    edit_->setStyleSheet(QString());
    refreshIcons();
}
void NSSearchField::setAction(std::function<void(const QString &)> action)
{
    QObject::connect(edit_, &QLineEdit::textChanged, this, [action](const QString &s) { action(s); });
}

/* ---- NSStepper --------------------------------------------------- */

NSStepper::NSStepper(QWidget *parent) : QWidget(parent)
{
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    spin_ = new QSpinBox(this);
    lay->addWidget(spin_);
}

void NSStepper::setMinValue(int minVal) { spin_->setMinimum(minVal); }
void NSStepper::setMaxValue(int maxVal) { spin_->setMaximum(maxVal); }
void NSStepper::setIntegerValue(int val) { spin_->setValue(val); }
int NSStepper::integerValue() const { return spin_->value(); }
void NSStepper::setControlSize(NSControlSize size)
{
    applyControlFontSize(spin_, size);
    spin_->setFixedHeight(size == NSMiniControlSize ? 16 : (size == NSSmallControlSize ? 21 : 25));
}
void NSStepper::setAction(std::function<void(int)> action)
{
    QObject::connect(spin_, QOverload<int>::of(&QSpinBox::valueChanged),
                     this, [action](int v) { action(v); });
}

/* ---- NSSlider ---------------------------------------------------- */

NSSlider::NSSlider(Qt::Orientation orientation, QWidget *parent)
    : QWidget(parent), orient_(orientation)
{
    lay_ = new QHBoxLayout(this);
    lay_->setContentsMargins(0, 0, 0, 0);
    rebuildControl();
}

void NSSlider::rebuildControl()
{
    if (slider_) { lay_->removeWidget(slider_); delete slider_; slider_ = nullptr; }
    if (dial_)   { lay_->removeWidget(dial_);   delete dial_;   dial_ = nullptr; }

    if (type_ == NSCircularSlider) {
        dial_ = new QDial(this);
        dial_->setRange(min_, max_);
        dial_->setValue(val_);
        dial_->setWrapping(true);
        const int sz = (size_ >= NSSmallControlSize) ? 28 : 38;
        dial_->setFixedSize(sz, sz);
        dial_->setNotchesVisible(ticks_ > 0);
        dial_->setProperty("aquaTickCount", ticks_);
        applyControlFontSize(dial_, size_);
        lay_->addWidget(dial_);
        QObject::connect(dial_, &QDial::valueChanged, this, [this](int v) {
            val_ = v;
            if (action_) action_(double(v));
        });
    } else {
        slider_ = new QSlider(orient_, this);
        slider_->setRange(min_, max_);
        slider_->setValue(val_);
        applyControlFontSize(slider_, size_);
        if (ticks_ > 0) {
            slider_->setTickInterval(qMax(1, (max_ - min_) / qMax(1, ticks_ - 1)));
            if (orient_ == Qt::Horizontal)
                slider_->setTickPosition(tickPos_ == NSTickMarkAbove ? QSlider::TicksAbove : QSlider::TicksBelow);
            else
                slider_->setTickPosition(tickPos_ == NSTickMarkLeft ? QSlider::TicksLeft : QSlider::TicksRight);
        }
        lay_->addWidget(slider_);
        QObject::connect(slider_, &QSlider::valueChanged, this, [this](int v) {
            val_ = v;
            if (action_) action_(double(v));
        });
    }
}

void NSSlider::setSliderType(NSSliderType type) { type_ = type; rebuildControl(); }
void NSSlider::setControlSize(NSControlSize size) { size_ = size; rebuildControl(); }
void NSSlider::setMinValue(double minVal) { min_ = int(minVal); if (slider_) slider_->setMinimum(min_); if (dial_) dial_->setMinimum(min_); }
void NSSlider::setMaxValue(double maxVal) { max_ = int(maxVal); if (slider_) slider_->setMaximum(max_); if (dial_) dial_->setMaximum(max_); }
void NSSlider::setDoubleValue(double val) { val_ = int(val); if (slider_) slider_->setValue(val_); if (dial_) dial_->setValue(val_); }
double NSSlider::doubleValue() const { return double(val_); }
void NSSlider::setNumberOfTickMarks(int count) { ticks_ = count; rebuildControl(); }
void NSSlider::setTickMarkPosition(NSTickMarkPosition pos) { tickPos_ = pos; rebuildControl(); }
void NSSlider::setAction(std::function<void(double)> action) { action_ = std::move(action); }

/* ---- NSProgressIndicator ----------------------------------------- */

NSProgressIndicator::NSProgressIndicator(QWidget *parent) : QWidget(parent)
{
    lay_ = new QHBoxLayout(this);
    lay_->setContentsMargins(0, 0, 0, 0);
    bar_ = new QProgressBar(this);
    bar_->setRange(0, 100);
    bar_->setValue(0);
    bar_->setTextVisible(false);
    lay_->addWidget(bar_);

    spinTimer_ = new QTimer(this);
    spinTimer_->setInterval(80);
    QObject::connect(spinTimer_, &QTimer::timeout, this, [this] {
        spinStep_ = (spinStep_ + 1) % 12;
        update();
    });
}

void NSProgressIndicator::setStyle(NSProgressIndicatorStyle style)
{
    style_ = style;
    if (style == NSProgressIndicatorSpinningStyle) {
        bar_->hide();
        setFixedSize(28, 28);
    } else {
        setMinimumSize(0, 0);
        setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        bar_->show();
    }
    update();
}

void NSProgressIndicator::setIndeterminate(bool flag)
{
    indet_ = flag;
    if (bar_) {
        if (flag) bar_->setRange(0, 0);
        else { bar_->setRange(int(min_), int(max_)); bar_->setValue(int(val_)); }
    }
}

void NSProgressIndicator::setMinValue(double minVal) { min_ = minVal; if (!indet_) bar_->setMinimum(int(min_)); }
void NSProgressIndicator::setMaxValue(double maxVal) { max_ = maxVal; if (!indet_) bar_->setMaximum(int(max_)); }
void NSProgressIndicator::setDoubleValue(double val) { val_ = val; if (!indet_) bar_->setValue(int(val_)); }
void NSProgressIndicator::setControlSize(NSControlSize size)
{
    if (style_ == NSProgressIndicatorSpinningStyle) {
        int s = (size == NSSmallControlSize || size == NSMiniControlSize) ? 16 : 30;
        setFixedSize(s, s);
    } else if (bar_) {
        applyControlFontSize(bar_, size);
        bar_->setFixedHeight((size == NSSmallControlSize || size == NSMiniControlSize) ? 12 : 19);
    }
}
void NSProgressIndicator::startAnimation() { animating_ = true; if (style_ == NSProgressIndicatorSpinningStyle) spinTimer_->start(); }
void NSProgressIndicator::stopAnimation() { animating_ = false; spinTimer_->stop(); update(); }

void NSProgressIndicator::paintEvent(QPaintEvent *)
{
    if (style_ != NSProgressIndicatorSpinningStyle) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QPointF c(width() / 2.0, height() / 2.0);
    const qreal rOuter = qMin(width(), height()) * 0.44;
    const qreal rInner = rOuter * 0.45;
    const qreal penW = qMax(1.4, rOuter * 0.19);
    for (int i = 0; i < 12; ++i) {
        int age = (spinStep_ - i + 12) % 12;
        int alpha = animating_ ? qMax(35, 225 - age * 17) : 110;
        p.setPen(QPen(QColor(0, 0, 0, alpha), penW, Qt::SolidLine, Qt::RoundCap));
        qreal ang = qDegreesToRadians(i * 30.0 - 90.0);
        p.drawLine(c + QPointF(qCos(ang) * rInner, qSin(ang) * rInner),
                   c + QPointF(qCos(ang) * rOuter, qSin(ang) * rOuter));
    }
}

/* ---- NSLevelIndicator -------------------------------------------- */

NSLevelIndicator::NSLevelIndicator(NSLevelIndicatorStyle style, QWidget *parent)
    : QWidget(parent), style_(style)
{
    setFixedHeight(18);
    setMinimumWidth(110);
}

void NSLevelIndicator::setLevelIndicatorStyle(NSLevelIndicatorStyle style) { style_ = style; update(); }
void NSLevelIndicator::setMinValue(double minVal) { min_ = minVal; update(); }
void NSLevelIndicator::setMaxValue(double maxVal) { max_ = maxVal; update(); }
void NSLevelIndicator::setWarningValue(double warnVal) { warn_ = warnVal; update(); }
void NSLevelIndicator::setCriticalValue(double critVal) { crit_ = critVal; update(); }
void NSLevelIndicator::setDoubleValue(double val) { val_ = qBound(min_, val, max_); update(); }

void NSLevelIndicator::mousePressEvent(QMouseEvent *ev)
{
    if (!editable_) return;
    double frac = qBound(0.0, double(ev->position().x()) / qMax(1, width()), 1.0);
    setDoubleValue(min_ + frac * (max_ - min_));
}

void NSLevelIndicator::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const double span = qMax(1e-6, max_ - min_);
    const double frac = qBound(0.0, (val_ - min_) / span, 1.0);
    QRect r = rect().adjusted(0, 2, -1, -2);

    auto zoneGradient = [&](const QRect &gr) {
        QLinearGradient g(gr.topLeft(), gr.bottomLeft());
        if (val_ >= crit_) {
            g.setColorAt(0.0, QColor(0xF6, 0x8A, 0x82));
            g.setColorAt(0.5, QColor(0xE8, 0x3E, 0x38));
            g.setColorAt(1.0, QColor(0xCC, 0x26, 0x22));
        } else if (val_ >= warn_) {
            g.setColorAt(0.0, QColor(0xF9, 0xE5, 0x7A));
            g.setColorAt(0.5, QColor(0xE8, 0xC6, 0x2B));
            g.setColorAt(1.0, QColor(0xCC, 0xA4, 0x16));
        } else {
            g.setColorAt(0.0, QColor(0xA4, 0xE0, 0x62));
            g.setColorAt(0.5, QColor(0x74, 0xC6, 0x2B));
            g.setColorAt(1.0, QColor(0x55, 0xA8, 0x18));
        }
        return g;
    };

    if (style_ == NSContinuousCapacityLevelIndicatorStyle) {
        QLinearGradient bg(r.topLeft(), r.bottomLeft());
        bg.setColorAt(0.0, QColor(0xD8, 0xD8, 0xD8));
        bg.setColorAt(1.0, QColor(0xEF, 0xEF, 0xEF));
        p.fillRect(r, bg);
        int fw = qRound(r.width() * frac);
        if (fw > 0) p.fillRect(QRect(r.x(), r.y(), fw, r.height()), zoneGradient(r));
        p.setPen(QColor(0x9E, 0x9E, 0x9E));
        p.drawRect(r);
    } else if (style_ == NSDiscreteCapacityLevelIndicatorStyle) {
        const int segs = qBound(2, int(max_ - min_), 16);
        const int filled = qRound(frac * segs);
        const double sw = double(r.width()) / segs;
        for (int i = 0; i < segs; ++i) {
            QRect sr(r.x() + int(i * sw), r.y(), qMax(3, int(sw) - 2), r.height());
            if (i < filled) p.fillRect(sr, zoneGradient(sr));
            else p.fillRect(sr, QColor(0xE2, 0xE2, 0xE2));
            p.setPen(QColor(0x98, 0x98, 0x98));
            p.drawRect(sr);
        }
    } else if (style_ == NSRelevancyLevelIndicatorStyle) {
        int bars = r.width() / 3;
        int filled = qRound(frac * bars);
        for (int i = 0; i < filled; ++i) {
            p.fillRect(r.x() + i * 3, r.y(), 2, r.height(), QColor(0x6E, 0x6E, 0x6E));
        }
    } else {
        /* NSRatingLevelIndicatorStyle: classic 5-star rating */
        const int stars = qBound(1, int(max_), 5);
        const int filled = qRound(val_);
        QFont f = font();
        f.setPixelSize(14);
        p.setFont(f);
        for (int i = 0; i < stars; ++i) {
            p.setPen(i < filled ? QColor(0x45, 0x45, 0x45) : QColor(0xB8, 0xB8, 0xB8));
            p.drawText(QRect(i * 18, 0, 18, height()), Qt::AlignCenter,
                       i < filled ? QStringLiteral("★") : QStringLiteral("·"));
        }
    }
}

/* ---- NSDatePicker, NSColorWell, NSPathControl -------------------- */

NSDatePicker::NSDatePicker(NSDatePickerStyle style, QWidget *parent)
    : QWidget(parent), style_(style)
{
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    if (style == NSClockAndCalendarDatePickerStyle) {
        cal_ = new QCalendarWidget(this);
        cal_->setGridVisible(false);
        cal_->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
        cal_->setHorizontalHeaderFormat(QCalendarWidget::SingleLetterDayNames);
        cal_->setFixedSize(224, 184);
        lay->addWidget(cal_);
    } else {
        edit_ = new QDateTimeEdit(QDateTime::currentDateTime(), this);
        edit_->setDisplayFormat("MM/dd/yyyy h:mm AP");
        if (style == NSTextFieldDatePickerStyle)
            edit_->setButtonSymbols(QAbstractSpinBox::NoButtons);
        lay->addWidget(edit_);
    }
}

void NSDatePicker::setDateValue(const QDateTime &dt)
{
    if (edit_) edit_->setDateTime(dt);
    if (cal_) cal_->setSelectedDate(dt.date());
}

QDateTime NSDatePicker::dateValue() const
{
    if (edit_) return edit_->dateTime();
    return cal_ ? QDateTime(cal_->selectedDate(), QTime(0, 0)) : QDateTime();
}

NSColorWell::NSColorWell(const QColor &color, QWidget *parent)
    : QWidget(parent), color_(color)
{
    setFixedSize(52, 26);
}

void NSColorWell::setColor(const QColor &color) { color_ = color; update(); }
void NSColorWell::setAction(std::function<void(const QColor &)> action) { action_ = std::move(action); }

void NSColorWell::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    QRect r = rect().adjusted(0, 0, -1, -1);
    QLinearGradient frameGrad(r.topLeft(), r.bottomLeft());
    frameGrad.setColorAt(0.0, QColor(0xF8, 0xF8, 0xF8));
    frameGrad.setColorAt(1.0, QColor(0xDF, 0xDF, 0xDF));
    p.fillRect(r, frameGrad);
    p.setPen(isEnabled() ? QColor(0x88, 0x88, 0x88) : QColor(0xB8, 0xB8, 0xB8));
    p.drawRect(r);

    QRect inner = r.adjusted(4, 4, -4, -4);
    p.fillRect(inner, isEnabled() ? color_ : color_.lighter(130));
    p.setPen(QColor(0x60, 0x60, 0x60));
    p.drawRect(inner);
}

void NSColorWell::mousePressEvent(QMouseEvent *)
{
    if (!isEnabled()) return;
    QColor chosen = QColorDialog::getColor(color_, this, "Colors");
    if (chosen.isValid()) {
        setColor(chosen);
        if (action_) action_(chosen);
    }
}

NSPathControl::NSPathControl(const QString &path, QWidget *parent)
    : QWidget(parent), path_(path)
{
    lay_ = new QHBoxLayout(this);
    lay_->setContentsMargins(6, 2, 6, 2);
    lay_->setSpacing(4);
    setStyleSheet("NSPathControl { background: #ffffff; border: 1px solid #b4b4b4; border-radius: 3px; }");
    rebuild();
}

void NSPathControl::setPath(const QString &path) { path_ = path; rebuild(); }

void NSPathControl::rebuild()
{
    while (QLayoutItem *it = lay_->takeAt(0)) {
        delete it->widget();
        delete it;
    }
    const QStringList parts = path_.split('/', Qt::SkipEmptyParts);
    for (int i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            auto *sep = new QLabel("▸", this);
            sep->setStyleSheet("color: #777777;");
            lay_->addWidget(sep);
        }
        auto *lbl = new QLabel(parts[i], this);
        QFont f = lbl->font();
        f.setPixelSize(11);
        lbl->setFont(f);
        lay_->addWidget(lbl);
    }
    lay_->addStretch();
}

/* ---- Containers -------------------------------------------------- */

NSTabView::NSTabView(QWidget *parent) : QWidget(parent)
{
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    tabs_ = new QTabWidget(this);
    lay->addWidget(tabs_);
}

void NSTabView::addTabViewItem(const QString &label, QWidget *view)
{
    QString escaped = label;
    escaped.replace("&", "&&");
    tabs_->addTab(view, escaped);
}
void NSTabView::selectTabViewItemAtIndex(int idx) { tabs_->setCurrentIndex(idx); }
int NSTabView::indexOfSelectedTabViewItem() const { return tabs_->currentIndex(); }
void NSTabView::setTabViewType(NSTabViewType type)
{
    switch (type) {
    case NSBottomTabsBezelBorder: tabs_->setTabPosition(QTabWidget::South); break;
    case NSLeftTabsBezelBorder:   tabs_->setTabPosition(QTabWidget::West);  break;
    case NSRightTabsBezelBorder:  tabs_->setTabPosition(QTabWidget::East);  break;
    default:                      tabs_->setTabPosition(QTabWidget::North); break;
    }
}

void NSTabView::setControlSize(NSControlSize size)
{
    applyControlFontSize(tabs_->tabBar(), size);
    tabs_->tabBar()->updateGeometry();
    tabs_->updateGeometry();
}

NSBox::NSBox(const QString &title, NSBoxType type, QWidget *parent)
    : QWidget(parent), type_(type)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    if (type == NSBoxSeparator) {
        auto *line = new QFrame(this);
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        outer->addWidget(line);
        content_ = line;
    } else {
        group_ = new QGroupBox(title, this);
        content_ = group_;
        contentLay_ = new QVBoxLayout(group_);
        contentLay_->setContentsMargins(10, 8, 10, 10);
        contentLay_->setSpacing(6);
        outer->addWidget(group_);
    }
}

void NSBox::setTitle(const QString &title) { if (group_) group_->setTitle(title); }

NSSplitView::NSSplitView(bool vertical, QWidget *parent) : QWidget(parent)
{
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    split_ = new QSplitter(vertical ? Qt::Horizontal : Qt::Vertical, this);
    lay->addWidget(split_);
}

void NSSplitView::setDividerStyle(NSSplitViewDividerStyle style)
{
    split_->setHandleWidth(style == NSSplitViewDividerStyleThin ? 1 : (style == NSSplitViewDividerStyleThick ? 8 : 6));
}
void NSSplitView::addSubview(QWidget *view) { split_->addWidget(view); }
void NSSplitView::setSizes(const QList<int> &sizes) { split_->setSizes(sizes); }

NSScrollView::NSScrollView(QWidget *parent) : QWidget(parent)
{
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    area_ = new QScrollArea(this);
    area_->setWidgetResizable(true);
    area_->setFrameShape(QFrame::NoFrame);
    lay->addWidget(area_);
}
void NSScrollView::setDocumentView(QWidget *view) { area_->setWidget(view); }
void NSScrollView::setHasVerticalScroller(bool flag) { area_->setVerticalScrollBarPolicy(flag ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff); }
void NSScrollView::setHasHorizontalScroller(bool flag) { area_->setHorizontalScrollBarPolicy(flag ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff); }

/* ---- Views ------------------------------------------------------- */

NSTableView::NSTableView(QWidget *parent) : QWidget(parent)
{
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    table_ = new QTableWidget(this);
    table_->setAlternatingRowColors(true);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->verticalHeader()->setVisible(false);
    table_->horizontalHeader()->setStretchLastSection(true);
    lay->addWidget(table_);
}

void NSTableView::setColumns(const QStringList &headers)
{
    table_->setColumnCount(headers.size());
    table_->setHorizontalHeaderLabels(headers);
}

void NSTableView::addRow(const QStringList &cells)
{
    const int r = table_->rowCount();
    table_->insertRow(r);
    for (int c = 0; c < cells.size() && c < table_->columnCount(); ++c)
        table_->setItem(r, c, new QTableWidgetItem(cells[c]));
}

void NSTableView::setUsesAlternatingRowBackgroundColors(bool flag) { table_->setAlternatingRowColors(flag); }
void NSTableView::selectRow(int row) { table_->selectRow(row); }

NSOutlineView::NSOutlineView(bool sourceList, QWidget *parent) : QWidget(parent)
{
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    tree_ = new QTreeWidget(this);
    tree_->setHeaderHidden(sourceList);
    if (sourceList) {
        /* Authentic Mac OS X 10.6 Source List measurements (matches 05_views_scroll_active.png):
           - Solid #D4DDE5 blue-grey background (no alternating white stripes!)
           - 20px child row height, 26px uppercase bold #606E80 group header height
           - Glossy blue selection bar (#5D91D9 -> #225BB5) with bold white text */
        tree_->setAlternatingRowColors(false);
        tree_->setIndentation(14);
        tree_->setUniformRowHeights(false);
        tree_->setRootIsDecorated(true);
        tree_->setStyleSheet(
            "QTreeView { background: #d4dde5; alternate-background-color: #d4dde5;"
            "  border: 1px solid #9e9e9e; outline: none; padding-top: 4px; }"
            "QTreeView::item { height: 20px; padding-left: 4px; color: #111111; border: none; }"
            "QTreeView::item:selected:active {"
            "  background: qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #5d91d9,stop:1 #225bb5);"
            "  border-top: 1px solid #4e82ca; border-bottom: 1px solid #1d50a3;"
            "  color: #ffffff; font-weight: bold; }"
            "QTreeView::item:selected:!active {"
            "  background: qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #b5b5b5,stop:1 #949494);"
            "  border-top: 1px solid #a2a2a2; border-bottom: 1px solid #848484;"
            "  color: #ffffff; font-weight: bold; }"
            "QTreeView::branch:selected:active {"
            "  background: qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #5d91d9,stop:1 #225bb5);"
            "  border-top: 1px solid #4e82ca; border-bottom: 1px solid #1d50a3; }"
            "QTreeView::branch:selected:!active {"
            "  background: qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #b5b5b5,stop:1 #949494); }");
    }
    lay->addWidget(tree_);
}

QTreeWidgetItem *NSOutlineView::addGroup(const QString &title)
{
    const bool isFirst = (tree_->topLevelItemCount() == 0);
    auto *it = new QTreeWidgetItem(tree_, {title});
    QFont f(QStringLiteral("Lucida Grande"));
    f.setBold(true);
    f.setPixelSize(11);
    it->setFont(0, f);
    it->setForeground(0, QColor(0x60, 0x6E, 0x80));
    it->setFlags(it->flags() & ~Qt::ItemIsSelectable);
    it->setSizeHint(0, QSize(0, isFirst ? 22 : 30));
    it->setTextAlignment(0, Qt::AlignLeft | Qt::AlignBottom);
    return it;
}

QTreeWidgetItem *NSOutlineView::addChild(QTreeWidgetItem *parent, const QString &title)
{
    auto *it = parent ? new QTreeWidgetItem(parent, {title}) : new QTreeWidgetItem(tree_, {title});
    QFont f(QStringLiteral("Lucida Grande"));
    f.setPixelSize(12);
    it->setFont(0, f);
    it->setSizeHint(0, QSize(0, 20));
    return it;
}

void NSOutlineView::expandAll() { tree_->expandAll(); }

NSTextView::NSTextView(const QString &text, QWidget *parent) : QWidget(parent)
{
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    edit_ = new QTextEdit(this);
    edit_->setPlainText(text);
    lay->addWidget(edit_);
}

void NSTextView::setString(const QString &text) { edit_->setPlainText(text); }
QString NSTextView::string() const { return edit_->toPlainText(); }
void NSTextView::setEditable(bool editable) { edit_->setReadOnly(!editable); }

NSImageView::NSImageView(NSImageFrameStyle style, QWidget *parent) : QWidget(parent)
{
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    label_ = new QLabel(this);
    label_->setAlignment(Qt::AlignCenter);
    lay->addWidget(label_);
    setImageFrameStyle(style);
}

void NSImageView::setImage(const QPixmap &pixmap) { label_->setPixmap(pixmap); }
void NSImageView::setImageFrameStyle(NSImageFrameStyle style)
{
    switch (style) {
    case NSImageFramePhoto:     label_->setStyleSheet("QLabel { background: white; border: 2px solid #888888; padding: 4px; }"); break;
    case NSImageFrameGrayBezel: label_->setStyleSheet("QLabel { background: #f8f8f8; border: 2px inset #b0b0b0; border-radius: 4px; }"); break;
    case NSImageFrameGroove:    label_->setStyleSheet("QLabel { background: #c4c4c4; border: 1px solid #929292; }"); break;
    case NSImageFrameButton:    label_->setStyleSheet("QLabel { background: #d6d6d6; border: 1px outset #8c8c8c; }"); break;
    default:                    label_->setStyleSheet(QString()); break;
    }
}

/* ---- NSToolbar & Standard Panels --------------------------------- */

NSToolbar::NSToolbar(NSWindow *window, const QString &title)
{
    NSSetWindowUnifiedToolbar(window->qtWindow(), true);
    bar_ = window->qtWindow()->addToolBar(title);
    bar_->setMovable(false);
}

QAction *NSToolbar::addItem(const QString &label, std::function<void()> action)
{
    QAction *a = bar_->addAction(label);
    if (action) {
        std::function<void()> fn = std::move(action);
        QObject::connect(a, &QAction::triggered, [fn] { fn(); });
    }
    return a;
}

void NSToolbar::addSeparator() { bar_->addSeparator(); }
void NSToolbar::addWidget(QWidget *widget) { bar_->addWidget(widget); }

NSPanel *NSPanel::utilityPanelWithTitle(const QString &title, int w, int h)
{
    auto *win = NSWindow::windowWithTitle(title, w, h);
    NSSetWindowCompactTitlebar(win->qtWindow(), true);
    return static_cast<NSPanel *>(win);
}

NSPanel *NSPanel::hudPanelWithTitle(const QString &title, int w, int h)
{
    auto *win = NSWindow::windowWithTitle(title, w, h);
    NSSetWindowCompactTitlebar(win->qtWindow(), true);
    win->qtWindow()->setStyleSheet("QMainWindow { background: rgba(45, 45, 45, 235); color: white; } QLabel { color: white; }");
    return static_cast<NSPanel *>(win);
}

NSPanel *NSPanel::texturedWindowWithTitle(const QString &title, int w, int h)
{
    auto *win = NSWindow::windowWithTitle(title, w, h);
    win->setTextured(true);
    return static_cast<NSPanel *>(win);
}

QString NSOpenPanel::runModal(const QString &title, QWidget *parent)
{
    QFileDialog dlg(parent, title);
    dlg.setFileMode(QFileDialog::ExistingFile);
    dlg.show();
    return dlg.exec() == QDialog::Accepted && !dlg.selectedFiles().isEmpty()
        ? dlg.selectedFiles().first() : QString();
}

QString NSSavePanel::runModal(const QString &title, const QString &defaultName, QWidget *parent)
{
    QFileDialog dlg(parent, title);
    dlg.setAcceptMode(QFileDialog::AcceptSave);
    if (!defaultName.isEmpty()) dlg.selectFile(defaultName);
    dlg.show();
    return dlg.exec() == QDialog::Accepted && !dlg.selectedFiles().isEmpty()
        ? dlg.selectedFiles().first() : QString();
}

QColor NSColorPanel::runModal(const QColor &initial, QWidget *parent)
{
    QColorDialog dlg(initial, parent);
    dlg.show();
    return dlg.exec() == QDialog::Accepted ? dlg.currentColor() : QColor();
}

QFont NSFontPanel::runModal(const QFont &initial, QWidget *parent)
{
    QFontDialog dlg(initial, parent);
    dlg.show();
    return dlg.exec() == QDialog::Accepted ? dlg.currentFont() : QFont();
}
