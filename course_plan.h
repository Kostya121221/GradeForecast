#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

inline constexpr int maxCourseWorks = 30;
inline constexpr int maxCourseWorkPoints = 1000;

struct CourseWork {
    int id{};
    std::string name;
    int maxPoints{};
    std::string dueDate;
    bool required{};
};

struct CoursePlan {
    std::string subject;
    int term{};
    int passPoints{};
    std::vector<CourseWork> works;

    const CourseWork* findWork(int workId) const;
};

using WorkScores = std::map<int, int>;

struct CourseStep {
    int workId{};
    int points{};
    bool overdue{};
};

enum class CourseStatus {
    Passed,
    Reachable,
    NeedsExtension,
    Unreachable
};

struct CourseAnalysis {
    int totalPoints{};
    int earnedPoints{};
    int assessedMaxPoints{};
    int assessedWorks{};
    int overdueWorks{};
    int requiredPending{};
    int requiredOverdue{};
    int onTimeCeiling{};
    int possibleCeiling{};
    std::optional<double> forecastPoints;
    CourseStatus status{};
    std::vector<CourseStep> steps;
};

void validateCoursePlan(const CoursePlan& plan);
bool isOverdue(const CourseWork& work, const std::string& today);
CourseAnalysis analyzeCourse(const CoursePlan& plan, const WorkScores& scores,
                             const std::string& today);
