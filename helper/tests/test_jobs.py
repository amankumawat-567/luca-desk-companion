"""Jobs, with a second brain that does what a test tells it to."""

import asyncio
from collections.abc import Callable
from datetime import UTC, datetime
from typing import Any

from app.device.messages import ConfirmAsk
from app.device.messages import Job as JobMessage
from app.gate.gate import Outcome
from app.jobs import planner as prompts
from app.jobs.board import Board, JobLimits, TooManyJobs
from app.jobs.job import Job, Step
from app.jobs.planner import Planner
from app.second_brain import BrainFailed
from app.session.conversation import Limits
from app.session.live import Call, YouSaid
from app.store.sqlite import SqliteStore
from app.tools.base import Args, Around, Risk, Tool, ToolFailed
from tests.scripted import until
from tests.test_socket import Start, talk, types

Plan = list[dict[str, Any]]


class Look(Args):
    what: str


def step(id: int, tool: str = "look", needs: list[int] | None = None, **args: Any) -> dict[str, Any]:
    return {
        "id": id,
        "title": f"Step {id}",
        "tool": tool,
        "args": args or {"what": str(id)},
        "needs": needs or [],
    }


class Brain:
    """Plans what it is given, and says back what it saw."""

    def __init__(self, *plans: Plan, update: Plan | None = None) -> None:
        self.plans, self.updated = list(plans), update
        self.asked: list[tuple[str, str]] = []

    async def ask(self, instructions: str, text: str) -> dict[str, Any]:
        self.asked.append((instructions, text))
        if instructions == prompts.PLAN:
            if not self.plans:
                raise BrainFailed("away")
            return {
                "name": "Plan my day",
                "steps": self.plans.pop(0) if len(self.plans) > 1 else self.plans[0],
            }
        if instructions == prompts.UPDATE:
            return {"steps": self.updated or []}
        if instructions == prompts.WRITE_STEP:
            return {"text": "written"}
        return {"answer": "You have a quiet day."}

    def times(self, instructions: str) -> int:
        return sum(i == instructions for i, _ in self.asked)


class Desk:
    """A board with one tool that reads and one that sends."""

    def __init__(
        self, brain: Brain, store: SqliteStore | None = None, limits: JobLimits | None = None
    ) -> None:
        self.store = store or SqliteStore(":memory:")
        self.looked: list[str] = []
        self.sent: list[str] = []
        self.failing: dict[str, int] = {}
        self.hold: set[str] = set()
        self.yes = True
        self.asks = 0
        self.at_once = self.most_at_once = 0
        self.seen: list[str] = []

        async def look(args: Look, around: Around) -> str:
            self.looked.append(args.what)
            self.at_once += 1
            self.most_at_once = max(self.at_once, self.most_at_once)
            try:
                await asyncio.sleep(0.01)
                while args.what in self.hold:
                    await asyncio.sleep(0.01)
            finally:
                self.at_once -= 1
            if self.failing.get(args.what, 0) > 0:
                self.failing[args.what] -= 1
                raise ToolFailed("The shop is closed.")
            return f"found {args.what}"

        async def send(args: Look, around: Around) -> str:
            return "never called straight"

        async def ask_you(job: Job, step: Step) -> Outcome:
            self.asks += 1
            if self.yes:
                self.sent.append(step.args["what"])
            return Outcome(self.yes, "Sent.", declined=not self.yes)

        async def changed(job: Job) -> None:
            self.seen.append(f"{job.status} {job.done}/{len(job.steps)}")

        tools: dict[str, Tool[Any]] = {
            "look": Tool("look", "Looks", Look, look, Risk.READ),
            "send": Tool("send", "Sends", Look, send),
            "pay": Tool("pay", "Pays", Look, send, Risk.NEVER),
        }
        plan = Planner(brain, tools, lambda: datetime(2026, 12, 25, tzinfo=UTC), lambda: "Lives in Pune")
        self.board = Board(self.store, plan, tools, None, changed, ask_you, limits)  # type: ignore[arg-type]

    async def over(self, job: Job) -> Job:
        await until(lambda: job.over)
        await asyncio.sleep(0)
        return job


async def test_steps_run_together_then_what_needs_them() -> None:
    brain = Brain([step(1), step(2), step(3, needs=[1, 2])], update=[step(3, needs=[1, 2], what="both")])
    desk = Desk(brain)
    job = await desk.over(desk.board.start("Plan my day"))
    assert (job.status, job.name, job.result) == ("done", "Plan my day", "You have a quiet day.")
    assert desk.looked[:2] in (["1", "2"], ["2", "1"]) and desk.looked[2] == "both"
    assert desk.most_at_once == 2
    assert "Lives in Pune" in brain.asked[0][1]
    assert "found 1" in next(t for i, t in brain.asked if i == prompts.UPDATE)
    assert "found both" in brain.asked[-1][1]
    assert desk.seen[0] == "planning 0/0" and desk.seen[-1] == "done 3/3"
    assert desk.board.news() == [job]
    await desk.board.told(job)
    assert desk.board.news() == []


