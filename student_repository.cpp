#include "student_repository.h"
#include "auth.h"

#include <libpq-fe.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>
#include <unistd.h>

namespace {
constexpr std::uintmax_t maximumBackupSize = 64ULL * 1024ULL * 1024ULL;
constexpr std::size_t maximumQuerySize = 64 * 1024;

enum class Query {
    SelectAll,
    SelectByCode,
    Count,
    SelectById,
    Insert,
    Update,
    Delete,
    DeleteOrphanStudent,
    BackupExport,
    BackupPrepare,
    BackupImport,
    ValidateBackupStudents,
    LockForRestore,
    ClearRecords,
    ClearStudents,
    RestoreStudents,
    RestoreRecords,
    CoursePlansAll,
    CoursePlanSelect,
    CourseGroups,
    CourseGroupScores,
    CoursePlanInsert,
    CoursePlanLock,
    CoursePlanUpdate,
    CourseWorksDelete,
    CourseWorkInsert,
    CoursePlanHasScores,
    RestoreScope,
    WorkScoresExist,
    CourseRecordLock,
    WorkScoresSelect,
    WorkScoresClear,
    WorkScoreInsert,
    NeedsSetup,
    BootstrapAdmin,
    SignIn,
    SignOut,
    TouchSession,
    SessionActive,
    ChangePassword,
    AddUser,
    SetEnabled,
    AssignGroup,
    RevokeGroup,
    ListUsers,
    ListAssignments,
    ListAudit
};

struct QueryFile {
    Query query;
    const char* fileName;
};

constexpr std::array<QueryFile, 47> queryFiles{{
    {Query::SelectAll, "select_all.sql"},
    {Query::SelectByCode, "select_by_code.sql"},
    {Query::Count, "count.sql"},
    {Query::SelectById, "select_by_id.sql"},
    {Query::Insert, "insert.sql"},
    {Query::Update, "update.sql"},
    {Query::Delete, "delete.sql"},
    {Query::DeleteOrphanStudent, "delete_orphan_student.sql"},
    {Query::BackupExport, "backup_export.sql"},
    {Query::BackupPrepare, "backup_prepare.sql"},
    {Query::BackupImport, "backup_import.sql"},
    {Query::ValidateBackupStudents, "validate_backup_students.sql"},
    {Query::LockForRestore, "lock_for_restore.sql"},
    {Query::ClearRecords, "clear_records.sql"},
    {Query::ClearStudents, "clear_students.sql"},
    {Query::RestoreStudents, "restore_students.sql"},
    {Query::RestoreRecords, "restore_records.sql"},
    {Query::CoursePlansAll, "course_plans_all.sql"},
    {Query::CoursePlanSelect, "course_plan_select.sql"},
    {Query::CourseGroups, "course_groups.sql"},
    {Query::CourseGroupScores, "course_group_scores.sql"},
    {Query::CoursePlanInsert, "course_plan_insert.sql"},
    {Query::CoursePlanLock, "course_plan_lock.sql"},
    {Query::CoursePlanUpdate, "course_plan_update.sql"},
    {Query::CourseWorksDelete, "course_works_delete.sql"},
    {Query::CourseWorkInsert, "course_work_insert.sql"},
    {Query::CoursePlanHasScores, "course_plan_has_scores.sql"},
    {Query::RestoreScope, "restore_scope.sql"},
    {Query::WorkScoresExist, "work_scores_exist.sql"},
    {Query::CourseRecordLock, "course_record_lock.sql"},
    {Query::WorkScoresSelect, "work_scores_select.sql"},
    {Query::WorkScoresClear, "work_scores_clear.sql"},
    {Query::WorkScoreInsert, "work_score_insert.sql"},
    {Query::NeedsSetup, "needs_setup.sql"},
    {Query::BootstrapAdmin, "bootstrap_admin.sql"},
    {Query::SignIn, "sign_in.sql"},
    {Query::SignOut, "sign_out.sql"},
    {Query::TouchSession, "touch_session.sql"},
    {Query::SessionActive, "session_active.sql"},
    {Query::ChangePassword, "change_password.sql"},
    {Query::AddUser, "add_user.sql"},
    {Query::SetEnabled, "set_enabled.sql"},
    {Query::AssignGroup, "assign_group.sql"},
    {Query::RevokeGroup, "revoke_group.sql"},
    {Query::ListUsers, "list_users.sql"},
    {Query::ListAssignments, "list_assignments.sql"},
    {Query::ListAudit, "list_audit.sql"}
}};

using Result = std::unique_ptr<PGresult, decltype(&PQclear)>;

std::string setting(const char* name, const char* fallback) {
    const char* value = std::getenv(name);
    return value == nullptr || *value == '\0' ? fallback : value;
}

bool isLoopbackHost(const std::string& host) {
    return host == "127.0.0.1" || host == "::1" || host == "localhost";
}

std::string databaseError(PGconn* connection, PGresult* result, const char* action) {
    if (!result && (!connection || PQstatus(connection) != CONNECTION_OK)) {
        return "Не удалось подключиться к PostgreSQL. Проверьте запуск базы и параметры подключения";
    }
    if (result) {
        const auto* state = PQresultErrorField(result, PG_DIAG_SQLSTATE);
        const auto* detail = PQresultErrorField(result, PG_DIAG_MESSAGE_PRIMARY);
        if (state && std::string(state) == "P0001" && detail) {
            return detail;
        }
        if (state && std::string(state) == "55P03") {
            return "Журнал сейчас изменяется. Повторите операцию позже";
        }
        if (state && std::string(state) == "42501") {
            return "Для этого действия нет доступа. Проверьте назначение и повторите вход";
        }
    }
    return action;
}

Result checkedResult(PGconn* connection, PGresult* rawResult, ExecStatusType expected,
                     const char* action) {
    Result result(rawResult, &PQclear);
    if (!result || PQresultStatus(result.get()) != expected) {
        const char* state = result ? PQresultErrorField(result.get(), PG_DIAG_SQLSTATE) : nullptr;
        const char* constraint = result ? PQresultErrorField(result.get(), PG_DIAG_CONSTRAINT_NAME) : nullptr;
        if (constraint && std::string(constraint) == "work_scores_record_plan_fkey") {
            throw std::runtime_error("Дисциплину и семестр записи с выставленными баллами изменить нельзя");
        }
        if (constraint && std::string(constraint) == "course_works_subject_term_name_key") {
            throw std::runtime_error("Две работы в одном плане имеют одинаковое название");
        }
        if (state && std::string(state) == "23505") {
            throw std::runtime_error("Такая учебная запись уже есть: проверьте код, дисциплину и семестр");
        }
        throw std::runtime_error(databaseError(connection, result.get(), action));
    }
    return result;
}

Result execute(PGconn* connection, const std::string& sql, const std::vector<std::string>& parameters,
               ExecStatusType expected, const char* action) {
    std::vector<const char*> values;
    values.reserve(parameters.size());
    for (const auto& parameter : parameters) {
        if (parameter.find('\0') != std::string::npos) {
            throw std::invalid_argument("В поле обнаружен недопустимый символ");
        }
        values.push_back(parameter.c_str());
    }

    const char* const* parameterValues = values.empty() ? nullptr : values.data();
    PGresult* rawResult = PQexecParams(connection, sql.c_str(), static_cast<int>(values.size()),
                                       nullptr, parameterValues, nullptr, nullptr, 0);
    return checkedResult(connection, rawResult, expected, action);
}

void executeCommand(PGconn* connection, const char* command) {
    checkedResult(connection, PQexec(connection, command), PGRES_COMMAND_OK, "Не удалось выполнить операцию PostgreSQL");
}

std::string readQuery(const std::filesystem::path& directory, const char* fileName) {
    const auto path = directory / fileName;
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size == 0 || size > maximumQuerySize) {
        throw std::runtime_error("Не удалось прочитать SQL-файл запроса: " + path.string());
    }

    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Не удалось открыть SQL-файл запроса: " + path.string());
    }

    std::string sql(static_cast<std::size_t>(size), '\0');
    if (!input.read(sql.data(), static_cast<std::streamsize>(sql.size()))) {
        throw std::runtime_error("Не удалось полностью прочитать SQL-файл запроса: " + path.string());
    }
    return sql;
}

