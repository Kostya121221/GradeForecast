#include "course_dialogs.h"
#include "account_dialogs.h"
#include "course_plan.h"
#include "reports.h"
#include "student_repository.h"
#include "ui_style.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QDate>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSpinBox>
#include <QSplitter>
#include <QStringList>
#include <QTableWidget>
#include <QTextDocument>
#include <QTextEdit>
#include <QVBoxLayout>
#include <algorithm>
#include <exception>
#include <iterator>
#include <set>
#include <utility>
#include <vector>

namespace {

constexpr int defaultWorkPoints = 10;

QString utf8(const std::string& value) {
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

QLabel* hint(const QString& text) {
    auto* label = new QLabel(text);
    label->setWordWrap(true);
    ui::secondary(label);
    return label;
}

QFrame* scorePanel() {
    auto* panel = new QFrame;
    panel->setObjectName("sheet");
    return panel;
}

QString planTitle(const CoursePlan& plan) {
    return QString("%1 · семестр %2").arg(utf8(plan.subject), QString::number(plan.term));
}

bool confirmDiscard(QWidget* parent) {
    return confirmAction(parent, "Несохранённые изменения", "Закрыть окно без сохранения?");
}

enum PlanColumn {
    PlanWorkName, PlanWorkMaximum, PlanWorkDate, PlanWorkRequired, PlanWorkRemove, PlanColumnCount
};

class CoursePlanDialog : public QDialog {
public:
    CoursePlanDialog(QWidget* parent, StudentRepository& store, const std::string& subject,
                     int term, const CoursePlan* original = nullptr)
        : QDialog(parent), store_(store), original_(original), subject_(subject), term_(term) {
        setWindowTitle(original_ ? "Изменение плана дисциплины" : "Новый план дисциплины");
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(16, 16, 16, 16);
        layout->setSpacing(12);
        layout->addWidget(ui::header(windowTitle(), QString("%1 · семестр %2")
                                     .arg(utf8(subject_), QString::number(term_))));

        auto* panel = scorePanel();
        auto* rules = new QHBoxLayout(panel);
        rules->setContentsMargins(18, 12, 18, 12);
        rules->setSpacing(14);
        auto* passLabel = new QLabel("<b>Проходной балл</b>");
        passPoints_ = ui::numberField();
        passLabel->setBuddy(passPoints_);
        passPoints_->setRange(1, maxCourseWorks * maxCourseWorkPoints);
        passPoints_->setAlignment(Qt::AlignCenter);
        passPoints_->setMinimumWidth(102);
        passPoints_->setToolTip("Минимум баллов для зачёта");
        rules->addWidget(passLabel);
        rules->addWidget(passPoints_);
        QString conditions = "Для зачёта нужно набрать проходной балл и получить оценки за все обязательные работы.";
        if (original_) {
            conditions += "\nПлан можно менять до выставления первых баллов.";
        }
        rules->addWidget(hint(conditions), 1);
        totalLabel_ = new QLabel;
        rules->addWidget(totalLabel_);
        layout->addWidget(panel);

        auto* actions = new QHBoxLayout;
        countLabel_ = new QLabel;
        actions->addWidget(countLabel_);
        actions->addStretch();
        if (!original_) {
            exampleButton_ = new QPushButton("Заполнить пример");
            exampleButton_->setAutoDefault(false);
            actions->addWidget(exampleButton_);
            connect(exampleButton_, &QPushButton::clicked, this, &CoursePlanDialog::fillExample);
        }
        addWorkButton_ = new QPushButton("Добавить работу");
        ui::icon(addWorkButton_, "add");
        addWorkButton_->setAutoDefault(false);
        actions->addWidget(addWorkButton_);
        layout->addLayout(actions);

        works_ = new QTableWidget(0, PlanColumnCount);
        works_->setHorizontalHeaderLabels({"Работа", "Макс. балл", "Срок",
                                           "Обязательная", ""});
        works_->verticalHeader()->hide();
        works_->setShowGrid(false);
        works_->setAlternatingRowColors(true);
        works_->setSelectionMode(QAbstractItemView::NoSelection);
        works_->horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed);
        works_->horizontalHeader()->setSectionResizeMode(PlanWorkName, QHeaderView::Stretch);
        works_->setColumnWidth(PlanWorkMaximum, 124);
        works_->setColumnWidth(PlanWorkDate, 158);
        works_->setColumnWidth(PlanWorkRequired, 148);
        works_->setColumnWidth(PlanWorkRemove, 116);
        works_->verticalHeader()->setDefaultSectionSize(52);
        works_->setStyleSheet(
            "QTableWidget QLineEdit, QTableWidget QSpinBox { margin: 6px; }"
            "QTableWidget QSpinBox QLineEdit { margin: 0; }"
            "QTableWidget QCheckBox { padding-left: 48px; }"
            "QTableWidget QPushButton { margin: 6px 10px; }");
        layout->addWidget(works_, 1);

        auto* footer = new QHBoxLayout;
        footer->addWidget(hint("Укажите срок в формате ГГГГ-ММ-ДД или оставьте поле пустым."), 1);
        auto* buttons = new QDialogButtonBox;
        auto* save = buttons->addButton("Сохранить план", QDialogButtonBox::AcceptRole);
        save->setDefault(true);
        ui::primary(save);
        buttons->addButton("Отмена", QDialogButtonBox::RejectRole);
        footer->addWidget(buttons);
        layout->addLayout(footer);
        if (original) {
            passPoints_->setValue(original->passPoints);
            for (const auto& work : original->works) {
                addWork(work);
            }
        } else {
            passPoints_->setValue(defaultWorkPoints);
            addWork({0, {}, defaultWorkPoints, {}, false});
        }
        refreshTotal();
        connect(passPoints_, &QSpinBox::valueChanged, this, &CoursePlanDialog::changed);
        connect(addWorkButton_, &QPushButton::clicked, this, [this] {
            addWork({0, {}, defaultWorkPoints, {}, false});
            works_->cellWidget(works_->rowCount() - 1, PlanWorkName)->setFocus();
            works_->scrollToBottom();
            changed();
        });
        connect(buttons, &QDialogButtonBox::accepted, this, &CoursePlanDialog::savePlan);
        connect(buttons, &QDialogButtonBox::rejected, this, &CoursePlanDialog::reject);
        setMinimumWidth(800);
        resize(1000, 558);
    }

    void reject() override {
        if (!dirty_ || confirmDiscard(this)) {
            QDialog::reject();
        }
    }

private:
    StudentRepository& store_;
    const CoursePlan* original_;
    bool dirty_{};
    std::string subject_;
    int term_;
    QSpinBox* passPoints_{};
    QTableWidget* works_{};
    QPushButton* addWorkButton_{};
    QPushButton* exampleButton_{};
    QLabel* totalLabel_{};
    QLabel* countLabel_{};

    void addWork(const CourseWork& work) {
        const int row = works_->rowCount();
        works_->insertRow(row);
        const QString workName = utf8(work.name);
        auto* name = new QLineEdit(workName);
        name->setMaxLength(std::max(128, static_cast<int>(workName.size())));
        name->setPlaceholderText("Название работы");
        auto* maximum = ui::numberField();
        maximum->setAlignment(Qt::AlignCenter);
        maximum->setRange(1, maxCourseWorkPoints);
        maximum->setValue(work.maxPoints);
        auto* date = new QLineEdit(utf8(work.dueDate));
        date->setAlignment(Qt::AlignCenter);
        date->setPlaceholderText("Без срока");
        date->setMaxLength(10);
        date->setValidator(new QRegularExpressionValidator(
            QRegularExpression("[0-9]{0,4}(-[0-9]{0,2}(-[0-9]{0,2})?)?"), date));
        auto* required = new QCheckBox("Да");
        required->setChecked(work.required);
        auto* remove = new QPushButton("Убрать");
        remove->setProperty("tone", "danger");
        remove->setAutoDefault(false);
        works_->setCellWidget(row, PlanWorkName, name);
        works_->setCellWidget(row, PlanWorkMaximum, maximum);
        works_->setCellWidget(row, PlanWorkDate, date);
        works_->setCellWidget(row, PlanWorkRequired, required);
        works_->setCellWidget(row, PlanWorkRemove, remove);

        connect(name, &QLineEdit::textChanged, this, &CoursePlanDialog::changed);
        connect(maximum, &QSpinBox::valueChanged, this, &CoursePlanDialog::changed);
        connect(date, &QLineEdit::textChanged, this, &CoursePlanDialog::changed);
        connect(required, &QCheckBox::toggled, this, &CoursePlanDialog::changed);
        connect(remove, &QPushButton::clicked, this, [this, remove] {
            for (int row = 0; row < works_->rowCount(); ++row) {
                if (works_->cellWidget(row, PlanWorkRemove) == remove) {
                    works_->removeRow(row);
                    changed();
                    return;
                }
            }
        });
    }

    CourseWork rowValue(int row) const {
        const auto* name = static_cast<QLineEdit*>(works_->cellWidget(row, PlanWorkName));
        const auto* maximum = static_cast<QSpinBox*>(works_->cellWidget(row, PlanWorkMaximum));
        const auto* date = static_cast<QLineEdit*>(works_->cellWidget(row, PlanWorkDate));
        const auto* required = static_cast<QCheckBox*>(works_->cellWidget(row, PlanWorkRequired));
        return {0, name->text().trimmed().toStdString(), maximum->value(),
                date->text().trimmed().toStdString(), required->isChecked()};
    }

    void changed() {
        dirty_ = true;
        refreshTotal();
    }

    void refreshTotal() {
        int total = 0;
        for (int row = 0; row < works_->rowCount(); ++row) {
            const auto* maximum = static_cast<QSpinBox*>(works_->cellWidget(row, PlanWorkMaximum));
            total += maximum->value();
        }
        totalLabel_->setText(QString("Всего баллов &nbsp; <b style='font-size:22px; color:%1'>%2</b>")
                                 .arg(total < passPoints_->value() ? "#b23a43" : "#175bcd").arg(total));
        totalLabel_->setToolTip(total < passPoints_->value() ? "Сумма меньше проходного балла" : "");
        countLabel_->setText(QString("<b style='font-size:17px'>Работы</b> &nbsp; %1 из %2")
                                 .arg(works_->rowCount()).arg(maxCourseWorks));
        addWorkButton_->setEnabled(works_->rowCount() < maxCourseWorks);
        if (exampleButton_) {
            bool empty = works_->rowCount() == 0;
            if (works_->rowCount() == 1) {
                const auto work = rowValue(0);
                empty = work.name.empty() && work.dueDate.empty() &&
                        work.maxPoints == defaultWorkPoints && !work.required;
            }
            exampleButton_->setEnabled(empty);
        }
    }

    void fillExample() {
        works_->setRowCount(0);
        addWork({0, "Лабораторная: анализ журнала событий", 40, {}, true});
        addWork({0, "Контрольная по управлению доступом", 20, {}, false});
        addWork({0, "Практическая: оценка рисков", 40, {}, false});
        passPoints_->setValue(60);
        changed();
    }

    void savePlan() {
        try {
            CoursePlan plan;
            plan.subject = subject_;
            plan.term = term_;
            plan.passPoints = passPoints_->value();
            for (int row = 0; row < works_->rowCount(); ++row) {
                plan.works.push_back(rowValue(row));
            }
            if (original_) {
                store_.updateCoursePlan(plan, *original_);
            } else {
                store_.createCoursePlan(plan);
            }
            accept();
        } catch (const std::exception& error) {
            showAppError(this, "Не удалось сохранить план", error);
        }
    }
};

void showStatus(QLabel* label, CourseStatus status) {
    QString color;
    QString background;
    switch (status) {
    case CourseStatus::Passed:
        label->setText("Условия зачёта выполнены");
        color = "#066557";
        background = "#d9f4ed";
        break;
    case CourseStatus::Reachable:
        label->setText("Зачёт достижим в срок");
        color = "#174fba";
        background = "#e0ebff";
        break;
    case CourseStatus::NeedsExtension:
        label->setText("Нужно согласовать продление");
        color = "#895109";
        background = "#fff0cf";
        break;
    case CourseStatus::Unreachable:
        label->setText("Баллов недостаточно");
        color = "#a43542";
        background = "#ffe4e8";
        break;
    }
    label->setStyleSheet(QString("color: %1; background: %2; padding: 6px 12px; "
                                 "border-radius: 12px; font-size: 13px; font-weight: bold;")
                             .arg(color, background));
}

QString pointLabel(const QString& caption, const QString& value, const QString& color = "#152d48") {
    return QString("<span style='color:#506780; font-size:13px'>%1</span><br>"
                   "<b style='color:%2; font-size:23px'>%3</b>").arg(caption, color, value);
}

class ScoreScale : public QProgressBar {
public:
    explicit ScoreScale(int passPoints) : passPoints_(passPoints) {
        setFixedHeight(24);
        setTextVisible(false);
        setAccessibleName("Набранные баллы");
    }

