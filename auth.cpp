#include "auth.h"

#include <algorithm>

bool validLoginFormat(const std::string& login) {
    return login.size() >= 3 && login.size() <= 32 &&
           std::all_of(login.begin(), login.end(), [](unsigned char ch) {
               return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                      (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' || ch == '.';
           });
}

bool validPasswordFormat(const std::string& password) {
    return password.size() >= 8 && password.size() <= 128 &&
           password.find_first_not_of(' ') != std::string::npos &&
           std::all_of(password.begin(), password.end(), [](unsigned char ch) {
               return ch >= 32 && ch <= 126;
           });
}
