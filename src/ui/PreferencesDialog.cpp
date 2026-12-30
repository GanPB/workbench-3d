#include "PreferencesDialog.h"

#include "ui/Language.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QFontMetrics>
#include <QFrame>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <algorithm>

namespace {

/// A speed control: two decimals, one small step per click, and a suffix that
/// says what the number means.
QDoubleSpinBox* makeSpeedBox(QWidget* parent, double value, double minimum, double maximum,
                             double step, const QString& suffix, const QString& tooltip)
{
    auto* box = new QDoubleSpinBox(parent);
    box->setRange(minimum, maximum);
    box->setDecimals(2);
    box->setSingleStep(step);
    box->setValue(value);
    box->setSuffix(suffix);
    box->setToolTip(tooltip);

    // The field carries two decimals and a suffix, and its step arrows take their
    // share of the width; without a floor the text itself was clipped. The floor
    // is measured from the text the box has to show rather than guessed, so it
    // also holds for the Spanish interface and larger UI fonts.
    const QFontMetrics metrics(box->fontMetrics());
    box->setMinimumWidth(
        qMax(160, metrics.horizontalAdvance(QStringLiteral("00.00") + suffix) + 56));
    // Some platform styles report a height that is just enough for the frame,
    // leaving the lower part of the digits clipped once the dialog stylesheet
    // supplies the field's text colour. Keep the text clear of both borders;
    // the style still owns the arrows and their exact placement.
    const int frame = box->style()->pixelMetric(QStyle::PM_DefaultFrameWidth, nullptr, box);
    box->setMinimumHeight(metrics.height() + 2 * frame + 6);
    box->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return box;
}

}  // namespace