bool validUtf8(const std::string& value) {
    std::size_t index = 0;
    while (index < value.size()) {
        const auto firstByte = static_cast<unsigned char>(value[index]);
        if (firstByte < 0x80) {
            ++index;
            continue;
        }

        std::size_t sequenceLength = 0;
        if (firstByte >= 0xc2 && firstByte <= 0xdf) {
            sequenceLength = 2;
        } else if (firstByte >= 0xe0 && firstByte <= 0xef) {
            sequenceLength = 3;
        } else if (firstByte >= 0xf0 && firstByte <= 0xf4) {
            sequenceLength = 4;
        } else {
            return false;
        }

        if (index + sequenceLength > value.size()) {
            return false;
        }

        const auto secondByte = static_cast<unsigned char>(value[index + 1]);
        if (secondByte < 0x80 || secondByte > 0xbf ||
            (firstByte == 0xe0 && secondByte < 0xa0) ||
            (firstByte == 0xed && secondByte > 0x9f) ||
            (firstByte == 0xf0 && secondByte < 0x90) ||
            (firstByte == 0xf4 && secondByte > 0x8f)) {
            return false;
        }

        for (std::size_t offset = 2; offset < sequenceLength; ++offset) {
            const auto nextByte = static_cast<unsigned char>(value[index + offset]);
            if (nextByte < 0x80 || nextByte > 0xbf) {
                return false;
            }
        }

        index += sequenceLength;
    }
    return true;
}

int readInteger(PGresult* result, int row, int column) {
    const char* value = PQgetvalue(result, row, column);
    char* end = nullptr;
    errno = 0;
    const long parsed = std::strtol(value, &end, 10);
    if (errno != 0 || end == value || *end != '\0' || parsed < 0 || parsed > 2147483647L) {
        throw std::runtime_error("PostgreSQL вернула некорректное целое значение");
    }
    return static_cast<int>(parsed);
}

std::string readText(PGresult* result, int row, int column) {
    return {PQgetvalue(result, row, column), static_cast<std::size_t>(PQgetlength(result, row, column))};
}

Student readStudent(PGresult* result, int row) {
    Student student;
    student.id = readInteger(result, row, 0);
    student.studentCode = readText(result, row, 1);
    student.name = readText(result, row, 2);
    student.group = readText(result, row, 3);
    student.subject = readText(result, row, 4);
    student.term = readInteger(result, row, 5);
    student.grade = readInteger(result, row, 6);
    student.attendance = readInteger(result, row, 7);
    student.labs = readInteger(result, row, 8);
    return student;
}

std::vector<Student> readStudents(PGresult* result) {
    const int rowCount = PQntuples(result);
    std::vector<Student> students;
    students.reserve(static_cast<std::size_t>(rowCount));
    for (int row = 0; row < rowCount; ++row) {
        students.push_back(readStudent(result, row));
    }
    return students;
}

