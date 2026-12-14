#include "reports.h"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <locale>
#include <map>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace reports {

namespace {
constexpr int minimumPassingGrade = 3;
constexpr int criticalAttendancePercent = 60;
constexpr int warningAttendancePercent = 75;
constexpr int lowLaboratoryCount = 3;
constexpr int targetLaboratoryCount = 5;
constexpr int mediumRiskPoints = 2;
constexpr int highRiskPoints = 5;
constexpr int finalStudyTerm = 12;

std::string spreadsheetCell(std::string value) {
    std::replace_if(value.begin(), value.end(), [](unsigned char ch) {
        return ch < 0x20 || ch == 0x7f;
    }, ' ');
    constexpr std::string_view formulaPrefixes = "=+-@\"";
    const auto first = value.find_first_not_of(' ');
    if (first != std::string::npos && formulaPrefixes.find(value[first]) != std::string_view::npos) {
        value.insert(value.begin(), '\'');
    }
    return value;
}

std::string courseStatusText(CourseStatus status) {
    switch (status) {
    case CourseStatus::Passed:
        return "Условия выполнены";
    case CourseStatus::Reachable:
        return "Достижим";
    case CourseStatus::NeedsExtension:
        return "Нужно согласование";
    case CourseStatus::Unreachable:
        return "Недостижим";
    }
    return {};
}

void includeStudent(WorkSummary& summary, const WorkScores& scores, const CourseAnalysis& analysis,
                    int passPoints, const std::string& today, std::size_t studentRow) {
    const auto& work = summary.work;
    const auto score = scores.find(work.id);
    if (score != scores.end()) {
        ++summary.assessed;
        summary.pointsSum += score->second;
        return;
    }

    if (analysis.status != CourseStatus::Reachable || isOverdue(work, today)) {
        return;
    }
    const int otherRequired = analysis.requiredPending - (work.required ? 1 : 0);
    const int pointsNeeded = std::max(0, passPoints - analysis.earnedPoints);
    if (otherRequired == 0 && pointsNeeded <= work.maxPoints) {
        summary.candidates.push_back({studentRow, pointsNeeded});
    }
}

void writeReportHeader(std::ostream& output, const CourseReportRow& headers) {
    output << "\xef\xbb\xbfДисциплина\tСеместр\tГруппа\tДата\tПроходной балл\tМаксимум";
    for (const auto& header : headers) {
        output << '\t' << header;
    }
    output << '\n';
}

void writeReportRow(std::ostream& output, const CourseGroupReport& report, const CourseReportRow& row) {
    output << spreadsheetCell(report.subject) << '\t' << report.term << '\t'
           << spreadsheetCell(report.group) << '\t' << report.date << '\t'
           << report.passPoints << '\t' << report.maxPoints;
    for (const auto& cell : row) {
        output << '\t' << spreadsheetCell(cell);
    }
    output << '\n';
}
}

std::string pointsText(const std::optional<double>& points) {
    if (!points) {
        return "—";
    }
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::fixed << std::setprecision(1) << *points;
    auto value = text.str();
    std::replace(value.begin(), value.end(), '.', ',');
    return value;
}

const CourseReportRow courseReportHeaders{
    "Код студента", "Студент", "Набрано", "Прогноз", "Макс. в срок",
    "Обяз. просрочено", "Зачёт", "Первый шаг"
};

const CourseReportRow workReportHeaders{
    "Работа", "Срок", "Обязательная", "Макс. балл", "Оценено",
    "Без оценки", "Средний, %", "Хватит одной, чел."
};

CourseReportRow WorkSummary::row(std::size_t studentCount) const {
    std::optional<double> meanPercent;
    if (assessed != 0) {
        meanPercent = 100.0 * pointsSum / assessed / work.maxPoints;
    }
    return {work.name, work.dueDate.empty() ? "Без срока" : work.dueDate,
            work.required ? "Да" : "Нет", std::to_string(work.maxPoints),
            std::to_string(assessed), std::to_string(studentCount - assessed),
            pointsText(meanPercent), std::to_string(candidates.size())};
}

CourseGroupReport courseGroupReport(const CourseGroupData& data, const std::string& today) {
    validateCoursePlan(data.plan);
    CourseGroupReport report{data.plan.subject, data.group, today,
                             data.plan.term, data.plan.passPoints, 0, {}, {}};
    report.works.reserve(data.plan.works.size());
    for (const auto& work : data.plan.works) {
        report.maxPoints += work.maxPoints;
        report.works.push_back({work, 0, 0.0, {}});
    }
    report.rows.reserve(data.students.size());
    for (const auto& student : data.students) {
        const auto analysis = analyzeCourse(data.plan, student.scores, today);
        for (auto& work : report.works) {
            includeStudent(work, student.scores, analysis, data.plan.passPoints, today, report.rows.size());
        }
        std::string firstStep = "—";
        if (!analysis.steps.empty()) {
            const auto& step = analysis.steps.front();
            const auto& work = *data.plan.findWork(step.workId);
            firstStep = work.name;
            if (step.points > 0) {
                firstStep += " — набрать " + std::to_string(step.points) + " из " + std::to_string(work.maxPoints);
            } else {
                firstStep += " — получить оценку";
            }
            if (step.overdue) {
                firstStep += " (согласовать сдачу)";
            }
        }
        report.rows.push_back({student.code, student.name, std::to_string(analysis.earnedPoints),
                               pointsText(analysis.forecastPoints), std::to_string(analysis.onTimeCeiling),
                               std::to_string(analysis.requiredOverdue), courseStatusText(analysis.status),
                               std::move(firstStep)});
    }
    return report;
}

