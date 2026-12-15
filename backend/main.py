from __future__ import annotations
import csv, os, time, uuid, logging, threading
from datetime import datetime
from pathlib import Path
from typing import Any
from collections import deque

import httpx
import psutil
from fastapi import FastAPI, HTTPException
from fastapi.responses import FileResponse
from fastapi.middleware.cors import CORSMiddleware
from pydantic import BaseModel, Field

ROOT = Path(__file__).resolve().parents[1]
LOGS = ROOT / "logs"
LOGS.mkdir(exist_ok=True)
SCHEDULER_LOG = LOGS / "scheduler_execution.log"
scheduler_logger = logging.getLogger("llmtrace.scheduler")
scheduler_logger.setLevel(logging.INFO)
if not scheduler_logger.handlers:
    handler = logging.FileHandler(SCHEDULER_LOG, encoding="utf-8")
    handler.setFormatter(logging.Formatter("%(asctime)s | %(levelname)s | %(message)s"))
    scheduler_logger.addHandler(handler)
    console_handler = logging.StreamHandler()
    console_handler.setFormatter(logging.Formatter("%(asctime)s | %(levelname)s | %(message)s"))
    scheduler_logger.addHandler(console_handler)
scheduler_logger.propagate = False
RUN_LOCK = threading.Lock()
OLLAMA_URL = os.getenv("OLLAMA_URL", "http://localhost:11434")
OLLAMA_MODEL = os.getenv("OLLAMA_MODEL", "gemma4:e2b")
SAFETY_RESERVE_MB = float(os.getenv("LLMTRACE_SAFETY_RESERVE_MB", "1024"))
MAX_TASK_MEMORY_MB = float(os.getenv("LLMTRACE_MAX_TASK_MEMORY_MB", "2000"))
MAX_ACTIVE_SESSIONS = max(1, int(os.getenv("LLMTRACE_MAX_ACTIVE_SESSIONS", "3")))
SESSION_TTL_SECONDS = max(20, int(os.getenv("LLMTRACE_SESSION_TTL_SECONDS", "40")))
# Mutex protects the registry; the bounded semaphore limits active browser tabs.
SESSION_MUTEX = threading.Lock()
ACTIVE_SESSIONS: dict[str, dict[str, Any]] = {}

CANONICAL_HEADERS = {
    "metrics.csv": ["Task_ID", "Task_Type", "Prompt", "Latency_ms", "Generated_Tokens", "Inference_ms", "Tokens_Per_Second"],
    "admission_experiments.csv": ["Timestamp", "Task_ID", "Task_Type", "Estimated_RAM_MB", "Available_RAM_MB", "Decision", "Reason", "Executed", "Latency_ms"],
    "dashboard_system_monitor.csv": ["time", "cpu", "ram", "used", "available"],
}

app = FastAPI(title="LLMTrace API", version="1.0.0", description="Local resource-aware LLM inference dashboard API")
app.add_middleware(
    CORSMiddleware,
    allow_origin_regex=r"^http://(localhost|127\.0\.0\.1):\d+$",
    allow_methods=["*"],
    allow_headers=["*"],
)

class TaskRequest(BaseModel):
    prompt: str = Field(min_length=1, max_length=10000)
    task_type: str = "Interactive"
    priority: int = Field(default=3, ge=1, le=5)
    max_tokens: int = Field(default=200, ge=1, le=2000)


class BatchTask(BaseModel):
    prompt: str = Field(min_length=1, max_length=10000)
    task_type: str = Field(default="Interactive", max_length=60)
    priority: int = Field(default=3, ge=1, le=5)
    max_tokens: int = Field(default=200, ge=1, le=2000)


class SchedulerRunRequest(BaseModel):
    algorithm: str = Field(pattern="^(FCFS|PRIORITY|ROUND_ROBIN)$")
    quantum: int = Field(default=25, ge=1, le=512)
    session_id: str = Field(min_length=8, max_length=100)
    tasks: list[BatchTask] = Field(min_length=1, max_length=20)


class BrowserSessionRequest(BaseModel):
    session_id: str = Field(min_length=8, max_length=100)
    label: str = Field(default="Browser tab", max_length=120)


