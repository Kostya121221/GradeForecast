DELETE FROM grade_forecast.course_works
WHERE subject = $1 AND term = $2;