std::vector<CoursePlan> readCoursePlans(PGresult* result) {
    std::vector<CoursePlan> plans;
    for (int row = 0; row < PQntuples(result); ++row) {
        std::string subject = PQgetvalue(result, row, 0);
        const int term = readInteger(result, row, 1);
        if (plans.empty() || plans.back().subject != subject || plans.back().term != term) {
            plans.push_back({std::move(subject), term, readInteger(result, row, 2), {}});
        }
        if (!PQgetisnull(result, row, 3)) {
            plans.back().works.push_back({
                readInteger(result, row, 3), PQgetvalue(result, row, 4),
                readInteger(result, row, 5), PQgetvalue(result, row, 6),
                *PQgetvalue(result, row, 7) == 't'
            });
        }
    }
    return plans;
}

bool samePlanContents(const CoursePlan& left, const CoursePlan& right) {
    if (left.subject != right.subject || left.term != right.term || left.passPoints != right.passPoints) {
        return false;
    }
    return std::equal(left.works.begin(), left.works.end(), right.works.begin(), right.works.end(),
                      [](const CourseWork& a, const CourseWork& b) {
        return a.name == b.name && a.maxPoints == b.maxPoints &&
               a.dueDate == b.dueDate && a.required == b.required;
    });
}

bool sameStoredPlan(const CoursePlan& left, const CoursePlan& right) {
    return samePlanContents(left, right) &&
           std::equal(left.works.begin(), left.works.end(), right.works.begin(),
                      [](const CourseWork& a, const CourseWork& b) { return a.id == b.id; });
}

std::uint32_t readCopyRowCount(PGresult* result) {
    const char* countText = PQcmdTuples(result);
    if (countText == nullptr || *countText == '\0') {
        return 0;
    }

    char* end = nullptr;
    errno = 0;
    const unsigned long count = std::strtoul(countText, &end, 10);
    if (errno != 0 || end == countText || *end != '\0' || count > 0xffffffffUL) {
        throw std::runtime_error("PostgreSQL вернула некорректное число обработанных записей");
    }
    return static_cast<std::uint32_t>(count);
}

class Transaction {
public:
    explicit Transaction(PGconn* connection, bool readSnapshot = false) : connection_(connection) {
        executeCommand(connection_, readSnapshot ? "BEGIN ISOLATION LEVEL REPEATABLE READ READ ONLY" : "BEGIN");
    }

    ~Transaction() {
        if (active_) {
            PGresult* result = PQexec(connection_, "ROLLBACK");
            if (result != nullptr) {
                PQclear(result);
            }
        }
    }

    void commit() {
        executeCommand(connection_, "COMMIT");
        active_ = false;
    }

private:
    PGconn* connection_{};
    bool active_{true};
};

class RestrictedTemporaryFile {
public:
    explicit RestrictedTemporaryFile(const std::filesystem::path& destination) {
        if (destination.filename().empty()) {
            throw std::runtime_error("Не задано имя CSV-файла");
        }

        auto directory = destination.parent_path();
        if (directory.empty()) {
            directory = ".";
        }
        auto templatePath = directory / (destination.filename().string() + ".tmp.XXXXXX");
        auto templateName = templatePath.string();
        std::vector<char> writableName(templateName.begin(), templateName.end());
        writableName.push_back('\0');

        const int descriptor = ::mkstemp(writableName.data());
        if (descriptor < 0) {
            throw std::runtime_error("Не удалось безопасно создать временный CSV-файл");
        }

        path_ = writableName.data();
        file_ = ::fdopen(descriptor, "wb");
        if (file_ == nullptr) {
            ::close(descriptor);
            std::error_code ignored;
            std::filesystem::remove(path_, ignored);
            throw std::runtime_error("Не удалось открыть временный CSV-файл");
        }
    }

    ~RestrictedTemporaryFile() {
        if (file_ != nullptr) {
            std::fclose(file_);
        }
        if (!committed_) {
            std::error_code ignored;
            std::filesystem::remove(path_, ignored);
        }
    }

    RestrictedTemporaryFile(const RestrictedTemporaryFile&) = delete;
    RestrictedTemporaryFile& operator=(const RestrictedTemporaryFile&) = delete;

    bool write(const char* data, std::size_t size) {
        return std::fwrite(data, 1, size, file_) == size;
    }

    void finish() {
        if (std::fflush(file_) != 0 || ::fsync(::fileno(file_)) != 0) {
            throw std::runtime_error("Не удалось полностью записать CSV-файл");
        }

        std::FILE* file = std::exchange(file_, nullptr);
        if (std::fclose(file) != 0) {
            throw std::runtime_error("Не удалось закрыть CSV-файл");
        }
    }

    void commit(const std::filesystem::path& destination) {
        if (file_ != nullptr) {
            throw std::runtime_error("Временный CSV-файл ещё не закрыт");
        }

        std::error_code error;
        std::filesystem::rename(path_, destination, error);
        if (error) {
            throw std::runtime_error("Не удалось безопасно сохранить CSV-файл");
        }
        committed_ = true;
    }

private:
    std::filesystem::path path_;
    std::FILE* file_{};
    bool committed_{};
};
}

