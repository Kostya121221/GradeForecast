#pragma once

#include "student.h"

#include <string>
#include <vector>

namespace riskFile {
void save(const std::vector<Student>& records, const std::string& login = {});
std::vector<Student> load(const std::string& login = {});
}
