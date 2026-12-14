BEGIN;
SELECT pg_advisory_xact_lock(190701, 4);
DO $$
BEGIN
    IF EXISTS (SELECT FROM pg_auth_members WHERE member = 'grade_forecast_app'::regrole)
       OR EXISTS (SELECT FROM pg_roles WHERE rolname = 'grade_forecast_app'
                  AND (rolsuper OR rolcreaterole OR rolcreatedb OR rolreplication OR rolbypassrls)) THEN
        RAISE EXCEPTION 'Проверьте привилегии и членство служебной роли PostgreSQL';
    END IF;
END;
$$;

SELECT to_regclass('grade_forecast.accounts') IS NULL AS apply_accounts \gset
\if :apply_accounts
SET LOCAL search_path = pg_catalog, grade_forecast, pg_temp;
REVOKE CREATE ON SCHEMA public, grade_forecast FROM PUBLIC, grade_forecast_app;
CREATE EXTENSION IF NOT EXISTS pgcrypto WITH SCHEMA public;
CREATE TABLE grade_forecast.accounts (
    login text PRIMARY KEY CHECK (login COLLATE "C" ~ '^[A-Za-z0-9_.-]{3,32}$'),
    password_hash text NOT NULL,
    role text NOT NULL CHECK (role IN ('admin', 'teacher', 'student')),
    student_id integer UNIQUE REFERENCES grade_forecast.students (id) ON DELETE RESTRICT,
    enabled boolean NOT NULL DEFAULT true,
    failed_attempts smallint NOT NULL DEFAULT 0 CHECK (failed_attempts BETWEEN 0 AND 5),
    locked_until timestamptz,
    CHECK ((role = 'student') = (student_id IS NOT NULL)),
    CHECK ((failed_attempts = 5) = (locked_until IS NOT NULL))
);

CREATE UNIQUE INDEX one_administrator ON grade_forecast.accounts (role) WHERE role = 'admin';

CREATE TABLE grade_forecast.assignments (
    login text NOT NULL REFERENCES grade_forecast.accounts (login),
    subject varchar(128) NOT NULL CHECK (btrim(subject) <> '' AND subject !~ '[[:cntrl:]]'),
    term smallint NOT NULL CHECK (term BETWEEN 1 AND 12),
    group_name varchar(128) NOT NULL CHECK (btrim(group_name) <> '' AND group_name !~ '[[:cntrl:]]'),
    PRIMARY KEY (login, subject, term, group_name)
);

CREATE UNLOGGED TABLE grade_forecast.sessions (
    pid integer PRIMARY KEY,
    backend_start timestamptz NOT NULL,
    login text NOT NULL REFERENCES grade_forecast.accounts (login),
    last_seen timestamptz NOT NULL DEFAULT clock_timestamp()
);

CREATE TABLE grade_forecast.audit_log (
    id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    occurred_at timestamptz NOT NULL DEFAULT clock_timestamp(),
    actor text NOT NULL,
    action text NOT NULL,
    target text NOT NULL,
    old_value text,
    new_value text
);

REVOKE ALL ON grade_forecast.accounts, grade_forecast.assignments, grade_forecast.sessions,
    grade_forecast.audit_log FROM PUBLIC, grade_forecast_app;
REVOKE ALL ON ALL SEQUENCES IN SCHEMA grade_forecast FROM PUBLIC, grade_forecast_app;

ALTER TABLE grade_forecast.academic_records
    DROP CONSTRAINT academic_records_student_id_fkey,
    ADD CONSTRAINT academic_records_student_id_fkey FOREIGN KEY (student_id)
        REFERENCES grade_forecast.students (id) ON UPDATE RESTRICT ON DELETE RESTRICT;
REVOKE INSERT (student_code, full_name, group_name), UPDATE (student_code, full_name, group_name)
    ON grade_forecast.students FROM grade_forecast_app;
GRANT UPDATE (points) ON grade_forecast.work_scores TO grade_forecast_app;

CREATE FUNCTION grade_forecast.backend_started() RETURNS timestamptz
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
    SELECT pg_stat_get_backend_start(slot)
    FROM pg_stat_get_backend_idset() AS slot
    WHERE pg_stat_get_backend_pid(slot) = pg_backend_pid()
$$;

