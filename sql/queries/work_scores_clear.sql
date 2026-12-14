DELETE FROM grade_forecast.work_scores
WHERE record_id = $1 AND work_id = $2;
