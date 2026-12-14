#include "ui_style.h"

#include <QApplication>
#include <QComboBox>
#include <QFont>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSpinBox>
#include <QStyleOptionSpinBox>
#include <QStyledItemDelegate>
#include <QStyleFactory>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

void drawSymbol(QPainter& p, const QString& name, const QColor& color) {
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (name == "add") {
        p.drawLine(5, 12, 19, 12);
        p.drawLine(12, 5, 12, 19);
    } else if (name == "search") {
        p.drawEllipse(4, 4, 13, 13);
        p.drawLine(15, 15, 21, 21);
    } else if (name == "records") {
        p.drawRoundedRect(QRectF(4, 3, 16, 18), 2, 2);
        for (int y : {8, 12, 16}) p.drawLine(8, y, 16, y);
    } else if (name == "attendance") {
        p.drawEllipse(3, 3, 18, 18);
        p.drawLine(8, 12, 11, 15);
        p.drawLine(11, 15, 16, 9);
    } else if (name == "grade") {
        p.drawPolygon(QPolygon({{12, 3}, {21, 8}, {12, 13}, {3, 8}}));
        p.drawPolyline(QPolygon({{6, 10}, {6, 16}, {12, 19}, {18, 16}, {18, 10}}));
        p.drawLine(21, 8, 21, 15);
    } else if (name == "risk") {
        p.drawPolygon(QPolygon({{12, 3}, {22, 20}, {2, 20}}));
        p.drawLine(12, 10, 12, 13);
        p.drawPoint(12, 17);
    } else if (name == "chart") {
        p.drawPolyline(QPolygon({{3, 18}, {10, 10}, {14, 14}, {21, 6}}));
        p.drawPolyline(QPolygon({{15, 6}, {21, 6}, {21, 12}}));
    } else if (name == "group") {
        p.drawEllipse(5, 4, 7, 7);
        p.drawArc(2, 14, 13, 12, 0, 180 * 16);
        p.drawArc(12, 4, 7, 7, -90 * 16, 180 * 16);
        p.drawArc(10, 14, 12, 12, 0, 80 * 16);
    } else if (name == "report") {
        p.drawLine(5, 19, 5, 12);
        p.drawLine(12, 19, 12, 5);
        p.drawLine(19, 19, 19, 9);
        p.drawLine(2, 20, 22, 20);
    }
}

QPixmap symbol(const QString& name, const QColor& color, int size) {
    QPixmap result(size * 2, size * 2);
    result.setDevicePixelRatio(2);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.scale(size / 24.0, size / 24.0);
    drawSymbol(painter, name, color);
    return result;
}

