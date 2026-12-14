BEGIN;
SELECT pg_advisory_xact_lock(190701, 3);
SELECT to_regclass('grade_forecast.course_plans') IS NULL AS apply_course_plans \gset
\if :apply_course_plans
ALTER TABLE grade_forecast.academic_records
    ADD CONSTRAINT academic_records_plan_key UNIQUE (id, subject, term);

CREATE TABLE grade_forecast.course_plans (
    subject varchar(128) NOT NULL
        CHECK (btrim(subject) <> '' AND subject !~ '[[:cntrl:]]'),
    term smallint NOT NULL CHECK (term BETWEEN 1 AND 12),
    pass_points integer NOT NULL CHECK (pass_points BETWEEN 1 AND 30000),
    PRIMARY KEY (subject, term)
);

CREATE TABLE grade_forecast.course_works (
    id integer GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    subject varchar(128) NOT NULL,
    term smallint NOT NULL,
    position smallint NOT NULL CHECK (position BETWEEN 1 AND 30),
    name varchar(128) NOT NULL
        CHECK (btrim(name) <> '' AND name !~ '[[:cntrl:]]'),
    max_points smallint NOT NULL CHECK (max_points BETWEEN 1 AND 1000),
    due_date date CHECK (due_date BETWEEN DATE '0001-01-01' AND DATE '9999-12-31'),
    required boolean NOT NULL,
    FOREIGN KEY (subject, term) REFERENCES grade_forecast.course_plans (subject, term),
    UNIQUE (subject, term, position),
    UNIQUE (subject, term, name),
    UNIQUE (id, subject, term, max_points)
);

CREATE TABLE grade_forecast.work_scores (
    record_id integer NOT NULL,
    work_id integer NOT NULL,
    subject varchar(128) NOT NULL,
    term smallint NOT NULL,
    max_points smallint NOT NULL,
    points smallint NOT NULL CHECK (points BETWEEN 0 AND max_points),
    PRIMARY KEY (record_id, work_id),
    CONSTRAINT work_scores_record_plan_fkey FOREIGN KEY (record_id, subject, term)
        REFERENCES grade_forecast.academic_records (id, subject, term) ON DELETE CASCADE,
    FOREIGN KEY (work_id, subject, term, max_points)
        REFERENCES grade_forecast.course_works (id, subject, term, max_points)
);

CREATE INDEX work_scores_work_idx ON grade_forecast.work_scores (work_id);

GRANT SELECT ON grade_forecast.course_plans TO grade_forecast_app;
GRANT INSERT (subject, term, pass_points), UPDATE (pass_points)
    ON grade_forecast.course_plans TO grade_forecast_app;
GRANT SELECT, DELETE ON grade_forecast.course_works TO grade_forecast_app;
GRANT INSERT (subject, term, position, name, max_points, due_date, required)
    ON grade_forecast.course_works TO grade_forecast_app;
GRANT USAGE ON SEQUENCE grade_forecast.course_works_id_seq TO grade_forecast_app;
GRANT SELECT, DELETE ON grade_forecast.work_scores TO grade_forecast_app;
GRANT INSERT (record_id, work_id, subject, term, max_points, points)
    ON grade_forecast.work_scores TO grade_forecast_app;
\endif
COMMIT;
