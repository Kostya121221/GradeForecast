#include "course_report_dialog.h"
#include "report_export.h"
#include "secure_export.h"
#include "student_repository.h"
#include "ui_style.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDate>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <optional>
#include <utility>

namespace {
void showError(QWidget* parent, const QString& text) {
    QMessageBox error(QMessageBox::Warning, "Отчёт по дисциплине", text, QMessageBox::Ok, parent);
    error.setTextFormat(Qt::PlainText);
    error.exec();
}

QTableWidget* reportTable(const QStringList& headers, int firstNumber, int lastNumber) {
    auto* table = new QTableWidget(0, static_cast<int>(headers.size()));
    table->setProperty("compact", true);
    table->setHorizontalHeaderLabels(headers);
    for (int column = 0; column < table->columnCount(); ++column) {
        const bool centered = column >= firstNumber && column <= lastNumber;
        const Qt::Alignment alignment = centered ? Qt::Alignment(Qt::AlignCenter) : Qt::AlignLeft | Qt::AlignVCenter;
        table->horizontalHeaderItem(column)->setTextAlignment(alignment);
    }
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->setShowGrid(false);
    table->verticalHeader()->hide();
    table->verticalHeader()->setMinimumSectionSize(40);
    table->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setMinimumSectionSize(80);
    return table;
}

QStringList labelsFor(const reports::CourseReportRow& headers) {
    QStringList labels;
    for (const auto& header : headers) {
        labels.append(QString::fromStdString(header));
    }
    return labels;
}

void setReportRow(QTableWidget* table, int row, const reports::CourseReportRow& values) {
    for (int column = 0; column < table->columnCount(); ++column) {
        const auto text = QString::fromStdString(values[column]);
        auto* item = new QTableWidgetItem(text);
        item->setToolTip("<qt>" + text.toHtmlEscaped() + "</qt>");
        if (table->horizontalHeaderItem(column)->textAlignment() == Qt::AlignCenter) {
            item->setTextAlignment(Qt::AlignCenter);
        }
        table->setItem(row, column, item);
    }
}

class CourseReportDialog : public QDialog {
public:
    CourseReportDialog(QWidget* parent, StudentRepository& repository, std::vector<CoursePlan> plans)
        : QDialog(parent), repository_(repository), plans_(std::move(plans)) {
        setWindowTitle("Успеваемость группы по дисциплине");
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(16, 16, 16, 16);
        layout->setSpacing(10);
        layout->addWidget(ui::header(windowTitle(), "Выберите строку в таблице, чтобы увидеть подробности по студенту или работе."));
        auto* filters = new QHBoxLayout;
        filters->setSpacing(12);
        planChoice_ = ui::choice();
        groupChoice_ = ui::choice();
        planChoice_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        groupChoice_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        for (const auto& plan : plans_) {
            planChoice_->addItem(QString("%1 · семестр %2")
                .arg(QString::fromStdString(plan.subject), QString::number(plan.term)));
        }
        filters->addWidget(new QLabel("<b>Дисциплина</b>"));
        filters->addWidget(planChoice_, 3);
        filters->addSpacing(8);
        filters->addWidget(new QLabel("<b>Группа</b>"));
        filters->addWidget(groupChoice_, 1);
        showReportButton_ = new QPushButton("Показать отчёт");
        ui::primary(showReportButton_);
        ui::icon(showReportButton_, "report");
        filters->addWidget(showReportButton_);
        layout->addLayout(filters);

        overview_ = ui::summary();
        studentCount_ = ui::metric(overview_, "Студентов", "group");
        workCount_ = ui::metric(overview_, "Работ в плане", "records");
        threshold_ = ui::metric(overview_, "Порог зачёта", "grade");
        date_ = ui::metric(overview_, "Дата отчёта", "attendance");
        layout->addWidget(overview_);
        summary_ = new QLabel;
        summary_->setTextFormat(Qt::PlainText);
        summary_->setWordWrap(true);
        summary_->setAlignment(Qt::AlignCenter);
        summary_->setStyleSheet("background: white; border: 1px solid #d6e0ed; border-radius: 12px; "
                                "font-size: 16px; color: #506780;");
        layout->addWidget(summary_, 1);
        tabs_ = new QTabWidget;
        auto* studentsPage = new QWidget;
        auto* studentsLayout = new QVBoxLayout(studentsPage);
        students_ = reportTable(labelsFor(reports::courseReportHeaders), 2, 6);
        students_->setObjectName("studentReport");
        ui::badges(students_, 6);
        students_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
        students_->setColumnWidth(0, 124);
        students_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
        students_->setColumnWidth(1, 170);
        students_->horizontalHeader()->setSectionResizeMode(7, QHeaderView::Stretch);
        studentsLayout->addWidget(students_, 1);
        firstStep_ = new QLabel;
        firstStep_->setTextFormat(Qt::RichText);
        firstStep_->setStyleSheet("background: #edf4ff; color: #173d75; padding: 10px 12px; border-radius: 7px;");
        firstStep_->setWordWrap(true);
        studentsLayout->addWidget(firstStep_);
        tabs_->addTab(studentsPage, "Студенты");

        auto* worksPage = new QWidget;
        auto* worksLayout = new QVBoxLayout(worksPage);
        worksLayout->setSpacing(5);
        works_ = reportTable(labelsFor(reports::workReportHeaders), 1, 7);
        works_->setObjectName("workReport");
        works_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        works_->horizontalHeader()->setMinimumSectionSize(88);
        works_->horizontalHeaderItem(6)->setToolTip("Средний процент от максимума среди выставленных баллов, включая нули.");
        works_->horizontalHeaderItem(7)->setToolTip("Сколько студентов могут получить зачёт, сдав только эту работу в срок.");
        worksLayout->addWidget(works_, 2);
        candidatesTitle_ = new QLabel;
        candidatesTitle_->setWordWrap(true);
        candidatesTitle_->setTextFormat(Qt::PlainText);
        candidatesTitle_->setStyleSheet("color: #1653ac; font-weight: bold; padding: 3px 4px;");
        worksLayout->addWidget(candidatesTitle_);
        candidates_ = reportTable({"Код студента", "Студент", "Набрано", "Для зачёта"}, 2, 2);
        candidates_->setObjectName("passCandidates");
        candidates_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        candidates_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
        worksLayout->addWidget(candidates_, 1);
        auto* hint = new QLabel("Студент может попасть в несколько списков. В TSV попадёт только верхняя таблица без имён и кодов.");
        ui::secondary(hint);
        hint->setWordWrap(true);
        worksLayout->addWidget(hint);
        tabs_->addTab(worksPage, "Работы");
        layout->addWidget(tabs_, 1);

        auto* buttons = new QDialogButtonBox;
        privateButton_ = buttons->addButton("ZIP с паролем", QDialogButtonBox::ActionRole);
        ui::primary(privateButton_);
        privateButton_->setToolTip("Сохранить выбранную таблицу в архиве с шифрованием AES-256");
        exportButton_ = buttons->addButton("Выгрузить TSV", QDialogButtonBox::ActionRole);
        ui::icon(exportButton_, "records");
        exportButton_->setToolTip("Сохранить таблицу студентов с прогнозом и первым шагом");
        buttons->addButton("Закрыть", QDialogButtonBox::RejectRole);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(planChoice_, &QComboBox::currentIndexChanged, this, &CourseReportDialog::loadGroups);
        connect(groupChoice_, &QComboBox::currentIndexChanged, this, &CourseReportDialog::clearReport);
        connect(students_, &QTableWidget::currentCellChanged, this, &CourseReportDialog::showFirstStep);
        connect(works_, &QTableWidget::currentCellChanged, this, &CourseReportDialog::showCandidates);
        connect(tabs_, &QTabWidget::currentChanged, this, [this] {
            exportButton_->setToolTip(viewingWorks()
                ? "Сохранить сводку по работам без имён и кодов студентов"
                : "Сохранить таблицу студентов с прогнозом и первым шагом");
        });
        connect(showReportButton_, &QPushButton::clicked, this, &CourseReportDialog::showReport);
        connect(privateButton_, &QPushButton::clicked, this, [this] {
            if (!report_) return;
            try {
                if (viewingWorks()) {
                    savePrivateArchive(this, repository_, "works.tsv", reports::courseWorksTsv(*report_));
                } else {
                    savePrivateArchive(this, repository_, "students.tsv", reports::courseGroupTsv(*report_));
                }
            } catch (const std::exception& error) {
                showError(this, QString::fromUtf8(error.what()));
            }
        });
        connect(exportButton_, &QPushButton::clicked, this, &CourseReportDialog::exportReport);
        loadGroups();
        setMinimumWidth(980);
        resize(1216, 636);
    }

private:
    StudentRepository& repository_;
    const std::vector<CoursePlan> plans_;
    std::optional<reports::CourseGroupReport> report_;
    QComboBox* planChoice_{};
    QComboBox* groupChoice_{};
    QLabel* summary_{};
    QFrame* overview_{};
    QLabel* studentCount_{};
    QLabel* workCount_{};
    QLabel* threshold_{};
    QLabel* date_{};
    QTabWidget* tabs_{};
    QTableWidget* students_{};
    QTableWidget* works_{};
    QTableWidget* candidates_{};
    QLabel* firstStep_{};
    QLabel* candidatesTitle_{};
    QPushButton* showReportButton_{};
    QPushButton* privateButton_{};
    QPushButton* exportButton_{};

