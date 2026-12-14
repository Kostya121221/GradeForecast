UPDATE grade_forecast.course_plans
SET pass_points = $3
WHERE subject = $1 AND term = $2;
