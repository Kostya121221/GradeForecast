SELECT 1
FROM grade_forecast.course_works AS w
JOIN grade_forecast.work_scores AS s ON s.work_id = w.id
WHERE w.subject = $1 AND w.term = $2
LIMIT 1;