class StudentRepository::Impl {
public:
    explicit Impl(const std::filesystem::path& queryDirectory) {
        for (const auto& file : queryFiles) {
            queries_.emplace(file.query, readQuery(queryDirectory, file.fileName));
        }

        const std::string host = setting("DB_HOST", "127.0.0.1");
        const std::string rootCertificate = setting("DB_SSLROOTCERT", "");
        const std::array<std::string, 10> parameterValues{{
            host,
            setting("DB_PORT", "5432"),
            setting("DB_NAME", "grade_forecast"),
            "grade_forecast_app",
            "5",
            "grade_forecast",
            "UTF8",
            "-c statement_timeout=30000 -c lock_timeout=5000 -c idle_in_transaction_session_timeout=10000",
            isLoopbackHost(host) ? "disable" : "verify-full",
            rootCertificate
        }};
        const std::array<const char*, 11> parameterNames{{
            "host", "port", "dbname", "user", "connect_timeout", "application_name",
            "client_encoding", "options", "sslmode", "sslrootcert", nullptr
        }};
        std::array<const char*, 11> values{};
        for (std::size_t index = 0; index < parameterValues.size(); ++index) {
            if (index != parameterValues.size() - 1 || !parameterValues[index].empty()) {
                values[index] = parameterValues[index].c_str();
            }
        }

        connection_.reset(PQconnectdbParams(parameterNames.data(), values.data(), 0));
        if (!connection_ || PQstatus(connection_.get()) != CONNECTION_OK) {
            throw std::runtime_error(connection_ == nullptr
                                         ? "Не удалось создать подключение к PostgreSQL"
                                         : databaseError(connection_.get(), nullptr,
                                                         "Не удалось подключиться к PostgreSQL"));
        }

        checkedResult(connection_.get(), PQexec(connection_.get(), "SET search_path = pg_catalog"),
                      PGRES_COMMAND_OK, "Не удалось настроить подключение к PostgreSQL");
    }

    const std::string& sql(Query query) const {
        const auto found = queries_.find(query);
        if (found == queries_.end()) {
            throw std::runtime_error("SQL-запрос не найден");
        }
        return found->second;
    }

    PGconn* connection() const {
        return connection_.get();
    }

    Result run(Query query, const std::vector<std::string>& parameters,
               ExecStatusType expected, const char* action) const {
        return execute(connection(), sql(query), parameters, expected, action);
    }

    std::string scalar(Query query, const std::vector<std::string>& values = {}) const {
        const auto result = run(query, values, PGRES_TUPLES_OK, "Ошибка при работе с учётной записью");
        if (PQntuples(result.get()) != 1 || PQnfields(result.get()) != 1) {
            throw std::runtime_error("Неожиданный ответ службы учётных записей");
        }
        return readText(result.get(), 0, 0);
    }

    void insertCourseWorks(const CoursePlan& plan) const {
        int position = 1;
        for (const auto& work : plan.works) {
            run(Query::CourseWorkInsert,
                {plan.subject, std::to_string(plan.term), std::to_string(position), work.name,
                 std::to_string(work.maxPoints), work.dueDate, work.required ? "true" : "false"},
                PGRES_COMMAND_OK, "Не удалось сохранить работу в плане");
            ++position;
        }
    }

    void lockCoursePlan(const std::vector<std::string>& key) const {
        const auto result = run(Query::CoursePlanLock, key, PGRES_TUPLES_OK,
                                "Не удалось получить доступ к плану дисциплины");
        if (PQntuples(result.get()) != 1) {
            throw std::runtime_error("План дисциплины больше не найден");
        }
    }

    void lockUnchangedRecord(const Student& original) const {
        const auto locked = run(Query::CourseRecordLock,
                                {std::to_string(original.id), original.subject, std::to_string(original.term)},
                                PGRES_TUPLES_OK, "Не удалось проверить учебную запись");
        if (PQntuples(locked.get()) != 1 || readInteger(locked.get(), 0, 0) != original.grade ||
            readInteger(locked.get(), 0, 1) != original.attendance || readInteger(locked.get(), 0, 2) != original.labs) {
            throw std::runtime_error("Учебная запись изменилась или удалена. Откройте запись заново");
        }
    }

private:
    std::unique_ptr<PGconn, decltype(&PQfinish)> connection_{nullptr, &PQfinish};
    std::map<Query, std::string> queries_;
};

StudentRepository::StudentRepository(std::filesystem::path queryDirectory)
    : impl_(std::make_unique<Impl>(queryDirectory)) {}

StudentRepository::~StudentRepository() = default;

bool StudentRepository::needsSetup() const {
    return impl_->scalar(Query::NeedsSetup) == "t";
}

bool StudentRepository::bootstrapAdmin(const std::string& login, const std::string& password) {
    if (!validLoginFormat(login) || !validPasswordFormat(password)) {
        throw std::invalid_argument("Проверьте логин и пароль администратора");
    }
    return impl_->scalar(Query::BootstrapAdmin, {login, password}) == "t";
}

bool StudentRepository::signIn(const std::string& login, const std::string& password) {
    if (!login_.empty()) {
        signOut();
    }
    const auto role = impl_->scalar(Query::SignIn, {login, password});
    if (role != "admin" && role != "teacher" && role != "student") {
        return false;
    }
    login_ = login;
    role_ = role;
    return true;
}

void StudentRepository::signOut() {
    login_.clear();
    role_.clear();
    impl_->scalar(Query::SignOut);
}

bool StudentRepository::touchSession() {
    return !role_.empty() && impl_->scalar(Query::TouchSession) == role_;
}

bool StudentRepository::sessionActive() const {
    return !role_.empty() && impl_->scalar(Query::SessionActive) == "t";
}

bool StudentRepository::changePassword(const std::string& oldPassword, const std::string& newPassword) {
    if (!validPasswordFormat(newPassword)) {
        throw std::invalid_argument("Новый пароль должен содержать от 8 до 128 печатных символов ASCII");
    }
    return impl_->scalar(Query::ChangePassword, {oldPassword, newPassword}) == "t";
}

const std::string& StudentRepository::login() const {
    return login_;
}

