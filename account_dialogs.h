#pragma once

#include <QMainWindow>
#include <QMessageBox>
#include <exception>
#include <memory>

class StudentRepository;

void showAppError(QWidget* parent, const QString& title, const std::exception& error,
                  QMessageBox::Icon icon = QMessageBox::Warning);
bool confirmAction(QWidget* parent, const QString& title, const QString& question);
bool authenticate(StudentRepository& store, const QString& notice);
bool runSession(StudentRepository& store, QMainWindow& window, QString& notice);
std::unique_ptr<QMainWindow> createAdminWindow(StudentRepository& store);
std::unique_ptr<QMainWindow> createStudentWindow(StudentRepository& store);
