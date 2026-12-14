#include "course_plan.h"

#include <algorithm>
#include <array>
#include <set>
#include <stdexcept>

namespace {
bool validLabel(const std::string& value) {
    if (value.empty() || value.size() > 512 || value.front() == ' ' || value.back() == ' ') {
        return false;
    }

    std::size_t count = 0;
    for (std::size_t offset = 0; offset < value.size(); ++count) {
        const auto first = static_cast<unsigned char>(value[offset++]);
        if (first < 0x80) {
            if (first < 0x20 || first == 0x7f) {
                return false;
            }
            continue;
        }

        int extra = 0;
        unsigned int codePoint = first;
        if (first >= 0xc2 && first <= 0xdf) {
            extra = 1;
            codePoint &= 0x1f;
        } else if (first >= 0xe0 && first <= 0xef) {
            extra = 2;
            codePoint &= 0x0f;
        } else if (first >= 0xf0 && first <= 0xf4) {
            extra = 3;
            codePoint &= 0x07;
        } else {
            return false;
        }

        for (int i = 0; i < extra; ++i) {
            if (offset >= value.size()) {
                return false;
            }
            const auto next = static_cast<unsigned char>(value[offset++]);
            if ((next & 0xc0) != 0x80) {
                return false;
            }
            codePoint = (codePoint << 6) | (next & 0x3f);
        }
        constexpr std::array<unsigned int, 4> minimum{0, 0x80, 0x800, 0x10000};
        if (codePoint < minimum[extra] || codePoint > 0x10ffff ||
            (codePoint >= 0xd800 && codePoint <= 0xdfff) ||
            (codePoint >= 0x80 && codePoint <= 0x9f)) {
            return false;
        }
    }
    return count <= 128;
}

bool validDate(const std::string& date) {
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') {
        return false;
    }
    for (std::size_t i = 0; i < date.size(); ++i) {
        if (i != 4 && i != 7 && (date[i] < '0' || date[i] > '9')) {
            return false;
        }
    }
    const int year = std::stoi(date.substr(0, 4));
    const int month = std::stoi(date.substr(5, 2));
    const int day = std::stoi(date.substr(8, 2));
    if (year == 0 || month < 1 || month > 12 || day < 1) {
        return false;
    }
    constexpr std::array<int, 12> monthDays{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leapYear = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return day <= monthDays[month - 1] + (month == 2 && leapYear ? 1 : 0);
}
}

bool isOverdue(const CourseWork& work, const std::string& today) {
    return !work.dueDate.empty() && work.dueDate < today;
}

const CourseWork* CoursePlan::findWork(int workId) const {
    const auto work = std::find_if(works.begin(), works.end(), [workId](const CourseWork& item) {
        return item.id == workId;
    });
    return work == works.end() ? nullptr : &*work;
}

void validateCoursePlan(const CoursePlan& plan) {
    if (!validLabel(plan.subject) || plan.term < 1 || plan.term > 12) {
        throw std::invalid_argument("Укажите дисциплину и семестр от 1 до 12.");
    }
    if (plan.works.empty() || plan.works.size() > maxCourseWorks) {
        throw std::invalid_argument("В плане должно быть от 1 до 30 работ.");
    }

    std::set<std::string> names;
    int totalMaxPoints = 0;
    for (const auto& work : plan.works) {
        if (!validLabel(work.name) || !names.insert(work.name).second) {
            throw std::invalid_argument("Названия работ должны быть заполнены, уникальны и не длиннее 128 символов.");
        }
        if (work.maxPoints < 1 || work.maxPoints > maxCourseWorkPoints) {
            throw std::invalid_argument("Максимум за работу должен быть от 1 до 1000 баллов.");
        }
        if (!work.dueDate.empty() && !validDate(work.dueDate)) {
            throw std::invalid_argument("Укажите действительную дату сдачи работы.");
        }
        totalMaxPoints += work.maxPoints;
    }
    if (plan.passPoints < 1 || plan.passPoints > totalMaxPoints) {
        throw std::invalid_argument("Проходной балл должен быть от 1 до суммы баллов за все работы.");
    }
}

CourseAnalysis analyzeCourse(const CoursePlan& plan, const WorkScores& scores,
                             const std::string& today) {
    validateCoursePlan(plan);
    if (!validDate(today)) {
        throw std::invalid_argument("Неверная дата расчёта.");
    }

    CourseAnalysis result;
    std::vector<const CourseWork*> pending;
    std::set<int> ids;
    int remainingOnTimePoints = 0;
    int remainingPoints = 0;
    for (const auto& work : plan.works) {
        if (work.id <= 0 || !ids.insert(work.id).second) {
            throw std::invalid_argument("Загрузите сохранённый план дисциплины.");
        }
        result.totalPoints += work.maxPoints;
        const auto score = scores.find(work.id);
        if (score != scores.end()) {
            if (score->second < 0 || score->second > work.maxPoints) {
                throw std::invalid_argument("Балл за работу выходит за допустимый диапазон.");
            }
            result.earnedPoints += score->second;
            result.assessedMaxPoints += work.maxPoints;
            ++result.assessedWorks;
            continue;
        }

        pending.push_back(&work);
        remainingPoints += work.maxPoints;
        if (work.required) {
            ++result.requiredPending;
        }
        if (isOverdue(work, today)) {
            ++result.overdueWorks;
            if (work.required) {
                ++result.requiredOverdue;
            }
        } else {
            remainingOnTimePoints += work.maxPoints;
        }
    }
    if (static_cast<std::size_t>(result.assessedWorks) != scores.size()) {
        throw std::invalid_argument("Найдены баллы за работы вне выбранного плана.");
    }

    result.onTimeCeiling = result.earnedPoints + remainingOnTimePoints;
    result.possibleCeiling = result.earnedPoints + remainingPoints;
    if (result.assessedMaxPoints > 0) {
        const double earnedFraction = static_cast<double>(result.earnedPoints) / result.assessedMaxPoints;
        result.forecastPoints = result.earnedPoints + earnedFraction * remainingOnTimePoints;
    }

    if (result.earnedPoints >= plan.passPoints && result.requiredPending == 0) {
        result.status = CourseStatus::Passed;
        return result;
    }
    if (result.possibleCeiling < plan.passPoints) {
        result.status = CourseStatus::Unreachable;
        return result;
    }

    const bool needsExtension = result.requiredOverdue > 0 ||
                                result.onTimeCeiling < plan.passPoints;
    result.status = needsExtension ? CourseStatus::NeedsExtension
                                   : CourseStatus::Reachable;
    std::stable_sort(pending.begin(), pending.end(),
                     [&today](const CourseWork* first, const CourseWork* second) {
        if (first->required != second->required) {
            return first->required;
        }
        if (first->maxPoints != second->maxPoints) {
            return first->maxPoints > second->maxPoints;
        }
        if (isOverdue(*first, today) != isOverdue(*second, today)) {
            return !isOverdue(*first, today);
        }
        if (first->dueDate.empty() != second->dueDate.empty()) {
            return !first->dueDate.empty();
        }
        return first->dueDate < second->dueDate;
    });

    int pointsToGo = std::max(0, plan.passPoints - result.earnedPoints);
    for (const auto* work : pending) {
        const bool overdue = isOverdue(*work, today);
        if ((!needsExtension && overdue) ||
            (!work->required && pointsToGo == 0)) {
            continue;
        }
        const int recommended = std::min(pointsToGo, work->maxPoints);
        result.steps.push_back({work->id, recommended, overdue});
        pointsToGo -= recommended;
    }
    return result;
}
