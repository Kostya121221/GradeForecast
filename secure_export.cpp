#include "secure_export.h"
#include "report_export.h"
#include "student_repository.h"
#include "ui_style.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <array>
#include <memory>
#include <zip.h>

namespace {
QByteArray askPassword(QWidget* parent) {
    QDialog dialog(parent);
    dialog.setWindowTitle("Пароль архива");
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(ui::header("Защита отчёта", "ZIP с шифрованием AES-256"));
    auto* hint = new QLabel("Задайте отдельный пароль от 12 символов. Передайте его получателю другим способом. Восстановить пароль архива нельзя.");
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto* form = new QFormLayout;
    auto* first = new QLineEdit;
    auto* again = new QLineEdit;
    for (auto* field : {first, again}) {
        field->setEchoMode(QLineEdit::Password);
        field->setMaxLength(128);
    }
    form->addRow("Пароль", first);
    form->addRow("Повторите пароль", again);
    layout->addLayout(form);
    auto* error = new QLabel;
    error->setProperty("tone", "warning");
    layout->addWidget(error);
    auto* buttons = new QDialogButtonBox;
    auto* accept = buttons->addButton("Создать ZIP", QDialogButtonBox::AcceptRole);
    ui::primary(accept);
    accept->setDefault(true);
    buttons->addButton("Отмена", QDialogButtonBox::RejectRole);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (first->text().trimmed().size() < 12 || first->text().contains(QChar::Null)) {
            error->setText("Укажите пароль длиной от 12 символов.");
        } else if (first->text() != again->text()) {
            error->setText("Пароли не совпадают.");
        } else {
            dialog.accept();
        }
    });
    first->setFocus();
    dialog.resize(560, dialog.sizeHint().height());
    if (dialog.exec() != QDialog::Accepted) return {};
    return first->text().toUtf8();
}

class ArchivePassword {
public:
    explicit ArchivePassword(QWidget* parent) : bytes(askPassword(parent)) {}
    ~ArchivePassword() { bytes.fill(0); }
    QByteArray bytes;
};

void writeEncrypted(QSaveFile& file, const char* entry, const std::string& contents, const char* password) {
    using Source = std::unique_ptr<zip_source_t, decltype(&zip_source_free)>;
    using Archive = std::unique_ptr<zip_t, decltype(&zip_discard)>;
    Source memory(zip_source_buffer_create(nullptr, 0, 0, nullptr), zip_source_free);
    if (!memory) throw std::runtime_error("Недостаточно памяти для архива.");
    Archive archive(zip_open_from_source(memory.get(), ZIP_CREATE | ZIP_TRUNCATE, nullptr), zip_discard);
    if (!archive) throw std::runtime_error("Не удалось создать ZIP.");
    zip_source_keep(memory.get());
    Source table(zip_source_buffer(archive.get(), contents.data(), contents.size(), 0), zip_source_free);
    if (!table || zip_file_add(archive.get(), entry, table.get(), ZIP_FL_ENC_UTF_8) != 0) {
        throw std::runtime_error("Не удалось подготовить данные.");
    }
    table.release();
    if (zip_file_set_encryption(archive.get(), 0, ZIP_EM_AES_256, password) < 0 ||
        zip_close(archive.get()) != 0) {
        throw std::runtime_error("Не удалось зашифровать файл. Архив не сохранён.");
    }
    archive.release();
    if (zip_source_open(memory.get()) < 0) throw std::runtime_error("Не удалось прочитать ZIP.");
    std::array<char, 16384> buffer{};
    zip_int64_t size;
    while ((size = zip_source_read(memory.get(), buffer.data(), buffer.size())) > 0) {
        if (file.write(buffer.data(), size) != size) break;
    }
    if (zip_source_close(memory.get()) != 0 || size != 0) throw std::runtime_error("Ошибка записи ZIP.");
}
}

void savePrivateArchive(QWidget* parent, StudentRepository& repository,
                        const char* entry, const std::string& contents) {
    QFileDialog picker(parent, "Сохранить защищённый архив", exportDirectory(), "Защищённый архив (*.zip)");
    picker.setAcceptMode(QFileDialog::AcceptSave);
    picker.setDefaultSuffix("zip");
    picker.selectFile(QFileInfo(QString::fromUtf8(entry)).baseName() + ".zip");
    if (picker.exec() != QDialog::Accepted) return;
    ArchivePassword password(parent);
    if (password.bytes.isEmpty()) return;
    const auto path = checkedFile(picker.selectedFiles().first(), "zip");
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)) {
        throw std::runtime_error("Ошибка открытия файла ZIP.");
    }
    writeEncrypted(file, entry, contents, password.bytes.constData());
    if (repository.role() != "teacher" || !repository.sessionActive()) {
        throw std::runtime_error("Сеанс завершён. Выгрузка отменена.");
    }
    if (!file.commit()) throw std::runtime_error("Не удалось сохранить ZIP.");
    QMessageBox::information(parent, "Выгрузка", "Архив с паролем сохранён.");
}