def read_csv(name: str) -> list[dict[str, Any]]:
    path = LOGS / name
    if not path.exists(): return []
    try:
        with path.open(newline="", encoding="utf-8") as f:
            rows = [r for r in csv.reader(f) if r]
    except Exception:
        return []
    if not rows: return []

    header, data_rows = rows[0], rows[1:]
    canonical = CANONICAL_HEADERS.get(name, header)
    normalized: list[dict[str, Any]] = []
    for row in data_rows:
        if len(row) == len(canonical):
            normalized.append(dict(zip(canonical, row)))
        elif len(row) == len(header):
            item = dict(zip(header, row))
            if set(header).issubset(set(canonical)):
                item = {key: item.get(key, "") for key in canonical}
            normalized.append(item)
        else:
            normalized.append(dict(zip(header, row)))
    return normalized


def append_csv(name: str, headers: list[str], row: dict[str, Any]):
    path = LOGS / name
    fresh = not path.exists() or path.stat().st_size == 0
    with path.open("a", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=headers)
        if fresh: writer.writeheader()
        writer.writerow(row)


def get_system_snapshot():
    vm = psutil.virtual_memory()
    cpu = psutil.cpu_percent(interval=0.15)
    disk = psutil.disk_usage(str(ROOT))
    return {
        "cpu_percent": cpu,
        "ram_total_mb": round(vm.total / 1024 / 1024, 1),
        "ram_used_mb": round((vm.total-vm.available) / 1024 / 1024, 1),
        "ram_available_mb": round(vm.available / 1024 / 1024, 1),
        "ram_percent": vm.percent,
        "disk_percent": disk.percent,
        "timestamp": datetime.now().isoformat(timespec="seconds"),
    }


@app.get("/api/health")
def health():
    ollama = False
    model_available = False
    try:
        r = httpx.get(f"{OLLAMA_URL}/api/tags", timeout=2)
        r.raise_for_status()
        ollama = True
        models = r.json().get("models", [])
        names = [m.get("name", "") for m in models]
        model_available = OLLAMA_MODEL in names or any(n.split(":")[0] == OLLAMA_MODEL.split(":")[0] for n in names)
    except Exception: pass
    return {"api": "online", "ollama": ollama, "model": OLLAMA_MODEL, "model_available": model_available}



def _prune_sessions_locked(now: float | None = None):
    """Remove expired browser leases. Caller must hold SESSION_MUTEX.
    Free capacity is derived from len(ACTIVE_SESSIONS), avoiding stale semaphore
    counters when browsers close or unload requests are delayed.
    """
    now = now or time.time()
    expired = [sid for sid, info in ACTIVE_SESSIONS.items()
               if now - info["last_seen_epoch"] > SESSION_TTL_SECONDS]
    for sid in expired:
        ACTIVE_SESSIONS.pop(sid, None)


def _session_status_locked(session_id: str | None = None):
    rows = [{
        "session_id": sid,
        "label": info["label"],
        "last_seen": datetime.fromtimestamp(info["last_seen_epoch"]).isoformat(timespec="seconds"),
    } for sid, info in ACTIVE_SESSIONS.items()]
    rows.sort(key=lambda r: r["last_seen"])
    return {
        "limit": MAX_ACTIVE_SESSIONS,
        "active_count": len(ACTIVE_SESSIONS),
        "available_slots": max(0, MAX_ACTIVE_SESSIONS - len(ACTIVE_SESSIONS)),
        "sessions": rows,
        "admitted": session_id in ACTIVE_SESSIONS if session_id else None,
        "session_id": session_id,
        "message": "Session admitted" if session_id in ACTIVE_SESSIONS else "Maximum of three active browser tabs reached" if session_id else "Session status",
    }


@app.get("/api/sessions")
def get_sessions():
    with SESSION_MUTEX:
        _prune_sessions_locked()
        return _session_status_locked()


