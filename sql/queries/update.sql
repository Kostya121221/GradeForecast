UPDATE grade_forecast.academic_records
SET subject = $1::varchar,
    term = $2::smallint,
    grade = $3::smallint,
    attendance = $4::smallint,
    labs = $5::smallint
WHERE id = $6::integer
RETURNING id;