class Choice final : public QComboBox {
public:
    using QComboBox::QComboBox;

private:
    void paintEvent(QPaintEvent* event) override {
        QComboBox::paintEvent(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(isEnabled() ? "#2d5687" : "#b8c5d6"), 1.8,
                            Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.translate(width() - 14, height() / 2);
        painter.drawPolyline(QPolygon({{-4, -2}, {0, 2}, {4, -2}}));
    }
};

class NumberField final : public QSpinBox {
    void paintEvent(QPaintEvent* event) override {
        QSpinBox::paintEvent(event);
        QStyleOptionSpinBox box;
        initStyleOption(&box);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        for (auto part : {QStyle::SC_SpinBoxUp, QStyle::SC_SpinBoxDown}) {
            const QRect button = style()->subControlRect(QStyle::CC_SpinBox, &box, part, this);
            const bool up = part == QStyle::SC_SpinBoxUp;
            const bool enabled = isEnabled() && (up ? value() < maximum() : value() > minimum());
            const QColor ink(enabled ? "#2d5687" : "#b8c5d6");
            const QPoint center = button.center();
            painter.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(center + QPoint(-3, 0), center + QPoint(3, 0));
            if (up) painter.drawLine(center + QPoint(0, -3), center + QPoint(0, 3));
        }
    }
};

class Banner final : public QFrame {
public:
    Banner(const QString& title, const QString& subtitle) : title_(title), subtitle_(subtitle) {
        setFixedHeight(74);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAccessibleName(title_ + ". " + subtitle_);
        setToolTip(subtitle_.toHtmlEscaped());
    }

private:
    QString title_;
    QString subtitle_;

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QLinearGradient bg(0, 0, width(), height());
        bg.setColorAt(0, QColor("#102a4b"));
        bg.setColorAt(1, QColor("#17478a"));
        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawRoundedRect(rect(), 12, 12);
        if (width() >= 700) {
            p.save();
            p.translate(width() - 416, 0);
            QPainterPath area;
            area.moveTo(0, 74);
            area.lineTo(58, 52);
            area.lineTo(90, 60);
            area.lineTo(150, 32);
            area.lineTo(191, 44);
            area.lineTo(248, 12);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(119, 239, 213, 105), 2));
            p.drawPath(area);
            area.lineTo(248, 74);
            area.closeSubpath();
            p.fillPath(area, QColor(117, 230, 219, 21));
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#66e1cc"));
            p.drawEllipse(QPoint(248, 12), 3, 3);
            p.restore();
        }
        p.setBrush(QColor("#2764af"));
        p.drawRoundedRect(16, 15, 44, 44, 10, 10);
        p.setBrush(QColor("#fafcff"));
        p.drawRoundedRect(26, 37, 6, 12, 2, 2);
        p.drawRoundedRect(35, 30, 6, 19, 2, 2);
        p.setBrush(QColor("#6ce6d0"));
        p.drawRoundedRect(44, 24, 6, 25, 2, 2);
        const bool brand = width() > 495;
        const int room = qMax(0, width() - (brand ? 249 : 92));
        QFont titleFont = font();
        titleFont.setPixelSize(width() > 650 ? 21 : 18);
        titleFont.setBold(true);
        p.setFont(titleFont);
        p.setPen(Qt::white);
        p.drawText(74, 32, p.fontMetrics().elidedText(title_, Qt::ElideRight, room));
        titleFont.setBold(false);
        titleFont.setPixelSize(13);
        p.setFont(titleFont);
        p.setPen(QColor("#d3e4ff"));
        p.drawText(75, 54, p.fontMetrics().elidedText(subtitle_, Qt::ElideRight, room));
        if (brand) {
            titleFont.setPixelSize(16);
            titleFont.setBold(true);
            p.setFont(titleFont);
            const int start = width() - 21 - p.fontMetrics().horizontalAdvance("GradeForecast");
            p.setPen(Qt::white);
            p.drawText(start, 43, "Grade");
            p.setPen(QColor("#7ce4d8"));
            p.drawText(start + p.fontMetrics().horizontalAdvance("Grade"), 43, "Forecast");
        }
    }
};

class BadgeDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const auto text = index.data().toString();
        QColor base("#e7effe"), ink("#17499e");
        if (text == "Недостижим" || text == "высокий" || text == "Отключён" || text == "Да") {
            base = QColor("#fde7e9");
            ink = QColor("#a82839");
        } else if (text == "Нужно согласование" || text == "средний") {
            base = QColor("#fff1d2");
            ink = QColor("#854400");
        } else if (text == "Условия выполнены" || text == "низкий" || text == "Включён" || text == "Студент") {
            base = QColor("#d8f6ee");
            ink = QColor("#046958");
        } else if (text == "Администратор") {
            base = QColor("#efebff");
            ink = QColor("#6243a6");
        }
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (option.state & QStyle::State_Selected) {
            painter->fillRect(option.rect, QColor("#e0edff"));
        }
        QFont font = option.font;
        font.setPixelSize(12);
        font.setBold(true);
        painter->setFont(font);
        const int w = qMin(option.rect.width() - 6, painter->fontMetrics().horizontalAdvance(text) + 22);
        QRect badge(0, 0, w, 24);
        badge.moveCenter(option.rect.center());
        painter->setPen(Qt::NoPen);
        painter->setBrush(base);
        painter->drawRoundedRect(badge, 9, 9);
        painter->setPen(ink);
        painter->drawText(badge, Qt::AlignCenter, painter->fontMetrics().elidedText(text, Qt::ElideRight, w - 5));
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& opt, const QModelIndex& index) const override {
        return QStyledItemDelegate::sizeHint(opt, index).expandedTo(
            QSize(opt.fontMetrics.horizontalAdvance(index.data().toString()) + 38, 40));
    }
};
}

