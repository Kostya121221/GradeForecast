INSERT INTO grade_forecast.academic_records
    (student_id, subject, term, grade, attendance, labs)
SELECT s.student_id, staged.subject, staged.term, staged.grade, staged.attendance, staged.labs
FROM pg_temp.backup_import_stage AS staged
JOIN pg_temp.resolved_students AS s ON s.student_code = staged.student_code;
