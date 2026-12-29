/* AppKit — lynxOS application framework.
   Qt 6 Widgets with the naming conventions of the macOS 10.6 SDK, so
   lynxOS apps read like AppKit code: NSApplication, NSWindow, NSMenu,
   NSAlert, NSBundle... NSString maps to QString. */

#ifndef APPKIT_H
#define APPKIT_H

#include <QColor>
#include <QDateTime>
#include <QIcon>
#include <QString>
#include <QWidget>
#include <QMainWindow>
#include <QLayout>
#include <functional>

typedef long NSInteger;
typedef NSInteger NSModalResponse;

/* ------------------------------------------------------------------ */
/* NSBundle — the app bundle on disk: Info.json, Resources/.          */

class NSBundle {
public:
    /*! The bundle of the running executable, found through
        /proc/self/exe (Contents/lynxOS/<exe> -> the bundle root). */
    static NSBundle *mainBundle();

    /*! Contents/Info.json values, e.g. key "CFBundleName". */
    QVariant objectForInfoDictionaryKey(const QString &key) const;

    /*! Contents/Resources/<name>.<ext>, or a null QString if absent. */
    QString pathForResource(const QString &name, const QString &ext) const;

    /*! The bundle root (the directory containing Contents/). */
    QString bundlePath() const { return bundlePath_; }

private:
    NSBundle();
    QString bundlePath_;
};

/* ------------------------------------------------------------------ */
/* NSApplication — the app object (wraps QApplication).               */

class NSApplication {
public:
    static NSApplication *sharedApplication();

    /*! The event loop; returns when all windows are closed (or quit). */
    void run();

    void setApplicationName(const QString &name);
    QString applicationName() const;

    /*! Displays the standard about panel — "About <AppName>": the app
        icon from the bundle's Resources/, the display name, the version
        (CFBundleShortVersionString / CFBundleVersion) and
        NSHumanReadableCopyright, all read from the bundle's Info.json. */
    void orderFrontStandardAboutPanel();

    void activateIgnoringOtherApps();

    /* ---- the system menu bar (SystemUIServer) ---- */

    /*! The app menu shown bold at the left of the bar ("About <App>",
        "Quit <App>"). AppKit builds that one automatically; replace it
        with your own (10.6's NSApplication setApplicationMenu:). It is
        published to the system menu bar with the window's menus. */
    void setApplicationMenu(class NSMenu *menu);
    class NSMenu *applicationMenu() const { return appMenu_; }

    /*! Make this app the menu bar's DEFAULT — what the bar shows when
        no window is active, like macOS falls back to Finder. Pass a
        menu for an extra titled menu (File, ...) or nullptr to just
        publish the app menu; call with `nullptr` again to withdraw
        (NSMenu::setDefaultApplicationMenu(nullptr) clears). Windowless
        apps (file managers) publish this way instead. */
    void setDefaultApplicationMenu(class NSMenu *menu = nullptr);

private:
    NSApplication(int &argc, char **argv);
    static NSApplication *shared_;
    QString name_;
    class NSMenu *appMenu_ = nullptr;
};

/* ------------------------------------------------------------------ */
/* NSWindow — a framed window with a menu bar (wraps QMainWindow).    */

class NSWindow {
public:
    /*! A window titled `title`, `w` x `h` points, centered. */
    static NSWindow *windowWithTitle(const QString &title, int w, int h);

    /*! The content view: add your widgets to its layout. */
    QWidget *contentView() const;
    QLayout *contentLayout() const;

    void setTitle(const QString &title);
    void setMainMenu(class NSMenu *menu);
    void setTextured(bool textured = true);
    void makeKeyAndOrderFront();
    void close();

    /* the underlying QMainWindow, for anything NSWindow doesn't wrap */
    class QMainWindow *qtWindow() const { return win_; }

private:
    NSWindow(const QString &title, int w, int h);
    class QMainWindow *win_;
};

/* ------------------------------------------------------------------ */
/* NSMenu / NSMenuItem — the menu bar.                                */

class NSMenu;

class NSMenuItem {
public:
    /*! action: the block to run when chosen (selector + target folded
        into a std::function); keyEquivalent: e.g. "Ctrl+Q" ("" for none). */
    NSMenuItem(const QString &title,
               std::function<void()> action = nullptr,
               const QString &keyEquivalent = QString());

