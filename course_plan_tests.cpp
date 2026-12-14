#include "course_plan.h"
#include "reports.h"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template<typename Action>
void requireInvalid(const Action& action, const char* message) {
    try {
        action();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error(message);
}

void checkSemesterForecast() {
    const Student first{1, "ST01", "Учебный студент", "АБ-521", "Сети", 2, 4, 90, 3};
    auto otherSubject = first;
    otherSubject.subject = "Криптография";
    otherSubject.grade = 5;
    auto otherStudent = first;
    otherStudent.studentCode = "ST02";
    otherStudent.term = 3;
    const auto oneTerm = reports::forecastText({first, otherSubject, otherStudent}, first.studentCode);
    require(oneTerm.find("4.50") != std::string::npos &&
            oneTerm.find("за два семестра") != std::string::npos &&
            oneTerm.find("Прогноз на") == std::string::npos,
            "Две дисциплины в одном семестре не дают тренда");

    auto next = first;
    next.term = 4;
    next.grade = 3;
    const auto falling = reports::forecastText({next, first}, first.studentCode);
    require(falling.find("снижается на 0.50") != std::string::npos &&
            falling.find("Прогноз на 5-й семестр — 2.50") != std::string::npos,
            "Изменение среднего балла должно учитывать пропущенный семестр");

    next.term = 12;
    next.grade = 5;
    const auto finalTerm = reports::forecastText({first, next}, first.studentCode);
    require(finalTerm.find("растёт на 0.10") != std::string::npos &&
            finalTerm.find("12-й семестр завершает") != std::string::npos &&
            finalTerm.find("Прогноз на") == std::string::npos,
            "После 12-го семестра показывается только наблюдаемый тренд");
}

void checkAnalysis() {
    CoursePlan plan{"Сетевая безопасность", 4, 60, {
        {1, "Лабораторная № 1", 20, "2026-12-10", true},
        {2, "Лабораторная № 2", 15, "2026-12-18", true},
        {3, "Анализ журнала", 25, "2026-12-21", false},
        {4, "Модель угроз", 40, "", false}
    }};
    const std::string today = "2026-12-18";
    const CoursePlan extra{"Практикум", 1, 30, {
        {1, "Обязательная", 10, "2026-12-10", true},
        {2, "Старый вариант", 20, "2026-12-12", false},
        {3, "Новый вариант", 20, "2026-12-19", false}
    }};
    const auto route = analyzeCourse(extra, {}, today);
    require(route.steps.size() == 2 && route.steps[0].overdue && route.steps[1].workId == 3,
            "При равных максимумах предпочтительна работа без продления");
    const auto empty = analyzeCourse(plan, {}, today);
    require(!empty.forecastPoints, "Без данных прогноз отсутствует");
    require(empty.status == CourseStatus::NeedsExtension, "Просроченная обязательная работа");
    require(empty.overdueWorks == 1 && empty.requiredPending == 2, "Срок сегодня ещё действует");

    const auto partial = analyzeCourse(plan, {{1, 16}}, today);
    require(partial.status == CourseStatus::Reachable, "Порог достижим");
    require(partial.earnedPoints == 16 && partial.onTimeCeiling == 96 && partial.totalPoints == 100,
            "Факт и верхняя граница");
    require(partial.forecastPoints && std::abs(*partial.forecastPoints - 80.0) < 0.0001,
            "Доля баллов рассчитывается по оценённым работам");
    require(partial.steps.size() == 2 && partial.steps[0].workId == 2 && partial.steps[0].points == 15 &&
            partial.steps[1].workId == 4 && partial.steps[1].points == 29,
            "Минимальный набор работ и недостающие баллы");

    const auto missing = analyzeCourse(plan, {{1, 20}, {3, 25}, {4, 40}}, today);
    require(missing.status == CourseStatus::Reachable && missing.steps.size() == 1 &&
            missing.steps[0].workId == 2 && missing.steps[0].points == 0,
            "Обязательная работа нужна и при набранном пороге");
    const auto zero = analyzeCourse(plan, {{1, 20}, {2, 0}, {3, 25}, {4, 40}}, today);
    require(zero.status == CourseStatus::Passed && zero.assessedWorks == 4 &&
            zero.requiredPending == 0 && zero.steps.empty(), "Нулевой результат считается выставленным");

    const auto unreachable = analyzeCourse(plan, {{1, 0}, {2, 0}, {4, 0}}, today);
    require(unreachable.status == CourseStatus::Unreachable && unreachable.possibleCeiling == 25 &&
            unreachable.steps.empty(), "Не обещать недостижимый порог");

    const auto overdue = analyzeCourse(plan, {{1, 16}}, "2026-12-22");
    require(overdue.status == CourseStatus::NeedsExtension && overdue.onTimeCeiling == 56 &&
            overdue.possibleCeiling == 96 && overdue.steps.front().overdue &&
            overdue.forecastPoints && std::abs(*overdue.forecastPoints - 48.0) < 0.0001,
            "Прогноз до срока и маршрут с согласованием");
    requireInvalid([&] { analyzeCourse(plan, {{1, 21}}, today); }, "Балл выше максимума");
    requireInvalid([&] { analyzeCourse(plan, {{5, 1}}, today); }, "Чужая работа в результатах");
}

void checkValidation() {
    CoursePlan plan{"Криптография", 1, 1, {{1, "Зачёт", 1, "2024-02-29", true}}};
    validateCoursePlan(plan);
    plan.works.front().dueDate = "2026-02-29";
    requireInvalid([&] { validateCoursePlan(plan); }, "Некорректная дата");
    plan.works.front().dueDate.clear();
    plan.works.push_back(plan.works.front());
    requireInvalid([&] { validateCoursePlan(plan); }, "Повтор названия");
    plan.works.pop_back();
    plan.passPoints = 2;
    requireInvalid([&] { validateCoursePlan(plan); }, "Порог выше суммы баллов");
}

void checkGroupReport() {
    const reports::CourseGroupData data{
        {"Основы информационной безопасности", 4, 60, {
            {1, "Лабораторная", 40, "2026-12-17", true},
            {2, "Контрольная", 20, {}, false},
            {3, "Проект", 40, {}, false}
        }},
        "АБ-521",
        {{"ST01", "Учебный студент", {{1, 30}, {2, 0}}},
         {"ST02", "+Имя в отчёте", {}}}
    };
    const auto report = reports::courseGroupReport(data, "2026-12-18");
    require(report.group == data.group && report.term == 4 && report.maxPoints == 100 &&
            report.passPoints == 60 && report.rows.size() == 2, "Реквизиты отчёта");
    require(report.rows[0][2] == "30" && report.rows[0][3] == "50,0" &&
            report.rows[0][4] == "70" && report.rows[0][5] == "0" &&
            report.rows[0][7].find("набрать 30") != std::string::npos, "Факт, прогноз и первый шаг");
    require(report.rows[1][3] == "—" && report.rows[1][5] == "1" &&
            report.rows[1][6] == "Нужно согласование", "Студент без оценок и просроченная обязательная работа");
    const auto tsv = reports::courseGroupTsv(report);
    const std::string expectedTsv =
        "\xef\xbb\xbfДисциплина\tСеместр\tГруппа\tДата\tПроходной балл\tМаксимум"
        "\tКод студента\tСтудент\tНабрано\tПрогноз\tМакс. в срок\tОбяз. просрочено\tЗачёт\tПервый шаг\n"
        "Основы информационной безопасности\t4\tАБ-521\t2026-12-18\t60\t100"
        "\tST01\tУчебный студент\t30\t50,0\t70\t0\tДостижим\tПроект — набрать 30 из 40\n"
        "Основы информационной безопасности\t4\tАБ-521\t2026-12-18\t60\t100"
        "\tST02\t'+Имя в отчёте\t0\t—\t60\t1\tНужно согласование"
        "\tЛабораторная — набрать 40 из 40 (согласовать сдачу)\n";
    require(tsv == expectedTsv, "TSV должен совпадать с отчётом и сохранять защиту текстовых полей");

    require(report.works.size() == 3, "Каждая работа должна попасть в сводку");
    const auto& project = report.works[2];
    require(project.candidates.size() == 1 && project.candidates[0].studentRow == 0 &&
            project.candidates[0].pointsNeeded == 30, "Для зачёта ST01 достаточно проекта на 30 баллов");
    const auto workTsv = reports::courseWorksTsv(report);
    const std::string expectedWorkTsv =
        "\xef\xbb\xbfДисциплина\tСеместр\tГруппа\tДата\tПроходной балл\tМаксимум"
        "\tРабота\tСрок\tОбязательная\tМакс. балл\tОценено\tБез оценки\tСредний, %\tХватит одной, чел.\n"
        "Основы информационной безопасности\t4\tАБ-521\t2026-12-18\t60\t100"
        "\tЛабораторная\t2026-12-17\tДа\t40\t1\t1\t75,0\t0\n"
        "Основы информационной безопасности\t4\tАБ-521\t2026-12-18\t60\t100"
        "\tКонтрольная\tБез срока\tНет\t20\t1\t1\t0,0\t0\n"
        "Основы информационной безопасности\t4\tАБ-521\t2026-12-18\t60\t100"
        "\tПроект\tБез срока\tНет\t40\t0\t2\t—\t1\n";
    require(workTsv == expectedWorkTsv,
            "Среднее учитывает ноль, пропускает пустую оценку и не раскрывает имена");
}

void checkOneWorkOptions() {
    reports::CourseGroupData data{
        {"Сети", 3, 60, {
            {1, "Обязательная", 60, {}, true},
            {2, "Контрольная", 20, "2026-12-18", false},
            {3, "=Практика", 30, "2026-12-19", false},
            {4, "Проект", 60, "2026-12-17", false}
        }},
        "АБ-521",
        {{"A", "Два варианта", {{1, 40}}},
         {"B", "Нужна только проверка", {{4, 60}}},
         {"C", "Уже есть зачёт", {{1, 60}}},
         {"D", "Нужны несколько работ", {{1, 10}}},
         {"E", "Контрольная проверена", {{1, 40}, {2, 0}}}}
    };
    auto report = reports::courseGroupReport(data, "2026-12-18");
    const auto& works = report.works;
    require(works[0].candidates.size() == 1 && works[0].candidates[0].studentRow == 1 &&
            works[0].candidates[0].pointsNeeded == 0, "Для обязательной работы достаточно проверки");
    require(works[1].candidates.size() == 1 && works[1].candidates[0].studentRow == 0 &&
            works[1].candidates[0].pointsNeeded == 20, "Срок сегодня действует, выставленный ноль учитывается");
    require(works[2].candidates.size() == 2 && works[2].candidates[0].studentRow == 0 &&
            works[2].candidates[1].studentRow == 4 && works[3].candidates.empty(),
            "Все подходящие варианты учитываются по отдельности, просроченные исключены");
    require(works[0].row(5)[6] == "62,5" &&
            reports::courseWorksTsv(report).find("\t'=Практика\t") != std::string::npos,
            "Средний процент считается по четырём оценкам, название работы защищено в TSV");
    data.plan.works[2].required = true;
    report = reports::courseGroupReport(data, "2026-12-19");
    require(report.works[0].candidates.empty() && report.works[1].candidates.empty() &&
            report.works[2].candidates.size() == 3,
            "Другая обязательная работа исключает одиночный вариант");
    data.students.clear();
    const auto empty = reports::courseGroupReport(data, "2026-12-19");
    require(empty.works[0].row(0)[6] == "—" && empty.works[0].candidates.empty(),
            "В пустой группе среднее отсутствует");
}
}

int main() {
    try {
        checkSemesterForecast();
        checkAnalysis();
        checkValidation();
        checkGroupReport();
        checkOneWorkOptions();
        std::cout << "Проверки плана и прогноза пройдены\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