CREATE FUNCTION grade_forecast.active_account()
RETURNS TABLE (login text, role text, student_id integer) ROWS 1
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
    SELECT a.login, a.role, a.student_id
    FROM sessions s JOIN accounts a USING (login)
    WHERE s.pid = pg_backend_pid() AND s.backend_start = backend_started()
      AND s.last_seen > clock_timestamp() - interval '15 minutes' AND a.enabled
$$;

CREATE FUNCTION grade_forecast.require_admin() RETURNS text
LANGUAGE plpgsql STABLE SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
DECLARE
    actor text;
BEGIN
    SELECT login INTO actor FROM active_account() WHERE role = 'admin';
    IF actor IS NULL THEN
        RAISE EXCEPTION 'Доступ разрешён только администратору';
    END IF;
    RETURN actor;
END;
$$;

CREATE FUNCTION grade_forecast.log_event(p_actor text, p_action text, p_target text,
                                        p_old text DEFAULT NULL, p_new text DEFAULT NULL)
RETURNS void
LANGUAGE sql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
    INSERT INTO audit_log (actor, action, target, old_value, new_value)
    VALUES (p_actor, p_action, p_target, p_old, p_new)
$$;

CREATE FUNCTION grade_forecast.needs_setup() RETURNS boolean
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
    SELECT NOT EXISTS (SELECT FROM accounts)
$$;

CREATE FUNCTION grade_forecast.bootstrap_admin(p_login text, p_password text) RETURNS boolean
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
BEGIN
    PERFORM pg_advisory_xact_lock(190701, 40);
    IF NOT needs_setup() THEN
        RETURN false;
    END IF;
    IF p_login IS NULL OR p_login COLLATE "C" !~ '^[A-Za-z0-9_.-]{3,32}$' THEN
        RAISE EXCEPTION 'Недопустимый логин администратора';
    END IF;
    INSERT INTO accounts (login, password_hash, role)
    VALUES (p_login, make_hash(p_password), 'admin')
    ON CONFLICT DO NOTHING;
    IF NOT FOUND THEN
        RETURN false;
    END IF;
    PERFORM log_event(p_login, 'Создание администратора', p_login);
    RETURN true;
END;
$$;

CREATE FUNCTION grade_forecast.verify_credentials(p_login text, p_password text) RETURNS text
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
DECLARE
    person accounts%ROWTYPE;
    candidate text;
    failures integer;
BEGIN
    SELECT * INTO person FROM accounts WHERE login = p_login FOR UPDATE;
    candidate := encode(public.digest(coalesce(p_password, ''), 'sha256'), 'hex');
    IF person.login IS NULL OR NOT person.enabled OR person.locked_until > clock_timestamp() THEN
        PERFORM public.crypt(candidate, public.gen_salt('bf', 11));
        RETURN '';
    END IF;
    IF public.crypt(candidate, person.password_hash) <> person.password_hash THEN
        failures := CASE WHEN person.locked_until IS NULL THEN person.failed_attempts + 1 ELSE 1 END;
        UPDATE accounts SET failed_attempts = failures,
            locked_until = CASE WHEN failures = 5 THEN clock_timestamp() + interval '15 minutes' END
        WHERE login = p_login;
        IF failures = 5 THEN
            DELETE FROM sessions WHERE login = p_login;
            PERFORM log_event(p_login, 'Блокировка на 15 минут', p_login);
        END IF;
        RETURN '';
    END IF;
    UPDATE accounts SET failed_attempts = 0, locked_until = NULL WHERE login = p_login;
    RETURN person.role;
END;
$$;

CREATE FUNCTION grade_forecast.sign_out() RETURNS void
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
DECLARE
    actor text;
BEGIN
    DELETE FROM sessions WHERE pid = pg_backend_pid() AND backend_start = backend_started()
    RETURNING login INTO actor;
    IF FOUND THEN
        PERFORM log_event(actor, 'Выход', actor);
    END IF;
END;
$$;

CREATE FUNCTION grade_forecast.sign_in(p_login text, p_password text) RETURNS text
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
DECLARE
    account_role text;
    attempted_login text;
