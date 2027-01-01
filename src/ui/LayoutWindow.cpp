#include "LayoutWindow.h"

#include "ui/AppStyle.h"
#include "ui/SheetLayoutWindow.h"
#include "ui/StockLayoutWindow.h"

#include <QEvent>
#include <QKeyEvent>
#include <QTabWidget>
#include <QVBoxLayout>

LayoutWindow::LayoutWindow(wb::Document* document, QWidget* parent)
    : QWidget(parent)
{
    setWindowFlag(Qt::Window, true);
    setWindowTitle(tr("Layouts"));
    setObjectName(QStringLiteral("layoutWindow"));
    setAttribute(Qt::WA_StyledBackground, true);
    resize(1080, 740);
    setMinimumSize(820, 560);
    applyStyle();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(0);

    tabs_ = new QTabWidget(this);
    tabs_->setObjectName(QStringLiteral("layoutTabs"));
    sheet_ = new SheetLayoutWindow(document, this);
    stock_ = new StockLayoutWindow(document, this);
    tabs_->addTab(sheet_, tr("Sheet layout"));
    tabs_->addTab(stock_, tr("Linear stock"));
    layout->addWidget(tabs_);

    connect(sheet_, &SheetLayoutWindow::documentEdited, this, &LayoutWindow::documentEdited);
}

void LayoutWindow::applyStyle()
{
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#layoutWindow { background: @window; }"
        "QTabWidget::pane { border: 1px solid @border; border-radius: 5px; top: -1px; "
        "background: @window; }"
        "QTabBar::tab { background: @surface; color: @muted; border: 1px solid @border; "
        "border-top-left-radius: 5px; border-top-right-radius: 5px; padding: 6px 14px; "
        "margin-right: 2px; }"
        "QTabBar::tab:selected { background: @window; color: @ink; border-bottom-color: @window; }"
        "QTabBar::tab:hover { color: @ink; }")));
}

void LayoutWindow::setDocument(wb::Document* document)
{
    if (sheet_) sheet_->setDocument(document);
    if (stock_) stock_->setDocument(document);
}

wb::Document* LayoutWindow::document() const
{
    return sheet_ ? sheet_->document() : nullptr;
}

void LayoutWindow::setUnit(wb::Unit unit)
{
    if (sheet_) sheet_->setUnit(unit);
    if (stock_) stock_->setUnit(unit);
}

void LayoutWindow::restyle()
{
    applyStyle();
    if (sheet_) sheet_->restyle();
    if (stock_) stock_->restyle();
}

void LayoutWindow::setProjectName(const QString& name)
{
    if (sheet_) sheet_->setProjectName(name);
    if (stock_) stock_->setProjectName(name);
}

void LayoutWindow::setProjectPath(const QString& path)
{
    if (stock_) stock_->setProjectPath(path);
}

void LayoutWindow::adoptProjectPath(const QString& path)
{
    if (stock_) stock_->adoptProjectPath(path);
}

void LayoutWindow::useProjectParts()
{
    if (sheet_) sheet_->useProjectParts();
    if (stock_) stock_->useProjectParts();
}

void LayoutWindow::reloadProjectPieces()
{
    if (sheet_) {
        sheet_->clearPieces();
        sheet_->useProjectParts();
    }
    if (stock_) {
        stock_->clearPieces();
        stock_->useProjectParts();
    }
}

int LayoutWindow::currentTab() const
{
    return tabs_ ? tabs_->currentIndex() : 0;
}

void LayoutWindow::setCurrentTab(int index)
{
    if (tabs_) tabs_->setCurrentIndex(index);
}

void LayoutWindow::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
}

void LayoutWindow::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        event->accept();
        close();
        return;
    }
    QWidget::keyPressEvent(event);
}
