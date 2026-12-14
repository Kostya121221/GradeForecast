CREATE TEMPORARY TABLE replaced_students ON COMMIT DROP AS
WITH removed AS (
    DELETE FROM grade_forecast.academic_records AS r
    USING pg_temp.restore_scope AS scope
    WHERE r.id = scope.id
    RETURNING r.student_id
)
SELECT DISTINCT student_id FROM removed;
