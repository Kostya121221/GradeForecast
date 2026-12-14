#pragma once

#include <string>

struct Student {
    int id{};
    std::string studentCode;
    std::string name;
    std::string group;
    std::string subject;
    int term{};
    int grade{};
    int attendance{};
    int labs{};
};