const std::string& StudentRepository::role() const {
    return role_;
}

void StudentRepository::addUser(const std::string& login, const std::string& password,
                                const std::string& role, const std::string& studentCode) {
    if (!validLoginFormat(login) || !validPasswordFormat(password)) {
        throw std::invalid_argument("Проверьте логин и пароль новой учётной записи");
    }
    impl_->scalar(Query::AddUser, {login, password, role, studentCode});
}

void StudentRepository::setEnabled(const std::string& login, bool enabled, bool unlockOnly) {
    impl_->scalar(Query::SetEnabled, {login, enabled ? "true" : "false", unlockOnly ? "true" : "false"});
}

void StudentRepository::assignGroup(const std::string& login, const std::string& subject,
                                    int term, const std::string& group) {
    impl_->scalar(Query::AssignGroup, {login, subject, std::to_string(term), group});
}

void StudentRepository::revokeGroup(const std::string& login, const std::string& subject,
                                    int term, const std::string& group) {
    impl_->scalar(Query::RevokeGroup, {login, subject, std::to_string(term), group});
}

std::vector<UserAccount> StudentRepository::users() const {
    const auto result = impl_->run(Query::ListUsers, {}, PGRES_TUPLES_OK, "Не удалось получить список пользователей");
    auto* rows = result.get();
    std::vector<UserAccount> accounts;
    for (int i = 0; i < PQntuples(rows); ++i) {
        accounts.push_back({readText(rows, i, 0), readText(rows, i, 1), readText(rows, i, 2),
                            readText(rows, i, 3) == "t", readText(rows, i, 4) == "t"});
    }
    return accounts;
}

std::vector<TeachingAssignment> StudentRepository::assignments() const {
    const auto result = impl_->run(Query::ListAssignments, {}, PGRES_TUPLES_OK, "Не удалось прочитать назначения");
    auto* rows = result.get();
    std::vector<TeachingAssignment> items;
    for (int i = 0; i < PQntuples(rows); ++i) {
        items.push_back({readText(rows, i, 0), readText(rows, i, 1), readInteger(rows, i, 2), readText(rows, i, 3)});
    }
    return items;
}

std::vector<AuditEntry> StudentRepository::audit() const {
    const auto result = impl_->run(Query::ListAudit, {}, PGRES_TUPLES_OK, "Не удалось прочитать журнал действий");
    auto* rows = result.get();
    std::vector<AuditEntry> events;
    for (int i = 0; i < PQntuples(rows); ++i) {
        events.push_back({readText(rows, i, 0), readText(rows, i, 1), readText(rows, i, 2),
                          readText(rows, i, 3), readText(rows, i, 4), readText(rows, i, 5)});
    }
    return events;
}

std::vector<Student> StudentRepository::all() const {
    const auto result = impl_->run(Query::SelectAll, {}, PGRES_TUPLES_OK, "Не удалось получить список студентов");
    return readStudents(result.get());
}

std::vector<Student> StudentRepository::byStudentCode(const std::string& studentCode) const {
    const auto result = impl_->run(Query::SelectByCode, {studentCode}, PGRES_TUPLES_OK,
                                  "Не удалось найти записи студента");
    return readStudents(result.get());
}

std::size_t StudentRepository::count() const {
    const auto result = impl_->run(Query::Count, {}, PGRES_TUPLES_OK, "Не удалось посчитать записи");
    const char* value = PQgetvalue(result.get(), 0, 0);
    char* end = nullptr;
    errno = 0;
    const auto parsed = std::strtoull(value, &end, 10);
    if (errno != 0 || end == value || *end != '\0' ||
        parsed > std::numeric_limits<std::size_t>::max()) {
        throw std::runtime_error("PostgreSQL вернула некорректное число записей");
    }
    return static_cast<std::size_t>(parsed);
}

std::optional<Student> StudentRepository::findById(int id) const {
    if (id < 1) {
        return std::nullopt;
    }

    const auto result = impl_->run(Query::SelectById, {std::to_string(id)}, PGRES_TUPLES_OK,
                                  "Не удалось найти запись");
    if (PQntuples(result.get()) == 0) {
        return std::nullopt;
    }
    return readStudent(result.get(), 0);
}

int StudentRepository::add(const Student& student) {
    validate(student);
    const std::vector<std::string> parameters{
        student.studentCode,
        student.name,
        student.group,
        student.subject,
        std::to_string(student.term),
        std::to_string(student.grade),
        std::to_string(student.attendance),
        std::to_string(student.labs)
    };
    const auto result = impl_->run(Query::Insert, parameters, PGRES_TUPLES_OK, "Не удалось добавить запись");
    if (PQntuples(result.get()) != 1) {
        throw std::runtime_error("У студента с таким кодом уже указаны другое ФИО или группа");
    }
    return readInteger(result.get(), 0, 0);
}

bool StudentRepository::update(const Student& original, const Student& student) {
    if (original.id < 1) {
        return false;
    }
    validate(student);
    Transaction transaction(impl_->connection());
    impl_->lockUnchangedRecord(original);
    if (student.subject == original.subject && student.term == original.term &&
        student.grade == original.grade && student.attendance == original.attendance && student.labs == original.labs) {
        transaction.commit();
        return true;
    }

    const std::vector<std::string> parameters{
        student.subject,
        std::to_string(student.term),
        std::to_string(student.grade),
        std::to_string(student.attendance),
        std::to_string(student.labs),
        std::to_string(original.id)
    };
    const auto result = impl_->run(Query::Update, parameters, PGRES_TUPLES_OK, "Не удалось изменить запись");
    transaction.commit();
    return PQntuples(result.get()) == 1;
}

