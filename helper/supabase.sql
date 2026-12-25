-- Luca's tables. Paste all of this into Supabase's SQL editor and press Run.
-- Running it again does no harm: it only adds what is missing.
--
-- Only the helper's secret key can reach them. Row-level security is on with
-- no policies, and nobody else is given any rights.

create table if not exists public.settings (
  key text primary key,
  value jsonb not null,
  updated_at timestamptz not null default now()
);

create table if not exists public.about_you (
  id smallint primary key default 1 check (id = 1),
  text text not null,
  updated_at timestamptz not null default now()
);

create table if not exists public.chats (
  id bigint generated always as identity primary key,
  created_at timestamptz not null default now(),
  started_at timestamptz not null,
  ended_at timestamptz not null,
  summary text not null,
  delete_after timestamptz not null
);

-- One row for a job, with its steps and what they found.
create table if not exists public.jobs (
  id text primary key,
  body jsonb not null,
  delete_after timestamptz not null
);

create table if not exists public.tool_misses (
  id bigint generated always as identity primary key,
  created_at timestamptz not null default now(),
  request text not null
);

create table if not exists public.usage (
  month text not null,
  kind text not null,
  amount bigint not null,
  primary key (month, kind)
);

create or replace function public.add_usage(in_month text, in_kind text, in_amount bigint)
returns void language sql set search_path = '' as $$
  insert into public.usage as u (month, kind, amount) values (in_month, in_kind, in_amount)
  on conflict (month, kind) do update set amount = u.amount + excluded.amount;
$$;

-- All of it or none of it.
create or replace function public.forget_everything()
returns void language sql set search_path = '' as $$
  delete from public.about_you where true;
  delete from public.chats where true;
  delete from public.jobs where true;
  delete from public.tool_misses where true;
$$;

alter table public.settings enable row level security;
alter table public.about_you enable row level security;
alter table public.chats enable row level security;
alter table public.jobs enable row level security;
alter table public.tool_misses enable row level security;
alter table public.usage enable row level security;

revoke all on public.settings, public.about_you, public.chats, public.jobs, public.tool_misses, public.usage
  from public, anon, authenticated;
revoke all on function public.add_usage(text, text, bigint), public.forget_everything()
  from public, anon, authenticated;

grant select, insert, update, delete
  on public.settings, public.about_you, public.chats, public.jobs, public.tool_misses, public.usage to service_role;
grant execute on function public.add_usage(text, text, bigint), public.forget_everything() to service_role;

notify pgrst, 'reload schema';
