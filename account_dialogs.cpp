#include "account_dialogs.h"
#include "ui_style.h"
#include <QDate>
#include <QSignalBlocker>
#include "auth.h"
#include "course_dialogs.h"
#include "student_repository.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QEvent>
#include <QEventLoop>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QStringList>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <exception>
#include <initializer_list>
#include <stdexcept>
#include <vector>

void showAppError(QWidget* parent, const QString& title, const std::exception& error, QMessageBox::Icon icon) {
    QMessageBox message(icon, title, {}, QMessageBox::Ok, parent);
    message.setTextFormat(Qt::PlainText);
    message.setText(QString::fromUtf8(error.what()));
    message.exec();
}

bool confirmAction(QWidget* parent, const QString& title, const QString& question) {
    QMessageBox message(QMessageBox::Question, title, {}, QMessageBox::Yes | QMessageBox::No, parent);
    message.setTextFormat(Qt::PlainText);
    message.setText(question);
    message.setDefaultButton(QMessageBox::No);
    message.button(QMessageBox::Yes)->setText("Да");
    message.button(QMessageBox::No)->setText("Нет");
    return message.exec() == QMessageBox::Yes;
}

namespace {
QString text(const std::string& value) {
    return QString::fromStdString(value);
}

QString roleName(const std::string& role) {
    if (role == "admin") {
        return "Администратор";
    }
    if (role == "teacher") {
        return "Преподаватель";
    }
    return "Студент";
}

QLabel* label(const QString& value = {}) {
    auto* result = new QLabel;
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    result->setText(value);
    return result;
}

QDialogButtonBox* formButtons(QDialog* dialog, const QString& action) {
    auto* buttons = new QDialogButtonBox;
    auto* accept = buttons->addButton(action, QDialogButtonBox::AcceptRole);
    ui::primary(accept);
    accept->setDefault(true);
    buttons->addButton("Отмена", QDialogButtonBox::RejectRole);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    return buttons;
}

QTableWidget* readOnlyTable(const QStringList& headers, int stretchColumn) {
    auto* table = new QTableWidget(0, static_cast<int>(headers.size()));
    table->setHorizontalHeaderLabels(headers);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->setShowGrid(false);
    table->verticalHeader()->setDefaultSectionSize(43);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(stretchColumn, QHeaderView::Stretch);
    table->horizontalHeader()->setMinimumSectionSize(80);
    return table;
}

void addRow(QTableWidget* table, const QStringList& fields) {
    const int row = table->rowCount();
    table->insertRow(row);
    for (int column = 0; column < table->columnCount(); ++column) {
        auto* item = new QTableWidgetItem(fields[column]);
        item->setToolTip(fields[column].toHtmlEscaped());
        table->setItem(row, column, item);
    }
}

enum class AccountAction { Setup, Login, Create, ChangePassword };

class AccountDialog : public QDialog {
public:
    static constexpr int RetryLogin = 2;