    void setSubmenu(NSMenu *submenu);
    NSMenu *submenu() const { return submenu_; }
    QString title() const { return title_; }

    /*! Greyed-out items publish as disabled and don't trigger. */
    void setEnabled(bool enabled);
    bool isEnabled() const { return enabled_; }

    /*! Checkmark (NSOnState = 1), Mixed (NSMixedState = -1), or Off (0). */
    void setState(NSInteger state);
    NSInteger state() const { return state_; }

    void setIcon(const QIcon &icon);
    QIcon icon() const { return icon_; }

private:
    friend class NSMenu;
    QString title_;
    std::function<void()> action_;
    QString key_;
    NSMenu *submenu_;
    bool enabled_ = true;
    NSInteger state_ = 0;
    QIcon icon_;
};

class NSMenu {
public:
    explicit NSMenu(const QString &title);

    void addItem(NSMenuItem *item);
    void addSeparator();

    /*! The menu's title (e.g. "File" when set as a main menu). */
    QString title() const { return title_; }

    /*! Install this menu as the application's main menu (the window's
        menu bar). */
    void setAsMainMenu();

    /*! Show as a standalone context menu at global screen coordinates. */
    void popUpContextMenu(const QPoint &globalPos, QWidget *parent = nullptr);

    const QVector<QAction *> &qtActions() const { return actions_; }

private:
    QString title_;
    QVector<QAction *> actions_;
    class QMenuBar *bar_;
};

/* ------------------------------------------------------------------ */
/* WindowServerWM caption protocol                                    */

/*! Asks WindowServerWM for the compact caption (macOS X's small 14 px
    titlebar) on `widget`'s window. Windows get the full caption by
    default — even dialogs — so this is only needed for palettes and
    other small utility windows. Sets the _LYNX_WM_COMPACT_CAPTION
    property; call BEFORE the window is shown (the WM reads it when it
    first manages the window). */
void NSSetWindowCompactTitlebar(QWidget *widget, bool compact = true);

/*! Asks WindowServerWM for the unified look (macOS X's textured windows):
    the caption flows into the app's toolbar with no separator line. Paint
    the toolbar right under the caption, starting with the caption's
    bottom color (#C4C4C4 active / #E6E6E6 inactive). Sets the
    _LYNX_WM_UNIFIED_TOOLBAR property; call BEFORE the window is shown. */
void NSSetWindowUnifiedToolbar(QWidget *widget, bool unified = true);

/*! Asks WindowServerWM for a full textured background window (macOS X 10.6
    NSTexturedBackgroundWindowMask, like panel_textured.png): seamless titlebar
    with no separator line and subtly rounded bottom corners. Call BEFORE show. */
void NSSetWindowTextured(QWidget *widget, bool textured = true);

/* ------------------------------------------------------------------ */
/* NSAlert — a modal alert (10.6 SDK naming).                         */

enum NSAlertStyle {
    NSInformationalAlertStyle = 0,  /* default: app icon, one button   */
    NSWarningAlertStyle       = 1,  /* caution icon                    */
    NSCriticalAlertStyle      = 2   /* critical: stop icon             */
};

/* NSModalResponse values returned by runModal. */
enum {
    NSAlertFirstButtonReturn  = 1000,
    NSAlertSecondButtonReturn = 1001,
    NSAlertThirdButtonReturn  = 1002
};

class NSAlert {
public:
    NSAlert();

    /*! Bold headline, e.g. "Delete this file?" */
    void setMessageText(const QString &message);
    /*! Explanatory body text under the headline. */
    void setInformativeText(const QString &informativeText);
    void setAlertStyle(NSAlertStyle style);

    /*! Buttons appear in order; the first is the default (Return),
        the second the alternate (Escape). Returns the NSAlert...Return
        constant for the button clicked. */
    void addButtonWithTitle(const QString &title);

    NSModalResponse runModal();

    /*! Window-attached Snow Leopard sheet (frameless, anchored directly beneath
        parentWindow's titlebar, tracks parent window movement/resizing). */
    NSModalResponse runSheetModalForWindow(QWidget *parentWindow);