PreferencesDialog::PreferencesDialog(const Settings& current, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Preferences"));
    setModal(true);
    setObjectName(QStringLiteral("preferencesDialog"));
    resize(780, 680);
    setMinimumSize(680, 460);
    defaultShortcuts_ = current.defaultShortcuts;

    // --- General -------------------------------------------------------------
    auto* generalTab = new QWidget(this);
    auto* generalLayout = new QVBoxLayout(generalTab);
    auto* languageBox = new QGroupBox(tr("Language"), generalTab);
    auto* languageForm = new QFormLayout(languageBox);
    language_ = new QComboBox(languageBox);
    styleComboBoxPopup(language_);
    // Every language is listed by its own name: someone who cannot read the
    // current interface still has to be able to find theirs in the list.
    for (const wb::Language language : wb::availableLanguages())
        language_->addItem(wb::languageName(language), wb::languageKey(language));
    language_->setObjectName(QStringLiteral("language"));
    const int chosenLanguage =
        language_->findData(current.language.isEmpty() ? QStringLiteral("en") : current.language);
    if (chosenLanguage >= 0) language_->setCurrentIndex(chosenLanguage);
    language_->setToolTip(tr("The interface language changes the next time Workbench 3D starts."));
    languageForm->addRow(tr("Interface language:"), language_);
    auto* languageNote = new QLabel(tr("The interface language changes the next time "
                                       "Workbench 3D starts."),
                                   generalTab);
    languageNote->setWordWrap(true);
    generalLayout->addWidget(languageBox);
    generalLayout->addWidget(languageNote);

    // Saving is about the document rather than the view, so it belongs here
    // beside the language rather than on the Display page.
    auto* savingBox = new QGroupBox(tr("Saving"), generalTab);
    auto* savingLayout = new QVBoxLayout(savingBox);
    autoSaveEnabled_ = new QCheckBox(tr("Auto-save the document"), savingBox);
    autoSaveEnabled_->setChecked(current.autoSaveEnabled);
    autoSaveEnabled_->setObjectName(QStringLiteral("autoSaveEnabled"));
    autoSaveEnabled_->setToolTip(tr("Writes a recovery copy of a modified document while you work.\n"
                                    "The saved document file is only replaced by Save."));
    savingLayout->addWidget(autoSaveEnabled_);

    autoSaveNotification_ = new QCheckBox(tr("Show auto-save notification"), savingBox);
    autoSaveNotification_->setChecked(current.autoSaveNotification);
    autoSaveNotification_->setObjectName(QStringLiteral("autoSaveNotification"));
    autoSaveNotification_->setToolTip(
        tr("Show a green message after the document is saved automatically."));
    savingLayout->addWidget(autoSaveNotification_);

    // The interval is only a question while auto-save runs, so its row is hidden
    // when the switch is off rather than sitting there disabled and confusing.
    auto* savingForm = new QFormLayout;
    autoSave_ = new QComboBox(savingBox);
    styleComboBoxPopup(autoSave_);
    for (const int minutes : kAutoSaveMinutes)
        autoSave_->addItem(tr("%1 min").arg(minutes), minutes);
    const int chosenInterval = autoSave_->findData(current.autoSaveMinutes);
    autoSave_->setCurrentIndex(chosenInterval >= 0 ? chosenInterval
                                                   : autoSave_->findData(kDefaultAutoSaveMinutes));
    autoSave_->setObjectName(QStringLiteral("autoSaveMinutes"));
    autoSave_->setToolTip(tr("How often the recovery copy is written."));
    savingForm->addRow(tr("Every:"), autoSave_);
    savingLayout->addLayout(savingForm);
    const auto showInterval = [savingForm, this](bool on) {
        if (autoSave_) savingForm->setRowVisible(autoSave_, on);
    };
    showInterval(current.autoSaveEnabled);
    connect(autoSaveEnabled_, &QCheckBox::toggled, this, showInterval);
    generalLayout->addWidget(savingBox);

    generalLayout->addStretch(1);

    // --- Camera -------------------------------------------------------------
    auto* cameraPage = new QWidget(this);
    auto* cameraPageLayout = new QVBoxLayout(cameraPage);
    cameraPageLayout->setContentsMargins(0, 0, 0, 0);
    auto* cameraScroll = new QScrollArea(cameraPage);
    cameraScroll->setObjectName(QStringLiteral("preferencePageScroll"));
    cameraScroll->setWidgetResizable(true);
    cameraScroll->setFrameShape(QFrame::NoFrame);
    cameraScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* cameraTab = new QWidget(cameraScroll);
    cameraTab->setObjectName(QStringLiteral("cameraPageContent"));
    auto* cameraLayout = new QVBoxLayout(cameraTab);
    cameraLayout->setContentsMargins(4, 4, 8, 4);
    cameraLayout->setSpacing(10);
    auto* cameraBox = new QGroupBox(tr("Speed"), cameraTab);
    auto* cameraForm = new QFormLayout(cameraBox);
    // A Windows-style form leaves each field at its own size hint, which squeezed
    // these three into a column barely wider than the arrows. The fields take the
    // row instead, so the whole number is readable.
    cameraForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    cameraForm->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    cameraForm->setVerticalSpacing(8);

    orbit_ = makeSpeedBox(
        cameraBox, current.orbitDegreesPerPixel, 0.05, 1.50, 0.05, tr(" deg/px"),
        tr("How far the view turns for each pixel the middle mouse button is dragged.\n"
           "Lower is calmer."));
    orbit_->setObjectName(QStringLiteral("orbitSpeed"));
    cameraForm->addRow(tr("Orbit (middle-drag)"), orbit_);

    pan_ = makeSpeedBox(
        cameraBox, current.panSpeed, 0.20, 3.00, 0.05, QStringLiteral("x"),
        tr("How far the view slides for each pixel of a Shift + middle-drag, relative to\n"
           "the drag distance."));
    pan_->setObjectName(QStringLiteral("panSpeed"));
    cameraForm->addRow(tr("Pan (Shift + middle-drag)"), pan_);

    zoom_ = makeSpeedBox(cameraBox, current.zoomSpeed, 0.20, 3.00, 0.05, QStringLiteral("x"),
                         tr("How far one wheel notch zooms. Shift + wheel is a quarter notch\n"
                            "and follows this setting too."));
    zoom_->setObjectName(QStringLiteral("zoomSpeed"));
    cameraForm->addRow(tr("Zoom (wheel)"), zoom_);

    // Direction is separate from speed: some pointers and touchpads feel
    // backwards, and swapping only the sense of a gesture leaves its rate alone.
    // All three start off, so the view behaves as it always has.
    auto* directionBox = new QGroupBox(tr("Direction"), cameraTab);
    auto* directionLayout = new QVBoxLayout(directionBox);
    directionLayout->setSpacing(8);
    invertOrbit_ = new QCheckBox(tr("Invert orbit (middle-drag)"), directionBox);
    invertOrbit_->setChecked(current.invertOrbit);
    invertOrbit_->setObjectName(QStringLiteral("invertOrbit"));
    invertOrbit_->setToolTip(tr("Turns the view the other way while the middle mouse button "
                                "is dragged."));
    directionLayout->addWidget(invertOrbit_);

    invertPan_ = new QCheckBox(tr("Invert pan (Shift + middle-drag)"), directionBox);
    invertPan_->setChecked(current.invertPan);
    invertPan_->setObjectName(QStringLiteral("invertPan"));
    invertPan_->setToolTip(tr("Slides the view the other way while the middle mouse button is "
                              "dragged with Shift."));
    directionLayout->addWidget(invertPan_);

    invertZoom_ = new QCheckBox(tr("Invert zoom (wheel)"), directionBox);
    invertZoom_->setChecked(current.invertZoom);
    invertZoom_->setObjectName(QStringLiteral("invertZoom"));
    invertZoom_->setToolTip(tr("A wheel notch toward the screen draws back instead of moving "
                               "in."));
    directionLayout->addWidget(invertZoom_);

    // The device the wheel gestures come from: a touchpad reports a smooth
    // stream of pixels rather than notches, so the same scroll would move the
    // view far more. The choice only changes how a gesture is read.
    auto* pointerBox = new QGroupBox(tr("Pointer"), cameraTab);
    auto* pointerForm = new QFormLayout(pointerBox);
    pointer_ = new QComboBox(pointerBox);
    styleComboBoxPopup(pointer_);
    pointer_->addItem(tr("Mouse (wheel)"), QStringLiteral("mouse"));
    pointer_->addItem(tr("Touchpad"), QStringLiteral("touchpad"));
    const int chosenPointer =
        pointer_->findData(current.pointer.isEmpty() ? QStringLiteral("mouse") : current.pointer);
    if (chosenPointer >= 0) pointer_->setCurrentIndex(chosenPointer);
    pointer_->setObjectName(QStringLiteral("pointerDevice"));
    pointer_->setToolTip(tr("A touchpad sends smooth scrolling instead of wheel notches, so it "
                            "is read as a gesture. The wheel of a mouse always zooms, even "
                            "when it reports fine deltas or only pixels."));
    pointerForm->addRow(tr("Device:"), pointer_);

    // What the pad's base gesture does. Shift and Ctrl each take one of the two
    // motions the base is not, so all three stay available without a middle
    // button. The row means nothing for a mouse, so it is hidden while one is
    // chosen.
    swipe_ = new QComboBox(pointerBox);
    styleComboBoxPopup(swipe_);
    swipe_->addItem(tr("Orbit"), QStringLiteral("orbit"));
    swipe_->addItem(tr("Pan"), QStringLiteral("pan"));
    swipe_->addItem(tr("Zoom"), QStringLiteral("zoom"));
    const int chosenSwipe =
        swipe_->findData(current.swipe.isEmpty() ? QStringLiteral("orbit") : current.swipe);
    if (chosenSwipe >= 0) swipe_->setCurrentIndex(chosenSwipe);
    swipe_->setObjectName(QStringLiteral("swipeAction"));
    swipe_->setToolTip(tr("Shift + swipe and Ctrl + swipe take the other two motions, so all "
                          "three stay one gesture away."));
    pointerForm->addRow(tr("Two-finger swipe mapped to:"), swipe_);

    const auto showSwipe = [pointerForm, this](int index) {
        if (swipe_)
            pointerForm->setRowVisible(
                swipe_, pointer_ &&
                            pointer_->itemData(index).toString() == QStringLiteral("touchpad"));
    };
    showSwipe(pointer_->currentIndex());
    connect(pointer_, &QComboBox::currentIndexChanged, this, showSwipe);

    // A drawing rule rather than a pointer one: the line tool places a point
    // picked by eye, and two such points drawn to the same length rarely land
    // on the same millimetre. Turning this on makes repeated lengths identical;
    // geometry the user snapped to is never moved either way.
    auto* drawingBox = new QGroupBox(tr("Drawing"), cameraTab);
    auto* drawingLayout = new QVBoxLayout(drawingBox);
    lengthRounding_ = new QCheckBox(tr("Round picked line lengths to whole millimetres"),
                                    drawingBox);
    lengthRounding_->setChecked(current.lengthRounding);
    lengthRounding_->setObjectName(QStringLiteral("lengthRounding"));
    lengthRounding_->setToolTip(
        tr("Two segments drawn to the same length by eye then come out identical.\n"
           "A point snapped to a vertex, edge or guide keeps its exact position either\n"
           "way, and a typed length is never rounded."));
    drawingLayout->addWidget(lengthRounding_);

    // Inch readouts and typed inch lengths share one fraction choice. Fractions
    // are only inch formatting; geometry still lives in metres.
    auto* fractionRow = new QHBoxLayout();
    fractionRow->addWidget(new QLabel(tr("Inch fractions:"), drawingBox));
    inchFraction_ = new QComboBox(drawingBox);
    styleComboBoxPopup(inchFraction_);
    inchFraction_->addItem(tr("Decimal (0.001 in)"), 0);
    inchFraction_->addItem(tr("1/2 in"), 2);
    inchFraction_->addItem(tr("1/4 in"), 4);
    inchFraction_->addItem(tr("1/8 in"), 8);
    inchFraction_->addItem(tr("1/16 in"), 16);
    inchFraction_->addItem(tr("1/32 in"), 32);
    const int chosenFraction = inchFraction_->findData(current.inchFraction);
    inchFraction_->setCurrentIndex(chosenFraction >= 0 ? chosenFraction
                                                       : inchFraction_->findData(16));
    inchFraction_->setObjectName(QStringLiteral("inchFraction"));
    inchFraction_->setToolTip(
        tr("How inch readouts are shown and how typed inch lengths round.\n"
           "Decimal keeps thousandths of an inch and does not round typed inches."));
    fractionRow->addWidget(inchFraction_, 1);
    drawingLayout->addLayout(fractionRow);

    // Optional stock sizes: a dragged or typed length of 300 mm or more rounds
    // up to the next standard lumber or sheet length. Off by default.
    stockSizeSnap_ = new QCheckBox(tr("Snap line and board lengths to standard stock sizes"),
                                   drawingBox);
    stockSizeSnap_->setChecked(current.stockSizeSnap);
    stockSizeSnap_->setObjectName(QStringLiteral("stockSizeSnap"));
    stockSizeSnap_->setToolTip(
        tr("A dragged or typed line or board length of 300 mm or more rounds up to "
           "the next standard\nlumber or sheet length, for example 1.0 m to 1.2 m. "
           "Shorter lengths stay as they are."));
    drawingLayout->addWidget(stockSizeSnap_);

    // Board snapping is on by default so boxes and boards assemble easily, but
    // a free placement should not fight a snap: this switch turns it off.
    boardSnapping_ = new QCheckBox(tr("Snap boards to other boards while moving"),
                                   drawingBox);
    boardSnapping_->setChecked(current.boardSnapping);
    boardSnapping_->setObjectName(QStringLiteral("boardSnapping"));
    boardSnapping_->setToolTip(
        tr("Moving a board near another board snaps it to the matching face, end "
           "or side.\nTurn this off to move boards freely without board snaps."));
    drawingLayout->addWidget(boardSnapping_);

    auto* cameraNote = new QLabel(
        tr("Middle-drag orbits, Shift + middle-drag pans and the wheel zooms. These speeds "
           "scale each gesture; they do not change which gesture does what."),
        cameraTab);
    cameraNote->setWordWrap(true);
    cameraLayout->addWidget(cameraBox);
    cameraLayout->addWidget(directionBox);
    cameraLayout->addWidget(pointerBox);
    cameraLayout->addWidget(drawingBox);
    cameraLayout->addWidget(cameraNote);
    cameraLayout->addStretch(1);

    // The scroll area keeps the page at the height its contents need, so a
    // dialog made shorter, or a larger interface font, scrolls the page rather
    // than pressing the Speed fields and Direction switches into each other.
    cameraScroll->setWidget(cameraTab);
    cameraPageLayout->addWidget(cameraScroll);

    // --- Display ------------------------------------------------------------
    auto* displayTab = new QWidget(this);
    auto* displayLayout = new QVBoxLayout(displayTab);
    auto* displayBox = new QGroupBox(tr("Scene"), displayTab);
    auto* displayBoxLayout = new QVBoxLayout(displayBox);
    xray_ = new QCheckBox(tr("X-ray: draw faces as glass (Ctrl+Shift+X)"), displayBox);
    xray_->setChecked(current.xray);
    xray_->setObjectName(QStringLiteral("xray"));
    referenceLines_ = new QCheckBox(tr("Reference lines while drawing"), displayBox);
    referenceLines_->setChecked(current.referenceLines);
    referenceLines_->setObjectName(QStringLiteral("referenceLines"));
    cursorDot_ = new QCheckBox(tr("Cursor dot at the drawing hotspot"), displayBox);
    cursorDot_->setChecked(current.cursorDot);
    cursorDot_->setObjectName(QStringLiteral("cursorDot"));
    displayBoxLayout->addWidget(xray_);
    displayBoxLayout->addWidget(referenceLines_);
    displayBoxLayout->addWidget(cursorDot_);

    // The two face cues are a pair from the project palette. Only which colour
    // carries the fill changes, so the two states always differ in hue and in
    // treatment; the second pair puts the muted colour on the selection.
    auto* cuesRow = new QHBoxLayout;
    cuesRow->addWidget(new QLabel(tr("Face highlight:"), displayBox));
    cues_ = new QComboBox(displayBox);
    styleComboBoxPopup(cues_);
    cues_->addItem(tr("Cyan selection, teal hover"));
    cues_->addItem(tr("Teal selection, cyan hover"));
    cues_->setCurrentIndex(current.mutedSelection ? 1 : 0);
    cues_->setObjectName(QStringLiteral("cuePalette"));
    cues_->setToolTip(tr("Which palette colour fills a selected face. The muted teal is the "
                       "strongest contrast\nagainst the model, but the edges drawn over a "
                       "selected face read less clearly under it."));
    cuesRow->addWidget(cues_, 1);
    displayBoxLayout->addLayout(cuesRow);

    // The window furniture rather than the drawing: the two bars can be let
    // through to what sits behind them, which is the canvas for the palette and
    // the window for the command bar.
    auto* interfaceBox = new QGroupBox(tr("Interface"), displayTab);
    auto* interfaceForm = new QFormLayout(interfaceBox);
    theme_ = new QComboBox(interfaceBox);
    styleComboBoxPopup(theme_);
    theme_->addItem(tr("Light"), themeModeKey(ThemeMode::Light));
    theme_->addItem(tr("Dark"), themeModeKey(ThemeMode::Dark));
    theme_->addItem(tr("Follow the system"), themeModeKey(ThemeMode::System));
    theme_->setObjectName(QStringLiteral("uiTheme"));
    const ThemeChoice storedTheme = themeChoiceFromKey(current.theme);
    const int chosenMode = theme_->findData(themeModeKey(themeModeOf(storedTheme)));
    if (chosenMode >= 0) theme_->setCurrentIndex(chosenMode);
    theme_->setToolTip(tr("Draws the menus, bars, panels and dialogs in this theme, as soon as\n"
                          "it is chosen. Follow the system uses the operating system's light\n"
                          "or dark setting. The editor keeps its own colours."));
    interfaceForm->addRow(tr("Interface theme:"), theme_);
    // The palette is its own list, so the brightness list above stays three
    // rows and every named palette still works with Light, Dark or the system.
    palette_ = new QComboBox(interfaceBox);
    styleComboBoxPopup(palette_);
    const struct {
        const char* name;
        ThemePalette palette;
    } palettes[] = {
        {"Classic", ThemePalette::Classic},
        {"Graphite", ThemePalette::Graphite},
        {"Studio", ThemePalette::Studio},
        {"Teal", ThemePalette::Teal},
        {"Forest", ThemePalette::Forest},
        {"Plum", ThemePalette::Plum},
        {"Amber", ThemePalette::Amber},
        {"Rose", ThemePalette::Rose},
    };
    for (const auto& entry : palettes)
        palette_->addItem(tr(entry.name), themePaletteKey(entry.palette));
    palette_->setObjectName(QStringLiteral("uiPalette"));
    const int chosenPalette =
        palette_->findData(themePaletteKey(themePaletteOf(storedTheme)));
    if (chosenPalette >= 0) palette_->setCurrentIndex(chosenPalette);
    palette_->setToolTip(tr("Chooses the colour palette for the interface, as soon as\n"
                            "it is chosen. The editor keeps its own colours."));
    interfaceForm->addRow(tr("Palette:"), palette_);
    chromeTranslucency_ = new QSpinBox(interfaceBox);
    chromeTranslucency_->setRange(0, 80);
    chromeTranslucency_->setSingleStep(5);
    chromeTranslucency_->setSuffix(QStringLiteral("%"));
    chromeTranslucency_->setValue(current.chromeTranslucency);
    chromeTranslucency_->setObjectName(QStringLiteral("chromeTranslucency"));
    chromeTranslucency_->setToolTip(
        tr("How much of what is behind the command bar and the tool palette shows through.\n"
           "0 draws them solid; higher lets more of the grid show through the palette."));
    interfaceForm->addRow(tr("Bar translucency:"), chromeTranslucency_);

    auto* displayNote = new QLabel(
        tr("These are saved with the camera speeds and key bindings when you press OK."),
        displayTab);
    displayNote->setWordWrap(true);
    displayLayout->addWidget(displayBox);
    displayLayout->addWidget(interfaceBox);
    displayLayout->addWidget(displayNote);
    displayLayout->addStretch(1);

    // --- Key bindings -------------------------------------------------------
    auto* keysTab = new QWidget(this);
    auto* keysLayout = new QVBoxLayout(keysTab);
    auto* table = new QTableWidget(static_cast<int>(current.shortcuts.size()), 2, keysTab);
    table->setHorizontalHeaderLabels({tr("Tool"), tr("Key")});
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setStretchLastSection(true);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setShowGrid(false);
    table->setObjectName(QStringLiteral("keyBindings"));

    for (int row = 0; row < static_cast<int>(current.shortcuts.size()); ++row) {
        const QPair<QString, QString>& entry = current.shortcuts[row];
        auto* name = new QTableWidgetItem(entry.first);
        name->setFlags(Qt::ItemIsEnabled);
        table->setItem(row, 0, name);

        auto* edit = new QKeySequenceEdit(QKeySequence(entry.second), table);
        edit->setClearButtonEnabled(true);
        edit->setObjectName(QStringLiteral("shortcut_%1").arg(entry.first));
        table->setCellWidget(row, 1, edit);
        shortcutEdits_.append({entry.first, edit});
    }
    table->resizeRowsToContents();
    // No row is current: the table is a list of bindings, not something to pick
    // from, and a current-row highlight would read as a selection.
    table->setCurrentIndex(QModelIndex());

    auto* keysNote = new QLabel(
        tr("Tool keys work in the viewport. Clear a key to leave that tool to the palette "
           "alone; two tools on the same key will make one of them unreachable."),
        keysTab);
    keysNote->setWordWrap(true);
    keysLayout->addWidget(table);
    keysLayout->addWidget(keysNote);

    // A list of pages down the left rather than a tab bar: the names read
    // horizontally, and adding a page costs one row of a list that scrolls
    // instead of squeezing the ones already there.
    auto* pageList = new QListWidget(this);
    pageList->setObjectName(QStringLiteral("preferencePages"));
    pageList->setSelectionMode(QAbstractItemView::SingleSelection);
    pageList->setUniformItemSizes(true);
    // The same blue the floating tool palette uses for its checked buttons, so
    // the selected page reads as part of the app rather than a default list.
    pageList->setStyleSheet(themedStyleSheet(QStringLiteral(
        "QListWidget {"
        "  border: none;"
        "  background: transparent;"
        "  outline: none;"
        "  padding: 4px;"
        "}"
        "QListWidget::item {"
        "  padding: 9px 12px;"
        "  border-radius: 7px;"
        "  color: @ink;"
        "  border-left: 3px solid transparent;"
        "}"
        "QListWidget::item:hover {"
        "  background: @hover;"
        "}"
        "QListWidget::item:selected {"
        "  background: @hover;"
        "  color: @ink;"
        "  border-left: 3px solid @accent;"
        "}")));
    pageList->addItem(tr("General"));
    pageList->addItem(tr("Camera"));
    pageList->addItem(tr("Display"));
    pageList->addItem(tr("Key bindings"));

    auto* pages = new QStackedWidget(this);
    pages->setObjectName(QStringLiteral("preferencePageStack"));
    pages->addWidget(generalTab);
    pages->addWidget(cameraPage);
    pages->addWidget(displayTab);
    pages->addWidget(keysTab);

    pageList->setCurrentRow(0);
    connect(pageList, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);

    // Give the page list a stable navigation column; the content gets the
    // remaining width.
    int listWidth = 0;
    for (int row = 0; row < pageList->count(); ++row) {
        const QFontMetrics metrics(pageList->font());
        listWidth = std::max(listWidth, metrics.horizontalAdvance(pageList->item(row)->text()));
    }
    pageList->setFixedWidth(std::max(150, listWidth + 48));

    auto* body = new QHBoxLayout;
    body->setSpacing(14);
    auto* navigation = new QFrame(this);
    navigation->setObjectName(QStringLiteral("preferencesNavigation"));
    auto* navigationLayout = new QVBoxLayout(navigation);
    navigationLayout->setContentsMargins(4, 6, 4, 6);
    navigationLayout->addWidget(pageList);
    body->addWidget(navigation);

    auto* content = new QFrame(this);
    content->setObjectName(QStringLiteral("preferencesContent"));
    auto* contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(14, 10, 14, 10);
    contentLayout->addWidget(pages, 1);
    body->addWidget(content, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    QPushButton* defaults = buttons->addButton(tr("Restore Defaults"),
                                               QDialogButtonBox::ResetRole);
    connect(defaults, &QPushButton::clicked, this, [this] { restoreDefaults(); });
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 18, 18, 14);
    layout->setSpacing(12);
    layout->addLayout(body, 1);
    auto* footerRule = new QFrame(this);
    footerRule->setFrameShape(QFrame::HLine);
    footerRule->setFrameShadow(QFrame::Plain);
    footerRule->setStyleSheet(themedStyleSheet(QStringLiteral("color: @softBorder;")));
    layout->addWidget(footerRule);
    layout->addWidget(buttons);

    // This dialog has a local stylesheet for its navigation and page cards.
    // Set its own text and surface colours too, rather than relying on the
    // platform palette inherited by native controls on Windows. The Camera
    // page's scroll area and its viewport stay transparent, so the page reads
    // as part of the content card behind it.
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "QDialog#preferencesDialog { background: @window; color: @ink; }"
        "QDialog#preferencesDialog QLabel, QDialog#preferencesDialog QCheckBox,"
        " QDialog#preferencesDialog QRadioButton { color: @ink; }"
        "QDialog#preferencesDialog QComboBox, QDialog#preferencesDialog QSpinBox,"
        " QDialog#preferencesDialog QDoubleSpinBox,"
        " QDialog#preferencesDialog QKeySequenceEdit { color: @ink; }"
        "QDialog#preferencesDialog QComboBox QAbstractItemView {"
        "  background: @surface; color: @ink; }"
        "QScrollArea#preferencePageScroll { background: transparent; border: none; }"
        "QScrollArea#preferencePageScroll > QWidget > QWidget { background: transparent; }"
        "QFrame#preferencesNavigation { background: @panel; border: 1px solid @border;"
        " border-radius: 12px; }"
        "QFrame#preferencesContent { background: @surface; border: 1px solid @border;"
        " border-radius: 12px; }")));
}