std::string courseGroupTsv(const CourseGroupReport& report) {
    std::ostringstream output;
    writeReportHeader(output, courseReportHeaders);
    for (const auto& row : report.rows) {
        writeReportRow(output, report, row);
    }
    return output.str();
}

std::string courseWorksTsv(const CourseGroupReport& report) {
    std::ostringstream output;
    writeReportHeader(output, workReportHeaders);
    for (const auto& summary : report.works) {
        writeReportRow(output, report, summary.row(report.rows.size()));
    }
    return output.str();
}

RiskAssessment assessRisk(const Student& student) {
    RiskAssessment assessment;
    int riskPoints = 0;

    if (student.grade < minimumPassingGrade) {
        riskPoints += 3;
        assessment.reasons.push_back("неудовлетворительная оценка");
    } else if (student.grade == minimumPassingGrade) {
        riskPoints += 2;
        assessment.reasons.push_back("оценка 3");
    }

    if (student.attendance < criticalAttendancePercent) {
        riskPoints += 2;
        assessment.reasons.push_back("посещаемость ниже 60%");
    } else if (student.attendance < warningAttendancePercent) {
        riskPoints += 1;
        assessment.reasons.push_back("посещаемость ниже 75%");
    }

    if (student.labs < lowLaboratoryCount) {
        riskPoints += 2;
        assessment.reasons.push_back("выполнено менее 3 лабораторных");
    } else if (student.labs < targetLaboratoryCount) {
        riskPoints += 1;
        assessment.reasons.push_back("выполнено менее 5 лабораторных");
    }

    if (riskPoints >= highRiskPoints) {
        assessment.level = "высокий";
    } else if (riskPoints >= mediumRiskPoints) {
        assessment.level = "средний";
    } else {
        assessment.level = "низкий";
    }

    if (assessment.reasons.empty()) {
        assessment.reasons.push_back("критерии риска не выявлены");
    }

    return assessment;
}

std::string riskText(const Student& student) {
    const auto assessment = assessRisk(student);
    std::ostringstream text;

    text << "Оценка риска для " << student.name << " (код " << student.studentCode << ", "
         << student.group << ")\n";
    text << "Уровень: " << assessment.level << "\n";
    text << "Причины:\n";

    for (const auto& reason : assessment.reasons) {
        text << " - " << reason << '\n';
    }

    text << "Индикатор помогает обратить внимание на запись и не заменяет решение преподавателя.\n";
    return text.str();
}

std::vector<GroupSummary> groupReport(const std::vector<Student>& students) {
    struct GroupTotals {
        std::size_t records{};
        double gradeSum{};
        double attendanceSum{};
        std::size_t atRiskCount{};
    };

    std::map<std::string, GroupTotals> groups;
    for (const auto& student : students) {
        auto& totals = groups[student.group];
        ++totals.records;
        totals.gradeSum += student.grade;
        totals.attendanceSum += student.attendance;
        if (assessRisk(student).level != "низкий") {
            ++totals.atRiskCount;
        }
    }

    std::vector<GroupSummary> summaries;
    summaries.reserve(groups.size());
    for (const auto& [groupName, totals] : groups) {
        const auto recordCount = static_cast<double>(totals.records);
        summaries.push_back({groupName, totals.records, totals.gradeSum / recordCount,
                             totals.attendanceSum / recordCount, totals.atRiskCount});
    }

    return summaries;
}

std::string groupReportText(const std::vector<GroupSummary>& summaries) {
    if (summaries.empty()) {
        return "Записей для отчета нет.\n";
    }

    std::ostringstream text;
    text << "Группа | Записей | Средний балл | Средняя посещаемость, % | Записей с риском\n";

    for (const auto& summary : summaries) {
        text << summary.group << " | " << summary.records << " | "
             << std::fixed << std::setprecision(2) << summary.averageGrade << " | "
             << summary.averageAttendance << " | " << summary.atRiskCount << " / "
             << summary.records << '\n';
    }

    return text.str();
}

std::vector<Student> atRisk(const std::vector<Student>& students) {
    std::vector<Student> result;

    for (const auto& student : students) {
        if (assessRisk(student).level != "низкий") {
            result.push_back(student);
        }
    }

    return result;
}

void sortByGrade(std::vector<Student>& students, bool descending) {
    std::stable_sort(students.begin(), students.end(), [descending](const Student& left, const Student& right) {
        if (descending) {
            return left.grade > right.grade;
        }
        return left.grade < right.grade;
    });
}

