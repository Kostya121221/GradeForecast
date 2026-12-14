SELECT 1
FROM grade_forecast.work_scores AS score
JOIN pg_temp.restore_scope AS scope ON scope.id = score.record_id
LIMIT 1;
