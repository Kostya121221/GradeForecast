DELETE FROM grade_forecast.students AS s
USING pg_temp.replaced_students AS old
WHERE s.id = old.student_id;
