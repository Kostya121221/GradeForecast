COPY (
    SELECT s.student_code,
           s.full_name AS name,
           s.group_name AS student_group,
           ar.subject,
           ar.term,
           ar.grade,
           ar.attendance,
           ar.labs
    FROM grade_forecast.academic_records AS ar
    JOIN grade_forecast.students AS s ON s.id = ar.student_id
    ORDER BY s.student_code, ar.term, ar.subject, ar.id
) TO STDOUT WITH (FORMAT CSV, HEADER TRUE, ENCODING 'UTF8');
