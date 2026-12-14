SELECT work_id, points
FROM grade_forecast.work_scores
WHERE record_id = $1
ORDER BY work_id;