async def test_writing_is_a_step_too() -> None:
    write = step(2, tool="write", needs=[1], task="Compare")
    brain = Brain([step(1), write], update=[write])
    desk = Desk(brain)
    job = await desk.over(desk.board.start("Compare"))
    assert job.steps[1].result == "written" and job.status == "done"


async def test_a_step_is_tried_twice_and_the_rest_goes_on() -> None:
    needs = step(3, needs=[2])
    desk = Desk(Brain([step(1), step(2), needs], update=[needs]))
    desk.failing = {"1": 1, "2": 9}
    job = await desk.over(desk.board.start("x"))
    assert [s.status for s in job.steps] == ["done", "failed", "skipped"]
    assert desk.looked.count("1") == 2 and desk.looked.count("2") == 2
    assert job.status == "done"  # the report says what is missing


async def test_when_nothing_worked_it_failed() -> None:
    desk = Desk(Brain([step(1)]))
    desk.failing = {"1": 9}
    job = await desk.over(desk.board.start("x"))
    assert (job.status, job.result) == ("failed", "The shop is closed.")
    assert (await desk.over(Desk(Brain()).board.start("x"))).status == "failed"


async def test_plans_that_break_the_rules_do_not_run() -> None:
    for bad in (
        [step(i) for i in range(1, 10)],
        [step(1, tool="pay")],
        [step(1, tool="rm")],
        [step(1, nonsense="x")],
        [step(1, needs=[2]), step(2, needs=[1])],
        [step(1), step(1)],
        [],
    ):
        desk = Desk(Brain(bad))
        assert (await desk.over(desk.board.start("x"))).status == "failed"
        assert desk.looked == []
        desk = Desk(Brain(bad, [step(1)]))  # a second try, told what was wrong
        assert (await desk.over(desk.board.start("x"))).status == ("done" if bad else "failed")


async def test_two_at_once_and_cancelling() -> None:
    desk = Desk(Brain([step(1)]))
    desk.hold = {"1"}
    one, two = desk.board.start("a"), desk.board.start("b")
    try:
        desk.board.start("c")
        raise AssertionError("a third job")
    except TooManyJobs:
        pass
    await until(lambda: len(desk.looked) == 2)
    assert await desk.board.cancel(one.id)
    assert one.status == "cancelled" and not await desk.board.cancel(one.id)
    desk.hold = set()
    await desk.over(two)
    assert desk.board.news() == [two]


async def test_time_limits() -> None:
    desk = Desk(Brain([step(1), step(2)]), limits=JobLimits(step=0.05))
    desk.hold = {"1"}
    job = await desk.over(desk.board.start("x"))
    assert [s.status for s in job.steps] == ["failed", "done"]
    desk = Desk(Brain([step(1)]), limits=JobLimits(job=0.05))
    desk.hold = {"1"}
    job = await desk.over(desk.board.start("x"))
    assert job.status == "failed" and "too long" in job.result


async def test_a_change_needs_your_yes() -> None:
    plan = [step(1), step(2, tool="send", needs=[1])]
    desk = Desk(Brain(plan, update=plan[1:]))
    job = await desk.over(desk.board.start("x"))
    assert job.status == "done" and desk.sent == ["2"]
    assert "waiting_for_you 1/2" in desk.seen
    desk = Desk(Brain(plan, update=plan[1:]))
    desk.yes = False
    job = await desk.over(desk.board.start("x"))
    assert job.status == "cancelled" and desk.sent == []


async def test_a_job_goes_on_after_a_restart() -> None:
    """V15. Three steps: one done, one cut short, one not begun."""
    last = step(3, needs=[1, 2])
    store = SqliteStore(":memory:")
    before = Desk(Brain([step(1), step(2), last]), store)
    before.hold = {"2"}
    job = before.board.start("x")
    await until(lambda: job.done == 1)
    await before.board.close()

    after = Desk(Brain([step(9)], update=[last]), store)
    await after.board.load()
    [again] = after.board.jobs()
    await after.over(again)
    assert again.status == "done"
    assert after.looked == ["2", "3"]  # the first is not done again
    later = Desk(Brain(), store)
    await later.board.load()
    assert [j.id for j in later.board.news()] == [job.id]


async def test_a_change_cut_short_asks_again() -> None:
    store = SqliteStore(":memory:")
    job = Job(
        request="x",
        status="waiting_for_you",
        steps=[Step(id=1, title="Send", tool="send", args={"what": "hi"}, status="running")],
    )
    await store.keep_job(job.id, job.model_dump(mode="json"))
    desk = Desk(Brain(), store)
    await desk.board.load()
    await desk.over(desk.board.jobs()[0])
    assert desk.asks == 1