BEGIN
    PERFORM sign_out();
    account_role := verify_credentials(p_login, p_password);
    IF account_role = '' THEN
        attempted_login := CASE WHEN p_login COLLATE "C" ~ '^[A-Za-z0-9_.-]{3,32}$'
                                THEN p_login ELSE '—' END;
        PERFORM log_event(attempted_login, 'Отказ во входе', attempted_login);
        RETURN '';
    END IF;
    DELETE FROM sessions WHERE pid = pg_backend_pid()
        OR last_seen <= clock_timestamp() - interval '15 minutes';
    INSERT INTO sessions (pid, backend_start, login)
    VALUES (pg_backend_pid(), backend_started(), p_login);
    PERFORM log_event(p_login, 'Вход', p_login);
    RETURN account_role;
END;
$$;

CREATE FUNCTION grade_forecast.session_active() RETURNS boolean
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
    SELECT EXISTS (SELECT FROM active_account())
$$;

CREATE FUNCTION grade_forecast.touch_session() RETURNS text
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
DECLARE
    account_role text;
BEGIN
    UPDATE sessions s SET last_seen = clock_timestamp()
    FROM accounts a
    WHERE s.pid = pg_backend_pid() AND s.backend_start = backend_started()
      AND s.last_seen > clock_timestamp() - interval '15 minutes'
      AND a.login = s.login AND a.enabled
    RETURNING a.role INTO account_role;
    RETURN coalesce(account_role, '');
END;
$$;

CREATE FUNCTION grade_forecast.change_password(p_old text, p_new text) RETURNS boolean
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
DECLARE
    actor text;
BEGIN
    SELECT login INTO actor FROM active_account();
    IF actor IS NULL THEN
        RETURN false;
    END IF;
    IF verify_credentials(actor, p_old) = '' THEN
        PERFORM log_event(actor, 'Отказ в смене пароля', actor);
        RETURN false;
    END IF;
    IF p_old = p_new THEN
        RAISE EXCEPTION 'Новый пароль должен отличаться от прежнего';
    END IF;
    UPDATE accounts SET password_hash = make_hash(p_new) WHERE login = actor;
    DELETE FROM sessions WHERE login = actor AND pid <> pg_backend_pid();
    PERFORM log_event(actor, 'Смена пароля', actor);
    RETURN true;
END;
$$;

CREATE FUNCTION grade_forecast.add_user(p_login text, p_password text, p_role text, p_student_code text)
RETURNS void
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
DECLARE
    actor text := require_admin();
    linked_id integer;
BEGIN
    IF p_login IS NULL OR p_login COLLATE "C" !~ '^[A-Za-z0-9_.-]{3,32}$' THEN
        RAISE EXCEPTION 'Логин должен содержать от 3 до 32 латинских букв, цифр или знаков _ . -';
    END IF;
    IF p_role = 'student' THEN
        SELECT id INTO linked_id FROM students WHERE student_code = p_student_code FOR KEY SHARE;
        IF NOT FOUND THEN
            RAISE EXCEPTION 'Студент с указанным кодом не найден';
        END IF;
    ELSIF p_role IS DISTINCT FROM 'teacher' OR p_student_code IS DISTINCT FROM '' THEN
        RAISE EXCEPTION 'Проверьте роль пользователя и код студента';
    END IF;
    INSERT INTO accounts (login, password_hash, role, student_id)
    VALUES (p_login, make_hash(p_password), p_role, linked_id)
    ON CONFLICT DO NOTHING;
    IF NOT FOUND THEN
        RAISE EXCEPTION 'Логин или код студента уже привязан к учётной записи';
    END IF;
    PERFORM log_event(actor, 'Создание пользователя', p_login, NULL,
        CASE WHEN p_role = 'student' THEN 'Студент ' || p_student_code ELSE 'Преподаватель' END);
END;
$$;

CREATE FUNCTION grade_forecast.set_enabled(p_login text, p_enabled boolean, p_unlock_only boolean) RETURNS void
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
DECLARE
    actor text := require_admin();
BEGIN
    UPDATE accounts SET enabled = p_enabled,
        failed_attempts = CASE WHEN p_enabled THEN 0 ELSE failed_attempts END,
        locked_until = CASE WHEN p_enabled THEN NULL ELSE locked_until END
    WHERE login = p_login AND role <> 'admin' AND p_enabled IS NOT NULL
      AND ((p_unlock_only AND p_enabled AND enabled AND locked_until > clock_timestamp())
           OR (NOT p_unlock_only AND enabled <> p_enabled));
    IF NOT FOUND THEN
        RAISE EXCEPTION 'Состояние учётной записи изменилось или операция недоступна. Обновите список';
    END IF;
    IF NOT p_enabled THEN
        DELETE FROM sessions WHERE login = p_login;
    END IF;
    PERFORM log_event(actor, CASE WHEN p_unlock_only THEN 'Разблокировка' WHEN p_enabled THEN 'Включение' ELSE 'Отключение' END, p_login);