std::string forecastText(const std::vector<Student>& students, const std::string& studentCode) {
    std::map<int, std::vector<int>> gradesByTerm;
    std::string studentName;
    double attendanceTotal = 0.0;
    std::size_t recordCount = 0;

    for (const auto& student : students) {
        if (student.studentCode != studentCode) {
            continue;
        }

        gradesByTerm[student.term].push_back(student.grade);
        studentName = student.name;
        attendanceTotal += student.attendance;
        ++recordCount;
    }

    if (gradesByTerm.empty()) {
        return "Для кода студента не найдены оценки.\n";
    }

    std::vector<std::pair<int, double>> termAverages;
    termAverages.reserve(gradesByTerm.size());

    for (const auto& [term, grades] : gradesByTerm) {
        const double gradeTotal = std::accumulate(grades.begin(), grades.end(), 0.0);
        const double averageGrade = gradeTotal / static_cast<double>(grades.size());
        termAverages.emplace_back(term, averageGrade);
    }

    const auto& [lastTerm, currentAverage] = termAverages.back();
    const double averageAttendance = attendanceTotal / static_cast<double>(recordCount);
    std::ostringstream text;
    text << studentName << " [" << studentCode << "]\n";
    text << "Семестров с оценками — " << termAverages.size() << ".\n";
    text << std::fixed << std::setprecision(2);
    text << "Средний балл за " << lastTerm << "-й семестр — " << currentAverage << ".\n";
    text << "Средняя посещаемость по записям журнала — " << averageAttendance << " %.\n";

    if (termAverages.size() == 1) {
        text << "Для оценки тренда нужны оценки хотя бы за два семестра.\n";
    } else {
        const double sampleCount = static_cast<double>(termAverages.size());
        double termTotal = 0.0;
        double gradeTotal = 0.0;
        double squaredTermTotal = 0.0;
        double termGradeTotal = 0.0;

        for (const auto& [term, averageGrade] : termAverages) {
            const double termNumber = static_cast<double>(term);
            termTotal += termNumber;
            gradeTotal += averageGrade;
            squaredTermTotal += termNumber * termNumber;
            termGradeTotal += termNumber * averageGrade;
        }

        const double slope = (sampleCount * termGradeTotal - termTotal * gradeTotal) /
                             (sampleCount * squaredTermTotal - termTotal * termTotal);
        if (slope >= 0.005) {
            text << "По линии тренда средний балл растёт на " << slope << " за семестр.\n";
        } else if (slope <= -0.005) {
            text << "По линии тренда средний балл снижается на " << -slope << " за семестр.\n";
        } else {
            text << "Изменение среднего балла по линии тренда меньше 0,01 за семестр.\n";
        }
        if (lastTerm < finalStudyTerm) {
            const double predictedAverage = std::clamp(currentAverage + slope, 2.0, 5.0);
            text << "Прогноз на " << lastTerm + 1 << "-й семестр — " << predictedAverage
                 << " (шкала 2–5).\n";
        }
    }
    if (lastTerm == finalStudyTerm) {
        text << "12-й семестр завершает учебный план. Дальнейший прогноз не рассчитывается.\n";
    }

    return text.str();
}

std::string groupSummaryTsv(const std::vector<GroupSummary>& summaries) {
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << "\xef\xbb\xbfГруппа\tЧисло записей\tСредний балл\tСредняя посещаемость, %\tЗаписей с риском\n";
    output << std::fixed << std::setprecision(2);

    for (const auto& summary : summaries) {
        output << spreadsheetCell(summary.group) << '\t' << summary.records << '\t' << summary.averageGrade << '\t'
               << summary.averageAttendance << '\t' << summary.atRiskCount << '\n';
    }

    return output.str();
}

void saveText(const std::vector<GroupSummary>& summaries, const std::filesystem::path& file) {
    std::ofstream output(file, std::ios::binary);
    if (!output) {
        throw std::runtime_error("Не удалось создать текстовый отчет");
    }
    output << groupSummaryTsv(summaries);
    output.close();
    if (!output) {
        throw std::runtime_error("Ошибка записи текстового отчета");
    }
}

void saveStudentsCsv(const std::vector<Student>& students, const std::filesystem::path& file) {
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    if (!output) {
        throw std::runtime_error("Не удалось создать CSV-файл");
    }

    output << "student_code,name,student_group,subject,term,grade,attendance,labs\r\n";
    for (const auto& student : students) {
        const auto writeField = [&output](const std::string& value) {
            output.put('"');
            for (const char character : value) {
                if (character == '"') {
                    output << "\"\"";
                } else {
                    output.put(character);
                }
            }
            output.put('"');
        };

        writeField(student.studentCode);
        output.put(',');
        writeField(student.name);
        output.put(',');
        writeField(student.group);
        output.put(',');
        writeField(student.subject);
        output << ',' << student.term << ',' << student.grade << ',' << student.attendance << ','
               << student.labs << "\r\n";
    }

    output.close();
    if (!output) {
        throw std::runtime_error("Ошибка записи CSV-файла");
    }
}

}
