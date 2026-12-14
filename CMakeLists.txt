cmake_minimum_required(VERSION 3.16)
project(grade_forecast VERSION 2.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_definitions(_POSIX_C_SOURCE=200809L)

find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets)
find_package(PostgreSQL REQUIRED)
find_library(ZIP_LIBRARY NAMES zip REQUIRED)

add_executable(grade_forecast
    main.cpp
    auth.cpp
    account_dialogs.cpp
    ui_style.cpp
    risk_file.cpp
    student_repository.cpp
    reports.cpp
    course_plan.cpp
    course_dialogs.cpp
    secure_export.cpp
    course_report_dialog.cpp
)

target_link_libraries(grade_forecast PRIVATE Qt6::Widgets PostgreSQL::PostgreSQL ${ZIP_LIBRARY})
target_compile_options(grade_forecast PRIVATE -Wall -Wextra -Wpedantic)

include(CTest)
if(BUILD_TESTING)
    add_executable(grade_forecast_checks
        tests.cpp
        auth.cpp
        student_repository.cpp
        reports.cpp
        course_plan.cpp
    )
    target_link_libraries(grade_forecast_checks PRIVATE PostgreSQL::PostgreSQL)
    target_compile_options(grade_forecast_checks PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME grade_forecast_checks COMMAND grade_forecast_checks)
    set_tests_properties(grade_forecast_checks PROPERTIES WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
    add_executable(course_plan_checks course_plan_tests.cpp course_plan.cpp reports.cpp)
    target_compile_options(course_plan_checks PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME course_plan_checks COMMAND course_plan_checks)

    add_executable(course_docker_check EXCLUDE_FROM_ALL
        course_docker_check.cpp
        auth.cpp
        account_dialogs.cpp
        ui_style.cpp
        risk_file.cpp
        course_dialogs.cpp
        secure_export.cpp
        course_report_dialog.cpp
        reports.cpp
        course_plan.cpp
        student_repository.cpp
    )
    target_link_libraries(course_docker_check PRIVATE Qt6::Widgets PostgreSQL::PostgreSQL ${ZIP_LIBRARY})
    target_compile_options(course_docker_check PRIVATE -Wall -Wextra -Wpedantic)
endif()
