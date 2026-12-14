COPY pg_temp.backup_import_stage
    (student_code, name, student_group, subject, term, grade, attendance, labs)
FROM STDIN WITH (FORMAT CSV, HEADER MATCH, ENCODING 'UTF8');
