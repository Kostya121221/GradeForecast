#pragma once

#include <string>
class StudentRepository;
class QWidget;

void savePrivateArchive(QWidget* parent, StudentRepository& repository,
                        const char* entry, const std::string& contents);
