SELECT s.student_code, s.full_name, ws.work_id, ws.points
FROM grade_forecast.academic_records AS r
JOIN grade_forecast.students AS s ON s.id = r.student_id
LEFT JOIN grade_forecast.work_scores AS ws ON ws.record_id = r.id
WHERE r.subject = $1 AND r.term = $2 AND s.group_name = $3
ORDER BY s.full_name, s.student_code, ws.work_id;