END;
$$;

CREATE FUNCTION grade_forecast.assign_group(p_login text, p_subject text, p_term integer, p_group text)
RETURNS void
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
DECLARE
    actor text := require_admin();
BEGIN
    IF NOT EXISTS (SELECT FROM accounts WHERE login = p_login AND role = 'teacher') THEN
        RAISE EXCEPTION 'Выберите преподавателя';
    END IF;
    IF p_term IS NULL OR p_term NOT BETWEEN 1 AND 12
       OR p_subject IS NULL OR btrim(p_subject) = '' OR length(p_subject) > 128 OR p_subject ~ '[[:cntrl:]]'
       OR p_group IS NULL OR btrim(p_group) = '' OR length(p_group) > 128 OR p_group ~ '[[:cntrl:]]' THEN
        RAISE EXCEPTION 'Проверьте название дисциплины, семестр и группу';
    END IF;
    INSERT INTO assignments (login, subject, term, group_name)
    VALUES (p_login, p_subject, p_term, p_group)
    ON CONFLICT DO NOTHING;
    IF NOT FOUND THEN
        RAISE EXCEPTION 'У преподавателя уже есть такое назначение';
    END IF;
    PERFORM log_event(actor, 'Назначение группы',
                      format('%s · %s · %s сем. · %s', p_login, p_subject, p_term, p_group));
END;
$$;

CREATE FUNCTION grade_forecast.revoke_group(p_login text, p_subject text, p_term integer, p_group text)
RETURNS void
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
DECLARE
    actor text := require_admin();
BEGIN
    DELETE FROM assignments
    WHERE login = p_login AND subject = p_subject AND term = p_term AND group_name = p_group;
    IF NOT FOUND THEN
        RAISE EXCEPTION 'Назначение преподавателя не найдено';
    END IF;
    DELETE FROM sessions WHERE login = p_login;
    PERFORM log_event(actor, 'Отзыв назначения',
                      format('%s · %s · %s сем. · %s', p_login, p_subject, p_term, p_group));
END;
$$;

CREATE FUNCTION grade_forecast.list_users()
RETURNS TABLE (login text, role text, student_code text, enabled boolean, locked boolean)
LANGUAGE plpgsql STABLE SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
BEGIN
    PERFORM require_admin();
    RETURN QUERY
        SELECT a.login, a.role, coalesce(s.student_code::text, ''), a.enabled,
               coalesce(a.locked_until > clock_timestamp(), false)
        FROM accounts a LEFT JOIN students s ON s.id = a.student_id
        ORDER BY a.login;
END;
$$;

CREATE FUNCTION grade_forecast.list_assignments()
RETURNS TABLE (login text, subject text, term integer, group_name text)
LANGUAGE plpgsql STABLE SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
DECLARE
    actor record;
BEGIN
    SELECT a.login, a.role INTO actor FROM active_account() a WHERE a.role IN ('admin', 'teacher');
    IF NOT FOUND THEN
        RAISE EXCEPTION 'Нет доступа к назначениям преподавателей';
    END IF;
    RETURN QUERY
        SELECT g.login, g.subject::text, g.term::integer, g.group_name::text
        FROM assignments g WHERE actor.role = 'admin' OR g.login = actor.login
        ORDER BY g.login, g.subject, g.term, g.group_name;
END;
$$;

CREATE FUNCTION grade_forecast.list_audit()
RETURNS TABLE (moment text, actor text, action text, target text, old_value text, new_value text)
LANGUAGE plpgsql STABLE SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
BEGIN
    PERFORM require_admin();
    RETURN QUERY
        SELECT to_char(l.occurred_at AT TIME ZONE 'UTC', 'DD.MM.YYYY HH24:MI:SS "UTC"'),
               l.actor, l.action, l.target, coalesce(l.old_value, ''), coalesce(l.new_value, '')
        FROM audit_log l ORDER BY l.id DESC LIMIT 500;
END;
$$;

CREATE FUNCTION grade_forecast.own_student_id() RETURNS integer
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
    SELECT student_id FROM active_account() WHERE role = 'student'
$$;

