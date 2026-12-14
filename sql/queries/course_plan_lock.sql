SELECT 1
FROM grade_forecast.course_plans
WHERE subject = $1 AND term = $2
FOR UPDATE;
