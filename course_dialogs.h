#pragma once

class QWidget;
class StudentRepository;
struct Student;
struct CoursePlan;

void editCoursePlans(QWidget* parent, StudentRepository& store);
bool createCoursePlanFor(QWidget* parent, StudentRepository& store, const Student& student);
void showCourseProgress(QWidget* parent, StudentRepository& store, const Student& student,
                        const CoursePlan& plan);
