#define main gradeForecastEntry
#include "main.cpp"
#undef main
#include "course_dialogs.h"
#include "course_report_dialog.h"
#include "student_repository.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QTimer>
#include <zip.h>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
const Student example{0, "DOCKER001", "Учебный студент", "АБ-521",
                      "Основы информационной безопасности", 4, 4, 90, 2};

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

QDialog& activeDialog() {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    require(dialog != nullptr, "Ожидаемое окно не открылось");
    return *dialog;
}

QPushButton& findButton(QDialog& dialog, const QString& text) {
    for (auto* button : dialog.findChildren<QPushButton*>()) {
        if (button->text() == text) {
            return *button;
        }
    }
    throw std::runtime_error("Ожидаемая кнопка отсутствует");
}

void pressButton(QWidget& widget, const QString& title) {
    for (auto* button : widget.findChildren<QPushButton*>()) {
        if (button->text() == title && button->isVisible() && button->isEnabled()) {
            button->click();
            QApplication::processEvents();
            return;
        }
    }
    throw std::runtime_error("Кнопка недоступна: " + title.toStdString());
}

void click(QDialog& dialog, const QString& text) {
    auto& button = findButton(dialog, text);
    require(button.isEnabled(), "Ожидаемая кнопка недоступна");
    button.click();
}

template<typename Action>
void whenDialogOpens(const Action& action) {
    QTimer::singleShot(0, [action] {
        try {
            action(activeDialog());
        } catch (const std::exception& error) {
            qFatal("%s", error.what());
        }
    });
}

CoursePlan loadPlan(StudentRepository& repository) {
    const auto plan = repository.coursePlan(example.subject, example.term);
    require(plan && plan->works.size() == 3 && plan->passPoints == 60,
            "План с тремя работами и порогом 60 отсутствует");
    return *plan;
}

void saveWindow(QWidget& dialog, const QString& fileName) {
    const auto output = qEnvironmentVariable("GF_CHECK_DIR");
    if (output.isEmpty()) {
        return;
    }
    QApplication::processEvents();
    require(dialog.grab().save(QDir(output).filePath(fileName)), "Не удалось сохранить снимок окна Qt");
}

void checkRoute(QDialog& dialog) {
    const auto* route = dialog.findChild<QTextEdit*>();
    require(route != nullptr && route->toPlainText().contains("Маршрут до зачёта") &&
                route->toPlainText().contains("набрать 30 из 40 баллов"),
            "Для достижения порога должна требоваться одна работа на 30 баллов");
}

QByteArray exportTsv(QDialog& dialog, const QString& path) {
    whenDialogOpens([path](QDialog& fileDialog) {
        auto* file = qobject_cast<QFileDialog*>(&fileDialog);
        require(file, "Не открылось окно сохранения TSV");
        file->selectFile(path);
        whenDialogOpens([](QDialog& notice) {
            auto* message = qobject_cast<QMessageBox*>(&notice);
            require(message && message->text() == "Отчёт сохранён.", "Программа не подтвердила запись TSV");
            message->accept();
        });
        require(QMetaObject::invokeMethod(file, "accept", Qt::DirectConnection),
                "Не удалось подтвердить путь к TSV");
    });
    click(dialog, "Выгрузить TSV");
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), "Файл TSV не создан");
    const auto outsiders = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup |
                           QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
    require((QFileInfo(path).permissions() & outsiders) == QFileDevice::Permissions(),
            "TSV доступен посторонней учётной записи");
    return file.readAll();
}

