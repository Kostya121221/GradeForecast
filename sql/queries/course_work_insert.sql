INSERT INTO grade_forecast.course_works (subject, term, position, name, max_points, due_date, required)
VALUES ($1, $2, $3, $4, $5, NULLIF($6, '')::date, $7);
