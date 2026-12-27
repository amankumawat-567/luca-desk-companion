"""Settings, read from the environment or from .env. A missing one stops the start-up."""

import sys
from pathlib import Path
from typing import Literal, Self

from pydantic import Field, SecretStr, ValidationError, field_validator, model_validator
from pydantic_settings import BaseSettings, SettingsConfigDict


class Settings(BaseSettings):
    model_config = SettingsConfigDict(env_file=".env", env_ignore_empty=True, extra="ignore")

    device_token: SecretStr
    owner_token: SecretStr
    link_secret: SecretStr
    google_api_key: SecretStr = Field(min_length=1)
    tavily_api_key: SecretStr | None = None
    groq_api_key: SecretStr | None = None  # without it, nothing is remembered between chats

    composio_api_key: SecretStr | None = None  # with Groq's: reads your calendar, email and health

    # Both, or neither: then it keeps things in a file on this computer.
    supabase_url: str | None = Field(default=None, pattern=r"^https?://[^/\s]+/?$")
    supabase_secret_key: SecretStr | None = None

    # 0.0.0.0 lets Luca reach it over your own Wi-Fi; as it is, only this computer can.
    host: str = "127.0.0.1"
    port: int = Field(default=8010, ge=1, le=65_535)

    voice_model: str = "gemini-4-live"
    voice_model_backup: str = "gemini-3.8-live"
    voice: str = "Leda"
    job_model: str = "openai/gpt-oss-120b"
    job_model_backup: str = "qwen/qwen3.8-27b"
    # Google's needs a paid key: with a free one it ends every conversation at the start.
    web_search: Literal["tavily", "google"] = "tavily"
    data_file: Path = Path("data/luca.db")
    pretend_tools: bool = False
    music_country: str = Field(default="IN", pattern=r"^[A-Z]{2}$")  # whose music comes first

    @field_validator("device_token", "owner_token", "link_secret")
    @classmethod
    def long_enough(cls, value: SecretStr) -> SecretStr:
        if len(value.get_secret_value()) < 32:
            raise ValueError("must be at least 32 characters; make one with: openssl rand -hex 32")
        return value

    @model_validator(mode="after")
    def supabase_needs_both(self) -> Self:
        if (self.supabase_url is None) != (self.supabase_secret_key is None):
            raise ValueError("SUPABASE_URL and SUPABASE_SECRET_KEY go together: set both, or neither")
        return self


def load_settings() -> Settings:
    try:
        return Settings()
    except ValidationError as problems:
        # Names only: the values are secrets.
        lines = [
            f"  {str(e['loc'][0]).upper() if e['loc'] else 'Settings'}: {e['msg']}"
            for e in problems.errors(include_input=False)
        ]
        sys.exit("The helper cannot start. Check helper/.env:\n" + "\n".join(lines))
