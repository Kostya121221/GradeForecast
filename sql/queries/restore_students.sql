CREATE TEMPORARY TABLE resolved_students ON COMMIT DROP AS
SELECT student_code,
       grade_forecast.resolve_student(student_code, name, student_group, subject, term) AS student_id
FROM (
    SELECT DISTINCT ON (student_code) student_code, name, student_group, subject, term
    FROM pg_temp.backup_import_stage
    ORDER BY student_code
) AS staged;
