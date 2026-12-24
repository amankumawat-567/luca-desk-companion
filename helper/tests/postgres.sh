#!/bin/sh
# A real Postgres with Supabase's web API in front, for tests/test_store.py. Needs Docker.
#   tests/postgres.sh start    then: TEST_SUPABASE=http://127.0.0.1:8124 uv run pytest tests/test_store.py
#   tests/postgres.sh stop
set -e
cd "$(dirname "$0")/.."
stop() {
  docker rm -f luca-test-api luca-test-db >/dev/null 2>&1 || true
  docker network rm luca-test >/dev/null 2>&1 || true
}
stop
[ "$1" = start ] || exit 0
docker network create luca-test >/dev/null
docker run -d --name luca-test-db --network luca-test -e POSTGRES_PASSWORD=test postgres:17-alpine >/dev/null
sql() { docker exec -i luca-test-db psql -q -v ON_ERROR_STOP=1 -h 127.0.0.1 -U postgres; }
for _ in $(seq 60); do echo "select 1" | sql >/dev/null 2>&1 && break; sleep 0.5; done
# The roles Supabase makes. Ours is the one that its secret key stands for.
echo "create role anon; create role authenticated; create role service_role bypassrls;" | sql
sql < supabase.sql
sql < supabase.sql  # twice does no harm
docker run -d --name luca-test-api --network luca-test -p 127.0.0.1:8124:3000 \
  -e PGRST_DB_URI=postgres://postgres:test@luca-test-db/postgres \
  -e PGRST_DB_SCHEMAS=public -e PGRST_DB_ANON_ROLE=service_role postgrest/postgrest:v13.0.7 >/dev/null
for _ in $(seq 60); do curl -sf http://127.0.0.1:8124/usage >/dev/null && exit 0; sleep 0.5; done
docker logs luca-test-api
exit 1
