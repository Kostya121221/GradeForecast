DELETE FROM grade_forecast.academic_records
WHERE id = $1::integer
RETURNING student_id;
