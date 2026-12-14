#include "risk_file.h"
#include "student_repository.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDataStream>
#include <QFile>
#include <QFileInfo>
#include <sys/stat.h>
#include <unistd.h>
#include <QSaveFile>

#include <stdexcept>
#include <utility>

namespace {
QString fileName(const std::string& login) {
    if (login.empty()) {
        return QStringLiteral("students_at_risk.dat");
    }
    const auto hash = QCryptographicHash::hash(QByteArray::fromStdString(login), QCryptographicHash::Sha256);
    return QStringLiteral("students_at_risk_%1.dat").arg(QString::fromLatin1(hash.toHex()));
}

QString privatePath(const std::string& login) {
    const QString name = fileName(login);
    struct stat status{};
    if (lstat(QFile::encodeName(name).constData(), &status) == 0 &&
        (!S_ISREG(status.st_mode) || status.st_uid != geteuid() || status.st_nlink != 1)) {
        throw std::runtime_error("Файл риска должен быть обычным файлом текущего пользователя");
    }
    return name;
}

constexpr quint32 magic = 0x47465231;
constexpr quint32 maxRows = 10000;
constexpr qint64 maxFileSize = 24 * 1024 * 1024;
constexpr quint16 maxTextSize = 512;

std::runtime_error invalidFile() {
    return std::runtime_error("Файл риска повреждён или имеет неизвестный формат");
}

void writeText(QDataStream& stream, const std::string& value) {
    stream << static_cast<quint16>(value.size());
    stream.writeRawData(value.data(), static_cast<int>(value.size()));
}

std::string readText(QDataStream& stream) {
    quint16 size{};
    stream >> size;
    if (stream.status() != QDataStream::Ok || size > maxTextSize) {
        throw invalidFile();
    }
    std::string value(size, '\0');
    if (stream.readRawData(value.data(), size) != size) {
        throw invalidFile();
    }
    return value;
}
}

void riskFile::save(const std::vector<Student>& records, const std::string& login) {
    if (records.size() > maxRows) {
        throw std::runtime_error("В файл риска можно записать не более 10 000 записей");
    }
    QSaveFile file(privatePath(login));
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)) {
        throw std::runtime_error("Не удалось открыть файл риска для записи");
    }
    QDataStream stream(&file);
    stream << magic << static_cast<quint32>(records.size());
    for (const auto& record : records) {
        StudentRepository::validate(record);
        writeText(stream, record.studentCode);
        writeText(stream, record.name);
        writeText(stream, record.group);
        writeText(stream, record.subject);
        stream << qint32(record.id) << qint16(record.term) << qint16(record.grade)
               << qint16(record.attendance) << qint16(record.labs);
    }
    if (stream.status() != QDataStream::Ok || !file.commit()) {
        throw std::runtime_error("Не удалось сохранить файл риска");
    }
}

std::vector<Student> riskFile::load(const std::string& login) {
    QFile file(privatePath(login));
    if (!file.open(QIODevice::ReadOnly)) {
        throw std::runtime_error("Не удалось открыть файл риска. Сначала сформируйте его");
    }
    if (file.size() > maxFileSize) {
        throw invalidFile();
    }
    QDataStream stream(&file);
    quint32 signature{}, count{};
    stream >> signature >> count;
    if (stream.status() != QDataStream::Ok || signature != magic || count > maxRows) {
        throw invalidFile();
    }
    std::vector<Student> records;
    records.reserve(count);
    for (quint32 i = 0; i < count; ++i) {
        Student record;
        record.studentCode = readText(stream);
        record.name = readText(stream);
        record.group = readText(stream);
        record.subject = readText(stream);
        qint32 id{};
        qint16 term{}, grade{}, attendance{}, labs{};
        stream >> id >> term >> grade >> attendance >> labs;
        if (stream.status() != QDataStream::Ok || id < 1) {
            throw invalidFile();
        }
        record.id = id;
        record.term = term;
        record.grade = grade;
        record.attendance = attendance;
        record.labs = labs;
        StudentRepository::validate(record);
        records.push_back(std::move(record));
    }
    if (!file.atEnd()) {
        throw invalidFile();
    }
    return records;
}