    /*! Convenience, 10.6 style: build an alert with its buttons in one
        call. Pass empty strings for no alternate/other button. */
    static NSAlert *alertWithMessageText(const QString &messageText,
                                         NSAlertStyle style,
                                         const QString &defaultButton,
                                         const QString &alternateButton,
                                         const QString &otherButton,
                                         const QString &informativeText);

private:
    QString message_;
    QString info_;
    NSAlertStyle style_;
    QStringList buttons_;
};

/* Legacy C-style panel functions (as in the 10.6 SDK; AppKit kept them
   through 10.6). Return NSAlertFirstButtonReturn (default), second, or
   third; 0 if the panel was cancelled without buttons. */
NSInteger NSRunAlertPanel(const QString &title, const QString &msg,
                          const QString &defaultButton,
                          const QString &alternateButton,
                          const QString &otherButton);
NSInteger NSRunInformationalAlertPanel(const QString &title,
                                       const QString &msg,
                                       const QString &defaultButton,
                                       const QString &alternateButton,
                                       const QString &otherButton);

/* ================================================================== */
/* Mac OS X 10.6 SDK UI Widgets (Qt 6 backed, AquaStyle-ready)        */
/* ================================================================== */

enum NSControlStateValue {
    NSMixedState = -1,
    NSOffState   = 0,
    NSOnState    = 1
};

enum NSControlSize {
    NSRegularControlSize = 0,
    NSSmallControlSize   = 1,
    NSMiniControlSize    = 2
};

enum NSButtonType {
    NSMomentaryLightButton  = 0,
    NSPushOnPushOffButton   = 1,
    NSToggleButton          = 2,
    NSSwitchButton          = 3,
    NSRadioButton           = 4,
    NSMomentaryChangeButton = 5,
    NSOnOffButton           = 6,
    NSMomentaryPushInButton = 7
};

enum NSBezelStyle {
    NSRoundedBezelStyle           = 1,
    NSRegularSquareBezelStyle     = 2,
    NSThickSquareBezelStyle       = 3,
    NSThickerSquareBezelStyle     = 4,
    NSDisclosureBezelStyle        = 5,
    NSShadowlessSquareBezelStyle  = 6,
    NSCircularBezelStyle          = 7,
    NSTexturedSquareBezelStyle    = 8,
    NSHelpButtonBezelStyle        = 9,
    NSSmallSquareBezelStyle       = 10,
    NSTexturedRoundedBezelStyle   = 11,
    NSRoundRectBezelStyle         = 12,
    NSRecessedBezelStyle          = 13,
    NSRoundedDisclosureBezelStyle = 14
};

enum NSSegmentStyle {
    NSSegmentStyleAutomatic       = 0,
    NSSegmentStyleRounded         = 1,
    NSSegmentStyleTexturedRounded = 2,
    NSSegmentStyleRoundRect       = 3,
    NSSegmentStyleTexturedSquare  = 4,
    NSSegmentStyleCapsule         = 5,
    NSSegmentStyleSmallSquare     = 6
};

enum NSSegmentSwitchTracking {
    NSSegmentSwitchTrackingSelectOne = 0,
    NSSegmentSwitchTrackingSelectAny = 1,
    NSSegmentSwitchTrackingMomentary = 2
};

enum NSSliderType {
    NSLinearSlider   = 0,
    NSCircularSlider = 1
};

enum NSTickMarkPosition {
    NSTickMarkBelow = 0,
    NSTickMarkAbove = 1,
    NSTickMarkLeft  = 1,
    NSTickMarkRight = 0
};

enum NSProgressIndicatorStyle {
    NSProgressIndicatorBarStyle      = 0,
    NSProgressIndicatorSpinningStyle = 1
};

enum NSLevelIndicatorStyle {
    NSRelevancyLevelIndicatorStyle          = 0,
    NSContinuousCapacityLevelIndicatorStyle = 1,
    NSDiscreteCapacityLevelIndicatorStyle   = 2,
    NSRatingLevelIndicatorStyle             = 3
};

enum NSDatePickerStyle {
    NSTextFieldAndStepperDatePickerStyle = 0,
    NSClockAndCalendarDatePickerStyle    = 1,
    NSTextFieldDatePickerStyle           = 2
};

