#pragma once

#include "course_plan.h"
#include "reports.h"
#include "student.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <functional>
#include <optional>
#include <string>
#include <vector>

struct UserAccount {
    std::string login, role, studentCode;
    bool enabled, locked;
};

struct TeachingAssignment {
    std::string login, subject;
    int term;
    std::string group;
};

struct AuditEntry {
    std::string time, login, action, object, before, after;
};

class StudentRepository {
public:
    explicit StudentRepository(std::filesystem::path queryDirectory);
    ~StudentRepository();

    StudentRepository(const StudentRepository&) = delete;
    StudentRepository& operator=(const StudentRepository&) = delete;
    StudentRepository(StudentRepository&&) = delete;
    StudentRepository& operator=(StudentRepository&&) = delete;

    bool needsSetup() const;
    bool bootstrapAdmin(const std::string& login, const std::string& password);
    bool signIn(const std::string& login, const std::string& password);
    void signOut();
    bool touchSession();
    bool sessionActive() const;
    bool changePassword(const std::string& oldPassword, const std::string& newPassword);
    const std::string& login() const;
    const std::string& role() const;
    void addUser(const std::string& login, const std::string& password,
                 const std::string& role, const std::string& studentCode = {});
    void setEnabled(const std::string& login, bool enabled, bool unlockOnly = false);
    void assignGroup(const std::string& login, const std::string& subject, int term, const std::string& group);
    void revokeGroup(const std::string& login, const std::string& subject, int term, const std::string& group);
    std::vector<UserAccount> users() const;
    std::vector<TeachingAssignment> assignments() const;
    std::vector<AuditEntry> audit() const;

    std::vector<Student> all() const;
    std::vector<Student> byStudentCode(const std::string& studentCode) const;
    std::size_t count() const;
    std::optional<Student> findById(int id) const;
    int add(const Student& student);
    bool update(const Student& original, const Student& student);
    bool remove(const Student& original, const WorkScores& expectedScores);
    std::vector<CoursePlan> coursePlans() const;
    std::optional<CoursePlan> coursePlan(const std::string& subject, int term) const;
    std::vector<std::string> courseGroups(const std::string& subject, int term) const;
    std::optional<reports::CourseGroupData> courseGroupData(const std::string& subject, int term,
                                                            const std::string& group) const;
    void createCoursePlan(const CoursePlan& plan);
    void updateCoursePlan(const CoursePlan& plan, const CoursePlan& original);
    WorkScores workScores(int recordId) const;
    void saveWorkScores(int recordId, const CoursePlan& plan, const WorkScores& scores,
                        const WorkScores& previous);
    std::string journalCsv() const;
    std::uint32_t createBackup(const std::filesystem::path& destination) const;
    std::uint32_t restoreBackup(const std::filesystem::path& source);

    static void validate(const Student& student);

private:
    std::uint32_t exportCsv(const std::function<bool(const char*, std::size_t)>& write) const;
    class Impl;
    std::unique_ptr<Impl> impl_;
    std::string login_, role_;
};
