# The helper as Render runs it. Try it here with:
#   docker build -t luca-helper . && docker run --rm --env-file .env -e HOST=0.0.0.0 -p 8010:8010 luca-helper
FROM python:3.12-slim
COPY --from=ghcr.io/astral-sh/uv:0.9 /uv /usr/local/bin/uv
# For songs (microytmusic, for personal use only).
RUN apt-get update && apt-get install -y --no-install-recommends ffmpeg && rm -rf /var/lib/apt/lists/*
WORKDIR /helper
ENV UV_COMPILE_BYTECODE=1 UV_LINK_MODE=copy UV_PYTHON_DOWNLOADS=never PYTHONUNBUFFERED=1 HOST=0.0.0.0
COPY pyproject.toml uv.lock ./
RUN uv sync --locked --no-dev --group songs && rm /usr/local/bin/uv
COPY app ./app
COPY microytmusic ./microytmusic
RUN useradd --no-create-home luca && mkdir data && chown luca data
USER luca
CMD [".venv/bin/python", "-m", "app.main"]
