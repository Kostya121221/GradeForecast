SELECT grade, attendance, labs
FROM grade_forecast.academic_records
WHERE id = $1 AND subject = $2 AND term = $3
FOR UPDATE;