enum NSTabViewType {
    NSTopTabsBezelBorder    = 0,
    NSLeftTabsBezelBorder   = 1,
    NSBottomTabsBezelBorder = 2,
    NSRightTabsBezelBorder  = 3
};

enum NSBoxType {
    NSBoxPrimary   = 0,
    NSBoxSecondary = 1,
    NSBoxSeparator = 2,
    NSBoxOldStyle  = 3,
    NSBoxCustom    = 4
};

enum NSSplitViewDividerStyle {
    NSSplitViewDividerStyleThick        = 1,
    NSSplitViewDividerStyleThin         = 2,
    NSSplitViewDividerStylePaneSplitter = 3
};

enum NSImageFrameStyle {
    NSImageFrameNone      = 0,
    NSImageFramePhoto     = 1,
    NSImageFrameGrayBezel = 2,
    NSImageFrameGroove    = 3,
    NSImageFrameButton    = 4
};

/* ---- NSButton (Push, CheckBox, Radio, Toggle, Bevel, Recessed) --- */
class NSButton : public QWidget {
public:
    explicit NSButton(const QString &title = QString(), QWidget *parent = nullptr);

    static NSButton *buttonWithTitle(const QString &title,
                                     std::function<void()> action = nullptr,
                                     QWidget *parent = nullptr);
    static NSButton *checkboxWithTitle(const QString &title,
                                       NSInteger state = NSOffState,
                                       QWidget *parent = nullptr);
    static NSButton *radioButtonWithTitle(const QString &title,
                                          bool selected = false,
                                          QWidget *parent = nullptr);

    void setTitle(const QString &title);
    QString title() const;
    void setButtonType(NSButtonType type);
    void setBezelStyle(NSBezelStyle style);
    void setControlSize(NSControlSize size);
    void setState(NSInteger state);
    NSInteger state() const;
    void setAllowsMixedState(bool flag);
    void setKeyEquivalent(const QString &key);
    void setAction(std::function<void()> action);
    class QAbstractButton *qtButton() const { return btn_; }

private:
    void rebuildButton(NSButtonType type);
    NSButtonType type_ = NSMomentaryPushInButton;
    NSBezelStyle bezel_ = NSRoundedBezelStyle;
    NSControlSize size_ = NSRegularControlSize;
    QString title_;
    bool mixedAllowed_ = false;
    bool isDefault_ = false;
    std::function<void()> action_;
    class QAbstractButton *btn_ = nullptr;
    class QHBoxLayout *lay_ = nullptr;
};

/* ---- NSSegmentedControl ------------------------------------------ */
class NSSegmentedControl : public QWidget {
public:
    explicit NSSegmentedControl(QWidget *parent = nullptr);

    void setSegmentCount(int count);
    int segmentCount() const;
    void setLabel(const QString &label, int segment);
    void setIcon(const QIcon &icon, int segment);
    void setWidth(int width, int segment);
    void setSelectedSegment(int segment);
    int selectedSegment() const;
    void setSelected(bool selected, int segment);
    bool isSelectedForSegment(int segment) const;
    void setSegmentStyle(NSSegmentStyle style);
    void setTrackingMode(NSSegmentSwitchTracking mode);
    void setControlSize(NSControlSize size);
    void setBezelStyle(NSBezelStyle style);
    void setAction(std::function<void(int)> action);

private:
    void updateSegmentStyles();
    NSSegmentStyle style_ = NSSegmentStyleRounded;
    NSSegmentSwitchTracking tracking_ = NSSegmentSwitchTrackingSelectOne;
    NSControlSize size_ = NSRegularControlSize;
    QVector<class QPushButton *> buttons_;
    class QHBoxLayout *lay_ = nullptr;
    std::function<void(int)> action_;
};

/* ---- NSPopUpButton & NSComboBox ---------------------------------- */
class NSPopUpButton : public QWidget {
public:
    explicit NSPopUpButton(bool pullsDown = false, QWidget *parent = nullptr);

    void addItemsWithTitles(const QStringList &titles);
    void selectItemAtIndex(int idx);
    int indexOfSelectedItem() const;
    QString titleOfSelectedItem() const;
    void setControlSize(NSControlSize size);
    void setBezelStyle(NSBezelStyle style);
    void setAction(std::function<void(int)> action);
    class QComboBox *qtComboBox() const { return combo_; }

private:
    bool pullsDown_ = false;
    class QComboBox *combo_ = nullptr;
    std::function<void(int)> action_;
};