void checkPrivateFile(const QString& path, const QByteArray& contents, const char* name,
                      const std::function<void()>& send) {
    const auto secret = qgetenv("GF_TEST_PASSWORD");
    whenDialogOpens([path, secret](QDialog& fileDialog) {
        auto* file = qobject_cast<QFileDialog*>(&fileDialog);
        require(file, "Нет окна сохранения ZIP");
        file->selectFile(path);
        whenDialogOpens([secret](QDialog& passwords) {
            const auto fields = passwords.findChildren<QLineEdit*>();
            require(fields.size() == 2, "Ожидается подтверждение пароля ZIP");
            fields[0]->setText(QString::fromUtf8(secret));
            fields[1]->setText("Different");
            click(passwords, "Создать ZIP");
            require(passwords.isVisible(), "Принят несовпадающий пароль ZIP");
            fields[1]->setText(QString::fromUtf8(secret));
            whenDialogOpens([](QDialog& notice) {
                auto* message = qobject_cast<QMessageBox*>(&notice);
                require(message && message->text() == "Архив с паролем сохранён.", "Ошибка сохранения ZIP");
                message->accept();
            });
            click(passwords, "Создать ZIP");
        });
        require(QMetaObject::invokeMethod(file, "accept", Qt::DirectConnection), "Не принят путь ZIP");
    });
    send();
    QFile stored(path);
    require(stored.open(QIODevice::ReadOnly), "Нет архива");
    const auto binary = stored.readAll();
    require(!binary.contains(secret) && !binary.contains("DOCKER001"), "Открытые данные в архиве");
    require((stored.permissions() & (QFile::ReadGroup | QFile::ReadOther | QFile::WriteGroup | QFile::WriteOther)) == 0,
            "ZIP доступен другим пользователям");
    std::unique_ptr<zip_t, decltype(&zip_discard)> zip(zip_open(QFile::encodeName(path).constData(), ZIP_RDONLY, nullptr),
                                                       zip_discard);
    zip_stat_t info;
    zip_stat_init(&info);
    require(zip && zip_get_num_entries(zip.get(), 0) == 1 && zip_stat(zip.get(), name, 0, &info) == 0 &&
            info.encryption_method == ZIP_EM_AES_256, "Не применено шифрование ZIP AES-256");
    auto read = [&](const char* password) {
        auto* member = zip_fopen_encrypted(zip.get(), name, 0, password);
        if (!member) return QByteArray();
        QByteArray result(contents.size() + 1, Qt::Uninitialized);
        const auto size = zip_fread(member, result.data(), result.size());
        const int error = zip_fclose(member);
        if (size < 0 || error != 0) return QByteArray();
        result.resize(size);
        return result;
    };
    require(read(nullptr).isEmpty() && read("OtherPassword") != contents && read(secret.constData()) == contents,
            "Не пройдена проверка расшифровки ZIP");
}

void checkReport(StudentRepository& repository, QWidget& parent) {
    QTemporaryDir directory;
    require(directory.isValid(), "Не удалось создать временный каталог для TSV");
    const auto path = QDir(exportDirectory()).filePath("report.tsv");
    const auto outside = directory.filePath("outside.tsv");
    const auto denied = [](const QString& name, const QString& type) {
        try {
            checkedFile(name, type);
            return false;
        } catch (const std::runtime_error&) {
            return true;
        }
    };
    require(denied(outside, "tsv") && denied(directory.filePath("outside.csv"), "csv") &&
            denied(path, "csv"), "Принят неверный путь или расширение");
    const auto link = path + ".link.tsv";
    require(QFile::link(outside, link) && denied(link, "tsv") && QFile::remove(link),
            "Символьная ссылка не отклонена");
    std::cout << "Проверены каталог выгрузки, расширение и отказ для символьной ссылки.\n";
    bool checked = false;
    whenDialogOpens([path, &checked](QDialog& dialog) {
        const auto selectors = dialog.findChildren<QComboBox*>();
        auto* tabs = dialog.findChild<QTabWidget*>();
        auto* table = dialog.findChild<QTableWidget*>("studentReport");
        auto* works = dialog.findChild<QTableWidget*>("workReport");
        auto* candidates = dialog.findChild<QTableWidget*>("passCandidates");
        require(selectors.size() == 2 && tabs && table && works && candidates,
                "Элементы управления отчётом недоступны");
        const auto textInColumn = [table](int column) {
            const auto* item = table->item(0, column);
            require(item, "В таблице отсутствует ячейка отчёта");
            return item->text();
        };
        auto* groups = selectors[1];
        const auto wanted = groups->findText(QString::fromStdString(example.group));
        const auto other = groups->findText("АБ-522");
        require(wanted >= 0 && other >= 0, "В списке отчёта должны быть обе учебные группы");

        groups->setCurrentIndex(wanted);
        auto& save = findButton(dialog, "Выгрузить TSV");
        require(!save.isEnabled(), "Выгрузка доступна до построения отчёта");
        click(dialog, "Показать отчёт");
        require(table->rowCount() == 1 && textInColumn(0) == "DOCKER001" &&
                    textInColumn(2) == "30" && textInColumn(3) == "50,0" &&
                    textInColumn(4) == "70" && textInColumn(7).contains("набрать 30"),
                "Окно отчёта показывает неверную группу, прогноз или маршрут");

        saveWindow(dialog, "students.png");
        const auto contents = exportTsv(dialog, path);
        checkPrivateFile(path + ".zip", contents, "students.tsv", [&] { click(dialog, "ZIP с паролем"); });
        const QByteArray expected = "\tDOCKER001\tУчебный студент\t30\t50,0\t70\t0\tДостижим\t";
        require(contents.startsWith("\xef\xbb\xbf") && contents.contains(expected) &&
                    !contents.contains("DOCKER002"), "TSV содержит неверную кодировку или строки");
        tabs->setCurrentIndex(1);
        require(works->rowCount() == 3 && works->currentRow() == 2 &&
                    candidates->rowCount() == 1 && candidates->item(0, 0) && candidates->item(0, 3) &&
                    candidates->item(0, 0)->text() == "DOCKER001" &&
                    candidates->item(0, 3)->text().contains("30 из 40"),
                "Для зачёта должна быть выбрана практическая на 30 баллов");
        saveWindow(dialog, "works.png");
        works->setCurrentCell(1, 0);
        require(candidates->rowCount() == 0 && works->item(1, 6) && works->item(1, 6)->text() == "0,0",
                "Ноль должен учитываться в среднем за контрольную");
        const auto workTsv = exportTsv(dialog, path + ".works.tsv");
        checkPrivateFile(path + ".works.zip", workTsv, "works.tsv", [&] { click(dialog, "ZIP с паролем"); });
        std::cout << "Обе вкладки сохранены в ZIP AES-256. Пароль проверен, таблицы совпали.\n";
        require(workTsv.startsWith("\xef\xbb\xbf") && workTsv.contains("Практическая: оценка рисков") &&
                    workTsv.contains("\t40\t0\t1\t—\t1\n") && !workTsv.contains("DOCKER001") &&
                    !workTsv.contains("Учебный студент") && !workTsv.contains("DOCKER002"),
                "В сводке должны быть показатели работ без персональных строк");

        const auto output = qEnvironmentVariable("GF_CHECK_DIR");
        if (!output.isEmpty()) {
            const QDir folder(output);
            require(QFile::copy(path, folder.filePath("students.tsv")), "Не удалось сохранить TSV студентов для проверки");
            require(QFile::copy(path + ".works.tsv", folder.filePath("works.tsv")), "Не удалось сохранить TSV работ для проверки");
        }

        works->setCurrentCell(2, 0);
        groups->setCurrentIndex(other);
        require(table->rowCount() == 0 && works->rowCount() == 0 && candidates->rowCount() == 0 &&
                    !save.isEnabled(), "При смене группы остался старый отчёт");
        click(dialog, "Показать отчёт");
        require(works->rowCount() == 3 && candidates->rowCount() == 0, "Остались студенты другой группы");
        tabs->setCurrentIndex(0);
        require(table->rowCount() == 1 && textInColumn(0) == "DOCKER002" &&
                    textInColumn(3) == "—", "Строка другой группы или отсутствие прогноза не проверены");
        checked = true;
        click(dialog, "Закрыть");
    });
    showCourseGroupReport(&parent, repository);
    require(checked, "Проверка окна отчёта не завершилась");
}

