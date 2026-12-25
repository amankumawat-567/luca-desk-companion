"""The job board. The second brain writes the steps; this runs them, keeps the limits and the status.

Everything that happens to a job is kept, so one that was cut short by a restart goes on after it.
Steps that only read are run again. One that changes something always asks you first, also after a restart.
"""

import asyncio
import contextlib
import logging
from collections.abc import Awaitable, Callable
from dataclasses import dataclass
from datetime import UTC, datetime, timedelta
from typing import Any

from pydantic import ValidationError

from app.device.messages import Job as JobMessage
from app.gate.gate import Outcome
from app.jobs.job import OVER, Job, Step
from app.jobs.planner import WRITE, BadPlan, Planner
from app.second_brain import BrainFailed
from app.store.base import Store, StoreFailed
from app.tools.base import RESULT_LIMIT, Around, Risk, Tool, ToolFailed

log = logging.getLogger("luca.jobs")

STILL_NEWS = timedelta(hours=12)  # a result older than this is not brought up any more


@dataclass(frozen=True)
class JobLimits:
    at_once: int = 2
    step: float = 60
    job: float = 5 * 60  # not counting the time it waits for you
    answer: float = 10 * 60
    tries: int = 2


class TooManyJobs(Exception):
    pass


Changed = Callable[[Job], Awaitable[None]]
AskYou = Callable[[Job, Step], Awaitable[Outcome]]
"""Asks for a yes in a chat, and does it. Waits for there to be a chat."""


