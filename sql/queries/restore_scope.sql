CREATE TEMPORARY TABLE restore_scope ON COMMIT DROP AS
SELECT r.id
FROM grade_forecast.academic_records AS r
JOIN grade_forecast.students AS s ON s.id = r.student_id
WHERE EXISTS (
    SELECT 1 FROM pg_temp.backup_import_stage AS imported
    WHERE imported.subject = r.subject AND imported.term = r.term
      AND imported.student_group = s.group_name
);