CREATE FUNCTION grade_forecast.teaches(p_subject text, p_term integer, p_group text DEFAULT NULL)
RETURNS boolean
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
    SELECT EXISTS (
        SELECT FROM active_account() a JOIN assignments g USING (login)
        WHERE a.role = 'teacher' AND g.subject = p_subject AND g.term = p_term
          AND (p_group IS NULL OR g.group_name = p_group)
    )
$$;

CREATE FUNCTION grade_forecast.teaches_record(p_student_id integer, p_subject text, p_term integer)
RETURNS boolean
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
    SELECT EXISTS (
        SELECT FROM students s
        WHERE s.id = p_student_id AND teaches(p_subject, p_term, s.group_name)
    )
$$;

CREATE FUNCTION grade_forecast.teaches_score(p_record_id integer)
RETURNS boolean
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
    SELECT EXISTS (
        SELECT FROM academic_records r
        WHERE r.id = p_record_id AND teaches_record(r.student_id, r.subject, r.term)
    )
$$;

CREATE FUNCTION grade_forecast.removable_student(p_id integer) RETURNS boolean
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
    SELECT EXISTS (
        SELECT FROM active_account() a JOIN assignments g USING (login)
        JOIN students s ON s.group_name = g.group_name
        WHERE a.role = 'teacher' AND s.id = p_id
          AND NOT EXISTS (SELECT FROM accounts u WHERE u.student_id = s.id)
          AND NOT EXISTS (SELECT FROM academic_records r WHERE r.student_id = s.id)
    )
$$;

ALTER TABLE grade_forecast.students ENABLE ROW LEVEL SECURITY;
ALTER TABLE grade_forecast.academic_records ENABLE ROW LEVEL SECURITY;
ALTER TABLE grade_forecast.course_plans ENABLE ROW LEVEL SECURITY;
ALTER TABLE grade_forecast.course_works ENABLE ROW LEVEL SECURITY;
ALTER TABLE grade_forecast.work_scores ENABLE ROW LEVEL SECURITY;

CREATE POLICY student_profile ON grade_forecast.students FOR SELECT TO grade_forecast_app
    USING (id = (SELECT grade_forecast.own_student_id())
           OR EXISTS (SELECT FROM grade_forecast.academic_records r WHERE r.student_id = students.id)
           OR grade_forecast.removable_student(id));
CREATE POLICY remove_orphan ON grade_forecast.students FOR DELETE TO grade_forecast_app
    USING (grade_forecast.removable_student(id));

CREATE POLICY own_records ON grade_forecast.academic_records FOR SELECT TO grade_forecast_app
    USING (student_id = (SELECT grade_forecast.own_student_id()));
CREATE POLICY assigned_records ON grade_forecast.academic_records FOR ALL TO grade_forecast_app
    USING (grade_forecast.teaches_record(student_id, subject, term))
    WITH CHECK (grade_forecast.teaches_record(student_id, subject, term));

CREATE POLICY own_plans ON grade_forecast.course_plans FOR SELECT TO grade_forecast_app
    USING (EXISTS (SELECT FROM grade_forecast.academic_records r
                   WHERE r.subject = course_plans.subject AND r.term = course_plans.term));
CREATE POLICY assigned_plans ON grade_forecast.course_plans FOR ALL TO grade_forecast_app
    USING (grade_forecast.teaches(subject, term))
    WITH CHECK (grade_forecast.teaches(subject, term));

CREATE POLICY own_works ON grade_forecast.course_works FOR SELECT TO grade_forecast_app
    USING (EXISTS (SELECT FROM grade_forecast.academic_records r
                   WHERE r.subject = course_works.subject AND r.term = course_works.term));
CREATE POLICY assigned_works ON grade_forecast.course_works FOR ALL TO grade_forecast_app
    USING (grade_forecast.teaches(subject, term))
    WITH CHECK (grade_forecast.teaches(subject, term));

CREATE POLICY own_scores ON grade_forecast.work_scores FOR SELECT TO grade_forecast_app
    USING (EXISTS (SELECT FROM grade_forecast.academic_records r WHERE r.id = work_scores.record_id));
CREATE POLICY assigned_scores ON grade_forecast.work_scores FOR ALL TO grade_forecast_app
    USING (grade_forecast.teaches_score(record_id))
    WITH CHECK (grade_forecast.teaches_score(record_id));