void PreferencesDialog::restoreDefaults()
{
    orbit_->setValue(Camera::kDefaultOrbitDegreesPerPixel);
    pan_->setValue(Camera::kDefaultPanSpeed);
    zoom_->setValue(Camera::kDefaultZoomSpeed);
    if (invertOrbit_) invertOrbit_->setChecked(false);
    if (invertPan_) invertPan_->setChecked(false);
    if (invertZoom_) invertZoom_->setChecked(false);
    xray_->setChecked(false);
    referenceLines_->setChecked(false);
    cursorDot_->setChecked(false);
    if (pointer_) pointer_->setCurrentIndex(0);
    if (swipe_) swipe_->setCurrentIndex(0);
    if (lengthRounding_) lengthRounding_->setChecked(false);
    if (inchFraction_) inchFraction_->setCurrentIndex(inchFraction_->findData(16));
    if (stockSizeSnap_) stockSizeSnap_->setChecked(false);
    if (boardSnapping_) boardSnapping_->setChecked(true);
    if (cues_) cues_->setCurrentIndex(0);
    if (theme_)
        theme_->setCurrentIndex(
            theme_->findData(themeModeKey(themeModeOf(kDefaultThemeChoice))));
    if (palette_)
        palette_->setCurrentIndex(
            palette_->findData(themePaletteKey(themePaletteOf(kDefaultThemeChoice))));
    if (chromeTranslucency_) chromeTranslucency_->setValue(kDefaultChromeTranslucency);
    if (autoSaveEnabled_) autoSaveEnabled_->setChecked(true);
    if (autoSaveNotification_) autoSaveNotification_->setChecked(true);
    if (autoSave_) autoSave_->setCurrentIndex(autoSave_->findData(kDefaultAutoSaveMinutes));
    if (language_)
        language_->setCurrentIndex(
            language_->findData(wb::languageKey(wb::Language::English)));

    // The shell passes the built-in keys, so the dialog does not carry a second
    // copy of the tool list that could drift from the palette.
    for (auto& entry : shortcutEdits_) {
        for (const auto& fallback : defaultShortcuts_) {
            if (fallback.first != entry.first) continue;
            entry.second->setKeySequence(QKeySequence(fallback.second));
            break;
        }
    }
}