    const CoursePlan& selectedPlan() const {
        return plans_.at(static_cast<std::size_t>(planChoice_->currentIndex()));
    }

    bool viewingWorks() const {
        return tabs_->currentIndex() == 1;
    }

    void showFirstStep(int row) {
        firstStep_->clear();
        if (!report_ || row < 0) {
            return;
        }
        const auto& student = report_->rows[row];
        const auto& detail = student[7] == "—" ? student[6] : student[7];
        firstStep_->setText(QString("<b>%1</b> &nbsp; · &nbsp; %2")
            .arg(QString::fromStdString(student[1]).toHtmlEscaped(), QString::fromStdString(detail).toHtmlEscaped()));
    }

    void showCandidates(int row) {
        candidates_->hide();
        candidates_->setRowCount(0);
        candidatesTitle_->clear();
        if (!report_ || row < 0) {
            return;
        }
        const auto& summary = report_->works[row];
        const QString name = QString::fromStdString(summary.work.name);
        if (summary.candidates.empty()) {
            candidatesTitle_->setText(isOverdue(summary.work, report_->date)
                ? name + " — срок истёк. Позднюю сдачу нужно согласовать."
                : name + " — в группе нет студентов, которым для зачёта хватит только этой работы.");
            return;
        }
        candidatesTitle_->setText("Для зачёта в срок достаточно одной работы «" + name + "»");
        candidates_->show();
        candidates_->setRowCount(static_cast<int>(summary.candidates.size()));
        for (int index = 0; index < candidates_->rowCount(); ++index) {
            const auto& candidate = summary.candidates[index];
            const auto& student = report_->rows[candidate.studentRow];
            for (int column = 0; column < 3; ++column) {
                candidates_->setItem(index, column, new QTableWidgetItem(QString::fromStdString(student[column])));
            }
            candidates_->item(index, 2)->setTextAlignment(Qt::AlignCenter);
            const QString needed = candidate.pointsNeeded == 0
                ? QString("Получить оценку за обязательную работу")
                : QString("Набрать не менее %1 из %2").arg(candidate.pointsNeeded).arg(summary.work.maxPoints);
            candidates_->setItem(index, 3, new QTableWidgetItem(needed));
        }
    }