CREATE FUNCTION grade_forecast.resolve_student(p_code text, p_name text, p_group text,
                                               p_subject text, p_term integer)
RETURNS integer
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
DECLARE
    matched_id integer;
BEGIN
    IF p_group IS NULL OR NOT teaches(p_subject, p_term, p_group) THEN
        RAISE EXCEPTION 'Нет назначения на эту дисциплину, семестр и группу';
    END IF;
    INSERT INTO students (student_code, full_name, group_name)
    VALUES (p_code, p_name, p_group)
    ON CONFLICT (student_code) DO NOTHING;
    SELECT id INTO matched_id FROM students
    WHERE student_code = p_code AND full_name = p_name AND group_name = p_group
    FOR KEY SHARE;
    IF NOT FOUND THEN
        RAISE EXCEPTION 'У студента с таким кодом уже указаны другое ФИО или группа';
    END IF;
    RETURN matched_id;
END;
$$;

CREATE FUNCTION grade_forecast.insert_record(p_code text, p_name text, p_group text, p_subject text,
                                             p_term integer, p_grade integer, p_attendance integer, p_labs integer)
RETURNS integer
LANGUAGE plpgsql SECURITY INVOKER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
DECLARE
    matched_id integer;
    record_id integer;
BEGIN
    matched_id := resolve_student(p_code, p_name, p_group, p_subject, p_term);
    INSERT INTO academic_records (student_id, subject, term, grade, attendance, labs)
    VALUES (matched_id, p_subject, p_term, p_grade, p_attendance, p_labs)
    RETURNING id INTO record_id;
    RETURN record_id;
END;
$$;

CREATE FUNCTION grade_forecast.audit_academic_change() RETURNS trigger
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
DECLARE
    actor text;
    item record;
    verb text;
    object_name text;
    course text;
    code text;
    work_name text;
    before_value text;
    after_value text;
BEGIN
    SELECT login INTO actor FROM active_account() WHERE role = 'teacher';
    IF actor IS NULL THEN
        IF session_user <> current_user THEN
            RAISE EXCEPTION 'Для изменения учебных данных нужен действующий сеанс преподавателя';
        END IF;
        actor := session_user;
    END IF;
    IF TG_OP = 'DELETE' THEN
        item := OLD;
        verb := 'Удаление';
    ELSIF TG_OP = 'INSERT' THEN
        item := NEW;
        verb := 'Добавление';
    ELSE
        item := NEW;
        verb := 'Изменение';
    END IF;
    IF TG_TABLE_NAME = 'students' THEN
        PERFORM log_event(actor, verb || ' студента', format('%s · %s', item.student_code, item.group_name));
        RETURN item;
    END IF;
    course := format('%s · %s сем.', item.subject, item.term);
    IF TG_TABLE_NAME = 'academic_records' THEN
        SELECT student_code INTO code FROM students WHERE id = item.student_id;
        IF TG_OP = 'DELETE' THEN
            DELETE FROM work_scores WHERE record_id = OLD.id;
        END IF;
        object_name := format('%s · %s', code, course);
        IF TG_OP <> 'INSERT' THEN
            before_value := format('Оценка %s · %s%% · ЛР %s', OLD.grade, OLD.attendance, OLD.labs);
        END IF;
        IF TG_OP <> 'DELETE' THEN
            after_value := format('Оценка %s · %s%% · ЛР %s', NEW.grade, NEW.attendance, NEW.labs);
        END IF;
        IF TG_OP = 'UPDATE' AND (OLD.subject, OLD.term) IS DISTINCT FROM (NEW.subject, NEW.term) THEN
            before_value := format('%s · %s сем. · %s', OLD.subject, OLD.term, before_value);
        END IF;
        PERFORM log_event(actor, verb || ' записи', object_name, before_value, after_value);
    ELSIF TG_TABLE_NAME = 'work_scores' THEN
        SELECT s.student_code, w.name INTO code, work_name
        FROM academic_records r JOIN students s ON s.id = r.student_id
        JOIN course_works w ON w.id = item.work_id
        WHERE r.id = item.record_id;
        object_name := format('%s · %s · %s', code, course, work_name);
        PERFORM log_event(actor, verb || ' балла', object_name, OLD.points::text, NEW.points::text);
    ELSE
        PERFORM 1 FROM course_plans WHERE subject = item.subject AND term = item.term FOR UPDATE;
        IF EXISTS (SELECT FROM work_scores WHERE subject = item.subject AND term = item.term) THEN
            RAISE EXCEPTION 'План с выставленными баллами нельзя изменить';
        END IF;
        IF TG_TABLE_NAME = 'course_plans' THEN
            PERFORM log_event(actor, verb || ' плана', course, OLD.pass_points::text, NEW.pass_points::text);
        ELSE
            object_name := format('%s · %s', course, item.name);
            PERFORM log_event(actor, verb || ' работы', object_name, OLD.max_points::text, NEW.max_points::text);
        END IF;
    END IF;
    RETURN item;