    AccountDialog(QWidget* parent, StudentRepository& store, AccountAction action, const QString& notice = {})
        : QDialog(parent), store_(store), action_(action) {
        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout;
        layout->setContentsMargins(18, 18, 18, 18);
        layout->setSpacing(15);
        form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        form->setVerticalSpacing(12);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        QString button;
        if (action == AccountAction::Setup) {
            setWindowTitle("Первый запуск — GradeForecast");
            layout->addWidget(ui::header("Первый запуск", "Создайте учётную запись администратора"));
            button = "Создать и войти";
        } else if (action == AccountAction::Login) {
            setWindowTitle("Вход — GradeForecast");
            layout->addWidget(ui::header("Вход в журнал", "Введите личный логин и пароль"));
            button = "Войти";
        } else if (action == AccountAction::Create) {
            setWindowTitle("Новый пользователь");
            layout->addWidget(ui::header("Новый пользователь", "Доступ к учебному журналу"));
            button = "Создать пользователя";
        } else {
            setWindowTitle("Смена пароля");
            layout->addWidget(ui::header("Смена пароля", text(store_.login())));
            button = "Сменить пароль";
        }
        if (action != AccountAction::Login) {
            auto* hint = label(action == AccountAction::ChangePassword
                ? "От 8 до 128 печатных символов ASCII. После смены пароля другие сеансы будут закрыты."
                : "Логин — 3–32 латинские буквы, цифры или знаки . _ -\nПароль — 8–128 печатных символов ASCII.");
            ui::secondary(hint);
            layout->addWidget(hint);
        }
        layout->addLayout(form);
        if (action == AccountAction::ChangePassword) {
            oldPassword_ = passwordField();
            form->addRow("Текущий пароль", oldPassword_);
        } else {
            login_ = new QLineEdit;
            login_->setMaxLength(33);
            form->addRow("Логин", login_);
        }
        password_ = passwordField();
        form->addRow(action == AccountAction::ChangePassword ? "Новый пароль" : "Пароль", password_);
        if (action != AccountAction::Login) {
            repeat_ = passwordField();
            form->addRow("Повторите пароль", repeat_);
        }
        if (action == AccountAction::Create) {
            role_ = ui::choice();
            role_->addItem("Преподаватель", "teacher");
            role_->addItem("Студент", "student");
            form->addRow("Роль", role_);
            code_ = new QLineEdit;
            code_->setMaxLength(33);
            code_->setPlaceholderText("Существующий код из журнала");
            form->addRow("Код студента", code_);
            const auto updateRole = [this, form] {
                const bool student = role_->currentData().toString() == "student";
                code_->setVisible(student);
                form->labelForField(code_)->setVisible(student);
            };
            connect(role_, &QComboBox::currentIndexChanged, this, updateRole);
            updateRole();
        }
        notice_ = label(notice);
        notice_->setProperty("tone", "warning");
        layout->addWidget(notice_);
        notice_->setVisible(!notice.isEmpty());
        auto* buttons = formButtons(this, button);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, this, &AccountDialog::submit);
        (login_ ? login_ : oldPassword_)->setFocus();
        resize(598, sizeHint().height());
    }

private:
    StudentRepository& store_;
    AccountAction action_;
    QLabel* notice_{};
    QLineEdit* login_{};
    QLineEdit* password_{};
    QLineEdit* repeat_{};
    QLineEdit* oldPassword_{};
    QComboBox* role_{};
    QLineEdit* code_{};

    QLineEdit* passwordField() {
        auto* field = new QLineEdit;
        field->setEchoMode(QLineEdit::Password);
        field->setMaxLength(129);
        return field;
    }

    void warn(const QString& message, QLineEdit* field) {
        notice_->setText(message);
        notice_->show();
        field->selectAll();
        field->setFocus();
        resize(width(), sizeHint().height());
    }

    void submit() {
        const auto login = login_ ? login_->text().toStdString() : std::string();
        const auto password = password_->text().toStdString();
        if (login_ && !validLoginFormat(login)) {
            warn("Проверьте логин. Используйте от 3 до 32 латинских букв, цифр или знаков . _ -", login_);
            return;
        }
        if (repeat_ && !validPasswordFormat(password)) {
            warn("Используйте 8–128 печатных символов ASCII. Пароль из одних пробелов недопустим.", password_);
            return;
        }
        if (repeat_ && repeat_->text() != password_->text()) {
            warn("Пароли не совпадают.", repeat_);
            return;
        }
        try {
            if (action_ == AccountAction::Setup) {
                if (!store_.bootstrapAdmin(login, password) || !store_.signIn(login, password)) {
                    done(RetryLogin);
                    return;
                }
            } else if (action_ == AccountAction::Login) {
                if (!store_.signIn(login, password)) {
                    password_->clear();
                    warn("Проверьте логин и пароль. После пяти неверных попыток вход блокируется на 15 минут. "
                         "Если доступ отключён, обратитесь к администратору.", password_);
                    return;
                }
            } else if (action_ == AccountAction::ChangePassword) {
                if (!store_.changePassword(oldPassword_->text().toStdString(), password)) {
                    oldPassword_->clear();
                    warn("Проверьте текущий пароль.", oldPassword_);
                    return;
                }
            } else {
                const auto role = role_->currentData().toString().toStdString();
                const auto code = role == "student" ? code_->text().trimmed().toStdString() : std::string();
                if (role == "student" && code.empty()) {
                    warn("Введите условный код студента из журнала.", code_);
                    return;
                }
                store_.addUser(login, password, role, code);
            }
            accept();
        } catch (const std::exception& error) {
            warn(QString::fromUtf8(error.what()), password_);
        }
    }
};