@app.post("/api/sessions/register")
def register_session(req: BrowserSessionRequest):
    now = time.time()
    with SESSION_MUTEX:
        _prune_sessions_locked(now)
        if req.session_id in ACTIVE_SESSIONS:
            ACTIVE_SESSIONS[req.session_id]["last_seen_epoch"] = now
            ACTIVE_SESSIONS[req.session_id]["label"] = req.label
            return _session_status_locked(req.session_id)
        # The registry length is the counting-semaphore capacity. Check and
        # insert while holding the mutex so two tabs cannot claim one slot.
        if len(ACTIVE_SESSIONS) >= MAX_ACTIVE_SESSIONS:
            status = _session_status_locked(req.session_id)
            status["admitted"] = False
            status["message"] = f"Session limit reached ({MAX_ACTIVE_SESSIONS} active tabs). Close a tab and retry."
            return status
        ACTIVE_SESSIONS[req.session_id] = {
            "label": req.label,
            "last_seen_epoch": now,
        }
        return _session_status_locked(req.session_id)


@app.post("/api/sessions/heartbeat")
def heartbeat_session(req: BrowserSessionRequest):
    now = time.time()
    with SESSION_MUTEX:
        _prune_sessions_locked(now)
        if req.session_id not in ACTIVE_SESSIONS:
            status = _session_status_locked(req.session_id)
            status["admitted"] = False
            status["message"] = "This tab has no active session lease."
            return status
        ACTIVE_SESSIONS[req.session_id]["last_seen_epoch"] = now
        return _session_status_locked(req.session_id)


@app.post("/api/sessions/release")
def release_session(req: BrowserSessionRequest):
    with SESSION_MUTEX:
        _prune_sessions_locked()
        ACTIVE_SESSIONS.pop(req.session_id, None)
        status = _session_status_locked(req.session_id)
        status["admitted"] = False
        status["message"] = "Session released"
        return status


@app.get("/api/system")
def system():
    snapshot = get_system_snapshot()
    append_csv("dashboard_system_monitor.csv", CANONICAL_HEADERS["dashboard_system_monitor.csv"], {
        "time": snapshot["timestamp"],
        "cpu": snapshot["cpu_percent"],
        "ram": snapshot["ram_percent"],
        "used": snapshot["ram_used_mb"],
        "available": snapshot["ram_available_mb"],
    })
    return snapshot


@app.get("/api/system/history")
def system_history():
    rows = read_csv("dashboard_system_monitor.csv")
    if rows:
        return rows[-60:]
    legacy = read_csv("system_monitor.csv")[-60:]
    history = []
    for row in legacy:
        try:
            total = float(row.get("Total_RAM_MB", 0))
            used = float(row.get("Used_RAM_MB", 0))
            ram = round(used / total * 100, 1) if total > 0 else 0
        except (TypeError, ValueError):
            ram = 0
        history.append({
            "time": row.get("Time_Seconds", ""),
            "cpu": row.get("CPU_Usage_Percent", ""),
            "ram": ram,
            "used": row.get("Used_RAM_MB", ""),
            "available": row.get("Available_RAM_MB", ""),
        })
    return history


@app.get("/api/logs")
def list_log_csvs():
    """List CSV log files currently present in the project logs directory."""
    files = []
    for path in sorted(LOGS.glob("*.csv"), key=lambda item: item.name.lower()):
        if path.is_file():
            stat = path.stat()
            files.append({
                "name": path.name,
                "size_bytes": stat.st_size,
                "updated_at": datetime.fromtimestamp(stat.st_mtime).isoformat(timespec="seconds"),
            })
    return {"files": files}


@app.get("/api/logs/{filename}")
def download_log_csv(filename: str):
    """Download a CSV log; only files directly inside logs/ are exposed."""
    if Path(filename).name != filename or not filename.lower().endswith(".csv"):
        raise HTTPException(status_code=400, detail="Invalid log filename")
    path = LOGS / filename
    if not path.is_file():
        raise HTTPException(status_code=404, detail="CSV log not found")
    return FileResponse(path, media_type="text/csv", filename=filename)


@app.get("/api/metrics")
def metrics():
    return read_csv("metrics.csv")[-100:]


