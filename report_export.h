#pragma once

#include <QDir>
#include <QSaveFile>
#include <QFileInfo>
#include <QString>
#include <sys/stat.h>
#include <unistd.h>
#include <stdexcept>
#include <string>

inline QString exportDirectory() {
    if (qEnvironmentVariableIsSet("GF_PRIVATE_EXPORTS")) {
        return QDir::home().filePath(".local/share/GradeForecast/exports");
    }
    if (QDir("/exports").exists()) {
        return "/exports";
    }
    return QDir::current().filePath("exports");
}

inline QString checkedFile(const QString& path, const QString& extension) {
    const QFileInfo target(path);
    const QFileInfo folder(exportDirectory());
    struct stat status{};
    const auto name = QFile::encodeName(target.absoluteFilePath());
    if (target.exists() && (lstat(name.constData(), &status) != 0 ||
            !S_ISREG(status.st_mode) || status.st_nlink != 1 || status.st_uid != geteuid())) {
        throw std::runtime_error("Выберите собственный файл без дополнительных ссылок.");
    }
    if (!folder.isDir() || folder.isSymLink() || target.isSymLink() ||
        target.dir().canonicalPath() != folder.canonicalFilePath() ||
        target.suffix().compare(extension, Qt::CaseInsensitive) != 0 ||
        target.fileName().startsWith('.') || (target.exists() && !target.isFile())) {
        throw std::runtime_error(QString("Выберите обычный файл .%1 в папке %2.")
                                 .arg(extension, folder.absoluteFilePath()).toStdString());
    }
    return QDir(folder.canonicalFilePath()).filePath(target.fileName());
}

inline void saveTsv(const QString& path, const std::string& contents) {
    QSaveFile file(checkedFile(path, "tsv"));
    const auto size = static_cast<qint64>(contents.size());
    if (!file.open(QIODevice::WriteOnly) ||
        !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
        file.write(contents.data(), size) != size || !file.commit()) {
        throw std::runtime_error("Не удалось сохранить файл. Проверьте права доступа и свободное место.");
    }
}