class StudentWindow : public QMainWindow {
public:
    explicit StudentWindow(StudentRepository& store) : store_(store) {
        setWindowTitle("Моя успеваемость — GradeForecast");
        auto* central = new QWidget;
        auto* layout = new QVBoxLayout(central);
        layout->setContentsMargins(16, 14, 16, 14);
        layout->setSpacing(12);
        layout->addWidget(ui::header("Моя успеваемость", "Студент  ·  " + text(store.login())));
        name_ = label();
        name_->setObjectName("sectionName");
        layout->addWidget(name_);
        grades_ = readOnlyTable({"Дисциплина", "Семестр", "Оценка", "Посещ., %", "Лаб. работы"}, 0);
        grades_->setObjectName("myGrades");
        layout->addWidget(grades_, 1);
        auto* summary = ui::summary();
        total_ = ui::metric(summary, "Набрано", "records");
        forecast_ = ui::metric(summary, "Прогноз", "chart");
        threshold_ = ui::metric(summary, "Порог зачёта", "grade");
        ceiling_ = ui::metric(summary, "Максимум в срок", "attendance");
        layout->addWidget(summary);
        advice_ = label();
        advice_->setMinimumHeight(36);
        layout->addWidget(advice_);
        connect(grades_, &QTableWidget::currentCellChanged, this, [this] { preview(); });
        auto* actions = new QHBoxLayout;
        auto* refresh = new QPushButton("Обновить");
        progress_ = new QPushButton("Работы и прогноз по дисциплине");
        ui::primary(progress_);
        ui::icon(progress_, "chart");
        actions->addWidget(progress_);
        actions->addStretch();
        actions->addWidget(refresh);
        layout->addLayout(actions);
        setCentralWidget(central);
        connect(refresh, &QPushButton::clicked, this, &StudentWindow::reload);
        connect(grades_, &QTableWidget::cellDoubleClicked, this, &StudentWindow::showProgress);
        connect(progress_, &QPushButton::clicked, this, &StudentWindow::showProgress);
        resize(1000, 535);
        reload();
    }

private:
    StudentRepository& store_;
    QLabel* name_{};
    QTableWidget* grades_{};
    QPushButton* progress_{};
    QLabel* total_{};
    QLabel* forecast_{};
    QLabel* threshold_{};
    QLabel* ceiling_{};
    QLabel* advice_{};

    void preview() {
        for (auto* metric : {total_, forecast_, threshold_, ceiling_}) metric->setText("—");
        advice_->clear();
        progress_->setEnabled(false);
        const auto* row = grades_->item(grades_->currentRow(), 0);
        if (!row) return;
        try {
            const auto entry = store_.findById(row->data(Qt::UserRole).toInt());
            if (!entry) {
                advice_->setText("Запись недоступна. Обновите журнал.");
                return;
            }
            const auto plan = store_.coursePlan(entry->subject, entry->term);
            if (!plan) {
                advice_->setText("Преподаватель ещё не добавил план дисциплины.");
                return;
            }
            const auto scores = store_.workScores(entry->id);
            const auto today = QDate::currentDate().toString(Qt::ISODate).toStdString();
            const auto result = analyzeCourse(*plan, scores, today);
            total_->setText(QString("%1 из %2").arg(result.earnedPoints).arg(result.totalPoints));
            forecast_->setText(result.forecastPoints ? ui::decimal(*result.forecastPoints) : "—");
            threshold_->setText(QString::number(plan->passPoints));
            ceiling_->setText(QString::number(result.onTimeCeiling));
            progress_->setEnabled(true);
            if (result.status == CourseStatus::Passed) {
                advice_->setText("Все условия зачёта выполнены.");
            } else if (result.status == CourseStatus::Unreachable) {
                advice_->setText("Оставшихся баллов недостаточно. Обсудите пересдачу с преподавателем.");
            } else if (result.status == CourseStatus::NeedsExtension) {
                advice_->setText("Согласуйте сдачу просроченных работ с преподавателем.");
            } else if (!result.steps.empty()) {
                const auto& step = result.steps.front();
                if (const auto* work = plan->findWork(step.workId)) {
                    if (step.points > 0) {
                        advice_->setText(QString("Следующий шаг  ·  %1 — набрать %2 из %3 баллов.")
                                         .arg(text(work->name), QString::number(step.points), QString::number(work->maxPoints)));
                    } else {
                        advice_->setText("Нужна оценка за обязательную работу «" + text(work->name) + "».");
                    }
                }
            }
        } catch (const std::exception& error) {
            advice_->setText(QString::fromUtf8(error.what()));
        }
    }