class NSComboBox : public QWidget {
public:
    explicit NSComboBox(QWidget *parent = nullptr);

    void addItemsWithObjectValues(const QStringList &values);
    void selectItemAtIndex(int idx);
    void setStringValue(const QString &text);
    QString stringValue() const;
    void setControlSize(NSControlSize size);
    class QComboBox *qtComboBox() const { return combo_; }

private:
    class QComboBox *combo_ = nullptr;
};

/* ---- NSTextField, NSSecureTextField, NSSearchField --------------- */
class NSTextField : public QWidget {
public:
    explicit NSTextField(const QString &text = QString(), QWidget *parent = nullptr);

    static NSTextField *labelWithString(const QString &text, QWidget *parent = nullptr);
    static NSTextField *boldLabelWithString(const QString &text, QWidget *parent = nullptr);
    static NSTextField *secondaryLabelWithString(const QString &text, QWidget *parent = nullptr);

    void setStringValue(const QString &text);
    QString stringValue() const;
    void setPlaceholderString(const QString &placeholder);
    void setEditable(bool editable);
    void setBezeled(bool bezeled);
    void setRounded(bool rounded);
    void setControlSize(NSControlSize size);
    void setBold(bool bold);
    void setTextColor(const QColor &color);
    class QLineEdit *qtLineEdit() const { return edit_; }

protected:
    class QLineEdit *edit_ = nullptr;
    class QLabel *label_ = nullptr;
    bool isLabelMode_ = false;
};

class NSSecureTextField : public NSTextField {
public:
    explicit NSSecureTextField(const QString &text = QString(), QWidget *parent = nullptr);
};

class NSSearchField : public QWidget {
public:
    explicit NSSearchField(const QString &placeholder = QStringLiteral("Search"),
                           QWidget *parent = nullptr);

    void setStringValue(const QString &text);
    QString stringValue() const;
    void setPlaceholderString(const QString &placeholder);
    void setControlSize(NSControlSize size);
    void setAction(std::function<void(const QString &)> action);
    class QLineEdit *qtLineEdit() const { return edit_; }

private:
    void refreshIcons();
    void layoutIcons();
    bool eventFilter(QObject *obj, QEvent *ev) override;
    NSControlSize size_ = NSRegularControlSize;
    class QLineEdit *edit_ = nullptr;
    class QLabel *searchLbl_ = nullptr;
    class QToolButton *clearBtn_ = nullptr;
};

/* ---- NSStepper --------------------------------------------------- */
class NSStepper : public QWidget {
public:
    explicit NSStepper(QWidget *parent = nullptr);

    void setMinValue(int minVal);
    void setMaxValue(int maxVal);
    void setIntegerValue(int val);
    int integerValue() const;
    void setControlSize(NSControlSize size);
    void setAction(std::function<void(int)> action);
    class QSpinBox *qtSpinBox() const { return spin_; }

private:
    class QSpinBox *spin_ = nullptr;
};

/* ---- NSSlider ---------------------------------------------------- */
class NSSlider : public QWidget {
public:
    explicit NSSlider(Qt::Orientation orientation = Qt::Horizontal,
                      QWidget *parent = nullptr);

    void setSliderType(NSSliderType type);
    void setControlSize(NSControlSize size);
    void setMinValue(double minVal);
    void setMaxValue(double maxVal);
    void setDoubleValue(double val);
    double doubleValue() const;
    void setNumberOfTickMarks(int count);
    void setTickMarkPosition(NSTickMarkPosition pos);
    void setAction(std::function<void(double)> action);

private:
    void rebuildControl();
    Qt::Orientation orient_ = Qt::Horizontal;
    NSSliderType type_ = NSLinearSlider;
    NSControlSize size_ = NSRegularControlSize;
    int min_ = 0, max_ = 100, val_ = 50;
    int ticks_ = 0;
    NSTickMarkPosition tickPos_ = NSTickMarkBelow;
    class QSlider *slider_ = nullptr;
    class QDial *dial_ = nullptr;
    class QHBoxLayout *lay_ = nullptr;
    std::function<void(double)> action_;
};

