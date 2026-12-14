#pragma once

#include <QFrame>
#include <QString>

class QApplication;
class QLabel;
class QPushButton;
class QComboBox;
class QSpinBox;
class QTableWidget;

namespace ui {
void apply(QApplication& app);
QComboBox* choice(QWidget* parent = nullptr);
QSpinBox* numberField();
QFrame* header(const QString& title, const QString& subtitle);
void primary(QPushButton* button);
void secondary(QLabel* label);
void icon(QPushButton* button, const QString& name);
void badges(QTableWidget* table, int column);
QLabel* metric(QFrame* strip, const QString& caption, const QString& symbol);
QFrame* summary();
QString decimal(double number);
}