def message_plan() -> Plan:
    return [
        {"id": 1, "title": "Tell Priya", "tool": "send_message", "args": {"to": "Priya", "text": "On my way"}}
    ]


def write_plan() -> Plan:
    return [{"id": 1, "title": "Think", "tool": "write", "args": {"task": "Think"}}]


FAST = Limits(tick=0.01, pause_for_news=0.05)


async def test_a_finished_job_is_told_once_in_the_chat(start: Start) -> None:
    async with start(FAST, brain=Brain(write_plan())) as helper, helper.luca() as luca:
        await talk(luca)
        helper.live.do(
            YouSaid("plan my day"), Call("g1", "job", {"action": "start", "request": "Plan my day"})
        )
        await until(lambda: helper.live.answers)
        assert "Started" in helper.live.answers[0][1]["output"]
        await asyncio.sleep(0.2)
        assert helper.live.notes == []  # you are waiting for an answer: not now
        helper.live.say("On it!")
        await until(lambda: helper.live.notes)
        assert "You have a quiet day." in helper.live.notes[0]
        helper.live.say("By the way, you have a quiet day.")
        await until(lambda: "job" in types(luca))
        await asyncio.sleep(0.2)
        assert len(helper.live.notes) == 1
        jobs = [m for m in luca.got if isinstance(m, JobMessage)]
        assert (jobs[-1].name, jobs[-1].done, jobs[-1].of, jobs[-1].status) == ("Plan my day", 1, 1, "done")
        await luca.goodbye()
        await asyncio.sleep(0.05)
        assert "chime" not in types(luca)


async def finished_alone(helper: Any, luca: Any) -> None:
    await talk(luca)
    helper.live.do(Call("g1", "job", {"action": "start", "request": "Plan my day"}))
    await until(lambda: helper.live.answers)
    await luca.goodbye()
    await until(lambda: "chime" in types(luca))


async def test_after_the_chat_it_chimes_and_waits(start: Start) -> None:
    async with start(FAST, brain=Brain(write_plan())) as helper, helper.luca() as luca:
        await finished_alone(helper, luca)
        assert helper.live.notes == []
        await luca.hey_luca("s2")
        await until(lambda: helper.live.notes)


async def test_asking_for_it_yourself_counts_as_told(start: Start) -> None:
    slow = Limits(tick=0.01, pause_for_news=0.3)
    async with start(slow, brain=Brain(write_plan())) as helper, helper.luca() as luca:
        await finished_alone(helper, luca)
        await luca.hey_luca("s2")
        helper.live.do(YouSaid("what did you find"), Call("g2", "job", {"action": "check"}))
        await until(lambda: len(helper.live.answers) == 2)
        assert "quiet day" in helper.live.answers[1][1]["output"]
        helper.live.say("A quiet day.")
        await asyncio.sleep(0.5)
        assert helper.live.notes == []


async def asked(start: Start, then: Callable[[Any, Any], Any]) -> None:
    async with start(FAST, brain=Brain(message_plan()), pretend_tools=True) as helper, helper.luca() as luca:
        await finished_alone(helper, luca)  # it needs a yes, so it chimes
        await luca.hey_luca("s2")
        await until(lambda: any(isinstance(m, ConfirmAsk) for m in luca.got))
        await until(lambda: helper.live.notes)
        assert "Send to Priya: On my way" in helper.live.notes[0]
        await then(helper, luca)


async def test_a_job_that_needs_a_yes_asks_in_the_next_chat(start: Start) -> None:
    async def yes(helper: Any, luca: Any) -> None:
        await luca.answer(True)
        await until(lambda: any(isinstance(m, JobMessage) and m.status == "done" for m in luca.got))

    async def no(helper: Any, luca: Any) -> None:
        await luca.answer(False)
        await until(lambda: any(isinstance(m, JobMessage) and m.status == "cancelled" for m in luca.got))

    async def leaves(helper: Any, luca: Any) -> None:
        await luca.goodbye()
        await until(lambda: types(luca).count("chime") == 2)
        await luca.hey_luca("s3")
        await until(lambda: sum(isinstance(m, ConfirmAsk) for m in luca.got) == 2)
        await yes(helper, luca)

    for then in (yes, no, leaves):
        await asked(start, then)


async def test_forgetting_everything_covers_jobs(start: Start) -> None:
    from tests.test_socket import owner

    async with start(FAST, brain=Brain(write_plan())) as helper, helper.luca() as luca, owner(helper) as web:
        await finished_alone(helper, luca)
        assert (await web.delete("/v1/memory", params={"confirm": "yes"})).status_code == 200
        await luca.hey_luca("s2")
        helper.live.do(Call("g2", "job", {"action": "check"}))
        await until(lambda: len(helper.live.answers) == 2)
        assert helper.live.answers[1][1]["output"] == "There are no jobs."
