# LLMTrace Dashboard (React + FastAPI)

This add-on brings a dashboard and task console to the existing C++ LLMTrace project. The original C++ scheduling, monitoring, and admission-control code is retained.

## Features
- Live CPU, RAM, and disk snapshots from the local host
- Live dashboard charts with persisted snapshot history (`logs/dashboard_system_monitor.csv`)
- Multi-task inference console: enter 1–20 task prompts, categories, priorities, and token limits
- User-selected FCFS, Priority, or cooperative token-quantum Round Robin scheduling for admitted Ollama inference requests
- Actual execution-order display, per-task responses, Round Robin slice history, and persistent scheduler logs
- RAM estimate and ADMIT / DEFER / REJECT policy before inference
- Ollama generation and response display
- CSV-backed admission experiment and inference metrics
- FCFS / Round Robin / Priority comparison chart based on the project's scheduler comparison CSV

## Requirements
- Ubuntu/Linux
- Python 3.10+
- Node.js 20+ and npm
- Ollama running locally, with the configured model available
- C++ toolchain and existing CMake dependencies for the original C++ CLI (unchanged)

## Launch
From the project root:

```bash
./start-dashboard.sh
```

The launcher creates a Python virtual environment and installs backend dependencies, then starts FastAPI and Vite. Open the Vite URL shown in the terminal (normally http://localhost:5173).

For subsequent runs, the launcher repeats dependency checks and starts both services. Use Ctrl+C to stop.

## Manual start
Terminal 1:
```bash
cd backend
python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements.txt
uvicorn main:app --reload --host 0.0.0.0 --port 8000
```
Terminal 2:
```bash
cd frontend
npm install
npm run dev
```

API health: http://localhost:8000/api/health
Interactive API docs: http://localhost:8000/docs

## Configuration
Copy `backend/.env.example` as a reference. The backend reads these environment variables:
- `OLLAMA_URL` (default `http://localhost:11434`)
- `OLLAMA_MODEL` (default `gemma4:e2b`)
- `LLMTRACE_SAFETY_RESERVE_MB` (default `1024`)
- `LLMTRACE_MAX_TASK_MEMORY_MB` (default `2000`)

The frontend can use `VITE_API_URL` to override the API base (default `http://localhost:8000/api`).

## Architecture and important scope note
The new dashboard API runs admission checks using the same estimate and thresholds as the current C++ AdmissionController and calls Ollama directly over HTTP for admitted tasks. It does **not** launch or invoke the C++ executable. The C++ engine remains available as the original CLI and its existing CSV files are read by the dashboard. The dashboard's inference/admission records are appended to `logs/metrics.csv` and `logs/admission_experiments.csv`. Dashboard CPU/RAM snapshots are persisted to `logs/dashboard_system_monitor.csv` and replayed into the live chart on reload. The API normalizes legacy C++ CSV headers so older and newer rows display correctly together.

## CSVs
- `logs/metrics.csv`: inference latency, generated token count, inference time, token throughput
- `logs/admission_experiments.csv`: decision, memory estimate, availability, execution flag, latency
- `logs/scheduler_comparison.csv`: scheduler simulation comparison produced by the original C++ CLI
- `logs/scheduler_execution.log`: timestamped backend console/file log with selected algorithm, frontend task IDs, admission decisions, execution order, and Round Robin turns
- `logs/scheduler_execution.csv`: per-task execution order and per-slice Round Robin trace for dashboard runs
- `logs/dashboard_system_monitor.csv`: CPU/RAM snapshots captured by the dashboard API

CSV logs are local runtime data. The project `.gitignore` intentionally excludes generated logs.


## Frontend-selected live inference scheduling

The Inference Console now accepts a batch of 1–20 tasks. Each task's prompt, category, priority (1 is highest), and maximum output tokens are supplied by the user. The user selects FCFS, Priority, or Round Robin before submitting the batch.

All tasks pass the resource admission check first. REJECT and DEFER tasks are logged and are not sent to Ollama. Admitted tasks are scheduled by the selected policy:
- FCFS: admitted tasks execute in frontend submission order.
- Priority: admitted tasks execute by ascending priority number; submission order breaks ties. This is non-preemptive: a running generation completes before the next task is selected.
- Round Robin: admitted tasks take turns making bounded Ollama generation requests, up to the configured token quantum. The task is requeued if the generation continues. This is cooperative chunked generation, not an OS-level preemption of a live Ollama process; each slice is a separate Ollama request and continuation context is sent with the prior generated text.

The dashboard API serializes scheduler runs so separate batches do not interleave. The backend writes `logs/scheduler_execution.log` (also printed in the backend terminal) and `logs/scheduler_execution.csv`. Generated task IDs are shared by the UI, admission records, inference metrics, and scheduler traces.

The existing C++ CLI is retained as a separate original demonstration path. The frontend-selected live scheduler is implemented in the FastAPI dashboard path and sends actual inference requests to Ollama.


## Combined scheduler + browser session control

The Inference Console retains the user-defined workload form:
- Choose 1–20 tasks and enter each task's prompt, category, priority, and token limit.
- Select FCFS, Round Robin, or Priority Scheduling.
- Configure the Round Robin token quantum.
- Run the batch and inspect execution order, responses, token counts, and metrics.

The three-tab session limit is an additional access-control layer; it does not replace or remove task entry or scheduler selection. Each browser tab registers a unique session ID. A thread-safe mutex protects the in-memory session registry and a bounded counting semaphore limits active tabs to three. A fourth tab is blocked from starting scheduled workloads until a slot is released or expires.

Session endpoints:
- `GET /api/sessions`
- `POST /api/sessions/register`
- `POST /api/sessions/heartbeat`
- `POST /api/sessions/release`

Scheduled runs include the tab's `session_id`; the backend rejects runs from tabs without an admitted lease. Heartbeats renew every 10 seconds and leases expire after 40 seconds by default. This in-memory registry is intended for one Uvicorn worker; multi-worker deployments require shared storage and distributed synchronization.

## Troubleshooting: inference and browser tab count

- Confirm FastAPI is running on port 8000 and Vite on port 5173.
- Check `http://localhost:8000/api/health`; `ollama` should be true and `model_available` should be true.
- Check `ollama list` and make sure the configured `OLLAMA_MODEL` (default `gemma4:e2b`) is installed.
- The browser session registry is exposed at `GET /api/sessions`. Register, heartbeat, and release use the matching `/api/sessions/*` routes.
- Scheduled batch requests include `session_id`; the API validates that the tab has an active lease before starting inference.
- The session limit is three. A blocked tab retries registration on its 10-second heartbeat interval.