void verifyJournal(StudentRepository& repository) {
    auto other = example;
    other.studentCode = "CHECK03";
    other.name = "Студент без риска";
    other.group = "АБ-523";
    other.grade = 5;
    other.attendance = 98;
    other.labs = 6;
    other.id = repository.add(other);

    MainWindow window(repository);
    window.show();
    QApplication::processEvents();
    auto* grid = window.findChild<QTableWidget*>();
    auto* code = window.findChild<QLineEdit*>();
    require(grid && code && grid->rowCount() == 3, "Нет учебных записей");
    for (int c = 0; c < grid->columnCount(); ++c) {
        require(grid->horizontalHeaderItem(c) &&
                !grid->horizontalHeaderItem(c)->text().contains("ID", Qt::CaseInsensitive),
                "В заголовке таблицы выведен идентификатор базы");
    }
    const auto push = [&window](const QString& name) {
        for (auto* b : window.findChildren<QPushButton*>()) {
            if (b->text() == name && b->isEnabled()) {
                b->click();
                QApplication::processEvents();
                return;
            }
        }
        throw std::runtime_error("Не найдена кнопка " + name.toStdString());
    };
    code->setText("DOCKER001");
    push("Найти");
    require(grid->rowCount() == 1 && grid->item(0, 0)->text() == "DOCKER001", "Ошибка поиска");
    code->setText("UNKNOWN");
    push("Найти");
    require(grid->rowCount() == 0, "Показана чужая запись");
    push("Показать всех");
    push("Сортировка: нет");
    require(grid->item(0, GradeColumn)->text() == "5", "Ошибка убывания");
    push("Оценка по убыванию");
    require(grid->item(0, GradeColumn)->text() == "4" && grid->item(2, GradeColumn)->text() == "5", "Ошибка возрастания");
    auto* header = grid->horizontalHeader();
    require(header->sectionsClickable(), "Заголовки столбцов недоступны");
    header->sectionClicked(AttendanceColumn);
    require(grid->item(0, AttendanceColumn)->text() == "98", "Нет сортировки по посещаемости");
    header->sectionClicked(AttendanceColumn);
    require(grid->item(0, AttendanceColumn)->text() == "90", "Не меняется порядок посещаемости");
    header->sectionClicked(GroupColumn);
    require(grid->item(0, GroupColumn)->text() == "АБ-523", "Не выбрана группа");
    header->sectionClicked(RiskColumn);
    require(grid->item(2, RiskColumn)->text() == "низкий", "Неверная сортировка по риску");
    header->sectionClicked(RiskColumn);
    header->sectionClicked(RiskColumn);
    require(!header->isSortIndicatorShown(), "Сброс сортировки");
    push("Только записи с риском");
    require(grid->rowCount() == 2, "Отбор по риску неверен");
    const auto summary = window.findChildren<QLabel*>("number");
    require(summary.size() == 4 && summary[0]->text() == "2" && summary[1]->text() == "4,0" &&
            summary[2]->text() == "90,0 %" && summary[3]->text() == "2",
            "Сводка не пересчитана после применения фильтра");
    push("Показать всех");
    require(grid->rowCount() == 3, "Сброс фильтров не восстановил журнал");

    code->setText("CHECK03");
    push("Найти");
    grid->selectRow(0);
    whenDialogOpens([](QDialog& form) {
        auto fields = form.findChildren<QSpinBox*>();
        require(!fields.isEmpty(), "Нет полей для редактирования");
        fields.last()->setValue(1);
        form.reject();
    });
    push("Изменить");
    require(repository.findById(other.id).value().labs == 6, "Отмена изменила запись");
    grid->selectRow(0);
    whenDialogOpens([](QDialog& form) {
        auto* msg = qobject_cast<QMessageBox*>(&form);
        require(msg && msg->button(QMessageBox::No), "Нет подтверждения удаления");
        msg->button(QMessageBox::No)->click();
    });
    push("Удалить");
    require(repository.count() == 3, "Отмена удалила запись");

    const auto prev = QDir::currentPath();
    QTemporaryDir directory;
    require(directory.isValid() && QDir::setCurrent(directory.path()), "Нет каталога для теста файла");
    const auto denied = [] {
        try {
            riskFile::load();
            return false;
        } catch (const std::exception&) {
            return true;
        }
    };
    require(denied(), "Принят отсутствующий файл");
    const auto atRisk = reports::atRisk(repository.all());
    riskFile::save(atRisk, repository.login());
    require(riskFile::load(repository.login()).size() == 2, "Именной файл риска не открылся");
    bool separate = false;
    try {
        riskFile::load("limited");
    } catch (const std::exception&) {
        separate = true;
    }
    require(separate, "Пользователи получили общий файл риска");
    riskFile::save(atRisk);
    const auto rows = riskFile::load();
    require(rows.size() == 2 && rows[0].studentCode != rows[1].studentCode &&
            rows[0].studentCode != other.studentCode && rows[1].studentCode != other.studentCode &&
            repository.count() == 3, "Двоичный файл содержит неверные записи");
    QFile truncated("students_at_risk.dat");
    require(truncated.resize(6) && denied(), "Принят неполный файл");
    riskFile::save({});
    require(riskFile::load().empty(), "Ошибка чтения пустой выборки");
    require(QDir::setCurrent(prev), "Не удалось восстановить рабочую папку");

    require(repository.remove(other, {}), "Не удалось убрать временный пример");
    push("Показать всех");
    require(grid->rowCount() == 2, "В журнале должны остаться две записи");
    window.resize(1250, 625);
    QApplication::processEvents();

    QAction* quit = nullptr;
    for (auto* action : window.findChildren<QAction*>()) {
        if (action->text() == "Выход") {
            quit = action;
        }
    }
    require(quit && quit->isEnabled(), "Нет команды выхода из журнала");
    QString notice;
    QTimer::singleShot(0, [&window, quit] {
        saveWindow(window, "journal.png");
        quit->trigger();
    });
    require(!runSession(repository, window, notice), "Выход вернул в окно входа");
    require(!window.isVisible(), "Команда выхода не закрыла журнал");
    std::cout << "Команда выхода из меню закрыла окно журнала.\n";
    std::cout << "Проверены поиск, сортировка в обе стороны, фильтр, отмена правки и удаления, отбор и чтение файла риска, обработка отсутствующего и повреждённого файла.\n";
}