    void setAnalysis(const CourseAnalysis& analysis) {
        forecast_ = analysis.forecastPoints.value_or(analysis.earnedPoints);
        setRange(0, analysis.totalPoints);
        setValue(analysis.earnedPoints);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF track(3, 5, width() - 6, 14);
        const auto position = [&](double points) {
            return track.left() + track.width() * points / maximum();
        };
        QPainterPath shape;
        shape.addRoundedRect(track, 7, 7);
        painter.setClipPath(shape);
        painter.fillRect(track, QColor("#e6edf6"));
        painter.fillRect(QRectF(track.topLeft(), QPointF(position(forecast_), track.bottom())), QColor("#13a390"));
        painter.fillRect(QRectF(track.topLeft(), QPointF(position(value()), track.bottom())), QColor("#175bcd"));
        painter.setClipping(false);
        const qreal pass = position(passPoints_);
        const QLineF marker(pass, 3, pass, height() - 3);
        painter.setPen(QPen(Qt::white, 6, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(marker);
        painter.setPen(QPen(QColor("#152d48"), 3, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(marker);
    }

private:
    int passPoints_;
    double forecast_{};
};

struct ScoreInputs {
    int workId{};
    QCheckBox* assessed{};
    QSpinBox* points{};
};

class CourseProgressDialog : public QDialog {
public:
    CourseProgressDialog(QWidget* parent, StudentRepository& store, const Student& student,
                         const CoursePlan& plan, WorkScores saved, bool readOnly)
        : QDialog(parent), store_(store), recordId_(student.id), plan_(plan), saved_(std::move(saved)) {
        setWindowTitle("Работы и прогноз по дисциплине");
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(16, 16, 16, 16);
        layout->setSpacing(10);
        layout->addWidget(ui::header(windowTitle(), utf8(student.name) + " · " + utf8(student.group)
                                     + " · " + planTitle(plan_)));
        auto* panel = scorePanel();
        auto* scoresLayout = new QVBoxLayout(panel);
        scoresLayout->setContentsMargins(18, 12, 18, 10);
        scoresLayout->setSpacing(6);
        auto* metrics = new QHBoxLayout;
        earned_ = new QLabel;
        forecast_ = new QLabel;
        auto* threshold = new QLabel(pointLabel("Порог зачёта", QString::number(plan_.passPoints)));
        ceiling_ = new QLabel;
        extended_ = new QLabel;
        metrics->addWidget(earned_, 1);
        metrics->addWidget(forecast_, 1);
        metrics->addWidget(threshold, 1);
        metrics->addWidget(ceiling_, 1);
        metrics->addWidget(extended_, 1);
        scoresLayout->addLayout(metrics);
        progress_ = new ScoreScale(plan_.passPoints);
        scoresLayout->addWidget(progress_);
        layout->addWidget(panel);

        auto* stats = new QHBoxLayout;
        summary_ = new QLabel;
        ui::secondary(summary_);
        stats->addWidget(summary_, 1);
        status_ = new QLabel;
        stats->addWidget(status_);
        layout->addLayout(stats);

        auto* split = new QSplitter(Qt::Vertical);
        auto* works = new QTableWidget(0, 5);
        works->setHorizontalHeaderLabels({"Работа", "Срок", "Обязательная", "Макс. балл",
                                          "Результат"});
        works->horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed);
        works->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        works->setColumnWidth(1, 126);
        works->setColumnWidth(2, 148);
        works->setColumnWidth(3, 118);
        works->setColumnWidth(4, readOnly ? 146 : 218);
        works->horizontalHeaderItem(0)->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        works->verticalHeader()->hide();
        works->verticalHeader()->setMinimumSectionSize(48);
        works->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        works->setAlternatingRowColors(true);
        works->setShowGrid(false);
        works->setEditTriggers(QAbstractItemView::NoEditTriggers);
        works->setSelectionMode(QAbstractItemView::NoSelection);
        split->addWidget(works);
        route_ = new QTextEdit;
        route_->setReadOnly(true);
        route_->document()->setDocumentMargin(12);
        route_->setStyleSheet("QTextEdit { background: white; border: 1px solid #d5e0ed; "
                              "border-left: 4px solid #175bcd; border-radius: 8px; padding: 0; }");
        route_->setMinimumHeight(100);
        split->addWidget(route_);
        split->setHandleWidth(10);
        split->setSizes({200, 116});
        split->setChildrenCollapsible(false);
        layout->addWidget(split, 1);

        auto* footer = new QHBoxLayout;
        auto* buttons = new QDialogButtonBox;
        if (!readOnly) {
            footer->addWidget(hint("Отметьте оценённые работы и укажите баллы. Прогноз обновится сразу."), 1);
            save_ = buttons->addButton("Сохранить баллы", QDialogButtonBox::AcceptRole);
            ui::primary(save_);
            connect(buttons, &QDialogButtonBox::accepted, this, &CourseProgressDialog::saveScores);
        }
        auto* cancel = buttons->addButton("Закрыть", QDialogButtonBox::RejectRole);
        if (readOnly) {
            ui::primary(cancel);
        }
        cancel->setDefault(true);
        connect(buttons, &QDialogButtonBox::rejected, this, &CourseProgressDialog::reject);
        footer->addWidget(buttons);
        layout->addLayout(footer);
        for (const auto& work : plan_.works) {
            addScoreRow(works, work);
        }
        refresh();
        setMinimumWidth(844);
        resize(1040, 632);
    }

    void reject() override {
        if (!save_ || scores() == saved_ || confirmDiscard(this)) {
            QDialog::reject();
        }
    }

private:
    StudentRepository& store_;
    int recordId_;
    const CoursePlan& plan_;
    WorkScores saved_;
    std::vector<ScoreInputs> inputs_;
    ScoreScale* progress_{};
    QLabel* earned_{};
    QLabel* forecast_{};
    QLabel* ceiling_{};
    QLabel* extended_{};
    QLabel* summary_{};
    QLabel* status_{};
    QTextEdit* route_{};
    QPushButton* save_{};

    void addScoreRow(QTableWidget* table, const CourseWork& work) {
        const int row = table->rowCount();
        table->insertRow(row);
        const QString name = utf8(work.name);
        auto* nameItem = new QTableWidgetItem(name);
        nameItem->setToolTip("<qt>" + name.toHtmlEscaped() + "</qt>");
        table->setItem(row, 0, nameItem);
        const QString date = work.dueDate.empty()
            ? QString("Без срока")
            : QDate::fromString(utf8(work.dueDate), Qt::ISODate).toString("dd.MM.yyyy");
        table->setItem(row, 1, new QTableWidgetItem(date));
        table->setItem(row, 2, new QTableWidgetItem(work.required ? "Да" : "Нет"));
        table->setItem(row, 3, new QTableWidgetItem(QString::number(work.maxPoints)));
        for (int column = 1; column < 4; ++column) {
            table->item(row, column)->setTextAlignment(Qt::AlignCenter);
        }
        table->item(row, 1)->setForeground(QColor("#506780"));
        table->item(row, 2)->setForeground(QColor(work.required ? "#175bcd" : "#506780"));
        const auto score = saved_.find(work.id);
        if (!save_) {
            const auto result = score == saved_.end() ? QString("Не оценена") : QString::number(score->second);
            auto* item = new QTableWidgetItem(result);
            item->setTextAlignment(Qt::AlignCenter);
            item->setForeground(QColor(score == saved_.end() ? "#506780" : "#175bcd"));
            table->setItem(row, 4, item);
            return;
        }
        auto* control = new QWidget;
        auto* controlLayout = new QHBoxLayout(control);
        controlLayout->setContentsMargins(10, 4, 10, 4);
        auto* assessed = new QCheckBox("Оценена");
        assessed->setAccessibleName("Работа оценена: " + name);
        auto* points = ui::numberField();
        points->setAlignment(Qt::AlignCenter);
        points->setMinimumWidth(84);
        points->setAccessibleName("Баллы за работу: " + name);
        points->setRange(0, work.maxPoints);
        assessed->setChecked(score != saved_.end());
        points->setEnabled(assessed->isChecked());
        if (assessed->isChecked()) {
            points->setValue(score->second);
        }
        controlLayout->addWidget(assessed);
        controlLayout->addWidget(points);
        table->setCellWidget(row, 4, control);
        inputs_.push_back({work.id, assessed, points});
        connect(assessed, &QCheckBox::toggled, this, [this, points](bool checked) {
            points->setEnabled(checked);
            refresh();
        });
        connect(points, &QSpinBox::valueChanged, this, &CourseProgressDialog::refresh);
    }

    WorkScores scores() const {
        WorkScores result;
        for (const auto& input : inputs_) {
            if (input.assessed->isChecked()) {
                result.emplace(input.workId, input.points->value());
            }
        }
        return result;
    }

    void refresh() {
        const auto current = save_ ? scores() : saved_;
        if (save_) {
            save_->setEnabled(current != saved_);
        }
        const auto today = QDate::currentDate().toString(Qt::ISODate).toStdString();
        const auto analysis = analyzeCourse(plan_, current, today);
        progress_->setAnalysis(analysis);
        const auto earned = QString("%1 <span style='font-size:16px; color:#506780'>из %2</span>")
                                .arg(analysis.earnedPoints).arg(analysis.totalPoints);
        earned_->setText(pointLabel("Набрано баллов", earned, "#175bcd"));
        forecast_->setText(pointLabel("Прогноз", utf8(reports::pointsText(analysis.forecastPoints)), "#087f72"));
        ceiling_->setText(pointLabel("Максимум в срок", QString::number(analysis.onTimeCeiling)));
        extended_->setVisible(analysis.overdueWorks > 0);
        extended_->setText(pointLabel("С продлением", QString::number(analysis.possibleCeiling)));
        showStatus(status_, analysis.status);
        summary_->setText(QString("Оценено <b>%1 из %2</b> &nbsp; · &nbsp; Просрочено <b>%3</b>"
                                  " &nbsp; · &nbsp; Обязательных без оценки <b>%4</b>")
                              .arg(analysis.assessedWorks).arg(static_cast<int>(plan_.works.size()))
                              .arg(analysis.overdueWorks).arg(analysis.requiredPending));

        QString route = "<b style='font-size:16px'>Маршрут до зачёта</b>";
        if (!analysis.steps.empty()) {
            route += QString(" &nbsp; <span style='color:#506780'>Минимум работ: %1</span>")
                         .arg(static_cast<int>(analysis.steps.size()));
        } else if (analysis.status == CourseStatus::Passed) {
            route += "<p style='margin:6px 0'>Проходной балл набран, все обязательные работы оценены.</p>";
        } else {
            route += "<p style='margin:6px 0'>Оставшихся работ не хватит. Уточните у преподавателя возможность пересдачи.</p>";
        }
        int number = 0;
        for (const auto& step : analysis.steps) {
            const auto* work = plan_.findWork(step.workId);
            if (!work) {
                continue;
            }
            const QString points = step.points == 0
                ? QString("получить отметку о проверке")
                : QString("набрать %1 из %2 баллов").arg(step.points).arg(work->maxPoints);
            route += QString("<p style='margin:6px 0'><b style='color:#175bcd'>%1.</b> %2 — "
                             "<b>%3</b>%4</p>").arg(QString::number(++number), utf8(work->name).toHtmlEscaped(),
                                                     points, step.overdue ? " (согласуйте срок)" : "");
        }
        route += "<span style='font-size:13px; color:#506780'>";
        route += analysis.forecastPoints
            ? "Прогноз переносит долю набранных баллов на доступные работы. Просроченные работы без оценки дают 0."
            : "Прогноз появится после первой оценки.";
        route_->setHtml(route + "</span>");
    }

    void saveScores() {
        try {
            store_.saveWorkScores(recordId_, plan_, scores(), saved_);
            accept();
        } catch (const std::exception& error) {
            showAppError(this, "Не удалось сохранить баллы", error);
        }
    }
};

}

void editCoursePlans(QWidget* parent, StudentRepository& store) {
    try {
        std::set<std::pair<std::string, int>> courses;
        for (const auto& entry : store.assignments()) {
            courses.emplace(entry.subject, entry.term);
        }
        if (courses.empty()) {
            QMessageBox::information(parent, "Планы дисциплин",
                                     "Пока нет назначений. Обратитесь к администратору.");
            return;
        }
        auto selected = courses.begin();
        if (courses.size() > 1) {
            QInputDialog picker(parent);
            picker.setWindowTitle("Планы дисциплин");
            picker.setLabelText("Выберите назначенную дисциплину, чтобы создать или изменить план.");
            picker.setOkButtonText("Открыть");
            picker.setCancelButtonText("Отмена");
            QStringList titles;
            for (const auto& [subject, term] : courses) {
                titles.append(QString("%1 · семестр %2").arg(utf8(subject), QString::number(term)));
            }
            picker.setComboBoxItems(titles);
            picker.setTextValue(titles.first());
            if (picker.exec() != QDialog::Accepted) {
                return;
            }
            const auto index = titles.indexOf(picker.textValue());
            if (index < 0) {
                return;
            }
            std::advance(selected, index);
        }
        const auto& [subject, term] = *selected;
        const auto original = store.coursePlan(subject, term);
        CoursePlanDialog dialog(parent, store, subject, term, original ? &*original : nullptr);
        dialog.exec();
    } catch (const std::exception& error) {
        showAppError(parent, "Не удалось открыть планы", error);
    }
}

void showCourseProgress(QWidget* parent, StudentRepository& store, const Student& student,
                        const CoursePlan& plan) {
    try {
        auto scores = store.workScores(student.id);
        analyzeCourse(plan, scores, QDate::currentDate().toString(Qt::ISODate).toStdString());
        CourseProgressDialog dialog(parent, store, student, plan, std::move(scores), store.role() != "teacher");
        dialog.exec();
    } catch (const std::exception& error) {
        showAppError(parent, "Не удалось открыть результаты работ", error);
    }
}

bool createCoursePlanFor(QWidget* parent, StudentRepository& store, const Student& student) {
    try {
        CoursePlanDialog dialog(parent, store, student.subject, student.term);
        return dialog.exec() == QDialog::Accepted;
    } catch (const std::exception& error) {
        showAppError(parent, "Не удалось открыть план", error);
        return false;
    }
}