    void reload() {
        const QSignalBlocker block(grades_);
        grades_->setRowCount(0);
        preview();
        try {
            const auto rows = store_.all();
            if (rows.empty()) {
                name_->setText("У вас пока нет записей в журнале.");
                return;
            }
            name_->setText(text(rows.front().name) + " · " + text(rows.front().group));
            for (const auto& entry : rows) {
                addRow(grades_, {text(entry.subject), QString::number(entry.term),
                                 QString::number(entry.grade), QString::number(entry.attendance),
                                 QString::number(entry.labs)});
                grades_->item(grades_->rowCount() - 1, 0)->setData(Qt::UserRole, entry.id);
            }
            grades_->setCurrentCell(0, 0);
            preview();
        } catch (const std::exception& error) {
            name_->setText(QString::fromUtf8(error.what()));
        }
    }

    void showProgress() {
        const auto* entry = grades_->item(grades_->currentRow(), 0);
        if (!entry) {
            return;
        }
        try {
            const auto record = store_.findById(entry->data(Qt::UserRole).toInt());
            if (!record) {
                reload();
                return;
            }
            const auto plan = store_.coursePlan(record->subject, record->term);
            if (!plan) {
                QMessageBox::information(this, "Работы по дисциплине", "Преподаватель пока не создал план дисциплины.");
                return;
            }
            showCourseProgress(this, store_, *record, *plan);
        } catch (const std::exception& error) {
            showAppError(this, "Работы по дисциплине", error);
        }
    }
};

bool assignTeacher(QWidget* parent, StudentRepository& store) {
    QDialog dialog(parent);
    dialog.setWindowTitle("Назначить группу");
    auto* layout = new QVBoxLayout(&dialog);
    auto* form = new QFormLayout;
    layout->addLayout(form);
    layout->insertWidget(0, ui::header("Назначить группу", "Доступ преподавателя к дисциплине"));
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(16);
    form->setVerticalSpacing(10);
    auto* teacher = ui::choice(&dialog);
    for (const auto& account : store.users()) {
        if (account.enabled && account.role == "teacher") {
            teacher->addItem(text(account.login));
        }
    }
    if (!teacher->count()) {
        QMessageBox::information(parent, "Назначения", "Сначала создайте или включите учётную запись преподавателя.");
        return false;
    }
    auto* subject = new QLineEdit;
    subject->setMaxLength(128);
    auto* term = ui::numberField();
    term->setRange(1, 12);
    auto* group = new QLineEdit;
    group->setMaxLength(128);
    form->addRow("Преподаватель", teacher);
    form->addRow("Дисциплина", subject);
    form->addRow("Семестр", term);
    form->addRow("Группа", group);
    auto* errorLabel = label();
    errorLabel->hide();
    layout->addWidget(errorLabel);
    auto* buttons = formButtons(&dialog, "Назначить");
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        try {
            if (subject->text().trimmed().isEmpty() || group->text().trimmed().isEmpty()) {
                throw std::runtime_error("Введите дисциплину и группу.");
            }
            store.assignGroup(teacher->currentText().toStdString(), subject->text().trimmed().toStdString(),
                              term->value(), group->text().trimmed().toStdString());
            dialog.accept();
        } catch (const std::exception& error) {
            errorLabel->setText(QString::fromUtf8(error.what()));
            errorLabel->show();
        }
    });
    dialog.resize(635, dialog.sizeHint().height());
    return dialog.exec() == QDialog::Accepted;
}