template<class Action>
void expectDenied(Action action, const char* message) {
    try {
        action();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error(message);
}

void setupAccounts(StudentRepository& admin, const std::string& password) {
    require(admin.needsSetup() && admin.bootstrapAdmin("setup_admin", password), "Создание администратора");
    require(!admin.needsSetup() && !admin.bootstrapAdmin("second_admin", password), "Повторная регистрация администратора");
    require(admin.signIn("setup_admin", password) && admin.role() == "admin", "Вход администратора");
    auto panel = createAdminWindow(admin);
    panel->show();
    QApplication::processEvents();
    whenDialogOpens([&](QDialog& form) {
        const auto fields = form.findChildren<QLineEdit*>(QString(), Qt::FindDirectChildrenOnly);
        require(fields.size() == 4, "Структура формы пользователя");
        fields[0]->setText("tester");
        saveWindow(form, "new_teacher.png");
        fields[1]->setText(QString::fromStdString(password));
        fields[2]->setText(QString::fromStdString(password));
        click(form, "Создать пользователя");
    });
    pressButton(*panel, "Создать пользователя");
    require(admin.users().size() == 2, "Учётная запись преподавателя не сохранилась");
    auto* tabs = panel->findChild<QTabWidget*>();
    require(tabs && tabs->count() == 3, "Не найдены вкладки администратора");
    tabs->setCurrentIndex(1);
    whenDialogOpens([](QDialog& form) {
        const auto fields = form.findChildren<QLineEdit*>(QString(), Qt::FindDirectChildrenOnly);
        auto* term = form.findChild<QSpinBox*>();
        require(fields.size() == 2 && term, "Структура формы назначения");
        fields[0]->setText(QString::fromStdString(example.subject));
        term->setValue(example.term);
        fields[1]->setText(QString::fromStdString(example.group));
        saveWindow(form, "assign.png");
        click(form, "Назначить");
    });
    pressButton(*panel, "Назначить группу");
    require(admin.assignments().size() == 1, "Назначение группы не сохранилось");
    panel.reset();
    admin.addUser("limited", password, "teacher");
    for (const auto& group : {"АБ-522", "АБ-523"}) {
        admin.assignGroup("tester", example.subject, example.term, group);
    }
    admin.assignGroup("limited", example.subject, example.term, "АБ-522");
    expectDenied([&] { admin.setEnabled("setup_admin", false); }, "Допущено отключение администратора");
    expectDenied([&] { admin.addUser("unknown", password, "student", "ABSENT"); }, "Несуществующий студент");
    expectDenied([&] { admin.addUser("another", password, "admin"); }, "Создан второй администратор");
    admin.signOut();
}

void checkAccounts(StudentRepository& teacher, const std::string& password) {
    StudentRepository admin("sql/queries");
    require(admin.all().empty() && admin.coursePlans().empty(), "Открыт доступ до входа");
    require(admin.signIn("setup_admin", password), "Повторный вход администратора");
    require(admin.all().empty() && admin.coursePlans().empty(), "Администратор получил учебный журнал");
    expectDenied([&] { admin.add(example); }, "Администратор записал оценку");
    expectDenied([&] { teacher.users(); }, "Преподаватель читает список аккаунтов");
    expectDenied([&] { teacher.audit(); }, "Преподаватель читает аудит");
    const auto plan = loadPlan(teacher);
    const auto student = teacher.byStudentCode(example.studentCode).at(0);
    const auto original = teacher.workScores(student.id);
    auto edited = original;
    edited[plan.works[0].id] = 31;
    teacher.saveWorkScores(student.id, plan, edited, original);
    teacher.saveWorkScores(student.id, plan, original, edited);
    bool audited = false;
    for (const auto& event : admin.audit()) {
        if (event.login == "tester" && event.object.find(example.studentCode) != std::string::npos &&
            event.before == "31" && event.after == "30") {
            audited = true;
        }
        require((event.action + event.object + event.before + event.after).find(password) == std::string::npos,
                "В журнал попал пароль");
    }
    require(audited && teacher.workScores(student.id) == original, "Не найдены прежний и новый балл");
    StudentRepository actor("sql/queries");
    require(actor.signIn("limited", password) && actor.assignments().size() == 1, "Назначение группы");
    require(actor.count() == 1 && actor.all().at(0).studentCode == "DOCKER002" &&
            actor.byStudentCode(example.studentCode).empty() && actor.workScores(student.id).empty(),
            "У преподавателя видны результаты чужой группы");
    auto outsider = example;
    outsider.studentCode = "OTHER";
    expectDenied([&] { actor.add(outsider); }, "Запись вне назначения");
    expectDenied([&] { actor.saveWorkScores(student.id, plan, edited, original); }, "Изменение чужой оценки");
    QTemporaryDir directory;
    require(directory.isValid(), "Нет временного каталога для CSV");
    const auto single = std::filesystem::path(directory.filePath("one.csv").toStdString());
    const auto empty = std::filesystem::path(directory.filePath("empty.csv").toStdString());
    require(actor.createBackup(single) == 1, "Выгрузка включает чужие группы");
    {
        std::ifstream input(single);
        std::string header;
        require(static_cast<bool>(std::getline(input, header)), "Не прочитан заголовок CSV");
        std::ofstream output(empty);
        output << header << '\n';
    }
    expectDenied([&] { teacher.restoreBackup(empty); }, "Принят пустой CSV");
    require(teacher.count() == 2, "Пустой CSV затронул журнал");
    require(teacher.restoreBackup(single) == 1 && teacher.count() == 2 &&
            teacher.workScores(student.id) == original && actor.count() == 1,
            "Импорт одной группы затронул баллы другой");
    std::cout << "Пустой CSV отклонён, восстановление одной группы не изменило оценки другой.\n";
    MainWindow limitedJournal(actor);
    QString notice;
    QTimer::singleShot(0, [&admin] {
        admin.revokeGroup("limited", example.subject, example.term, "АБ-522");
    });
    require(runSession(actor, limitedJournal, notice) && !limitedJournal.isVisible() && !notice.isEmpty(),
            "После отзыва назначения открытый журнал остался на экране");
    std::cout << "После отзыва назначения Qt закрыл открытый журнал преподавателя.\n";
    require(!actor.sessionActive() && !actor.touchSession() && actor.all().empty(), "Отзыв не завершил сеанс");
    admin.assignGroup("limited", example.subject, example.term, "АБ-522");
    require(actor.signIn("pupil", password) && actor.role() == "student", "Вход студента");
    require(actor.count() == 1 && actor.byStudentCode("DOCKER002").empty() &&
            actor.workScores(student.id) == original, "Изоляция студента");
    expectDenied([&] { actor.users(); }, "Студент читает пользователей");
    expectDenied([&] { actor.journalCsv(); }, "Студент выгрузил журнал");
    expectDenied([&] { actor.addUser("wrong", password, "teacher"); }, "Студент создал преподавателя");
    expectDenied([&] { actor.saveWorkScores(student.id, plan, edited, original); }, "Студент изменил балл");
    expectDenied([&] { actor.remove(student, original); }, "Студент удалил запись");
    require(teacher.workScores(student.id) == original, "После отказов изменились результаты");

    auto window = createStudentWindow(actor);
    window->show();
    QApplication::processEvents();
    auto* grades = window->findChild<QTableWidget*>("myGrades");
    require(grades && grades->rowCount() == 1, "В окне студента неверное число строк");
    const auto summary = window->findChildren<QLabel*>("number");
    require(summary.size() == 4 && summary[0]->text().startsWith("30 ") &&
            summary[1]->text() == "50,0" && summary[2]->text() == "60" && summary[3]->text() == "70",
            "Показатели студента не согласованы с прогнозом");
    QTimer::singleShot(0, [&window] {
        saveWindow(*window, "my_grades.png");
        window->close();
    });
    require(!runSession(actor, *window, notice), "Выход студента");
    whenDialogOpens([](QDialog& form) {
        auto* table = form.findChild<QTableWidget*>();
        require(table && table->rowCount() == 3 && table->item(0, 4)->text() == "30" &&
                table->item(1, 4)->text() == "0" && table->item(2, 4)->text() == "Не оценена" &&
                form.findChildren<QSpinBox*>().empty() && form.findChildren<QCheckBox*>().empty(),
                "Окно студента допускает правку или показывает неверные баллы");
        checkRoute(form);
        saveWindow(form, "student.png");
        click(form, "Закрыть");
    });
    showCourseProgress(window.get(), actor, student, plan);
    window.reset();
    auto management = createAdminWindow(admin);
    management->show();
    management->resize(1160, 620);
    QApplication::processEvents();
    auto* tabs = management->findChild<QTabWidget*>();
    require(tabs && tabs->count() == 3 && management->findChild<QTableWidget*>("users")->rowCount() == 4,
            "Состав панели администратора");
    QTimer::singleShot(0, [&management, tabs] {
        saveWindow(*management, "admin.png");
        tabs->setCurrentIndex(1);
        saveWindow(*management, "assignments.png");
        tabs->setCurrentIndex(2);
        auto* audit = management->findChild<QTableWidget*>("audit");
        for (int i = 0; i < audit->rowCount(); ++i) {
            if (audit->item(i, 3)->text().contains("DOCKER001") && audit->item(i, 2)->text().contains("балл")) {
                audit->setCurrentCell(i, 2);
                audit->scrollToItem(audit->item(i, 2), QAbstractItemView::PositionAtCenter);
                break;
            }
        }
        saveWindow(*management, "audit.png");
        management->close();
    });
    require(!runSession(admin, *management, notice), "Выход администратора");
    require(management->findChild<QTableWidget*>("audit")->rowCount() > 0, "История изменений пуста");
    management.reset();
    const auto changed = password + "_new";
    StudentRepository otherSession("sql/queries");
    require(otherSession.signIn("pupil", password), "Второй вход студента");
    require(!actor.changePassword("NotCurrent", changed) && actor.changePassword(password, changed),
            "Смена пароля без проверки старого");
    require(!otherSession.sessionActive() && actor.sessionActive(), "Проверка отзыва после смены пароля");
    actor.signOut();
    require(!actor.signIn("pupil", password) && actor.signIn("pupil", changed), "Старый пароль сохранил доступ");
    admin.setEnabled("pupil", false);
    expectDenied([&] { admin.setEnabled("pupil", true, true); }, "Устаревшая разблокировка включила аккаунт");
    require(!actor.touchSession() && !actor.signIn("pupil", changed), "Отключённый пользователь сохранил доступ");
    admin.setEnabled("pupil", true);
    for (int n = 0; n < 5; ++n) {
        require(!actor.signIn("pupil", "Incorrect"), "Неверный пароль принят");
    }
    require(!otherSession.signIn("pupil", changed), "Блокировка не действует на другом подключении");
    admin.setEnabled("pupil", true, true);
    require(actor.signIn("pupil", changed) && actor.changePassword(changed, password), "Разблокировка");
    actor.signOut();
    admin.signOut();
    std::cout << "Проверены роли, изоляция групп и студентов, аудит смены баллов, отзыв прав, смена пароля и блокировка.\n";
}

void seed(StudentRepository& repository, QWidget& parent) {
    require(repository.count() == 0 && repository.coursePlans().empty(),
            "Для заполнения нужна пустая тестовая база");
    whenDialogOpens([](QDialog& dialog) {
        click(dialog, "Заполнить пример");
        saveWindow(dialog, "plan.png");
        click(dialog, "Сохранить план");
    });
    createCoursePlanFor(&parent, repository, example);
    const auto plan = loadPlan(repository);

    MainWindow journal(repository);
    journal.show();
    QApplication::processEvents();
    whenDialogOpens([](QDialog& dialog) {
        const auto fields = dialog.findChildren<QLineEdit*>(QString(), Qt::FindDirectChildrenOnly);
        const auto numbers = dialog.findChildren<QSpinBox*>();
        require(fields.size() == 2 && numbers.size() == 3, "Структура формы записи");
        fields[0]->setText(QString::fromStdString(example.studentCode));
        fields[1]->setText(QString::fromStdString(example.name));
        numbers[0]->setValue(example.grade);
        numbers[1]->setValue(example.attendance);
        numbers[2]->setValue(example.labs);
        saveWindow(dialog, "new_record.png");
        click(dialog, "Сохранить");
    });
    pressButton(journal, "Добавить");
    const auto id = repository.byStudentCode(example.studentCode).at(0).id;
    journal.close();
    const auto student = repository.findById(id);
    require(student.has_value(), "Новая учебная запись не появилась");
    whenDialogOpens([](QDialog& dialog) {
        const auto marks = dialog.findChildren<QCheckBox*>();
        const auto fields = dialog.findChildren<QSpinBox*>();
        require(marks.size() == 3 && fields.size() == 3, "Ожидалось три поля ввода баллов");
        marks[0]->setChecked(true);
        fields[0]->setValue(30);
        marks[1]->setChecked(true);
        checkRoute(dialog);
        saveWindow(dialog, "forecast.png");
        click(dialog, "Сохранить баллы");
    });
    showCourseProgress(&parent, repository, *student, plan);
    const WorkScores expected{{plan.works[0].id, 30}, {plan.works[1].id, 0}};
    require(repository.workScores(id) == expected, "Сохранение баллов в PostgreSQL завершилось неверно");
    auto other = example;
    other.studentCode = "DOCKER002";
    other.name = "Студент другой группы";
    other.group = "АБ-522";
    repository.add(other);
    verifyJournal(repository);
    checkReport(repository, parent);
    std::cout << "План, записи и баллы сохранены. Окно отчёта и TSV проверены.\n";
}

void verify(StudentRepository& repository, QWidget& parent) {
    const auto plan = loadPlan(repository);
    const auto records = repository.byStudentCode(example.studentCode);
    require(records.size() == 1, "После перезапуска не найдена учебная запись");
    const auto scores = repository.workScores(records.front().id);
    const WorkScores expected{{plan.works[0].id, 30}, {plan.works[1].id, 0}};
    require(scores == expected, "После перезапуска изменились баллы или отсутствующая оценка");

    const auto result = analyzeCourse(plan, scores, "2026-12-18");
    require(result.forecastPoints && std::abs(*result.forecastPoints - 50.0) < 0.0001 &&
                result.onTimeCeiling == 70 && result.steps.size() == 1 &&
                result.steps.front().points == 30, "Прогноз после перезапуска неверен");

    bool reopened = false;
    whenDialogOpens([&reopened](QDialog& dialog) {
        const auto marks = dialog.findChildren<QCheckBox*>();
        const auto fields = dialog.findChildren<QSpinBox*>();
        require(marks.size() == 3 && fields.size() == 3 &&
                    marks[0]->isChecked() && fields[0]->value() == 30 &&
                    marks[1]->isChecked() && fields[1]->value() == 0 && !marks[2]->isChecked(),
                "Окно результатов не загрузило сохранённые значения");
        checkRoute(dialog);
        saveWindow(dialog, "forecast.png");
        reopened = true;
        click(dialog, "Закрыть");
    });
    showCourseProgress(&parent, repository, records.front(), plan);
    require(reopened, "Не удалось открыть сохранённые результаты");

    checkReport(repository, parent);

    QTemporaryDir directory;
    require(directory.isValid(), "Не удалось создать временный каталог для CSV");
    const auto csv = std::filesystem::path(directory.filePath("journal.csv").toStdString());
    require(repository.createBackup(csv) == 2, "В CSV должны быть две учебные записи");
    QFile reference(QString::fromStdString(csv.string()));
    require(reference.open(QIODevice::ReadOnly), "Не прочитана копия журнала");
    const auto bytes = reference.readAll();
    require(QByteArray::fromStdString(repository.journalCsv()) == bytes, "Состав выгрузки журнала изменился");
    MainWindow teacher(repository);
    teacher.show();
    const auto exportMenu = [&](const QString& name) {
        for (auto* action : teacher.findChildren<QAction*>()) {
            if (action->text() == name) {
                action->trigger();
                return;
            }
        }
        throw std::runtime_error("Не найдена защищённая выгрузка в меню");
    };
    const QDir output(exportDirectory());
    checkPrivateFile(output.filePath("journal.zip"), bytes, "journal.csv",
                     [&] { exportMenu("Сохранить журнал в ZIP с паролем"); });
    const auto summary = reports::groupSummaryTsv(reports::groupReport(repository.all()));
    checkPrivateFile(output.filePath("groups.zip"), QByteArray::fromStdString(summary), "groups.tsv",
                     [&] { exportMenu("Сводка в ZIP с паролем"); });
    teacher.close();
    std::cout << "Журнал CSV и сводка групп TSV в ZIP AES-256 проверены.\n";
    bool protectedScores = false;
    try {
        repository.restoreBackup(csv);
    } catch (const std::exception& error) {
        protectedScores = std::string(error.what()).find("CSV не содержит баллов") != std::string::npos;
    }
    require(protectedScores && repository.workScores(records.front().id) == expected,
            "Восстановление из CSV должно сохранить выставленные баллы");
    std::cout << "После перезапуска: 30, 0 и не оценена. Прогноз 50, для зачёта нужна работа на 30 баллов. Повторный отчёт и TSV проверены.\n";
}
}