class Board:
    def __init__(
        self,
        store: Store,
        planner: Planner,
        tools: dict[str, Tool[Any]],
        around: Around,
        changed: Changed,
        ask_you: AskYou,
        limits: JobLimits | None = None,
    ) -> None:
        self._store = store
        self._planner = planner
        self._tools = tools
        self._around = around
        self._changed = changed
        self._ask_you = ask_you
        self._limits = limits or JobLimits()
        self._jobs: dict[str, Job] = {}  # the latest last
        self._running: dict[str, asyncio.Task[None]] = {}

    def jobs(self) -> list[Job]:
        """The latest first."""
        return list(reversed(self._jobs.values()))

    def news(self) -> list[Job]:
        """Over, and not told yet. The oldest first."""
        since = datetime.now(UTC) - STILL_NEWS
        return [
            j
            for j in self._jobs.values()
            if j.status in ("done", "failed") and not j.told and j.finished_at and j.finished_at > since
        ]

    async def load(self) -> None:
        """After a restart: goes on with what was cut short. Raises StoreFailed."""
        for body in await self._store.jobs():
            try:
                job = Job.model_validate(body)
            except ValidationError:  # written by some other version
                continue
            if job.id in self._jobs:
                continue
            self._jobs[job.id] = job
            if not job.over:
                log.info("goes on after a restart job=%s", job.id)
                for step in job.steps:
                    if step.status == "running":
                        step.status, step.tries = "waiting", 0
                self._begin(job)
        self._jobs = dict(sorted(self._jobs.items(), key=lambda j: j[1].created_at))

    def start(self, request: str) -> Job:
        if len(self._running) >= self._limits.at_once:
            raise TooManyJobs
        job = Job(request=request)
        self._jobs[job.id] = job
        self._begin(job)
        return job

    async def cancel(self, id: str) -> bool:
        job = self._jobs.get(id)
        if job is None or job.over:
            return False
        job.status = "cancelled"  # first, so nothing else is started
        if task := self._running.get(id):
            task.cancel()
            await asyncio.gather(task, return_exceptions=True)
        await self._finish(job, "cancelled")
        return True

    async def forget(self) -> None:
        """All of them, running or not."""
        for id in list(self._running):
            await self.cancel(id)
        self._jobs.clear()

    async def told(self, job: Job) -> None:
        job.told = True
        await self._keep(job)

    async def close(self) -> None:
        """The helper is stopping. What is running stays as it is in the store, and goes on next time."""
        tasks = list(self._running.values())
        for task in tasks:
            task.cancel()
        await asyncio.gather(*tasks, return_exceptions=True)

    # One job

    def _begin(self, job: Job) -> None:
        task = asyncio.create_task(self._run(job))
        self._running[job.id] = task
        task.add_done_callback(lambda _: self._running.pop(job.id, None))

    async def _run(self, job: Job) -> None:
        try:
            async with asyncio.timeout(self._limits.job) as limit:
                await self._work(job, limit)
        except TimeoutError:
            await self._finish(job, "failed", f"{job.name} took too long, so Luca stopped it.")
        except (BrainFailed, BadPlan) as e:
            log.warning("job failed job=%s detail=%s", job.id, e)
            await self._finish(job, "failed", "Luca couldn't work out how to do that just now.")
        except Exception:
            log.exception("job broke job=%s", job.id)
            await self._finish(job, "failed", "Something went wrong with it.")

    async def _work(self, job: Job, limit: asyncio.Timeout) -> None:
        await self._update(job)
        if not job.steps:
            await self._planner.plan(job)
        job.status = "running"
        await self._update(job)
        while waiting := [s for s in job.steps if s.status == "waiting"]:
            over = {s.id: s for s in job.steps if s.over}
            ready = [s for s in waiting if set(s.needs) <= over.keys()]
            for step in ready:
                needed = [over[n] for n in step.needs]
                if needed and all(n.status != "done" for n in needed):
                    step.status, step.result = "skipped", "What it needed could not be had."
            ready = [s for s in ready if s.status == "waiting"]
            # What changes something waits for your yes, one at a time, after the rest is done.
            reads = [s for s in ready if not self._changes(s)]
            if reads:
                await asyncio.gather(*(self._step(job, s) for s in reads))
            for step in [s for s in ready if self._changes(s)]:
                clock = asyncio.get_running_loop()
                left = (limit.when() or clock.time()) - clock.time()
                limit.reschedule(None)  # you may take your time
                said_yes = await self._ask(job, step)
                limit.reschedule(clock.time() + left)
                if not said_yes:
                    await self._finish(job, "cancelled")
                    return
            left_over = [s for s in job.steps if s.status == "waiting"]
            if any(s.needs for s in left_over):
                await self._planner.update(job)
                await self._update(job)
        if not any(s.status == "done" for s in job.steps):
            await self._finish(job, "failed", next((s.result for s in job.steps if s.result), ""))
            return
        await self._finish(job, "done", await self._planner.report(job))

    def _changes(self, step: Step) -> bool:
        return step.tool != WRITE and self._tools[step.tool].risk is not Risk.READ

    async def _step(self, job: Job, step: Step) -> None:
        while step.status == "waiting":
            step.status = "running"
            step.tries += 1
            await self._update(job)
            try:
                async with asyncio.timeout(self._limits.step):
                    if step.tool == WRITE:
                        text = await self._planner.write(job, step)
                    else:
                        tool = self._tools[step.tool]
                        text = await tool.run(tool.args.model_validate(step.args), self._around)
                step.status, step.result = "done", text[:RESULT_LIMIT]
            except (TimeoutError, ToolFailed, BrainFailed, ValidationError) as e:
                failed = str(e) if isinstance(e, ToolFailed) else "It did not answer."
                log.warning("step failed job=%s tool=%s try=%d", job.id, step.tool, step.tries)
                step.result = failed[:RESULT_LIMIT]
                step.status = "waiting" if step.tries < self._limits.tries else "failed"
            except Exception:
                log.exception("step broke job=%s tool=%s", job.id, step.tool)
                step.status, step.result = "failed", "It did not work."
        await self._update(job)

    async def _ask(self, job: Job, step: Step) -> bool:
        """False if you said no, or nothing for 10 minutes."""
        job.status = "waiting_for_you"
        await self._update(job)
        try:
            async with asyncio.timeout(self._limits.answer):
                outcome = await self._ask_you(job, step)
        except TimeoutError:
            return False
        if outcome.declined:
            return False
        step.status = "done" if outcome.ok else "failed"
        step.result = outcome.text
        job.status = "running"
        await self._update(job)
        return True

    async def _finish(self, job: Job, status: Any, result: str = "") -> None:
        assert status in OVER
        job.status, job.result = status, result
        job.finished_at = datetime.now(UTC)
        seconds = (job.finished_at - job.created_at).total_seconds()
        log.info("job over job=%s status=%s steps=%d seconds=%.0f", job.id, status, len(job.steps), seconds)
        await self._update(job)

    async def _update(self, job: Job) -> None:
        await self._keep(job)
        with contextlib.suppress(Exception):  # the screen is not worth a job
            await self._changed(job)

    async def _keep(self, job: Job) -> None:
        try:
            await self._store.keep_job(job.id, job.model_dump(mode="json"))
        except StoreFailed as e:
            log.warning("a job was not kept job=%s: %s", job.id, e)


def message(job: Job) -> JobMessage:
    return JobMessage(job=job.id, name=job.name, done=job.done, of=len(job.steps), status=job.status)
