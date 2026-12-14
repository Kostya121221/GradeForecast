CREATE TEMPORARY TABLE backup_import_stage (
    student_code text NOT NULL,
    name text NOT NULL,
    student_group text NOT NULL,
    subject text NOT NULL,
    term smallint NOT NULL,
    grade smallint NOT NULL,
    attendance smallint NOT NULL,
    labs smallint NOT NULL
) ON COMMIT DROP;
