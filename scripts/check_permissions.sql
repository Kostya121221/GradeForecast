\getenv pass GF_TEST_PASSWORD
BEGIN;
SET LOCAL ROLE grade_forecast_app;
DO $$
BEGIN
    IF has_table_privilege(current_user, 'grade_forecast.accounts', 'SELECT')
       OR has_table_privilege(current_user, 'grade_forecast.sessions', 'UPDATE')
       OR has_table_privilege(current_user, 'grade_forecast.audit_log', 'DELETE')
       OR has_table_privilege(current_user, 'grade_forecast.audit_log', 'UPDATE')
       OR has_table_privilege(current_user, 'grade_forecast.audit_log', 'INSERT')
       OR has_table_privilege(current_user, 'grade_forecast.assignments', 'INSERT') THEN
        RAISE EXCEPTION 'Лишние права служебной роли';
    END IF;
    IF EXISTS (SELECT FROM grade_forecast.academic_records)
       OR EXISTS (SELECT FROM grade_forecast.work_scores)
       OR EXISTS (SELECT FROM grade_forecast.students) THEN
        RAISE EXCEPTION 'Данные доступны до входа';
    END IF;
END;
$$;
SELECT grade_forecast.sign_in('pupil', :'pass');
DO $$
BEGIN
    IF (SELECT count(*) FROM grade_forecast.academic_records) <> 1
       OR (SELECT count(*) FROM grade_forecast.work_scores) <> 2 THEN
        RAISE EXCEPTION 'Неверная выборка студента';
    END IF;
END;
$$;
RESET ROLE;
UPDATE grade_forecast.sessions
SET last_seen = clock_timestamp() - interval '16 minutes'
WHERE pid = pg_backend_pid();
SET LOCAL ROLE grade_forecast_app;
DO $$
BEGIN
    IF grade_forecast.session_active() OR grade_forecast.touch_session() <> ''
       OR EXISTS (SELECT FROM grade_forecast.academic_records)
       OR EXISTS (SELECT FROM grade_forecast.work_scores)
       OR EXISTS (SELECT FROM grade_forecast.students) THEN
        RAISE EXCEPTION 'Не отозван просроченный сеанс';
    END IF;
END;
$$;
ROLLBACK;
\echo 'Проверены права служебной роли и истечение сеанса по серверному времени.'