@app.get("/api/experiments")
def experiments():
    return read_csv("admission_experiments.csv")[-100:]


@app.get("/api/scheduler/comparison")
def scheduler_comparison():
    rows = read_csv("scheduler_comparison.csv")
    return rows


@app.get("/api/scheduler/metrics")
def scheduler_metrics():
    return read_csv("scheduling_metrics.csv")[-100:]


def _admission_for_task(task_id: str, req: BatchTask):
    snapshot = get_system_snapshot()
    estimated_mb = 50.0 + req.max_tokens * 0.05
    available_mb = snapshot["ram_available_mb"]
    decision = "ADMIT"
    reason = "Sufficient memory available"
    if estimated_mb > MAX_TASK_MEMORY_MB:
        decision, reason = "REJECT", "Task exceeds the maximum memory limit"
    elif available_mb <= 0:
        decision, reason = "DEFER", "Unable to determine available system RAM"
    elif available_mb - SAFETY_RESERVE_MB < estimated_mb:
        decision, reason = "DEFER", "Insufficient available RAM; wait and retry"
    return snapshot, estimated_mb, available_mb, decision, reason


def _run_ollama_slice(client: httpx.Client, req: BatchTask, prompt: str, max_tokens: int):
    payload = {
        "model": OLLAMA_MODEL,
        "prompt": prompt,
        "think": False,
        "stream": False,
        "options": {"num_predict": max_tokens},
    }
    response = client.post(f"{OLLAMA_URL}/api/generate", json=payload)
    response.raise_for_status()
    return response.json()


def _execute_one_task(client, task_record, algorithm, quantum):
    req = task_record["request"]
    task_id = task_record["task_id"]
    started_at = datetime.now().isoformat(timespec="seconds")
    started = time.perf_counter()
    generated_parts = []
    generated_tokens = 0
    eval_ns_total = 0
    slices = []
    status = "COMPLETED"
    error_detail = ""

    if algorithm == "ROUND_ROBIN":
        remaining = req.max_tokens
        slice_no = 0
        while remaining > 0:
            slice_no += 1
            slice_tokens = min(quantum, remaining)
            if generated_parts:
                continuation_prompt = (
                    f"{req.prompt}\\n\\n"
                    "Continue the answer from where it stopped. Do not repeat earlier text. "
                    "Here is the answer so far:\\n"
                    + "".join(generated_parts)
                )
            else:
                continuation_prompt = req.prompt
            slice_started = time.perf_counter()
            try:
                data = _run_ollama_slice(client, req, continuation_prompt, slice_tokens)
            except Exception as exc:
                status = "ERROR"
                error_detail = str(exc)
                scheduler_logger.exception("task=%s slice=%s Ollama error: %s", task_id, slice_no, exc)
                break

            part = str(data.get("response", "") or "")
            part_tokens = int(data.get("eval_count") or 0)
            eval_ns = int(data.get("eval_duration") or 0)
            generated_parts.append(part)
            generated_tokens += part_tokens
            eval_ns_total += eval_ns
            remaining = max(0, req.max_tokens - generated_tokens)
            slice_elapsed_ms = round((time.perf_counter() - slice_started) * 1000, 2)
            slices.append({
                "slice": slice_no,
                "requested_tokens": slice_tokens,
                "generated_tokens": part_tokens,
                "remaining_tokens": remaining,
                "latency_ms": slice_elapsed_ms,
            })
            scheduler_logger.info(
                "algorithm=ROUND_ROBIN task=%s slice=%s requested_quantum=%s generated=%s remaining_estimate=%s",
                task_id, slice_no, slice_tokens, part_tokens, remaining
            )
            # A short generation normally means the model reached a stop condition.
            if part_tokens < slice_tokens or data.get("done_reason") == "stop" or not part.strip():
                break
            if generated_tokens >= req.max_tokens:
                break
    else:
        try:
            data = _run_ollama_slice(client, req, req.prompt, req.max_tokens)
            generated_parts.append(str(data.get("response", "") or ""))
            generated_tokens = int(data.get("eval_count") or 0)
            eval_ns_total = int(data.get("eval_duration") or 0)
        except Exception as exc:
            status = "ERROR"
            error_detail = str(exc)
            scheduler_logger.exception("algorithm=%s task=%s Ollama error: %s", algorithm, task_id, exc)

    latency_ms = round((time.perf_counter() - started) * 1000, 2)
    eval_ms = round(eval_ns_total / 1_000_000, 2)
    tps = round(generated_tokens / (eval_ns_total / 1e9), 2) if eval_ns_total > 0 else 0
    response_text = "".join(generated_parts)
    completed_at = datetime.now().isoformat(timespec="seconds")

    if status == "COMPLETED":
        append_csv("metrics.csv", CANONICAL_HEADERS["metrics.csv"], {
            "Task_ID": task_id, "Task_Type": req.task_type, "Prompt": req.prompt,
            "Latency_ms": latency_ms, "Generated_Tokens": generated_tokens,
            "Inference_ms": eval_ms, "Tokens_Per_Second": tps,
        })

    return {
        "task_id": task_id, "task_type": req.task_type, "prompt": req.prompt,
        "priority": req.priority, "max_tokens": req.max_tokens,
        "decision": "ADMIT", "status": status, "reason": error_detail or "Admitted and executed",
        "executed": status == "COMPLETED", "response": response_text,
        "latency_ms": latency_ms, "generated_tokens": generated_tokens,
        "inference_ms": eval_ms, "tokens_per_second": tps, "slices": slices,
        "started_at": started_at, "completed_at": completed_at,
    }


