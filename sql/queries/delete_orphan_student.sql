DELETE FROM grade_forecast.students AS s
WHERE s.id = $1::integer
  AND NOT EXISTS (
      SELECT 1
      FROM grade_forecast.academic_records AS ar
      WHERE ar.student_id = s.id
  );
