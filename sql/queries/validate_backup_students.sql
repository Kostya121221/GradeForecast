SELECT student_code
FROM pg_temp.backup_import_stage
GROUP BY student_code
HAVING COUNT(DISTINCT name) > 1 OR COUNT(DISTINCT student_group) > 1
LIMIT 1;