class AdminWindow : public QMainWindow {
public:
    explicit AdminWindow(StudentRepository& store) : store_(store) {
        setWindowTitle("Управление доступом — GradeForecast");
        auto* central = new QWidget;
        auto* layout = new QVBoxLayout(central);
        layout->setContentsMargins(16, 14, 16, 14);
        layout->setSpacing(9);
        layout->addWidget(ui::header("Управление доступом", "Администратор  ·  " + text(store_.login())));
        tabs_ = new QTabWidget;
        layout->addWidget(tabs_, 1);
        setCentralWidget(central);

        users_ = readOnlyTable({"Логин", "Роль", "Код студента", "Доступ", "Блокировка входа"}, 0);
        users_->setObjectName("users");
        ui::badges(users_, 1);
        ui::badges(users_, 3);
        auto* create = new QPushButton("Создать пользователя");
        ui::primary(create);
        ui::icon(create, "add");
        toggle_ = new QPushButton("Отключить");
        unlock_ = new QPushButton("Разблокировать");
        addTab("Пользователи", users_, {create, toggle_, unlock_});
        connect(create, &QPushButton::clicked, this, [this] {
            AccountDialog dialog(this, store_, AccountAction::Create);
            if (dialog.exec() == QDialog::Accepted) {
                reload();
            }
        });
        connect(users_, &QTableWidget::currentCellChanged, this, &AdminWindow::updateActions);
        connect(toggle_, &QPushButton::clicked, this, [this] { changeAccess(false); });
        connect(unlock_, &QPushButton::clicked, this, [this] { changeAccess(true); });

        groups_ = readOnlyTable({"Преподаватель", "Дисциплина", "Семестр", "Группа"}, 1);
        groups_->setObjectName("assignments");
        auto* assign = new QPushButton("Назначить группу");
        ui::primary(assign);
        ui::icon(assign, "group");
        revoke_ = new QPushButton("Отозвать");
        revoke_->setProperty("tone", "danger");
        addTab("Назначения", groups_, {assign, revoke_});
        connect(groups_, &QTableWidget::currentCellChanged, this, &AdminWindow::updateActions);
        connect(assign, &QPushButton::clicked, this, [this] {
            try {
                if (assignTeacher(this, store_)) {
                    reload();
                }
            } catch (const std::exception& error) {
                showAppError(this, "Назначения", error);
            }
        });
        connect(revoke_, &QPushButton::clicked, this, &AdminWindow::revoke);

        events_ = readOnlyTable({"Когда", "Кто", "Действие", "Объект", "Было", "Стало"}, 3);
        events_->setObjectName("audit");
        events_->setProperty("compact", true);
        events_->verticalHeader()->setDefaultSectionSize(46);
        events_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
        events_->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Stretch);
        auto* audit = addTab("Аудит", events_, {});
        audit->insertWidget(0, label("Последние 500 событий. Выберите строку, чтобы увидеть подробности."));
        details_ = new QPlainTextEdit;
        details_->setReadOnly(true);
        details_->setMaximumHeight(150);
        audit->insertWidget(2, details_);
        connect(events_, &QTableWidget::currentCellChanged, this, &AdminWindow::showDetails);
        connect(tabs_, &QTabWidget::currentChanged, this, &AdminWindow::reload);
        resize(1140, 625);
        reload();
    }