END;
$$;

CREATE FUNCTION grade_forecast.lock_score_plan() RETURNS trigger
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
BEGIN
    PERFORM 1 FROM course_plans WHERE subject = NEW.subject AND term = NEW.term FOR SHARE;
    RETURN NEW;
END;
$$;

CREATE TRIGGER audit_student AFTER INSERT OR DELETE ON grade_forecast.students
    FOR EACH ROW EXECUTE FUNCTION grade_forecast.audit_academic_change();
CREATE TRIGGER audit_record AFTER INSERT OR UPDATE ON grade_forecast.academic_records
    FOR EACH ROW EXECUTE FUNCTION grade_forecast.audit_academic_change();
CREATE TRIGGER audit_record_removal BEFORE DELETE ON grade_forecast.academic_records
    FOR EACH ROW EXECUTE FUNCTION grade_forecast.audit_academic_change();
CREATE TRIGGER audit_plan AFTER INSERT OR UPDATE ON grade_forecast.course_plans
    FOR EACH ROW EXECUTE FUNCTION grade_forecast.audit_academic_change();
CREATE TRIGGER audit_work AFTER INSERT OR DELETE ON grade_forecast.course_works
    FOR EACH ROW EXECUTE FUNCTION grade_forecast.audit_academic_change();
CREATE TRIGGER audit_score AFTER INSERT OR UPDATE OR DELETE ON grade_forecast.work_scores
    FOR EACH ROW EXECUTE FUNCTION grade_forecast.audit_academic_change();
CREATE TRIGGER lock_score_plan BEFORE INSERT OR UPDATE ON grade_forecast.work_scores
    FOR EACH ROW EXECUTE FUNCTION grade_forecast.lock_score_plan();

REVOKE EXECUTE ON ALL FUNCTIONS IN SCHEMA grade_forecast FROM PUBLIC, grade_forecast_app;
GRANT EXECUTE ON FUNCTION
    grade_forecast.needs_setup(),
    grade_forecast.bootstrap_admin(text, text),
    grade_forecast.sign_in(text, text),
    grade_forecast.sign_out(),
    grade_forecast.session_active(),
    grade_forecast.touch_session(),
    grade_forecast.change_password(text, text),
    grade_forecast.add_user(text, text, text, text),
    grade_forecast.set_enabled(text, boolean, boolean),
    grade_forecast.assign_group(text, text, integer, text),
    grade_forecast.revoke_group(text, text, integer, text),
    grade_forecast.list_users(),
    grade_forecast.list_assignments(),
    grade_forecast.list_audit(),
    grade_forecast.own_student_id(),
    grade_forecast.teaches(text, integer, text),
    grade_forecast.teaches_record(integer, text, integer),
    grade_forecast.teaches_score(integer),
    grade_forecast.removable_student(integer),
    grade_forecast.resolve_student(text, text, text, text, integer),
    grade_forecast.insert_record(text, text, text, text, integer, integer, integer, integer)
TO grade_forecast_app;
\endif
CREATE OR REPLACE FUNCTION grade_forecast.make_hash(p_password text) RETURNS text
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, grade_forecast, pg_temp
AS $$
BEGIN
    IF p_password IS NULL OR btrim(p_password) = '' OR p_password COLLATE "C" !~ '^[ -~]{8,128}$' THEN
        RAISE EXCEPTION 'Пароль должен содержать от 8 до 128 печатных ASCII-символов и не может состоять только из пробелов';
    END IF;
    RETURN public.crypt(encode(public.digest(p_password, 'sha256'), 'hex'), public.gen_salt('bf', 11));
END;
$$;
REVOKE EXECUTE ON FUNCTION grade_forecast.make_hash(text) FROM PUBLIC, grade_forecast_app;
COMMIT;
