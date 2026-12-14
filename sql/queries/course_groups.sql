SELECT DISTINCT s.group_name
FROM grade_forecast.academic_records AS r
JOIN grade_forecast.students AS s ON s.id = r.student_id
WHERE r.subject = $1 AND r.term = $2
ORDER BY s.group_name;