int main(int argc, char* argv[]) {
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    ui::apply(app);
    app.setQuitOnLastWindowClosed(false);
    try {
        require(argc == 2, "Укажите seed или verify");
        const std::string mode = argv[1];
        require(mode == "seed" || mode == "verify", "Неизвестный режим проверки");
        QTimer::singleShot(90000, [] { qFatal("Окно проверки не завершило операцию"); });
        StudentRepository repository("sql/queries");
        QWidget parent;
        const auto password = qgetenv("GF_TEST_PASSWORD").toStdString();
        require(!password.empty(), "Нет временного пароля проверки");
        if (mode == "seed") {
            setupAccounts(repository, password);
            whenDialogOpens([&password](QDialog& form) {
                auto fields = form.findChildren<QLineEdit*>(QString(), Qt::FindDirectChildrenOnly);
                require(fields.size() == 2, "Ожидаются логин и пароль");
                fields.front()->setText("tester");
                saveWindow(form, "login.png");
                fields.last()->setText(QString::fromStdString(password));
                click(form, "Войти");
            });
            require(authenticate(repository, {}) && repository.role() == "teacher", "Вход преподавателя");
            seed(repository, parent);
            require(repository.signIn("setup_admin", password), "Повторный вход администратора");
            repository.addUser("pupil", password, "student", example.studentCode);
        } else {
            require(!repository.needsSetup() && repository.signIn("tester", password), "Учётные записи не сохранились");
            verify(repository, parent);
            checkAccounts(repository, password);
        }
        repository.signOut();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Проверка Docker: " << error.what() << '\n';
        return 1;
    }
}
