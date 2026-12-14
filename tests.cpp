#include "auth.h"
#include "reports.h"
#include "student_repository.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto timestamp = std::chrono::high_resolution_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
                ("grade_forecast_checks_" + std::to_string(timestamp));
        std::filesystem::create_directories(path_);
    }

    ~TemporaryDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const {
        return path_;
    }

private:
    std::filesystem::path path_;
};

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template<class Action>
void requireThrows(Action action, const char* message) {
    try {
        action();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error(message);
}

Student sample() {
    return Student{0, "ST001", "Иванов Иван", "АБ-521", "Основы ИБ", 2, 4, 85, 6};
}

void checkValidation() {
    StudentRepository::validate(sample());

    auto invalidStudent = sample();
    invalidStudent.attendance = 101;
    requireThrows([&] { StudentRepository::validate(invalidStudent); },
                  "Посещаемость вне шкалы должна отклоняться");

    invalidStudent = sample();
    invalidStudent.name = std::string("\xc0\xaf", 2);
    requireThrows([&] { StudentRepository::validate(invalidStudent); },
                  "Некорректный UTF-8 должен отклоняться");

    invalidStudent = sample();
    invalidStudent.studentCode = "код_01";
    requireThrows([&] { StudentRepository::validate(invalidStudent); },
                  "Код студента должен содержать только разрешенные ASCII-символы");
}

void checkRiskAndReports() {
    auto highRiskStudent = sample();
    highRiskStudent.grade = 2;
    highRiskStudent.attendance = 50;
    highRiskStudent.labs = 1;
    require(reports::assessRisk(highRiskStudent).level == "высокий",
            "Совокупные признаки должны определять высокий риск");

    auto mediumRiskStudent = sample();
    mediumRiskStudent.grade = 3;
    mediumRiskStudent.attendance = 70;
    require(reports::assessRisk(mediumRiskStudent).level == "средний",
            "Промежуточные признаки должны определять средний риск");

    auto students = std::vector<Student>{sample(), highRiskStudent};
    reports::sortByGrade(students, true);
    require(students.front().grade >= students.back().grade,
            "Сортировка по убыванию должна учитывать оценку");
    reports::sortByGrade(students, false);
    require(students.front().grade <= students.back().grade,
            "Сортировка по возрастанию должна учитывать оценку");

    const auto summaries = reports::groupReport({sample(), highRiskStudent});
    require(summaries.size() == 1 && summaries[0].records == 2 &&
                summaries[0].averageGrade == 3.0 && summaries[0].atRiskCount == 1,
            "Сводка должна считать средний балл и риск");

    auto laterTermStudent = sample();
    laterTermStudent.term = 4;
    laterTermStudent.grade = 3;
    const auto forecast = reports::forecastText({sample(), laterTermStudent}, "ST001");
    require(forecast.find("ST001") != std::string::npos &&
                forecast.find("2.50") != std::string::npos,
            "Прогноз должен использовать фактические номера семестров");
}

void checkAuthentication() {
    require(validLoginFormat("User_01") && !validLoginFormat("aa") && !validLoginFormat("abc def") &&
            !validLoginFormat(std::string(33, 'a')), "Ограничения логина не соблюдены");
    require(!validPasswordFormat("        ") && validPasswordFormat("one word") &&
            validPasswordFormat("Valid123") && !validPasswordFormat("short") &&
            !validPasswordFormat("Password\n") && validPasswordFormat(std::string(128, '!')) &&
            !validPasswordFormat(std::string(129, '!')), "Ограничения пароля не соблюдены");
}

void checkExport(const std::filesystem::path& folder) {
    auto highRiskStudent = sample();
    highRiskStudent.grade = 2;
    highRiskStudent.attendance = 50;
    highRiskStudent.labs = 1;

    const auto reportPath = folder / "report.tsv";
    reports::saveText(reports::groupReport({sample(), highRiskStudent}), reportPath);
    require(std::filesystem::file_size(reportPath) > 20,
            "Экспорт сводки должен создавать непустой TSV-файл");

    const auto backupPath = folder / "students.csv";
    reports::saveStudentsCsv({sample()}, backupPath);
    std::ifstream backup(backupPath, std::ios::binary);
    const std::string contents((std::istreambuf_iterator<char>(backup)), std::istreambuf_iterator<char>());
    require(contents.find("student_code,name,student_group,subject,term,grade,attendance,labs") == 0,
            "CSV-экспорт должен использовать заголовок, ожидаемый PostgreSQL");
}

std::string testPassword() {
    const char* secret = std::getenv("GF_TEST_PASSWORD");
    if (!secret || !validPasswordFormat(secret)) {
        throw std::runtime_error("Используйте сценарий проверки во временной базе");
    }
    return secret;
}

void prepareEditors(StudentRepository& repository, const std::string& subject, int term) {
    require(repository.signIn("setup_admin", testPassword()), "Не удалось открыть тестовый сеанс администратора");
    repository.assignGroup("tester", subject, term, "АБ-521");
    require(repository.signIn("tester", testPassword()), "Не удалось открыть сеанс преподавателя");
}

void checkDatabaseParameters(const std::filesystem::path& queryDirectory) {
    StudentRepository repository(queryDirectory);
    auto student = sample();
    const auto timestamp = std::chrono::high_resolution_clock::now().time_since_epoch().count();
    student.studentCode = "SEC" + std::to_string(timestamp);
    student.name = "О'Коннор Иван";
    student.group = "АБ-521";

    prepareEditors(repository, student.subject, student.term);
    const int id = repository.add(student);
    try {
        const auto savedStudent = repository.findById(id);
        require(savedStudent.has_value() && savedStudent->name == student.name &&
                    savedStudent->group == student.group,
                "SQL-подобный текст должен сохраниться как обычные значения полей");

        const auto searchedStudents = repository.byStudentCode(student.studentCode);
        require(searchedStudents.size() == 1 && searchedStudents[0].id == id,
                "Поиск по коду должен возвращать только совпавшую запись");

        auto duplicate = student;
        duplicate.grade = 2;
        requireThrows([&] { repository.add(duplicate); },
                      "Повторное добавление должно отклоняться");
        const auto unchanged = repository.findById(id);
        require(unchanged && unchanged->grade == student.grade,
                "Попытка повторного добавления не должна менять оценку");

        StudentRepository secondEditor(queryDirectory);
        require(secondEditor.signIn("tester", testPassword()), "Вход второго преподавателя");
        const auto opened = secondEditor.findById(id);
        require(opened.has_value(), "Второе окно должно получить исходную запись");
        require(repository.update(*savedStudent, *savedStudent), "Сохранение записи без правок");
        auto corrected = *savedStudent;
        corrected.grade = 5;
        require(repository.update(*savedStudent, corrected), "Первое окно должно сохранить новую оценку");
        auto stale = *opened;
        stale.attendance = 90;
        requireThrows([&] { secondEditor.update(*opened, stale); },
                      "Второе окно не должно перезаписать исправленную оценку");
        const auto current = secondEditor.findById(id);
        require(current && current->grade == 5 && current->attendance == student.attendance,
                "После конфликта запись должна содержать только первую правку");
        stale = *current;
        stale.attendance = 90;
        require(secondEditor.update(*current, stale), "После повторного открытия правку можно сохранить");
        requireThrows([&] { repository.remove(*current, {}); },
                      "Нельзя подтвердить удаление по устаревшей версии записи");
        require(repository.remove(stale, {}), "Тестовую запись должно быть возможно удалить");
    } catch (...) {
        const auto remaining = repository.findById(id);
        if (remaining && remaining->studentCode == student.studentCode && repository.workScores(id).empty()) {
            repository.remove(*remaining, {});
        }
        throw;
    }
}

void checkPlanConflicts(const std::filesystem::path& queryDirectory) {
    StudentRepository firstEditor(queryDirectory);
    StudentRepository secondEditor(queryDirectory);
    const auto timestamp = std::chrono::high_resolution_clock::now().time_since_epoch().count();
    const auto suffix = std::to_string(timestamp);
    CoursePlan plan{"Проверка правок " + suffix, 2, 10, {{0, "Контрольная", 20, {}, true}}};
    prepareEditors(firstEditor, plan.subject, plan.term);
    require(secondEditor.signIn("tester", testPassword()), "Не удалось войти во втором окне");
    firstEditor.createCoursePlan(plan);
    const auto original = firstEditor.coursePlan(plan.subject, plan.term);
    const auto opened = secondEditor.coursePlan(plan.subject, plan.term);
    require(original && opened && original->works.size() == 1 && opened->works.size() == 1,
            "Оба окна должны загрузить план");

    firstEditor.updateCoursePlan(plan, *original);
    const auto unchanged = secondEditor.coursePlan(plan.subject, plan.term);
    require(unchanged && unchanged->works.size() == 1 && unchanged->works[0].id == original->works[0].id,
            "Сохранение без правок не должно пересоздавать работы");
    plan.passPoints = 15;
    firstEditor.updateCoursePlan(plan, *original);
    auto stale = *opened;
    stale.works[0].name = "Новая работа";
    requireThrows([&] { secondEditor.updateCoursePlan(stale, *opened); },
                  "Правка по устаревшему плану должна быть отклонена");
    const auto current = secondEditor.coursePlan(plan.subject, plan.term);
    require(current && current->passPoints == 15 && current->works.size() == 1 &&
                current->works[0].name == "Контрольная", "После конфликта должна остаться первая правка");

    auto student = sample();
    student.studentCode = "EDIT" + suffix;
    student.subject = plan.subject;
    student.id = firstEditor.add(student);
    const auto before = secondEditor.workScores(student.id);
    const WorkScores saved{{current->works[0].id, 0}};
    firstEditor.saveWorkScores(student.id, *current, saved, before);
    plan.passPoints = 12;
    requireThrows([&] { secondEditor.updateCoursePlan(plan, *current); },
                  "Выставленный ноль блокирует правку плана");
    requireThrows([&] { secondEditor.saveWorkScores(student.id, *current, before, before); },
                  "Сохранение старой формы не должно стирать чужие баллы");
    requireThrows([&] { secondEditor.remove(student, before); },
                  "Новые баллы должны отменять удаление по старому подтверждению");
    require(secondEditor.workScores(student.id) == saved, "При отказе нужно сохранить выставленный ноль");
    require(firstEditor.remove(student, saved), "Не удалось удалить тестовую учебную запись");
}

void runUnitChecks() {
    const TemporaryDirectory temporaryDirectory;
    const auto& folder = temporaryDirectory.path();

    checkValidation();
    checkRiskAndReports();
    checkAuthentication();
    checkExport(folder);
}

}

int main(int argc, char* argv[]) {
    try {
        runUnitChecks();
        const std::string mode = argc == 3 ? argv[1] : "";
        if (mode == "--postgres-isolated") {
            checkDatabaseParameters(argv[2]);
            checkPlanConflicts(argv[2]);
        }
        std::cout << "Проверки пройдены.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Проверка не пройдена: " << error.what() << '\n';
        return 1;
    }
}