bool StudentRepository::remove(const Student& original, const WorkScores& expectedScores) {
    if (original.id < 1) {
        return false;
    }
    Transaction transaction(impl_->connection());
    impl_->lockUnchangedRecord(original);
    if (workScores(original.id) != expectedScores) {
        throw std::runtime_error("Баллы за работы изменились. Удаление отменено. Проверьте результаты студента");
    }
    const auto result = impl_->run(Query::Delete, {std::to_string(original.id)}, PGRES_TUPLES_OK,
                                  "Не удалось удалить запись");
    if (PQntuples(result.get()) == 0) {
        transaction.commit();
        return false;
    }

    const int studentId = readInteger(result.get(), 0, 0);
    impl_->run(Query::DeleteOrphanStudent, {std::to_string(studentId)}, PGRES_COMMAND_OK,
               "Не удалось удалить студента без учебных записей");
    transaction.commit();
    return true;
}

std::vector<CoursePlan> StudentRepository::coursePlans() const {
    const auto result = impl_->run(Query::CoursePlansAll, {}, PGRES_TUPLES_OK,
                                   "Не удалось загрузить планы дисциплин");
    return readCoursePlans(result.get());
}

std::optional<CoursePlan> StudentRepository::coursePlan(const std::string& subject, int term) const {
    const auto result = impl_->run(Query::CoursePlanSelect, {subject, std::to_string(term)},
                                   PGRES_TUPLES_OK, "Не удалось загрузить план дисциплины");
    auto plans = readCoursePlans(result.get());
    if (plans.empty()) {
        return std::nullopt;
    }
    return std::move(plans.front());
}

std::vector<std::string> StudentRepository::courseGroups(const std::string& subject, int term) const {
    const auto result = impl_->run(Query::CourseGroups, {subject, std::to_string(term)}, PGRES_TUPLES_OK,
                                   "Не удалось получить группы по дисциплине");
    std::vector<std::string> groups;
    for (int row = 0; row < PQntuples(result.get()); ++row) {
        groups.emplace_back(PQgetvalue(result.get(), row, 0));
    }
    return groups;
}

std::optional<reports::CourseGroupData> StudentRepository::courseGroupData(
    const std::string& subject, int term, const std::string& group) const {
    Transaction transaction(impl_->connection(), true);
    auto plan = coursePlan(subject, term);
    if (!plan) {
        return std::nullopt;
    }
    const auto result = impl_->run(Query::CourseGroupScores, {subject, std::to_string(term), group},
                                   PGRES_TUPLES_OK, "Не удалось загрузить баллы группы");
    reports::CourseGroupData data{std::move(*plan), group, {}};
    for (int row = 0; row < PQntuples(result.get()); ++row) {
        const char* code = PQgetvalue(result.get(), row, 0);
        if (data.students.empty() || data.students.back().code != code) {
            data.students.push_back({code, PQgetvalue(result.get(), row, 1), {}});
        }
        if (!PQgetisnull(result.get(), row, 2)) {
            data.students.back().scores.emplace(readInteger(result.get(), row, 2),
                                                readInteger(result.get(), row, 3));
        }
    }
    transaction.commit();
    return data;
}

void StudentRepository::createCoursePlan(const CoursePlan& plan) {
    validateCoursePlan(plan);
    Transaction transaction(impl_->connection());
    const auto result = impl_->run(Query::CoursePlanInsert,
                                    {plan.subject, std::to_string(plan.term), std::to_string(plan.passPoints)},
                                    PGRES_TUPLES_OK, "Не удалось создать план дисциплины");
    if (PQntuples(result.get()) == 0) {
        throw std::runtime_error("Для этой дисциплины и семестра уже есть план");
    }
    impl_->insertCourseWorks(plan);
    transaction.commit();
}

void StudentRepository::updateCoursePlan(const CoursePlan& plan, const CoursePlan& original) {
    validateCoursePlan(plan);
    Transaction transaction(impl_->connection());
    const std::vector<std::string> key{plan.subject, std::to_string(plan.term)};
    impl_->lockCoursePlan(key);
    const auto currentPlan = coursePlan(plan.subject, plan.term);
    if (!currentPlan || !sameStoredPlan(*currentPlan, original)) {
        throw std::runtime_error("План дисциплины изменился. Откройте план заново");
    }
    if (samePlanContents(*currentPlan, plan)) {
        transaction.commit();
        return;
    }
    const auto result = impl_->run(Query::CoursePlanHasScores, key, PGRES_TUPLES_OK,
                                   "Не удалось проверить наличие баллов");
    if (PQntuples(result.get()) != 0) {
        throw std::runtime_error("План с выставленными баллами нельзя изменить");
    }

    impl_->run(Query::CoursePlanUpdate,
               {plan.subject, std::to_string(plan.term), std::to_string(plan.passPoints)},
               PGRES_COMMAND_OK, "Не удалось изменить проходной балл");
    impl_->run(Query::CourseWorksDelete, key, PGRES_COMMAND_OK, "Не удалось заменить работы в плане");
    impl_->insertCourseWorks(plan);
    transaction.commit();
}

WorkScores StudentRepository::workScores(int recordId) const {
    const auto result = impl_->run(Query::WorkScoresSelect, {std::to_string(recordId)},
                                   PGRES_TUPLES_OK, "Не удалось загрузить баллы");
    WorkScores scores;
    for (int row = 0; row < PQntuples(result.get()); ++row) {
        scores.emplace(readInteger(result.get(), row, 0), readInteger(result.get(), row, 1));
    }
    return scores;
}