/* ---- NSProgressIndicator ----------------------------------------- */
class NSProgressIndicator : public QWidget {
public:
    explicit NSProgressIndicator(QWidget *parent = nullptr);

    void setStyle(NSProgressIndicatorStyle style);
    void setIndeterminate(bool flag);
    void setMinValue(double minVal);
    void setMaxValue(double maxVal);
    void setDoubleValue(double val);
    void setControlSize(NSControlSize size);
    void startAnimation();
    void stopAnimation();

protected:
    void paintEvent(QPaintEvent *ev) override;

private:
    NSProgressIndicatorStyle style_ = NSProgressIndicatorBarStyle;
    bool indet_ = false;
    bool animating_ = false;
    int spinStep_ = 0;
    double min_ = 0.0, max_ = 100.0, val_ = 0.0;
    class QProgressBar *bar_ = nullptr;
    class QTimer *spinTimer_ = nullptr;
    class QHBoxLayout *lay_ = nullptr;
};

/* ---- NSLevelIndicator -------------------------------------------- */
class NSLevelIndicator : public QWidget {
public:
    explicit NSLevelIndicator(NSLevelIndicatorStyle style = NSContinuousCapacityLevelIndicatorStyle,
                              QWidget *parent = nullptr);

    void setLevelIndicatorStyle(NSLevelIndicatorStyle style);
    void setMinValue(double minVal);
    void setMaxValue(double maxVal);
    void setWarningValue(double warnVal);
    void setCriticalValue(double critVal);
    void setDoubleValue(double val);
    double doubleValue() const { return val_; }
    void setEditable(bool editable) { editable_ = editable; }

protected:
    void paintEvent(QPaintEvent *ev) override;
    void mousePressEvent(QMouseEvent *ev) override;

private:
    NSLevelIndicatorStyle style_;
    double min_ = 0.0, max_ = 100.0, warn_ = 65.0, crit_ = 85.0, val_ = 50.0;
    bool editable_ = false;
};

/* ---- NSDatePicker, NSColorWell, NSPathControl -------------------- */
class NSDatePicker : public QWidget {
public:
    explicit NSDatePicker(NSDatePickerStyle style = NSTextFieldAndStepperDatePickerStyle,
                          QWidget *parent = nullptr);

    void setDateValue(const QDateTime &dt);
    QDateTime dateValue() const;

private:
    NSDatePickerStyle style_;
    class QDateTimeEdit *edit_ = nullptr;
    class QCalendarWidget *cal_ = nullptr;
};

class NSColorWell : public QWidget {
public:
    explicit NSColorWell(const QColor &color = QColor(0x38, 0x85, 0xEB),
                         QWidget *parent = nullptr);

    void setColor(const QColor &color);
    QColor color() const { return color_; }
    void setAction(std::function<void(const QColor &)> action);

protected:
    void paintEvent(QPaintEvent *ev) override;
    void mousePressEvent(QMouseEvent *ev) override;

private:
    QColor color_;
    std::function<void(const QColor &)> action_;
};

class NSPathControl : public QWidget {
public:
    explicit NSPathControl(const QString &path = QStringLiteral("/System/Library/Frameworks/AppKit.framework"),
                           QWidget *parent = nullptr);

    void setPath(const QString &path);
    QString path() const { return path_; }

private:
    void rebuild();
    QString path_;
    class QHBoxLayout *lay_ = nullptr;
};

/* ---- Containers: NSTabView, NSBox, NSSplitView, NSScrollView ----- */
class NSTabView : public QWidget {
public:
    explicit NSTabView(QWidget *parent = nullptr);

    void addTabViewItem(const QString &label, QWidget *view);
    void selectTabViewItemAtIndex(int idx);
    int indexOfSelectedTabViewItem() const;
    void setTabViewType(NSTabViewType type);
    void setControlSize(NSControlSize size);
    class QTabWidget *qtTabWidget() const { return tabs_; }

private:
    class QTabWidget *tabs_ = nullptr;
};

class NSBox : public QWidget {
public:
    explicit NSBox(const QString &title = QString(),
                   NSBoxType type = NSBoxPrimary,
                   QWidget *parent = nullptr);

