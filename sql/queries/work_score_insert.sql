INSERT INTO grade_forecast.work_scores (record_id, work_id, subject, term, max_points, points)
SELECT $1, id, subject, term, max_points, $3
FROM grade_forecast.course_works
WHERE id = $2
ON CONFLICT (record_id, work_id) DO UPDATE SET points = EXCLUDED.points;
