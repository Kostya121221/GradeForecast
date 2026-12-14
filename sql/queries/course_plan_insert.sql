INSERT INTO grade_forecast.course_plans (subject, term, pass_points)
VALUES ($1, $2, $3)
ON CONFLICT (subject, term) DO NOTHING
RETURNING 1;