    void setTitle(const QString &title);
    QWidget *contentView() const { return content_; }
    QLayout *contentLayout() const { return contentLay_; }

private:
    NSBoxType type_;
    class QGroupBox *group_ = nullptr;
    QWidget *content_ = nullptr;
    QLayout *contentLay_ = nullptr;
};

class NSSplitView : public QWidget {
public:
    explicit NSSplitView(bool vertical = true, QWidget *parent = nullptr);

    void setDividerStyle(NSSplitViewDividerStyle style);
    void addSubview(QWidget *view);
    void setSizes(const QList<int> &sizes);
    class QSplitter *qtSplitter() const { return split_; }

private:
    class QSplitter *split_ = nullptr;
};

class NSScrollView : public QWidget {
public:
    explicit NSScrollView(QWidget *parent = nullptr);

    void setDocumentView(QWidget *view);
    void setHasVerticalScroller(bool flag);
    void setHasHorizontalScroller(bool flag);
    class QScrollArea *qtScrollArea() const { return area_; }

private:
    class QScrollArea *area_ = nullptr;
};

/* ---- Views: NSTableView, NSOutlineView, NSTextView, NSImageView -- */
class NSTableView : public QWidget {
public:
    explicit NSTableView(QWidget *parent = nullptr);

    void setColumns(const QStringList &headers);
    void addRow(const QStringList &cells);
    void setUsesAlternatingRowBackgroundColors(bool flag);
    void selectRow(int row);
    class QTableWidget *qtTableWidget() const { return table_; }

private:
    class QTableWidget *table_ = nullptr;
};

class NSOutlineView : public QWidget {
public:
    explicit NSOutlineView(bool sourceList = false, QWidget *parent = nullptr);

    class QTreeWidgetItem *addGroup(const QString &title);
    class QTreeWidgetItem *addChild(class QTreeWidgetItem *parent, const QString &title);
    void expandAll();
    class QTreeWidget *qtTreeWidget() const { return tree_; }

private:
    class QTreeWidget *tree_ = nullptr;
};

class NSTextView : public QWidget {
public:
    explicit NSTextView(const QString &text = QString(), QWidget *parent = nullptr);

    void setString(const QString &text);
    QString string() const;
    void setEditable(bool editable);
    class QTextEdit *qtTextEdit() const { return edit_; }

private:
    class QTextEdit *edit_ = nullptr;
};

class NSImageView : public QWidget {
public:
    explicit NSImageView(NSImageFrameStyle style = NSImageFrameNone,
                         QWidget *parent = nullptr);

    void setImage(const QPixmap &pixmap);
    void setImageFrameStyle(NSImageFrameStyle style);

private:
    class QLabel *label_ = nullptr;
};

/* ---- NSToolbar & Standard Panels (NSPanel, Open/Save/Color/Font) - */
class NSToolbar {
public:
    explicit NSToolbar(NSWindow *window, const QString &title = QStringLiteral("Toolbar"));

    class QAction *addItem(const QString &label, std::function<void()> action = nullptr);
    void addSeparator();
    void addWidget(QWidget *widget);
    class QToolBar *qtToolBar() const { return bar_; }

private:
    class QToolBar *bar_ = nullptr;
};

class NSPanel : public NSWindow {
public:
    static NSPanel *utilityPanelWithTitle(const QString &title, int w, int h);
    static NSPanel *hudPanelWithTitle(const QString &title, int w, int h);
    static NSPanel *texturedWindowWithTitle(const QString &title, int w, int h);
};

class NSOpenPanel {
public:
    static QString runModal(const QString &title = QStringLiteral("Open"),
                            QWidget *parent = nullptr);
};

class NSSavePanel {
public:
    static QString runModal(const QString &title = QStringLiteral("Save"),
                            const QString &defaultName = QString(),
                            QWidget *parent = nullptr);
};

class NSColorPanel {
public:
    static QColor runModal(const QColor &initial = QColor(0x38, 0x85, 0xEB),
                           QWidget *parent = nullptr);
};

class NSFontPanel {
public:
    static QFont runModal(const QFont &initial = QFont(),
                          QWidget *parent = nullptr);
};

#endif /* APPKIT_H */
