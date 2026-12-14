#pragma once

#include "student.h"
#include "course_plan.h"

#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace reports {

struct RiskAssessment {
    std::string level;
    std::vector<std::string> reasons;
};
struct GroupSummary {
    std::string group;
    std::size_t records{};
    double averageGrade{};
    double averageAttendance{};
    std::size_t atRiskCount{};
};

struct CourseStudentScores {
    std::string code;
    std::string name;
    WorkScores scores;
};

struct CourseGroupData {
    CoursePlan plan;
    std::string group;
    std::vector<CourseStudentScores> students;
};

using CourseReportRow = std::array<std::string, 8>;

struct PassCandidate {
    std::size_t studentRow{};
    int pointsNeeded{};
};

struct WorkSummary {
    CourseWork work;
    std::size_t assessed{};
    double pointsSum{};
    std::vector<PassCandidate> candidates;

    CourseReportRow row(std::size_t studentCount) const;
};

struct CourseGroupReport {
    std::string subject;
    std::string group;
    std::string date;
    int term{};
    int passPoints{};
    int maxPoints{};
    std::vector<CourseReportRow> rows;
    std::vector<WorkSummary> works;
};

extern const CourseReportRow courseReportHeaders;
extern const CourseReportRow workReportHeaders;
std::string pointsText(const std::optional<double>& points);
CourseGroupReport courseGroupReport(const CourseGroupData& data, const std::string& today);
std::string courseGroupTsv(const CourseGroupReport& report);
std::string courseWorksTsv(const CourseGroupReport& report);

RiskAssessment assessRisk(const Student& student);
std::string riskText(const Student& student);
std::vector<GroupSummary> groupReport(const std::vector<Student>& students);
std::string groupReportText(const std::vector<GroupSummary>& summaries);
std::string groupSummaryTsv(const std::vector<GroupSummary>& summaries);
std::vector<Student> atRisk(const std::vector<Student>& students);
void sortByGrade(std::vector<Student>& students, bool descending = true);
std::string forecastText(const std::vector<Student>& students, const std::string& studentCode);
void saveText(const std::vector<GroupSummary>& summaries, const std::filesystem::path& file);
void saveStudentsCsv(const std::vector<Student>& students, const std::filesystem::path& file);

}