def _write_scheduler_csv(run_id, algorithm, order_rows):
    headers = ["Run_ID", "Algorithm", "Execution_Position", "Task_ID", "Priority",
               "Task_Type", "Slice_Number", "Requested_Tokens", "Generated_Tokens",
               "Remaining_Tokens", "Status", "Started_At", "Completed_At"]
    path = LOGS / "scheduler_execution.csv"
    fresh = not path.exists() or path.stat().st_size == 0
    with path.open("a", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=headers)
        if fresh:
            writer.writeheader()
        for row in order_rows:
            writer.writerow({"Run_ID": run_id, "Algorithm": algorithm, **row})


@app.post("/api/scheduler/run")
def run_scheduled_batch(req: SchedulerRunRequest):
    # Validate the browser lease before accepting an inference workload.
    with SESSION_MUTEX:
        _prune_sessions_locked()
        if req.session_id not in ACTIVE_SESSIONS:
            raise HTTPException(status_code=403, detail="This browser tab is not admitted. Open Session Control and wait for an available slot.")
        ACTIVE_SESSIONS[req.session_id]["last_seen_epoch"] = time.time()
    # One active run at a time so independent browser submissions cannot interleave.
    if not RUN_LOCK.acquire(blocking=False):
        raise HTTPException(status_code=409, detail="A scheduler run is already in progress. Please wait for it to finish.")
    try:
        run_id = datetime.now().strftime("%Y%m%d-%H%M%S") + "-" + uuid.uuid4().hex[:6]
        algorithm = req.algorithm
        quantum = req.quantum
        task_records = []
        results = []
        order_rows = []
        scheduler_logger.info("========== RUN START run_id=%s algorithm=%s tasks=%s quantum=%s ==========",
                              run_id, algorithm, len(req.tasks), quantum if algorithm == "ROUND_ROBIN" else "N/A")
        scheduler_logger.info("run_id=%s frontend task count=%s", run_id, len(req.tasks))
        for index, task in enumerate(req.tasks, start=1):
            task_id = f"{run_id}-T{index:02d}"
            snapshot, estimated_mb, available_mb, decision, reason = _admission_for_task(task_id, task)
            stamp = datetime.now().strftime("%Y-%m-%d %H:%M:%S")
            append_csv("admission_experiments.csv", CANONICAL_HEADERS["admission_experiments.csv"], {
                "Timestamp": stamp, "Task_ID": task_id, "Task_Type": task.task_type,
                "Estimated_RAM_MB": round(estimated_mb, 2), "Available_RAM_MB": available_mb,
                "Decision": decision, "Reason": reason, "Executed": "No", "Latency_ms": "N/A",
            })
            scheduler_logger.info("task=%s submitted_index=%s priority=%s category=%s max_tokens=%s prompt=%r admission=%s reason=%s",
                                  task_id, index, task.priority, task.task_type, task.max_tokens, task.prompt, decision, reason)
            record = {"task_id": task_id, "request": task, "decision": decision,
                      "estimated_ram_mb": round(estimated_mb, 2), "available_ram_mb": available_mb,
                      "reason": reason, "submission_index": index}
            task_records.append(record)
            if decision != "ADMIT":
                results.append({
                    "task_id": task_id, "task_type": task.task_type, "prompt": task.prompt,
                    "priority": task.priority, "max_tokens": task.max_tokens, "decision": decision,
                    "status": decision, "reason": reason, "executed": False, "response": "",
                    "estimated_ram_mb": round(estimated_mb, 2), "available_ram_mb": available_mb,
                })

        admitted = [r for r in task_records if r["decision"] == "ADMIT"]
        if algorithm == "FCFS":
            ordered = sorted(admitted, key=lambda r: r["submission_index"])
        elif algorithm == "PRIORITY":
            ordered = sorted(admitted, key=lambda r: (r["request"].priority, r["submission_index"]))
        else:
            ordered = list(admitted)

        scheduler_logger.info("run_id=%s admitted_order=%s",
                              run_id, " -> ".join(r["task_id"] for r in ordered) or "(none)")

        position = 0
        with httpx.Client(timeout=600) as client:
            if algorithm == "ROUND_ROBIN":
                rr_queue = deque(ordered)
                while rr_queue:
                    record = rr_queue.popleft()
                    position += 1
                    task = record["request"]
                    # Execute one cooperative generation slice for this task.
                    # Reuse the shared task executor's single-slice behaviour by making a
                    # bounded request with the accumulated answer carried in the prompt.
                    state = record.setdefault("rr_state", {"generated": "", "tokens": 0, "slices": [], "done": False})
                    slice_no = len(state["slices"]) + 1
                    remaining = max(0, task.max_tokens - state["tokens"])
                    slice_tokens = min(quantum, remaining)
                    if slice_tokens <= 0:
                        continue
                    if state["generated"]:
                        prompt = (f"{task.prompt}\\n\\nContinue without repeating. "
                                  f"Answer so far:\\n{state['generated']}")
                    else:
                        prompt = task.prompt
                    slice_started_at = datetime.now().isoformat(timespec="seconds")
                    slice_start = time.perf_counter()
                    try:
                        data = _run_ollama_slice(client, task, prompt, slice_tokens)
                        part = str(data.get("response", "") or "")
                        part_tokens = int(data.get("eval_count") or 0)
                        eval_ns = int(data.get("eval_duration") or 0)
                        state["generated"] += part
                        state["tokens"] += part_tokens
                        state["slices"].append({"slice": slice_no, "requested_tokens": slice_tokens,
                                                "generated_tokens": part_tokens,
                                                "remaining_tokens": max(0, task.max_tokens-state["tokens"])})
                        state["eval_ns"] = state.get("eval_ns", 0) + eval_ns
                        state["latency_ms"] = state.get("latency_ms", 0) + (time.perf_counter()-slice_start)*1000
                        state["done"] = (part_tokens < slice_tokens or data.get("done_reason") == "stop"
                                         or not part.strip() or state["tokens"] >= task.max_tokens)
                        scheduler_logger.info("algorithm=ROUND_ROBIN position=%s task=%s slice=%s quantum=%s generated=%s remaining=%s",
                                              position, record["task_id"], slice_no, slice_tokens,
                                              part_tokens, max(0, task.max_tokens-state["tokens"]))
                        order_rows.append({
                            "Execution_Position": position, "Task_ID": record["task_id"],
                            "Priority": task.priority, "Task_Type": task.task_type,
                            "Slice_Number": slice_no, "Requested_Tokens": slice_tokens,
                            "Generated_Tokens": part_tokens,
                            "Remaining_Tokens": max(0, task.max_tokens-state["tokens"]),
                            "Status": "COMPLETED" if state["done"] else "REQUEUED",
                            "Started_At": slice_started_at,
                            "Completed_At": datetime.now().isoformat(timespec="seconds"),
                        })
                    except Exception as exc:
                        state["done"] = True
                        state["error"] = str(exc)
                        scheduler_logger.exception("algorithm=ROUND_ROBIN task=%s slice=%s failed", record["task_id"], slice_no)
                    if not state["done"]:
                        rr_queue.append(record)

                for record in ordered:
                    task = record["request"]
                    state = record.get("rr_state", {})
                    err = state.get("error", "")
                    eval_ns = state.get("eval_ns", 0)
                    latency = round(state.get("latency_ms", 0), 2)
                    tokens_generated = state.get("tokens", 0)
                    eval_ms = round(eval_ns/1_000_000, 2)
                    tps = round(tokens_generated/(eval_ns/1e9), 2) if eval_ns > 0 else 0
                    completed = not err and bool(state.get("generated"))
                    result = {
                        "task_id": record["task_id"], "task_type": task.task_type, "prompt": task.prompt,
                        "priority": task.priority, "max_tokens": task.max_tokens, "decision": "ADMIT",
                        "status": "COMPLETED" if completed else "ERROR", "reason": err or "Completed using cooperative token-quantum Round Robin",
                        "executed": completed, "response": state.get("generated", ""),
                        "latency_ms": latency, "generated_tokens": tokens_generated,
                        "inference_ms": eval_ms, "tokens_per_second": tps, "slices": state.get("slices", []),
                        "estimated_ram_mb": record["estimated_ram_mb"], "available_ram_mb": record["available_ram_mb"],
                    }
                    results.append(result)
                    if completed:
                        append_csv("metrics.csv", CANONICAL_HEADERS["metrics.csv"], {
                            "Task_ID": record["task_id"], "Task_Type": task.task_type, "Prompt": task.prompt,
                            "Latency_ms": latency, "Generated_Tokens": tokens_generated,
                            "Inference_ms": eval_ms, "Tokens_Per_Second": tps,
                        })
            else:
                for record in ordered:
                    position += 1
                    scheduler_logger.info("algorithm=%s position=%s task=%s START priority=%s",
                                          algorithm, position, record["task_id"], record["request"].priority)
                    result = _execute_one_task(client, record, algorithm, quantum)
                    result["estimated_ram_mb"] = record["estimated_ram_mb"]
                    result["available_ram_mb"] = record["available_ram_mb"]
                    results.append(result)
                    order_rows.append({
                        "Execution_Position": position, "Task_ID": record["task_id"],
                        "Priority": record["request"].priority, "Task_Type": record["request"].task_type,
                        "Slice_Number": 1, "Requested_Tokens": record["request"].max_tokens,
                        "Generated_Tokens": result.get("generated_tokens", 0),
                        "Remaining_Tokens": 0, "Status": result["status"],
                        "Started_At": result.get("started_at", ""),
                        "Completed_At": result.get("completed_at", ""),
                    })
                    scheduler_logger.info("algorithm=%s position=%s task=%s FINISHED status=%s latency_ms=%s",
                                          algorithm, position, record["task_id"], result["status"], result.get("latency_ms"))

        # Keep the UI order aligned with the scheduler order; non-admitted tasks remain listed first by submission.
        admitted_ids = {r["task_id"] for r in ordered}
        non_admitted = [r for r in results if r["decision"] != "ADMIT"]
        executed_results = [r for r in results if r["decision"] == "ADMIT"]
        final_results = non_admitted + executed_results
        if order_rows:
            _write_scheduler_csv(run_id, algorithm, order_rows)
        scheduler_logger.info("========== RUN END run_id=%s algorithm=%s execution_order=%s ==========",
                              run_id, algorithm, " -> ".join(r["Task_ID"] for r in order_rows) or "(none)")
        return {
            "run_id": run_id, "algorithm": algorithm, "quantum": quantum if algorithm == "ROUND_ROBIN" else None,
            "submitted_count": len(req.tasks), "admitted_count": len(admitted),
            "deferred_count": sum(1 for r in task_records if r["decision"] == "DEFER"),
            "rejected_count": sum(1 for r in task_records if r["decision"] == "REJECT"),
            "execution_order": list(dict.fromkeys(row["Task_ID"] for row in order_rows)),
            "schedule_trace": order_rows,
            "results": final_results,
        }
    finally:
        RUN_LOCK.release()


