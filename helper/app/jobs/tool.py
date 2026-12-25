"""The voice model's one tool for jobs."""

from typing import Any, Literal

from pydantic import Field

from app.jobs.board import Board, TooManyJobs
from app.tools.base import Args, Around, Risk, Tool, ToolFailed


class JobArgs(Args):
    action: Literal["start", "check", "cancel"]
    request: str = Field(
        default="",
        max_length=600,
        description="For start: all that is wanted, complete in itself, with every detail the user gave",
    )
    name: str = Field(default="", max_length=60, description="For cancel: which one. The latest if left out")


def job_tool(board: Board) -> Tool[Any]:
    async def run(args: JobArgs, around: Around) -> str:
        match args.action:
            case "start":
                if not args.request.strip():
                    raise ToolFailed("What should the job be?")
                try:
                    board.start(args.request.strip())
                except TooManyJobs as e:
                    raise ToolFailed("Two jobs are running already. One has to end first.") from e
                return (
                    "Started, not finished. Say in a few words that you are on it. You will be told when it "
                    "is done, so don't guess the result."
                )
            case "check":
                jobs = board.jobs()[:4]
                for job in jobs:
                    if job.over and not job.told:
                        await board.told(job)  # and so not brought up again
                return "\n".join(map(str, jobs)) or "There are no jobs."
            case "cancel":
                going = [j for j in board.jobs() if not j.over]
                wanted = args.name.lower().strip()
                match = [
                    j for j in going if wanted and (wanted in j.name.lower() or j.name.lower() in wanted)
                ]
                if not going:
                    return "No job is running."
                job = (match or going)[0]
                await board.cancel(job.id)
                return f"Cancelled: {job.name}."

    return Tool(
        "job",
        "Work of several steps, done in the background while the user goes on: a morning brief, planning the "
        "day, or anything that needs several searches or several apps put together. For one quick question "
        "use that tool instead. check says how jobs go and what the last ones found; cancel stops one.",
        JobArgs,
        run,
        Risk.READ,
        phrases=(
            "morning brief", "plan my day", "research and compare", "find the best", "look into it",
            "what are you working on", "cancel that job", "background", "summary of everything", "report",
        ),
    )  # fmt: skip
