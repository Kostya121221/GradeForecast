SELECT p.subject, p.term, p.pass_points, w.id, w.name, w.max_points,
       to_char(w.due_date, 'YYYY-MM-DD'), w.required
FROM grade_forecast.course_plans AS p
LEFT JOIN grade_forecast.course_works AS w USING (subject, term)
ORDER BY p.subject, p.term, w.position;