private:
    StudentRepository& store_;
    QTabWidget* tabs_{};
    QTableWidget* users_{};
    QTableWidget* groups_{};
    QTableWidget* events_{};
    QPlainTextEdit* details_{};
    QPushButton* toggle_{};
    QPushButton* unlock_{};
    QPushButton* revoke_{};
    std::vector<UserAccount> accounts_;
    std::vector<TeachingAssignment> assignments_;

    QVBoxLayout* addTab(const QString& title, QTableWidget* table, std::initializer_list<QPushButton*> buttons) {
        auto* page = new QWidget;
        auto* layout = new QVBoxLayout(page);
        layout->setContentsMargins(14, 14, 14, 14);
        layout->setSpacing(12);
        layout->addWidget(table, 1);
        auto* actions = new QHBoxLayout;
        for (auto* button : buttons) {
            actions->addWidget(button);
        }
        actions->addStretch();
        auto* refresh = new QPushButton("Обновить");
        actions->addWidget(refresh);
        connect(refresh, &QPushButton::clicked, this, &AdminWindow::reload);
        layout->addLayout(actions);
        tabs_->addTab(page, title);
        return layout;
    }

    void updateActions() {
        const int row = users_->currentRow();
        const bool selected = row >= 0 && row < static_cast<int>(accounts_.size()) &&
                              accounts_[row].role != "admin";
        toggle_->setEnabled(selected);
        toggle_->setText(selected && !accounts_[row].enabled ? "Включить" : "Отключить");
        unlock_->setEnabled(selected && accounts_[row].enabled && accounts_[row].locked);
        revoke_->setEnabled(groups_->currentRow() >= 0);
    }

    void reload() {
        const int tab = tabs_->currentIndex();
        auto* table = tab == 0 ? users_ : tab == 1 ? groups_ : events_;
        const int previous = table->currentRow();
        table->setRowCount(0);
        try {
            if (tab == 0) {
                accounts_ = store_.users();
                for (const auto& user : accounts_) {
                    addRow(users_, {text(user.login), roleName(user.role),
                                    user.studentCode.empty() ? QString("—") : text(user.studentCode),
                                    user.enabled ? "Включён" : "Отключён", user.locked ? "Да" : "Нет"});
                }
            } else if (tab == 1) {
                assignments_ = store_.assignments();
                for (const auto& entry : assignments_) {
                    addRow(groups_, {text(entry.login), text(entry.subject), QString::number(entry.term),
                                     text(entry.group)});
                }
            } else {
                details_->clear();
                for (const auto& event : store_.audit()) {
                    addRow(events_, {text(event.time), text(event.login), text(event.action),
                                     text(event.object), text(event.before), text(event.after)});
                }
            }
            if (table->rowCount() > 0) {
                table->setCurrentCell(previous >= 0 && previous < table->rowCount() ? previous : 0, 0);
            }
        } catch (const std::exception& error) {
            showAppError(this, "Не удалось обновить список", error);
        }
        updateActions();
    }

    void changeAccess(bool unlock) {
        const int row = users_->currentRow();
        if (row < 0 || row >= static_cast<int>(accounts_.size()) || accounts_[row].role == "admin") {
            return;
        }
        const auto user = accounts_[row];
        const bool enabled = unlock || !user.enabled;
        const QString action = unlock ? "Разблокировать" : enabled ? "Включить" : "Отключить";
        QString question = action + " учётную запись «" + text(user.login) + "»?";
        if (!enabled) {
            question += "\nВсе сеансы этого пользователя будут завершены.";
        }
        if (!confirmAction(this, "Управление доступом", question)) {
            return;
        }
        try {
            store_.setEnabled(user.login, enabled, unlock);
            reload();
        } catch (const std::exception& error) {
            showAppError(this, "Не удалось изменить доступ", error);
        }
    }

    void revoke() {
        const int row = groups_->currentRow();
        if (row < 0 || row >= static_cast<int>(assignments_.size())) {
            return;
        }
        const auto entry = assignments_[row];
        const auto question = QString("Отозвать у преподавателя «%1» доступ к группе «%2»?\n"
                                      "%3 · семестр %4\nВсе сеансы преподавателя будут завершены.")
            .arg(text(entry.login), text(entry.group), text(entry.subject), QString::number(entry.term));
        if (!confirmAction(this, "Отзыв назначения", question)) {
            return;
        }
        try {
            store_.revokeGroup(entry.login, entry.subject, entry.term, entry.group);
            reload();
        } catch (const std::exception& error) {
            showAppError(this, "Не удалось отозвать назначение", error);
        }
    }

    void showDetails(int row) {
        details_->clear();
        if (row < 0) {
            return;
        }
        QStringList lines;
        for (int column = 0; column < events_->columnCount(); ++column) {
            const auto* item = events_->item(row, column);
            if (item) {
                lines.append(events_->horizontalHeaderItem(column)->text() + " — " + item->text());
            }
        }
        details_->setPlainText(lines.join('\n'));
    }
};

class Session : public QObject {
public:
    Session(StudentRepository& store, QMainWindow& window, QString& notice)
        : store_(store), window_(window), notice_(notice) {
        notice_.clear();
        auto* menu = window_.menuBar()->addMenu("Учётная запись");
        menu->addAction(roleName(store_.role()) + " · " + text(store_.login()))->setEnabled(false);
        menu->addSeparator();
        menu->addAction("Сменить пароль", this, [this] {
            AccountDialog dialog(&window_, store_, AccountAction::ChangePassword);
            if (dialog.exec() == QDialog::Accepted) {
                QMessageBox::information(&window_, "Смена пароля", "Пароль изменён.");
            }
        });
        auto* changeUser = menu->addAction("Сменить пользователя", this, [this] {
            finish(true, {});
        });
        changeUser->setShortcut(QKeySequence("Ctrl+Shift+L"));
        menu->addAction("Выход", &window_, &QWidget::close)->setShortcut(QKeySequence("Ctrl+Q"));
        connect(&watchdog_, &QTimer::timeout, this, [this] { checkSession(); });
    }