void StudentRepository::saveWorkScores(int recordId, const CoursePlan& plan, const WorkScores& scores,
                                       const WorkScores& previous) {
    validateCoursePlan(plan);
    Transaction transaction(impl_->connection());
    impl_->lockCoursePlan({plan.subject, std::to_string(plan.term)});
    const auto currentPlan = coursePlan(plan.subject, plan.term);
    if (!currentPlan || !sameStoredPlan(*currentPlan, plan)) {
        throw std::runtime_error("План дисциплины изменился. Откройте окно баллов заново");
    }

    const std::string id = std::to_string(recordId);
    const auto lockedRecord = impl_->run(Query::CourseRecordLock, {id, plan.subject, std::to_string(plan.term)},
                                         PGRES_TUPLES_OK, "Не удалось получить доступ к выбранной записи");
    if (PQntuples(lockedRecord.get()) != 1) {
        throw std::runtime_error("Учебная запись удалена или относится к другой дисциплине либо семестру");
    }
    if (workScores(recordId) != previous) {
        throw std::runtime_error("Баллы уже изменились. Откройте окно баллов заново");
    }
    if (scores == previous) {
        transaction.commit();
        return;
    }
    for (const auto& [workId, points] : scores) {
        const auto* work = plan.findWork(workId);
        if (!work || points < 0 || points > work->maxPoints) {
            throw std::runtime_error("Проверьте баллы и состав работ в дисциплине");
        }
    }

    for (const auto& entry : previous) {
        if (scores.count(entry.first) == 0) {
            impl_->run(Query::WorkScoresClear, {id, std::to_string(entry.first)}, PGRES_COMMAND_OK,
                       "Не удалось снять оценку за работу");
        }
    }
    for (const auto& [workId, points] : scores) {
        const auto old = previous.find(workId);
        if (old != previous.end() && old->second == points) {
            continue;
        }
        impl_->run(Query::WorkScoreInsert, {id, std::to_string(workId), std::to_string(points)},
                   PGRES_COMMAND_OK, "Не удалось сохранить балл");
    }
    transaction.commit();
}

std::uint32_t StudentRepository::createBackup(const std::filesystem::path& destination) const {
    if (role_ != "teacher" || !sessionActive()) {
        throw std::runtime_error("Для работы с CSV нужен активный сеанс преподавателя");
    }
    RestrictedTemporaryFile output(destination);
    const auto count = exportCsv([&](const char* chunk, std::size_t size) {
        return output.write(chunk, size);
    });
    output.finish();
    output.commit(destination);
    return count;
}

std::string StudentRepository::journalCsv() const {
    if (role_ != "teacher" || !sessionActive()) {
        throw std::runtime_error("Для работы с CSV нужен активный сеанс преподавателя");
    }
    std::string result;
    exportCsv([&](const char* chunk, std::size_t size) {
        try {
            result.append(chunk, size);
            return true;
        } catch (const std::bad_alloc&) {
            return false;
        }
    });
    return result;
}

std::uint32_t StudentRepository::exportCsv(const std::function<bool(const char*, std::size_t)>& write) const {
    PGresult* rawCopy = PQexec(impl_->connection(), impl_->sql(Query::BackupExport).c_str());
    Result copyResult = checkedResult(impl_->connection(), rawCopy, PGRES_COPY_OUT,
                                      "Не удалось начать выгрузку резервной копии");
    bool fileTooLarge = false;
    bool writeFailed = false;
    std::uintmax_t totalBytes = 0;
    int copyStatus = 0;
    char* buffer = nullptr;
    while ((copyStatus = PQgetCopyData(impl_->connection(), &buffer, 0)) > 0) {
        const auto chunkSize = static_cast<std::uintmax_t>(copyStatus);
        if (chunkSize > maximumBackupSize - totalBytes) {
            fileTooLarge = true;
        } else {
            totalBytes += chunkSize;
            if (!fileTooLarge && !writeFailed) {
                writeFailed = !write(buffer, static_cast<std::size_t>(copyStatus));
            }
        }
        PQfreemem(buffer);
        buffer = nullptr;
    }

    const bool copyFailed = copyStatus == -2;
    Result finalResult(PQgetResult(impl_->connection()), &PQclear);
    if (copyFailed) {
        throw std::runtime_error(databaseError(impl_->connection(), finalResult.get(),
                                               "Ошибка при выгрузке CSV из PostgreSQL"));
    }
    if (!finalResult || PQresultStatus(finalResult.get()) != PGRES_COMMAND_OK) {
        throw std::runtime_error(databaseError(impl_->connection(), finalResult.get(),
                                               "Не удалось завершить выгрузку CSV"));
    }
    const auto rowCount = readCopyRowCount(finalResult.get());
    if (fileTooLarge) {
        throw std::runtime_error("Размер резервной копии превышает 64 МиБ");
    }
    if (writeFailed) {
        throw std::runtime_error("Ошибка записи резервной копии");
    }

    return rowCount;
}