    void clearReport() {
        tabs_->hide();
        overview_->hide();
        summary_->show();
        report_.reset();
        students_->setRowCount(0);
        works_->setRowCount(0);
        candidates_->setRowCount(0);
        firstStep_->clear();
        candidatesTitle_->clear();
        privateButton_->setEnabled(false);
        exportButton_->setEnabled(false);
        const bool hasGroup = groupChoice_->currentIndex() >= 0;
        showReportButton_->setEnabled(hasGroup);
        summary_->setText(hasGroup ? "Выберите группу и нажмите «Показать отчёт»."
                                   : "По этой дисциплине пока нет записей в журнале.");
    }

    void loadGroups() {
        const QSignalBlocker blockGroupChanges(groupChoice_);
        groupChoice_->clear();
        try {
            const auto& plan = selectedPlan();
            for (const auto& group : repository_.courseGroups(plan.subject, plan.term)) {
                groupChoice_->addItem(QString::fromStdString(group));
            }
        } catch (const std::exception& error) {
            clearReport();
            summary_->setText("Не удалось загрузить список групп.");
            showError(this, QString::fromUtf8(error.what()));
            return;
        }
        clearReport();
    }

    void showReport() {
        clearReport();
        try {
            const auto& plan = selectedPlan();
            const auto data = repository_.courseGroupData(plan.subject, plan.term,
                                                           groupChoice_->currentText().toStdString());
            if (!data || data->students.empty()) {
                summary_->setText("В журнале нет записей по выбранной дисциплине и группе.");
                return;
            }
            const auto date = QDate::currentDate();
            report_ = reports::courseGroupReport(*data, date.toString(Qt::ISODate).toStdString());
            studentCount_->setText(QString::number(static_cast<qulonglong>(report_->rows.size())));
            workCount_->setText(QString::number(static_cast<qulonglong>(report_->works.size())));
            threshold_->setText(QString("%1 из %2").arg(report_->passPoints).arg(report_->maxPoints));
            date_->setText(date.toString("dd.MM.yyyy"));
            summary_->hide();
            overview_->show();
            tabs_->show();
            students_->setRowCount(static_cast<int>(report_->rows.size()));
            for (int row = 0; row < students_->rowCount(); ++row) {
                setReportRow(students_, row, report_->rows[row]);
            }
            students_->setCurrentCell(0, 0);
            works_->setRowCount(static_cast<int>(report_->works.size()));
            int mostCandidates = 0;
            for (int row = 0; row < works_->rowCount(); ++row) {
                const auto& summary = report_->works[row];
                setReportRow(works_, row, summary.row(report_->rows.size()));
                if (summary.candidates.size() > report_->works[mostCandidates].candidates.size()) {
                    mostCandidates = row;
                }
            }
            works_->setCurrentCell(mostCandidates, 0);
            privateButton_->setEnabled(true);
            exportButton_->setEnabled(true);
        } catch (const std::exception& error) {
            clearReport();
            summary_->setText("Не удалось построить отчёт.");
            showError(this, QString::fromUtf8(error.what()));
        }
    }

