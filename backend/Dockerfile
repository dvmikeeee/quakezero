FROM python:3.12-slim

ENV PYTHONDONTWRITEBYTECODE=1 \
    PYTHONUNBUFFERED=1 \
    CENTRAL_HOST=0.0.0.0 \
    CENTRAL_PORT=8787 \
    CENTRAL_DB=/data/central.db

WORKDIR /app

# Build context is the repository root (see backend/docker-compose.yml).
COPY backend /app/backend
COPY tools/central /app/tools/central
COPY docs/CENTRAL_ARCHITECTURE.md /app/docs/CENTRAL_ARCHITECTURE.md

RUN useradd --create-home --uid 10001 ironveil && mkdir -p /data && chown -R ironveil:ironveil /data /app
USER ironveil

VOLUME ["/data"]
EXPOSE 8787

HEALTHCHECK --interval=10s --timeout=3s --start-period=5s --retries=3 \
  CMD python -c "import urllib.request,sys; sys.exit(0 if urllib.request.urlopen('http://127.0.0.1:8787/api/v1/health', timeout=2).status == 200 else 1)"

CMD ["python", "backend/server.py"]
