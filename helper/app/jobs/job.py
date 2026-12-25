"""A job: work of several steps, done in the background while you talk or after."""

import secrets
from datetime import UTC, datetime
from typing import Any, Literal

from pydantic import BaseModel, Field

MOST_STEPS = 8

JobStatus = Literal["planning", "running", "waiting_for_you", "done", "failed", "cancelled"]
StepStatus = Literal["waiting", "running", "done", "failed", "skipped"]
OVER = ("done", "failed", "cancelled")


class Step(BaseModel):
    id: int
    title: str = Field(max_length=80)
    tool: str
    args: dict[str, Any] = {}
    needs: list[int] = []
    status: StepStatus = "waiting"
    tries: int = 0
    result: str = ""

    @property
    def over(self) -> bool:
        return self.status in ("done", "failed", "skipped")


class Job(BaseModel):
    id: str = Field(default_factory=lambda: secrets.token_hex(6))
    name: str = "Your job"
    request: str
    status: JobStatus = "planning"
    steps: list[Step] = []
    result: str = ""  # what Luca says about it, once
    told: bool = False
    created_at: datetime = Field(default_factory=lambda: datetime.now(UTC))
    finished_at: datetime | None = None

    @property
    def over(self) -> bool:
        return self.status in OVER

    @property
    def done(self) -> int:
        return sum(s.over for s in self.steps)

    def __str__(self) -> str:
        """The one line that the voice model sees."""
        match self.status:
            case "planning":
                return f"{self.name}: working out the steps"
            case "running":
                now = [s.title for s in self.steps if s.status == "running"]
                doing = f" Now: {', '.join(now)}." if now else ""
                return f"{self.name}: {self.done} of {len(self.steps)} steps done.{doing}"
            case "waiting_for_you":
                return f"{self.name}: waiting for the user's yes"
            case "done" | "failed":
                return f"{self.name}: {self.status}. {self.result}"
        return f"{self.name}: cancelled"
