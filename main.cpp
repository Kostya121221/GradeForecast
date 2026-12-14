#include "account_dialogs.h"
#include "ui_style.h"
#include "course_dialogs.h"
#include "course_report_dialog.h"
#include "report_export.h"
#include "secure_export.h"
#include "reports.h"
#include "risk_file.h"
#include "student_repository.h"
#include <QApplication>
#include <QAbstractItemView>
#include <QByteArray>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMainWindow>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <tuple>
#include <vector>

namespace {
enum TableColumn {
    StudentCodeColumn,
    NameColumn,
    GroupColumn,
    SubjectColumn,
    TermColumn,
    GradeColumn,
    AttendanceColumn,
    LabsColumn,
    RiskColumn,
    ColumnCount
};

enum class SortMode {
    None,
    Descending,
    Ascending
};

class RiskItem final : public QTableWidgetItem {
public:
    explicit RiskItem(const QString& level) : QTableWidgetItem(level) {
        setData(Qt::UserRole + 1, level == "высокий" ? 2 : level == "средний" ? 1 : 0);
    }

    bool operator<(const QTableWidgetItem& other) const override {
        return data(Qt::UserRole + 1).toInt() < other.data(Qt::UserRole + 1).toInt();
    }
};

QString fromUtf8(const std::string& value) {
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

std::string toUtf8(const QString& value) {
    const QByteArray bytes = value.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

class RecordDialog : public QDialog {
public:
    explicit RecordDialog(QWidget* parent, const std::vector<TeachingAssignment>& assignments,
                          const Student* original = nullptr) : QDialog(parent) {
        setWindowTitle(original ? "Изменение записи" : "Новая запись");
        setModal(true);
        auto* form = new QFormLayout;
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(16, 16, 16, 16);
        layout->setSpacing(16);
        layout->addWidget(ui::header(windowTitle(), "Журнал преподавателя"));
        form->setVerticalSpacing(10);
        form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        layout->addLayout(form);
        code_ = new QLineEdit(this);
        code_->setMaxLength(32);
        auto* codeValidator = new QRegularExpressionValidator(
            QRegularExpression("[A-Za-z0-9_-]{0,32}"), code_);
        code_->setValidator(codeValidator);
        name_ = new QLineEdit(this);
        name_->setMaxLength(128);
        assignment_ = ui::choice(this);
        assignment_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        assignment_->setMinimumContentsLength(30);
        int selected = original ? -1 : 0;
        for (const auto& entry : assignments) {
            if (original && entry.group != original->group) {
                continue;
            }
            const auto title = QString("%1 · %2 · семестр %3").arg(
                fromUtf8(entry.group), fromUtf8(entry.subject), QString::number(entry.term));
            const int index = assignment_->count();
            assignment_->addItem(title, fromUtf8(entry.group));
            assignment_->setItemData(index, fromUtf8(entry.subject), Qt::UserRole + 1);
            assignment_->setItemData(index, entry.term, Qt::UserRole + 2);
            assignment_->setItemData(index, title.toHtmlEscaped(), Qt::ToolTipRole);
            if (original && entry.subject == original->subject && entry.term == original->term) {
                selected = index;
            }
        }
        if (selected < 0 || !assignment_->count()) {
            throw std::runtime_error("Нет подходящего назначения. Обратитесь к администратору.");
        }
        assignment_->setCurrentIndex(selected);
        grade_ = ui::numberField();
        grade_->setRange(2, 5);
        attendance_ = ui::numberField();
        attendance_->setRange(0, 100);
        labs_ = ui::numberField();
        labs_->setRange(0, 30);
        form->addRow("Условный код студента", code_);
        form->addRow("ФИО", name_);
        form->addRow("Назначение", assignment_);
        form->addRow("Оценка в журнале", grade_);
        form->addRow("Посещаемость, %", attendance_);
        form->addRow("Выполнено лабораторных", labs_);
        auto* buttons = new QDialogButtonBox;
        ui::primary(buttons->addButton("Сохранить", QDialogButtonBox::AcceptRole));
        buttons->addButton("Отмена", QDialogButtonBox::RejectRole);
        connect(buttons, &QDialogButtonBox::accepted, this, &RecordDialog::validateAndAccept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);
        if (original) {
            code_->setReadOnly(true);
            name_->setReadOnly(true);
            code_->setText(fromUtf8(original->studentCode));
            name_->setText(fromUtf8(original->name));
            grade_->setValue(original->grade);
            attendance_->setValue(original->attendance);
            labs_->setValue(original->labs);
        } else {
            grade_->setValue(3);
        }
        resize(790, sizeHint().height());
    }

    Student value() const {
        Student student;
        student.studentCode = toUtf8(code_->text().trimmed());
        student.name = toUtf8(name_->text().trimmed());
        student.group = toUtf8(assignment_->currentData().toString());
        student.subject = toUtf8(assignment_->currentData(Qt::UserRole + 1).toString());
        student.term = assignment_->currentData(Qt::UserRole + 2).toInt();
        student.grade = grade_->value();
        student.attendance = attendance_->value();
        student.labs = labs_->value();
        return student;
    }

private:
    QLineEdit* code_{};
    QLineEdit* name_{};
    QComboBox* assignment_{};
    QSpinBox* grade_{};
    QSpinBox* attendance_{};
    QSpinBox* labs_{};

    void validateAndAccept() {
        try {
            StudentRepository::validate(value());
            accept();
        } catch (const std::exception& error) {
            showAppError(this, "Проверьте запись", error);
        }
    }
};

void showText(QWidget* parent, const QString& title, const std::string& text) {
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    auto* view = new QTextEdit(&dialog);
    view->setReadOnly(true);
    view->setPlainText(fromUtf8(text));
    auto* buttons = new QDialogButtonBox(&dialog);
    buttons->addButton("Закрыть", QDialogButtonBox::RejectRole);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(ui::header(title, "Журнал преподавателя"));
    layout->addWidget(view);
    layout->addWidget(buttons);
    dialog.resize(720, 480);
    dialog.exec();
}

class MainWindow : public QMainWindow {
public:
    explicit MainWindow(StudentRepository& store) : store_(store) {
        if (store.role() != "teacher") {
            throw std::runtime_error("Журнал доступен только преподавателю");
        }
        setWindowTitle("Анализ успеваемости студентов — GradeForecast");
        resize(1240, 690);
        auto* central = new QWidget(this);
        auto* layout = new QVBoxLayout(central);
        layout->setContentsMargins(16, 13, 16, 13);
        layout->setSpacing(12);
        layout->addWidget(ui::header("Учебный журнал", "Преподаватель  ·  " + fromUtf8(store_.login())));
        auto* courseActions = new QHBoxLayout;
        auto* assignments = new QPushButton("Мои назначения");
        auto* plans = new QPushButton("Планы дисциплин");
        auto* report = new QPushButton("Отчёт по группе");
        auto* courseProgress = new QPushButton("Работы и прогноз по дисциплине");
        ui::icon(assignments, "group");
        ui::icon(plans, "records");
        ui::icon(report, "report");
        ui::primary(courseProgress);
        ui::icon(courseProgress, "chart");
        courseActions->addWidget(assignments);
        courseActions->addWidget(plans);
        courseActions->addWidget(report);
        courseActions->addStretch();
        courseActions->addWidget(courseProgress);
        connect(report, &QPushButton::clicked, this, [this] { showCourseGroupReport(this, store_); });
        connect(assignments, &QPushButton::clicked, this, &MainWindow::showAssignments);
        connect(plans, &QPushButton::clicked, this, &MainWindow::openPlans);
        connect(courseProgress, &QPushButton::clicked, this, &MainWindow::openCourseProgress);
        layout->addLayout(courseActions);

        auto* totals = ui::summary();
        countView_ = ui::metric(totals, "Записей в выборке", "records");
        averageView_ = ui::metric(totals, "Средняя оценка", "grade");
        attendanceView_ = ui::metric(totals, "Посещаемость", "attendance");
        riskView_ = ui::metric(totals, "Средний и высокий риск", "risk");
        layout->addWidget(totals);

        auto* sheet = new QFrame;
        sheet->setObjectName("sheet");
        auto* panel = new QVBoxLayout(sheet);
        panel->setContentsMargins(14, 14, 14, 10);
        panel->setSpacing(11);
        layout->addWidget(sheet, 1);
        auto* searchLine = new QHBoxLayout;
        studentCodeEdit_ = new QLineEdit;
        studentCodeEdit_->setPlaceholderText("Точный код студента");
        studentCodeEdit_->setAccessibleName("Код студента");
        studentCodeEdit_->setMaxLength(32);
        studentCodeEdit_->setClearButtonEnabled(true);
        studentCodeEdit_->setMinimumWidth(185);
        auto* search = new QPushButton("Найти");
        ui::icon(search, "search");
        auto* reset = new QPushButton("Показать всех");
        auto* riskFilter = new QPushButton("Только записи с риском");
        riskFilter->setCheckable(true);
        auto* sort = new QPushButton("Сортировка: нет");
        auto* risk = new QPushButton("Оценить выбранную запись");
        searchLine->addWidget(studentCodeEdit_, 1);
        searchLine->addWidget(search);
        searchLine->addSpacing(12);
        searchLine->addWidget(riskFilter);
        searchLine->addWidget(sort);
        searchLine->addWidget(reset);
        panel->addLayout(searchLine);

        auto* dataActions = new QHBoxLayout;
        auto* add = new QPushButton("Добавить");
        auto* edit = new QPushButton("Изменить");
        auto* remove = new QPushButton("Удалить");
        ui::primary(add);
        ui::icon(add, "add");
        remove->setProperty("tone", "danger");
        dataActions->addWidget(add);
        dataActions->addWidget(edit);
        dataActions->addWidget(remove);
        dataActions->addStretch();
        dataActions->addWidget(risk);

        auto* dataMenu = menuBar()->addMenu("Данные");
        dataMenu->addAction("Сохранить журнал в ZIP с паролем", this, [this] {
            try {
                savePrivateArchive(this, store_, "journal.csv", store_.journalCsv());
            } catch (const std::exception& error) {
                showAppError(this, "Выгрузка журнала", error);
            }
        });
        dataMenu->addAction("Сохранить журнал в CSV", this, [this] { createBackup(); });
        dataMenu->addAction("Восстановить журнал из CSV", this, [this] { restoreBackup(); });
        dataMenu->addSeparator();
        dataMenu->addAction("Выход", this, &QWidget::close);
        auto* reportMenu = menuBar()->addMenu("Отчёты");
        reportMenu->addAction("По дисциплине и группе", this, [this] { showCourseGroupReport(this, store_); });
        reportMenu->addAction("Прогноз по семестрам", this, [this] { showForecast(); });
        reportMenu->addAction("Сводка по группам", this, [this] { showSummary(); });
        reportMenu->addAction("Сводка в ZIP с паролем", this, [this] { exportSummary(true); });
        reportMenu->addAction("Экспорт сводки в TSV", this, [this] { exportSummary(false); });
        reportMenu->addSeparator();
        reportMenu->addAction("Сформировать файл риска", this, [this] { createRiskFile(); });
        reportMenu->addAction("Открыть файл риска", this, [this] { showRiskFile(); });

        table_ = new QTableWidget(0, ColumnCount);
        table_->setHorizontalHeaderLabels({
            "Код", "Студент", "Группа", "Дисциплина", "Семестр", "Оценка",
            "Посещ., %", "Лаб. работы", "Риск"
        });
        table_->setSelectionBehavior(QAbstractItemView::SelectRows);
        table_->setSelectionMode(QAbstractItemView::SingleSelection);
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->setAlternatingRowColors(true);
        table_->verticalHeader()->hide();
        table_->verticalHeader()->setDefaultSectionSize(46);
        table_->setShowGrid(false);
        table_->setWordWrap(true);
        ui::badges(table_, RiskColumn);
        auto* header = table_->horizontalHeader();
        header->setSectionResizeMode(QHeaderView::ResizeToContents);
        header->setSectionResizeMode(NameColumn, QHeaderView::Stretch);
        header->setSectionResizeMode(SubjectColumn, QHeaderView::Stretch);
        header->setMinimumSectionSize(64);
        table_->horizontalHeaderItem(RiskColumn)->setToolTip(
            "Риск по оценке в журнале, посещаемости и выполненным лабораторным");
        panel->addWidget(table_, 1);
        panel->addLayout(dataActions);
        status_ = new QLabel;
        status_->setTextFormat(Qt::PlainText);
        ui::secondary(status_);
        panel->addWidget(status_);
        setCentralWidget(central);

        connect(add, &QPushButton::clicked, this, &MainWindow::addRecord);
        connect(edit, &QPushButton::clicked, this, &MainWindow::editRecord);
        connect(remove, &QPushButton::clicked, this, &MainWindow::removeRecord);
        connect(search, &QPushButton::clicked, this, &MainWindow::applyStudentCodeSearch);
        connect(studentCodeEdit_, &QLineEdit::returnPressed, this, &MainWindow::applyStudentCodeSearch);
        connect(reset, &QPushButton::clicked, this, &MainWindow::clearFilters);
        connect(riskFilter, &QPushButton::toggled, this, &MainWindow::refresh);
        sortButton_ = sort;
        header->setSectionsClickable(true);
        sort->setToolTip("Выберите поле щелчком по заголовку. Повторный щелчок меняет порядок.");
        connect(header, &QHeaderView::sectionClicked, this, &MainWindow::changeSort);
        connect(sort, &QPushButton::clicked, this, [this] { changeSort(sortColumn_); });
        connect(risk, &QPushButton::clicked, this, &MainWindow::showRisk);
        connect(table_, &QTableWidget::cellDoubleClicked, this, &MainWindow::openCourseProgress);
        riskFilter_ = riskFilter;
        refresh();
    }

private:
    StudentRepository& store_;
    QTableWidget* table_{};
    QLineEdit* studentCodeEdit_{};
    QLabel* status_{};
    QLabel* countView_{};
    QLabel* averageView_{};
    QLabel* attendanceView_{};
    QLabel* riskView_{};
    QPushButton* riskFilter_{};
    QPushButton* sortButton_{};
    std::string activeStudentCode_;
    SortMode sortMode_{SortMode::None};

    int sortColumn_{GradeColumn};

    void changeSort(int column) {
        if (column != sortColumn_ || sortMode_ == SortMode::None) {
            sortMode_ = SortMode::Descending;
        } else {
            sortMode_ = sortMode_ == SortMode::Descending ? SortMode::Ascending : SortMode::None;
        }
        sortColumn_ = sortMode_ == SortMode::None ? GradeColumn : column;
        refresh();
    }

    void refresh() {
        table_->setRowCount(0);
        try {
            const auto students = activeStudentCode_.empty()
                                      ? store_.all()
                                      : store_.byStudentCode(activeStudentCode_);
            const auto totalRows = store_.count();
            double grades = 0;
            double attendance = 0;
            int atRisk = 0;
            for (const auto& student : students) {
                const auto level = reports::assessRisk(student).level;
                if (riskFilter_->isChecked() && level == "низкий") {
                    continue;
                }

                appendRow(student, level);
                grades += student.grade;
                attendance += student.attendance;
                if (level != "низкий") ++atRisk;
            }
            const int count = table_->rowCount();
            countView_->setText(QString::number(count));
            averageView_->setText(count > 0 ? ui::decimal(grades / count) : "—");
            attendanceView_->setText(count > 0 ? ui::decimal(attendance / count) + " %" : "—");
            riskView_->setText(QString::number(atRisk));
            auto* header = table_->horizontalHeader();
            header->setSortIndicatorShown(sortMode_ != SortMode::None);
            if (sortMode_ == SortMode::None) {
                sortButton_->setText("Сортировка: нет");
            } else {
                const bool descending = sortMode_ == SortMode::Descending;
                const auto direction = descending ? Qt::DescendingOrder : Qt::AscendingOrder;
                header->setSortIndicator(sortColumn_, direction);
                table_->sortItems(sortColumn_, direction);
                const auto field = table_->horizontalHeaderItem(sortColumn_)->text();
                sortButton_->setText(field + (descending ? " по убыванию" : " по возрастанию"));
            }
            QString state = QString("Показано записей: %1 из %2")
                                .arg(table_->rowCount())
                                .arg(static_cast<qulonglong>(totalRows));
            if (!activeStudentCode_.empty()) {
                state += " | код: " + fromUtf8(activeStudentCode_);
            }
            if (riskFilter_->isChecked()) {
                state += " | включен фильтр риска";
            }

            if (count > 0) {
                table_->selectRow(0);
            } else if (totalRows > 0) {
                state = "По вашему запросу нет записей. Снимите фильтр или проверьте код.";
            }
            if (totalRows == 0) {
                state = store_.assignments().empty()
                    ? "Пока нет назначений. Попросите администратора назначить дисциплину, семестр и группу."
                    : "Журнал пуст. Откройте «Планы дисциплин» и добавьте запись по своему назначению.";
            }
            status_->setText(state);
        } catch (const std::exception& error) {
            table_->setRowCount(0);
            for (auto* metric : {countView_, averageView_, attendanceView_, riskView_}) {
                metric->setText("—");
            }
            status_->setText("Не удалось прочитать базу данных.");
            showAppError(this, "Не удалось обновить таблицу", error, QMessageBox::Critical);
        }
    }

    void appendRow(const Student& student, const std::string& riskLevel) {
        const int row = table_->rowCount();
        table_->insertRow(row);
        const std::array<QString, ColumnCount> values{
            fromUtf8(student.studentCode),
            fromUtf8(student.name),
            fromUtf8(student.group),
            fromUtf8(student.subject),
            QString::number(student.term),
            QString::number(student.grade),
            QString::number(student.attendance),
            QString::number(student.labs),
            fromUtf8(riskLevel)
        };
        for (int column = 0; column < ColumnCount; ++column) {
            const auto& value = values[static_cast<std::size_t>(column)];
            auto* item = column == RiskColumn ? new RiskItem(value) : new QTableWidgetItem(value);
            item->setToolTip(item->text().toHtmlEscaped());
            item->setData(Qt::UserRole, student.id);
            if (column == NameColumn || column == GradeColumn) {
                auto font = item->font();
                font.setBold(true);
                item->setFont(font);
            }
            if (column >= TermColumn) {
                item->setTextAlignment(Qt::AlignCenter);
            }
            if (column >= TermColumn && column <= LabsColumn) {
                item->setData(Qt::EditRole, values[static_cast<std::size_t>(column)].toInt());
            }
            table_->setItem(row, column, item);
        }
    }

    std::optional<Student> selectedStudent() const {
        const auto selectedRows = table_->selectionModel()->selectedRows(StudentCodeColumn);
        if (selectedRows.size() != 1) {
            return std::nullopt;
        }

        bool validId = false;
        const int id = selectedRows.first().data(Qt::UserRole).toInt(&validId);
        if (!validId) {
            return std::nullopt;
        }

        return store_.findById(id);
    }

    void addRecord() {
        try {
            RecordDialog dialog(this, store_.assignments());
            if (dialog.exec() != QDialog::Accepted) {
                return;
            }
            store_.add(dialog.value());
            refresh();
        } catch (const std::exception& error) {
            showAppError(this, "Не удалось добавить запись", error, QMessageBox::Critical);
        }
    }

    void editRecord() {
        try {
            const auto original = selectedStudent();
            if (!original) {
                QMessageBox::information(this, "Изменение записи", "Сначала выберите запись в таблице.");
                return;
            }
            RecordDialog dialog(this, store_.assignments(), &*original);
            if (dialog.exec() != QDialog::Accepted) {
                return;
            }

            if (!store_.update(*original, dialog.value())) {
                throw std::runtime_error("Запись больше не найдена");
            }
            refresh();
        } catch (const std::exception& error) {
            showAppError(this, "Не удалось изменить запись", error, QMessageBox::Critical);
        }
    }

    void removeRecord() {
        try {
            const auto student = selectedStudent();
            if (!student) {
                QMessageBox::information(this, "Удаление записи", "Сначала выберите запись в таблице.");
                return;
            }
            const auto scores = store_.workScores(student->id);
            const auto question = QString("Удалить учебную запись?\n\n%1 (код %2, группа %3)\n"
                                          "%4, семестр %5\n\nВместе с записью будут удалены результаты работ. "
                                          "Количество оценок: %6.")
                .arg(fromUtf8(student->name), fromUtf8(student->studentCode), fromUtf8(student->group),
                     fromUtf8(student->subject), QString::number(student->term),
                     QString::number(static_cast<qulonglong>(scores.size())));
            if (!confirmAction(this, "Удаление записи", question)) {
                return;
            }
            if (!store_.remove(*student, scores)) {
                throw std::runtime_error("Запись больше не найдена");
            }
            refresh();
        } catch (const std::exception& error) {
            showAppError(this, "Не удалось удалить запись", error, QMessageBox::Critical);
        }
    }

    void showAssignments() {
        try {
            std::ostringstream text;
            const auto assignments = store_.assignments();
            if (assignments.empty()) {
                text << "Пока нет назначений. Обратитесь к администратору.";
            } else {
                text << "Планы доступны только по назначенным дисциплинам и семестрам. "
                        "Журнал и отчёты включают только назначенные группы.\n\n";
                for (const auto& entry : assignments) {
                    text << entry.subject << " · семестр " << entry.term << " · группа " << entry.group << '\n';
                }
            }
            showText(this, "Мои назначения", text.str());
        } catch (const std::exception& error) {
            showAppError(this, "Мои назначения", error);
        }
    }

    void openPlans() {
        try {
            editCoursePlans(this, store_);
        } catch (const std::exception& error) {
            showAppError(this, "Планы дисциплин", error);
        }
    }

    void openCourseProgress() {
        try {
            const auto student = selectedStudent();
            if (!student) {
                QMessageBox::information(this, "Работы по дисциплине", "Сначала выберите учебную запись в таблице.");
                return;
            }
            auto plan = store_.coursePlan(student->subject, student->term);
            if (!plan) {
                if (!createCoursePlanFor(this, store_, *student)) {
                    return;
                }
                plan = store_.coursePlan(student->subject, student->term);
            }
            if (plan) {
                showCourseProgress(this, store_, *student, *plan);
            }
        } catch (const std::exception& error) {
            showAppError(this, "Работы по дисциплине", error);
        }
    }

    void createBackup() {
        const QString file = QFileDialog::getSaveFileName(
            this, "Сохранить журнал в CSV", QDir(exportDirectory()).filePath("students_backup.csv"),
            "CSV-файлы (*.csv)");
        if (file.isEmpty()) {
            return;
        }

        try {
            const QByteArray pathBytes = checkedFile(file, "csv").toUtf8();
            const auto count = store_.createBackup(std::filesystem::path(pathBytes.constData()));
            QMessageBox::information(this, "CSV-копия создана",
                                     QString("Сохранено записей: %1").arg(static_cast<qulonglong>(count)));
        } catch (const std::exception& error) {
            showAppError(this, "Не удалось создать копию", error, QMessageBox::Critical);
        }
    }

    void restoreBackup() {
        const QString file = QFileDialog::getOpenFileName(
            this, "Выбрать CSV-копию", exportDirectory(), "CSV-файлы (*.csv)");
        if (file.isEmpty()) {
            return;
        }

        if (!confirmAction(this, "Восстановление базы",
                           "Для каждой группы, дисциплины и семестра из CSV будет заменён весь список записей. "
                           "Отсутствующие в нём студенты потеряют записи по этой дисциплине. "
                           "Если есть баллы за работы, замена отменится. Продолжить?")) {
            return;
        }

        try {
            const QByteArray pathBytes = checkedFile(file, "csv").toUtf8();
            const auto count = store_.restoreBackup(std::filesystem::path(pathBytes.constData()));
            clearFilters();
            QMessageBox::information(this, "Записи восстановлены",
                                     QString("Восстановлено записей: %1").arg(static_cast<qulonglong>(count)));
        } catch (const std::exception& error) {
            showAppError(this, "Не удалось восстановить базу", error, QMessageBox::Critical);
        }
    }

    void applyStudentCodeSearch() {
        activeStudentCode_ = toUtf8(studentCodeEdit_->text().trimmed());
        refresh();
    }

    void clearFilters() {
        const QSignalBlocker blockRiskFilter(riskFilter_);
        activeStudentCode_.clear();
        studentCodeEdit_->clear();
        riskFilter_->setChecked(false);
        sortMode_ = SortMode::None;
        sortColumn_ = GradeColumn;
        refresh();
    }

    void showRisk() {
        try {
            const auto student = selectedStudent();
            if (!student) {
                QMessageBox::information(this, "Оценка риска", "Сначала выберите запись в таблице.");
                return;
            }
            showText(this, "Оценка риска", reports::riskText(*student));
        } catch (const std::exception& error) {
            showAppError(this, "Ошибка чтения", error, QMessageBox::Critical);
        }
    }

    void showForecast() {
        try {
            const auto student = selectedStudent();
            if (!student) {
                QMessageBox::information(this, "Прогноз", "Сначала выберите запись в таблице.");
                return;
            }
            showText(this, "Описательный прогноз",
                     reports::forecastText(store_.byStudentCode(student->studentCode), student->studentCode));
        } catch (const std::exception& error) {
            showAppError(this, "Ошибка чтения", error, QMessageBox::Critical);
        }
    }

    void showSummary() {
        try {
            showText(this, "Сводка по группам", reports::groupReportText(reports::groupReport(store_.all())));
        } catch (const std::exception& error) {
            showAppError(this, "Не удалось построить сводку", error, QMessageBox::Critical);
        }
    }

    void exportSummary(bool protect) {
        try {
            if (protect) {
                savePrivateArchive(this, store_, "groups.tsv", reports::groupSummaryTsv(reports::groupReport(store_.all())));
                return;
            }
            const QString file = QFileDialog::getSaveFileName(
                this, "Сохранить сводку", QDir(exportDirectory()).filePath("сводка_успеваемости.tsv"),
                "Табличные файлы (*.tsv)");
            if (file.isEmpty()) {
                return;
            }

            saveTsv(file, reports::groupSummaryTsv(reports::groupReport(store_.all())));
            QMessageBox::information(this, "Экспорт завершен", "Сводка сохранена в выбранный файл.");
        } catch (const std::exception& error) {
            showAppError(this, "Не удалось сохранить сводку", error, QMessageBox::Critical);
        }
    }

    void createRiskFile() {
        try {
            const auto rows = reports::atRisk(store_.all());
            riskFile::save(rows, store_.login());
            QMessageBox::information(this, "Файл риска сохранён",
                                     QString("Сохранено записей: %1").arg(static_cast<qulonglong>(rows.size())));
        } catch (const std::exception& error) {
            showAppError(this, "Не удалось сформировать файл", error, QMessageBox::Critical);
        }
    }

    void showRiskFile() {
        try {
            auto rows = riskFile::load(store_.login());
            const auto current = reports::atRisk(store_.all());
            const auto values = [](const Student& s) {
                return std::tie(s.id, s.studentCode, s.name, s.group, s.subject, s.term,
                                s.grade, s.attendance, s.labs);
            };
            const bool upToDate = std::equal(rows.begin(), rows.end(), current.begin(), current.end(),
                [&values](const Student& a, const Student& b) { return values(a) == values(b); });
            if (!upToDate) {
                rows = current;
                riskFile::save(rows, store_.login());
            }
            std::ostringstream text;
            if (!upToDate) {
                text << "Файл обновлён по доступным записям журнала.\n";
            }
            text << "Записей в файле риска: " << rows.size() << "\n\n";
            if (rows.empty()) {
                text << "Записей со средним или высоким уровнем риска не найдено.\n";
            }
            for (const auto& student : rows) {
                text << student.studentCode << " | " << student.name << " | " << student.group << " | "
                     << student.subject << " | семестр " << student.term << " | оценка " << student.grade
                     << " | посещаемость " << student.attendance << "% | лабораторных " << student.labs
                     << " | риск: " << reports::assessRisk(student).level << '\n';
            }
            showText(this, "Записи с риском", text.str());
        } catch (const std::exception& error) {
            showAppError(this, "Не удалось открыть файл риска", error, QMessageBox::Critical);
        }
    }
};

}

int main(int argc, char* argv[]) {
    umask(0077);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    ui::apply(app);
    app.setQuitOnLastWindowClosed(false);
    QApplication::setOrganizationName("NSTU");
    QApplication::setApplicationName("grade_forecast");
    const auto launchDirectory = std::filesystem::current_path();
    const auto queryDirectory = launchDirectory / "sql" / "queries";
    const QString dataDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dataDirectory.isEmpty() || !QDir().mkpath(dataDirectory) || !QDir::setCurrent(dataDirectory) ||
        !QDir().mkpath(exportDirectory())) {
        QMessageBox::critical(nullptr, "Ошибка запуска", "Не удалось подготовить папку для данных приложения.");
        return 1;
    }
    try {
        StudentRepository store(queryDirectory);
        QString notice;
        while (authenticate(store, notice)) {
            std::unique_ptr<QMainWindow> window;
            if (store.role() == "admin") {
                window = createAdminWindow(store);
            } else if (store.role() == "teacher") {
                window = std::make_unique<MainWindow>(store);
            } else if (store.role() == "student") {
                window = createStudentWindow(store);
            } else {
                store.signOut();
                throw std::runtime_error("Неизвестная роль пользователя");
            }
            const bool signInAgain = runSession(store, *window, notice);
            window.reset();
            store.signOut();
            if (!signInAgain) {
                break;
            }
        }
        return 0;
    } catch (const std::exception& error) {
        showAppError(nullptr, "Ошибка приложения", error, QMessageBox::Critical);
        return 1;
    }
}