@app.get("/api/scheduler/history")
def scheduler_history():
    return read_csv("scheduler_execution.csv")[-300:]


@app.get("/api/scheduler/log")
def scheduler_log():
    if not SCHEDULER_LOG.exists():
        return {"content": ""}
    return {"content": SCHEDULER_LOG.read_text(encoding="utf-8", errors="replace")[-30000:]}


@app.post("/api/tasks")
def submit_task(req: TaskRequest):
    task_id = str(uuid.uuid4())[:8]
    snapshot = get_system_snapshot()
    estimated_mb = 50.0 + req.max_tokens * 0.05
    available_mb = snapshot["ram_available_mb"]
    decision = "ADMIT"
    reason = "Sufficient memory available"
    if estimated_mb > MAX_TASK_MEMORY_MB:
        decision, reason = "REJECT", "Task exceeds the maximum memory limit"
    elif available_mb <= 0:
        decision, reason = "DEFER", "Unable to determine available system RAM"
    elif available_mb - SAFETY_RESERVE_MB < estimated_mb:
        decision, reason = "DEFER", "Insufficient available RAM; wait and retry"

    stamp = datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    executed = False
    latency_ms: float | str = "N/A"
    response_text = ""
    generated_tokens = 0
    eval_duration_ms = 0
    tokens_per_second = 0

    error_detail = ""
    if decision == "ADMIT":
        payload = {"model": OLLAMA_MODEL, "prompt": req.prompt, "think": False, "stream": False, "options": {"num_predict": req.max_tokens}}
        start = time.perf_counter()
        try:
            with httpx.Client(timeout=600) as client:
                resp = client.post(f"{OLLAMA_URL}/api/generate", json=payload)
                resp.raise_for_status()
            elapsed = (time.perf_counter() - start) * 1000
            data = resp.json()
            latency_ms = round(elapsed, 2)
            response_text = str(data.get("response", "") or "")
            generated_tokens = int(data.get("eval_count") or 0)
            eval_ns = int(data.get("eval_duration") or 0)
            eval_duration_ms = round(eval_ns / 1_000_000, 2)
            tokens_per_second = round(generated_tokens / (eval_ns / 1e9), 2) if eval_ns > 0 else 0
            executed = True
            append_csv("metrics.csv", CANONICAL_HEADERS["metrics.csv"], {
                "Task_ID": task_id, "Task_Type": req.task_type, "Prompt": req.prompt, "Latency_ms": latency_ms,
                "Generated_Tokens": generated_tokens, "Inference_ms": eval_duration_ms, "Tokens_Per_Second": tokens_per_second})
        except (httpx.HTTPError, ValueError, TypeError) as exc:
            error_detail = f"Ollama request failed: {exc}"
            reason = f"{reason} ({error_detail})"
    append_csv("admission_experiments.csv", CANONICAL_HEADERS["admission_experiments.csv"], {
        "Timestamp": stamp, "Task_ID": task_id, "Task_Type": req.task_type, "Estimated_RAM_MB": round(estimated_mb,2),
        "Available_RAM_MB": available_mb, "Decision": decision, "Reason": reason, "Executed": "Yes" if executed else "No", "Latency_ms": latency_ms})
    if error_detail:
        raise HTTPException(status_code=502, detail=error_detail)
    return {"task_id": task_id, "task_type": req.task_type, "decision": decision, "reason": reason, "estimated_ram_mb": round(estimated_mb,2),
            "available_ram_mb": available_mb, "executed": executed, "latency_ms": latency_ms, "response": response_text,
            "generated_tokens": generated_tokens, "inference_ms": eval_duration_ms, "tokens_per_second": tokens_per_second, "timestamp": stamp}