namespace ui {
QComboBox* choice(QWidget* parent) {
    auto* box = new Choice(parent);
    box->setProperty("choices", true);
    return box;
}

QSpinBox* numberField() {
    return new NumberField;
}

QFrame* header(const QString& title, const QString& subtitle) {
    return new Banner(title, subtitle);
}

void primary(QPushButton* button) {
    button->setProperty("tone", "primary");
}

void secondary(QLabel* label) {
    label->setProperty("tone", "secondary");
}

void icon(QPushButton* button, const QString& name) {
    const bool main = button->property("tone").toString() == "primary";
    button->setIcon(QIcon(symbol(name, QColor(main ? "#ffffff" : "#2059ae"), 18)));
    button->setIconSize(QSize(18, 18));
}

void badges(QTableWidget* table, int column) {
    table->setItemDelegateForColumn(column, new BadgeDelegate(table));
}

QFrame* summary() {
    auto* box = new QFrame;
    box->setObjectName("summary");
    auto* layout = new QHBoxLayout(box);
    layout->setContentsMargins(2, 10, 2, 10);
    layout->setSpacing(0);
    return box;
}

QLabel* metric(QFrame* strip, const QString& caption, const QString& glyph) {
    auto* layout = static_cast<QHBoxLayout*>(strip->layout());
    if (layout->count()) {
        auto* separator = new QFrame;
        separator->setObjectName("separator");
        separator->setFixedSize(1, 40);
        layout->addWidget(separator);
    }
    auto* entry = new QHBoxLayout;
    entry->setContentsMargins(15, 0, 8, 0);
    entry->setSpacing(10);
    const bool warning = glyph == "risk";
    const bool good = glyph == "attendance";
    auto* picture = new QLabel;
    picture->setFixedSize(38, 38);
    picture->setAlignment(Qt::AlignCenter);
    picture->setStyleSheet(QString("border-radius:11px;background:%1;")
                           .arg(warning ? "#fff2df" : good ? "#dcf6ef" : "#e7f0ff"));
    picture->setPixmap(symbol(glyph, QColor(warning ? "#b35b0b" : good ? "#087f72" : "#215bc4"), 24));
    entry->addWidget(picture);
    auto* column = new QVBoxLayout;
    column->setSpacing(1);
    auto* title = new QLabel(caption);
    secondary(title);
    column->addWidget(title);
    auto* value = new QLabel("—");
    value->setObjectName("number");
    column->addWidget(value);
    entry->addLayout(column, 1);
    layout->addLayout(entry, 1);
    return value;
}

QString decimal(double number) {
    return QLocale(QLocale::Russian).toString(number, 'f', 1);
}

void apply(QApplication& app) {
    app.setStyle(QStyleFactory::create("Fusion"));
    QFont font("DejaVu Sans");
    font.setPixelSize(14);
    app.setFont(font);
    QPalette palette = app.palette();
    palette.setColor(QPalette::Window, QColor("#f3f6fb"));
    palette.setColor(QPalette::Base, Qt::white);
    palette.setColor(QPalette::Text, QColor("#152d48"));
    palette.setColor(QPalette::WindowText, QColor("#152d48"));
    palette.setColor(QPalette::Highlight, QColor("#dceafd"));
    palette.setColor(QPalette::HighlightedText, QColor("#102a4b"));
    palette.setColor(QPalette::Button, Qt::white);
    palette.setColor(QPalette::ButtonText, QColor("#152d48"));
    palette.setColor(QPalette::PlaceholderText, QColor("#667b92"));
    app.setPalette(palette);
    app.setWindowIcon(QIcon(symbol("report", QColor("#175bcd"), 48)));
    app.setStyleSheet(R"ui(
        QMainWindow, QDialog, QMessageBox {background: #f3f6fb;}
        QLabel {color: #152d48; background: transparent;}
        QLabel[tone="secondary"] {color: #506780; font-size: 13px;}
        QLabel[tone="warning"] {color: #aa2e39; font-size: 13px; font-weight: bold;}
        QLabel#number {font-size: 21px; font-weight: bold;}
        QLabel#sectionName {font-size: 17px; font-weight: bold;}
        QFrame#summary, QFrame#sheet {background-color: white; border: 1px solid #d6e0ed; border-radius: 12px;}
        QFrame#separator {background: #dee6ef;}
        QMenuBar {color: #25415f; background: white; padding: 3px 8px; border-bottom: 1px solid #dfe6f1;}
        QMenuBar::item {background: transparent; padding: 5px 11px;}
        QMenuBar::item:selected, QMenu::item:selected {background: #e6effe; color: #174ca6; border-radius: 5px;}
        QMenu {background: white; border: 1px solid #ccd8e7; color: #152d48; padding: 5px;}
        QMenu::item {padding: 8px 26px 8px 14px;}
        QMenu::item:disabled {color: #637894;}
        QMenu::separator {height: 1px; margin: 4px; background: #e6ebf4;}
        QPushButton {border-radius: 7px; border: 1px solid #bdcde0; background-color: white;
                     min-height: 32px; padding: 0 11px; color: #203d60;}
        QPushButton:hover {border-color: #6094de; background: #edf4ff; color: #134795;}
        QPushButton:focus {border: 2px solid #3676d1; padding: 0 10px; min-height: 30px;}
        QPushButton:pressed, QPushButton:checked {background: #e2eeff; border-color: #5993ed; color: #174fa5;}
        QPushButton[tone="primary"] {background: #175bcd; color: white; border-color: #175bcd; font-weight: bold;}
        QPushButton[tone="primary"]:hover {background: #104cae; border-color: #104cae;}
        QPushButton[tone="primary"]:focus {border-color: #0c3174;}
        QPushButton[tone="primary"]:pressed {background: #103f90;}
        QPushButton[tone="danger"] {color: #ac3446; border-color: #edc8ce;}
        QPushButton[tone="danger"]:hover {background: #ffebed; border-color: #d45868;}
        QPushButton:disabled, QPushButton[tone="primary"]:disabled {background: #e9eef5; border-color: #dce5ef; color: #73869e;}
        QLineEdit, QComboBox, QSpinBox {background: white; color: #162f4b; border: 1px solid #becfe3;
                     padding: 0 8px; min-height: 32px; border-radius: 7px; selection-background-color: #ccdefc;}
        QComboBox, QSpinBox {padding-right: 28px;}
        QComboBox[choices="true"]::drop-down {width: 25px; border: 0; border-left: 1px solid #d6e0ed;}
        QSpinBox::up-button, QSpinBox::down-button {width: 21px; border: none; border-left: 1px solid #d6e0ed;
                     background-color: #edf4fd; subcontrol-origin: border;}
        QSpinBox::up-button {subcontrol-position: top right; margin: 1px 1px 0 0; border-top-right-radius: 6px;}
        QSpinBox::down-button {subcontrol-position: bottom right; margin: 0 1px 1px 0; border-bottom-right-radius: 6px;}
        QSpinBox::up-arrow, QSpinBox::down-arrow {image: none; width: 0; height: 0;}
        QSpinBox::up-button:hover, QSpinBox::down-button:hover {background-color: #d3e6ff;}
        QSpinBox QLineEdit {border: none; padding: 0; min-height: 0px;}
        QLineEdit:focus, QComboBox:focus, QSpinBox:focus {border-color: #2471d6;}
        QLineEdit:read-only, QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled {background: #eef2f8; color: #506780;}
        QCheckBox {spacing: 7px; color: #243f60;}
        QCheckBox::indicator {width: 18px; height: 18px;}
        QComboBox QAbstractItemView {background: white; border: 1px solid #bdcde0; selection-background-color: #e0edff;}
        QTabWidget::pane {background: white; border: 1px solid #d6e0ed; border-radius: 9px; top: -1px;}
        QTabBar::tab {background: transparent; color: #48617e; margin-right: 3px; padding: 10px 18px;
                      font-weight: bold; border-bottom: 3px solid transparent;}
        QTabBar::tab:selected {color: #175bcd; border-bottom-color: #175bcd;}
        QTabBar::tab:hover {background: #e9f1ff;}
        QTableView {background: white; alternate-background-color: #f7faff; border: 1px solid #d6e0ed;
                    border-radius: 9px; gridline-color: #e4ecf5; color: #1a3654; outline: 0;
                    selection-color: #103565; selection-background-color: #e0edff;}
        QTableView::item {padding: 3px 5px; border-bottom: 1px solid #e6edf6;}
        QTableView::item:selected {background: #e0edff; color: #123d72;}
        QTableView::item:hover:!selected {background: #edf5ff;}
        QHeaderView {background-color: #eef3fb;}
        QHeaderView::section {background-color: #e9eff8; border: none; border-bottom: 1px solid #d5e0ee;
                              color: #34516f; padding: 6px; min-height: 23px; font-size: 13px; font-weight: bold;}
        QTableView[compact="true"], QTableView[compact="true"] QHeaderView::section {font-size: 13px;}
        QTableView[compact="true"]::item {padding: 3px 4px;}
        QTableView[compact="true"] QHeaderView::section {padding: 5px 4px;}
        QTableCornerButton::section {border: 0; background: #e9eff8;}
        QTextEdit, QPlainTextEdit {background: white; color: #213e5c; border-radius: 8px; border: 1px solid #d6e0ed; padding: 6px;}
        QToolTip {color: white; background: #18395c; padding: 6px; border: none;}
        QSplitter::handle {background: #eef3f8;}
    )ui");
}
}