    void exportReport() {
        if (!report_) {
            return;
        }
        const bool exportWorks = viewingWorks();
        const QString title = exportWorks ? "Сводка по работам без имён студентов" : "Успеваемость студентов";
        QFileDialog dialog(this, title, exportDirectory(), "Табличные файлы (*.tsv)");
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix("tsv");
        dialog.selectFile(exportWorks ? "работы_группы.tsv" : "успеваемость_группы.tsv");
        if (dialog.exec() != QDialog::Accepted) {
            return;
        }
        try {
            const auto tsv = exportWorks ? reports::courseWorksTsv(*report_) : reports::courseGroupTsv(*report_);
            if (!repository_.sessionActive()) {
                clearReport();
                showError(this, "Сеанс завершён. Войдите снова.");
                return;
            }
            saveTsv(dialog.selectedFiles().first(), tsv);
            QMessageBox::information(this, "Выгрузка отчёта", "Отчёт сохранён.");
        } catch (const std::exception& error) {
            showError(this, QString::fromUtf8(error.what()));
        }
    }
};
}

void showCourseGroupReport(QWidget* parent, StudentRepository& repository) {
    try {
        auto plans = repository.coursePlans();
        if (plans.empty()) {
            QMessageBox::information(parent, "Отчёт по дисциплине", "Сначала создайте план дисциплины.");
            return;
        }
        CourseReportDialog dialog(parent, repository, std::move(plans));
        dialog.exec();
    } catch (const std::exception& error) {
        showError(parent, QString::fromUtf8(error.what()));
    }
}