std::uint32_t StudentRepository::restoreBackup(const std::filesystem::path& source) {
    if (role_ != "teacher" || !sessionActive()) {
        throw std::runtime_error("Для работы с CSV нужен активный сеанс преподавателя");
    }
    std::error_code error;
    const auto size = std::filesystem::file_size(source, error);
    if (error || size == 0 || size > maximumBackupSize) {
        throw std::runtime_error("CSV-файл резервной копии отсутствует, пуст или больше 64 МиБ");
    }

    std::ifstream input(source, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Не удалось открыть CSV-файл резервной копии");
    }

    Transaction transaction(impl_->connection());
    impl_->run(Query::BackupPrepare, {}, PGRES_COMMAND_OK, "Не удалось подготовить временную таблицу для восстановления");
    Result copyResult = checkedResult(
        impl_->connection(), PQexec(impl_->connection(), impl_->sql(Query::BackupImport).c_str()),
        PGRES_COPY_IN, "Не удалось начать восстановление из CSV");

    std::array<char, 16384> buffer{};
    std::uintmax_t totalBytes = 0;
    bool inputFailed = false;
    bool inputTooLarge = false;
    while (input) {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto bytesRead = input.gcount();
        if (bytesRead > 0) {
            const auto chunkSize = static_cast<std::uintmax_t>(bytesRead);
            if (chunkSize > maximumBackupSize - totalBytes) {
                inputFailed = true;
                inputTooLarge = true;
                break;
            }
            totalBytes += chunkSize;
            if (PQputCopyData(impl_->connection(), buffer.data(), static_cast<int>(bytesRead)) != 1) {
                inputFailed = true;
                break;
            }
        }
    }
    if (!input.eof() && input.fail()) {
        inputFailed = true;
    }

    const char* copyError = inputTooLarge ? "CSV backup exceeds the maximum size" :
                            inputFailed ? "Error reading CSV backup" : nullptr;
    if (PQputCopyEnd(impl_->connection(), copyError) != 1) {
        inputFailed = true;
    }

    Result finalResult(PQgetResult(impl_->connection()), &PQclear);
    if (inputTooLarge) {
        throw std::runtime_error("CSV-файл превышает 64 МиБ");
    }
    if (inputFailed) {
        throw std::runtime_error(databaseError(impl_->connection(), finalResult.get(),
                                               "Не удалось передать CSV в PostgreSQL"));
    }
    if (!finalResult || PQresultStatus(finalResult.get()) != PGRES_COMMAND_OK) {
        throw std::runtime_error(databaseError(impl_->connection(), finalResult.get(),
                                               "CSV-файл не соответствует структуре базы данных"));
    }

    const auto imported = readCopyRowCount(finalResult.get());
    if (imported == 0) {
        throw std::runtime_error("В файле нет записей. Журнал оставлен без изменений");
    }
    const auto inconsistentStudents = impl_->run(Query::ValidateBackupStudents, {}, PGRES_TUPLES_OK,
                                                 "Не удалось проверить CSV-файл");
    if (PQntuples(inconsistentStudents.get()) != 0) {
        throw std::runtime_error("В резервной копии для одного кода указаны разные имя или группа");
    }

    impl_->run(Query::LockForRestore, {}, PGRES_COMMAND_OK, "Не удалось получить доступ к таблицам для восстановления");
    impl_->run(Query::RestoreScope, {}, PGRES_COMMAND_OK, "Не удалось определить состав замены");
    const auto courseScores = impl_->run(Query::WorkScoresExist, {}, PGRES_TUPLES_OK,
                                         "Не удалось проверить наличие баллов за работы");
    if (PQntuples(courseScores.get()) != 0) {
        throw std::runtime_error("CSV не содержит баллов за работы. Для восстановления используйте полную копию PostgreSQL");
    }
    impl_->run(Query::ClearRecords, {}, PGRES_COMMAND_OK, "Не удалось удалить прежние учебные записи");
    impl_->run(Query::ClearStudents, {}, PGRES_COMMAND_OK, "Не удалось удалить прежние сведения о студентах");
    impl_->run(Query::RestoreStudents, {}, PGRES_COMMAND_OK, "Не удалось восстановить список студентов");
    const auto result = impl_->run(Query::RestoreRecords, {}, PGRES_COMMAND_OK,
                                   "Не удалось восстановить учебные записи");
    if (readCopyRowCount(result.get()) != imported || !sessionActive()) {
        throw std::runtime_error("Восстановление отменено. Проверьте записи и права доступа");
    }
    transaction.commit();
    return imported;
}

void StudentRepository::validate(const Student& student) {
    const bool validNumbers = student.term >= 1 && student.term <= 12 &&
                              student.grade >= 2 && student.grade <= 5 &&
                              student.attendance >= 0 && student.attendance <= 100 &&
                              student.labs >= 0 && student.labs <= 30;
    if (!validNumbers) {
        throw std::runtime_error("В записи есть числа вне допустимых диапазонов");
    }

    const auto validText = [](const std::string& value) {
        if (value.empty() || value.size() > 512 || value.find_first_not_of(' ') == std::string::npos ||
            !validUtf8(value)) {
            return false;
        }

        const auto characterCount = static_cast<std::size_t>(std::count_if(
            value.begin(), value.end(), [](unsigned char character) {
                return (character & 0xc0) != 0x80;
            }));
        if (characterCount > 128) {
            return false;
        }

        for (unsigned char character : value) {
            if (character < 0x20 || character == 0x7f) {
                return false;
            }
        }
        return true;
    };

    const bool validStudentCode = !student.studentCode.empty() && student.studentCode.size() <= 32 &&
                                  std::all_of(student.studentCode.begin(), student.studentCode.end(),
                                              [](unsigned char character) {
                                                  return (character >= 'A' && character <= 'Z') ||
                                                         (character >= 'a' && character <= 'z') ||
                                                         (character >= '0' && character <= '9') ||
                                                         character == '-' || character == '_';
                                              });
    if (!validStudentCode) {
        throw std::runtime_error("Код студента может содержать до 32 латинских букв, цифр, дефисов и подчеркиваний");
    }

    if (!validText(student.name) || !validText(student.group) || !validText(student.subject)) {
        throw std::runtime_error("Имя, группа и дисциплина должны быть заполнены корректным UTF-8 и содержать не более 128 символов");
    }
}