    bool run() {
        idle_.start();
        checked_.start();
        touched_.start();
        watchdog_.start(1000);
        qApp->installEventFilter(this);
        window_.show();
        loop_.exec();
        qApp->removeEventFilter(this);
        return switchUser_;
    }

private:
    static constexpr int minute = 60000;
    StudentRepository& store_;
    QMainWindow& window_;
    QString& notice_;
    QTimer watchdog_;
    QElapsedTimer idle_;
    QElapsedTimer checked_;
    QElapsedTimer touched_;
    QEventLoop loop_;
    bool active_{};
    bool finished_{};
    bool switchUser_{};

    bool eventFilter(QObject* object, QEvent* event) override {
        if (object == &window_ && event->type() == QEvent::Close) {
            finish(false, {});
            return false;
        }
        if (!event->spontaneous()) {
            return false;
        }
        switch (event->type()) {
        case QEvent::KeyPress:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseMove:
        case QEvent::Wheel:
        case QEvent::TouchBegin:
        case QEvent::TouchUpdate:
            active_ = true;
            checkSession();
            if (finished_) {
                return true;
            }
            idle_.restart();
            break;
        default:
            break;
        }
        return false;
    }

    void checkSession() {
        if (finished_) {
            return;
        }
        if (idle_.elapsed() >= 15 * minute) {
            finish(true, "Сеанс завершён после 15 минут бездействия. Войдите снова.");
            return;
        }
        if (checked_.elapsed() < 5000) {
            return;
        }
        try {
            const bool updateActivity = active_ && touched_.elapsed() >= minute;
            const bool valid = updateActivity ? store_.touchSession() : store_.sessionActive();
            if (!valid) {
                finish(true, "Сеанс завершён. Войдите снова.");
                return;
            }
            if (updateActivity) {
                active_ = false;
                touched_.restart();
            }
            checked_.restart();
        } catch (const std::exception&) {
            finish(true, "Не удалось проверить доступ. Войдите снова.");
        }
    }

    void finish(bool switchUser, const QString& notice) {
        if (finished_) {
            return;
        }
        finished_ = true;
        switchUser_ = switchUser;
        notice_ = notice;
        watchdog_.stop();
        QList<QPointer<QWidget>> windows;
        for (auto* widget : QApplication::topLevelWidgets()) {
            if (widget->isVisible()) {
                windows.append(QPointer<QWidget>(widget));
            }
        }
        for (const auto& widget : windows) {
            if (auto* dialog = qobject_cast<QDialog*>(widget.data())) {
                dialog->done(QDialog::Rejected);
            } else if (widget) {
                widget->hide();
            }
        }
        loop_.quit();
    }
};
}

bool authenticate(StudentRepository& store, const QString& notice) {
    const auto action = store.needsSetup() ? AccountAction::Setup : AccountAction::Login;
    AccountDialog dialog(nullptr, store, action, notice);
    const int result = dialog.exec();
    if (result == AccountDialog::RetryLogin) {
        AccountDialog login(nullptr, store, AccountAction::Login, "Администратор уже создан. Войдите в свою учётную запись.");
        return login.exec() == QDialog::Accepted;
    }
    return result == QDialog::Accepted;
}

bool runSession(StudentRepository& store, QMainWindow& window, QString& notice) {
    Session session(store, window, notice);
    return session.run();
}

std::unique_ptr<QMainWindow> createAdminWindow(StudentRepository& store) {
    if (store.role() != "admin") {
        throw std::runtime_error("Только администратор может управлять доступом");
    }
    return std::make_unique<AdminWindow>(store);
}

std::unique_ptr<QMainWindow> createStudentWindow(StudentRepository& store) {
    if (store.role() != "student") {
        throw std::runtime_error("Личная успеваемость доступна только студенту");
    }
    return std::make_unique<StudentWindow>(store);
}
