"""What the owner can change while the helper runs. Until then, these are as in the environment."""

from typing import Annotated, Any, Self

from pydantic import BaseModel, ConfigDict, Field

from app.settings import Settings

ModelName = Annotated[str, Field(pattern=r"^[A-Za-z0-9][A-Za-z0-9._/-]{1,79}$")]


class Choices(BaseModel):
    model_config = ConfigDict(extra="forbid", strict=True)

    voice: Annotated[str, Field(pattern=r"^[A-Za-z]{2,30}$")]
    voice_model: ModelName
    voice_model_backup: ModelName
    job_model: ModelName
    job_model_backup: ModelName
    memory: bool = True

    @classmethod
    def at_first(cls, settings: Settings) -> Self:
        return cls(**{name: getattr(settings, name) for name in cls.model_fields if hasattr(settings, name)})

    def changed(self, changes: dict[str, Any]) -> Self:
        """Raises ValidationError if one of them is not right."""
        return self.model_validate(self.model_dump() | changes)
