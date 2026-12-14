SELECT ar.id, s.student_code, s.full_name, s.group_name,
       ar.subject, ar.term, ar.grade, ar.attendance, ar.labs
FROM grade_forecast.academic_records AS ar
JOIN grade_forecast.students AS s ON s.id = ar.student_id
WHERE s.student_code = $1::text
ORDER BY ar.term, ar.subject, ar.id;