PreferencesDialog::Settings PreferencesDialog::settings() const
{
    Settings chosen;
    chosen.orbitDegreesPerPixel = orbit_->value();
    chosen.panSpeed = pan_->value();
    chosen.zoomSpeed = zoom_->value();
    chosen.invertOrbit = invertOrbit_ && invertOrbit_->isChecked();
    chosen.invertPan = invertPan_ && invertPan_->isChecked();
    chosen.invertZoom = invertZoom_ && invertZoom_->isChecked();
    chosen.xray = xray_->isChecked();
    chosen.referenceLines = referenceLines_->isChecked();
    chosen.cursorDot = cursorDot_->isChecked();
    chosen.mutedSelection = cues_ && cues_->currentIndex() == 1;
    chosen.chromeTranslucency = chromeTranslucency_ ? chromeTranslucency_->value()
                                                    : kDefaultChromeTranslucency;
    chosen.theme =
        theme_ && palette_
            ? themeKey(themeChoiceFor(themeModeFromKey(theme_->currentData().toString()),
                                      themePaletteFromKey(palette_->currentData().toString())))
            : themeKey(kDefaultThemeChoice);
    chosen.lengthRounding = lengthRounding_ && lengthRounding_->isChecked();
    chosen.inchFraction = inchFraction_ && inchFraction_->currentData().isValid()
                              ? inchFraction_->currentData().toInt()
                              : 16;
    chosen.stockSizeSnap = stockSizeSnap_ && stockSizeSnap_->isChecked();
    chosen.boardSnapping = !boardSnapping_ || boardSnapping_->isChecked();
    chosen.pointer = pointer_ && !pointer_->currentData().toString().isEmpty()
                         ? pointer_->currentData().toString()
                         : QStringLiteral("mouse");
    chosen.swipe = swipe_ && !swipe_->currentData().toString().isEmpty()
                       ? swipe_->currentData().toString()
                       : QStringLiteral("orbit");
    chosen.autoSaveEnabled = !autoSaveEnabled_ || autoSaveEnabled_->isChecked();
    chosen.autoSaveNotification = !autoSaveNotification_ || autoSaveNotification_->isChecked();
    chosen.autoSaveMinutes = autoSave_ && autoSave_->currentData().isValid()
                                 ? autoSave_->currentData().toInt()
                                 : kDefaultAutoSaveMinutes;
    chosen.language = language_ ? language_->currentData().toString() : QStringLiteral("en");
    for (const auto& entry : shortcutEdits_) {
        chosen.shortcuts.append(
            {entry.first, entry.second->keySequence().toString(QKeySequence::PortableText)});
    }
    return chosen;
}
