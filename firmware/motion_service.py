from collections import deque
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import random
import threading
import time
from urllib.parse import parse_qs, urlsplit
 
HOST = os.environ.get("SPECTER_MOTION_HOST", "0.0.0.0")
PORT = int(os.environ.get("SPECTER_MOTION_PORT", "8767"))
HARDWARE = os.environ.get("SPECTER_GPIO_CONFIRMED", "").upper() == "YES"
HISTORY = Path(os.environ.get("SPECTER_MOTION_LOG", str(Path.home() / "specter_motion_history.jsonl")))
STEPS_PER_MM = 100.0     # MEASURE and recalibrate on the built robot
STEP_DELAY_S = 0.001    # 1 ms between half-steps (software-timed)
LIMITS_MM = {"GEN_X": 185.0, "MEAS_X": 185.0, "GEN_Y": 7.5, "MEAS_Y": 7.5}
PINS = {
    # Raspberry Pi BCM GPIO pin assignments for the four-axis motion service.
    "GEN_X":  (17, 18, 27, 22),
    "MEAS_X": (23, 24, 25, 4),
    "GEN_Y":  (5, 6, 13, 19),
    "MEAS_Y": (12, 16, 20, 21),
}
INVERT = {axis: False for axis in PINS}   # Set True only after direction testing
HALF_STEP = (
    (1, 0, 0, 0), (1, 1, 0, 0),
    (0, 1, 0, 0), (0, 1, 1, 0),
    (0, 0, 1, 0), (0, 0, 1, 1),
    (0, 0, 0, 1), (1, 0, 0, 1),
)
 
 
class Stopped(Exception):
    """An operator STOP interrupted a movement."""
 
 
class MotionController:
    def __init__(self) -> None:
        self.lock = threading.RLock()
        self.stop_event = threading.Event()
        self.steps = {axis: 0 for axis in PINS}
        self.phase = {axis: 0 for axis in PINS}
        self.referenced = False
        self.running = False
        self.job_id = 0
        self.last_error = ""
        self.coils = {}
        self.mode = "HARDWARE" if HARDWARE else "SIMULATION"
        flat_pins = [p for pins in PINS.values() for p in pins]
        if len(flat_pins) != len(set(flat_pins)):
            raise RuntimeError("GPIO pin mapping contains duplicates")
        if HARDWARE:
            try:
                from gpiozero import OutputDevice
            except ImportError as exc:
                raise RuntimeError("Install python3-gpiozero / lgpio on the Pi") from exc
            for axis, pins in PINS.items():
                self.coils[axis] = [OutputDevice(pin, active_high=True, initial_value=False)
                                    for pin in pins]
        self._event("service_started", {"mode": self.mode, "gpio_confirmed": HARDWARE})
 
    def _event(self, action: str, details: dict | None = None) -> None:
        with self.lock:
            record = {
                "utc_time": datetime.now(timezone.utc).isoformat(),
                "event": action,
                "steps": dict(self.steps),
                "position_mm": {a: round(s / STEPS_PER_MM, 3) for a, s in self.steps.items()},
                "job_id": self.job_id,
            }
            if details is not None:
                record["details"] = details
            HISTORY.parent.mkdir(parents=True, exist_ok=True)
            with HISTORY.open("a", encoding="utf-8") as f:
                f.write(json.dumps(record, separators=(",", ":")) + "\n")
 
    def history(self, limit: int = 100) -> list[dict]:
        limit = max(1, min(1000, limit))
        if not HISTORY.exists():
            return []
        with HISTORY.open(encoding="utf-8") as f:
            lines = deque(f, maxlen=limit)
        out = []
        for line in lines:
            try:
                out.append(json.loads(line))
            except json.JSONDecodeError:
                pass
        return out
 
    def status(self) -> dict:
        with self.lock:
            return {
                "mode": self.mode,
                "running": self.running,
                "referenced": self.referenced,
                "stop_requested": self.stop_event.is_set(),
                "job_id": self.job_id,
                "last_error": self.last_error,
                "position_mm": {a: round(s / STEPS_PER_MM, 3) for a, s in self.steps.items()},
                "limits_mm": LIMITS_MM,
                "steps_per_mm": STEPS_PER_MM,
                "history_path": str(HISTORY),
            }
 
    def _phase(self, axis: str, index: int) -> None:
        if not HARDWARE:
            return
        for pin, value in zip(self.coils[axis], HALF_STEP[index]):
            pin.on() if value else pin.off()
 
    def release_all(self) -> None:
        if HARDWARE:
            for coils in self.coils.values():
                for pin in coils:
                    pin.off()
 
    def reference_at_current_physical_origin(self) -> dict:
        with self.lock:
            if self.running:
                raise ValueError("Cannot set reference while moving")
            self.steps = {axis: 0 for axis in PINS}
            self.phase = {axis: 0 for axis in PINS}
            self.referenced = True
            self.last_error = ""
            self.stop_event.clear()
        self._event("manual_origin_referenced", {"warning": "No hardware homing switches are monitored"})
        return self.status()
 
    def emergency_stop(self) -> dict:
        self.stop_event.set()
        self.release_all()
        self._event("stop_requested", {"warning": "Position may require re-reference"})
        return self.status()
 
    @staticmethod
    def _to_steps(axis: str, mm: float) -> int:
        if not isinstance(mm, (int, float)) or not (0 <= mm <= LIMITS_MM[axis]):
            raise ValueError(f"{axis}: target must be 0..{LIMITS_MM[axis]} mm")
        return round(mm * STEPS_PER_MM)
 
    def _move_axis(self, axis: str, target_steps: int) -> None:
        with self.lock:
            current = self.steps[axis]
        direction = 1 if target_steps > current else -1
        total = abs(target_steps - current)
        for _ in range(total):
            if self.stop_event.is_set():
                raise Stopped("Operator STOP interrupted motion")
            self.phase[axis] = (self.phase[axis] + direction) % 8
            phase_index = self.phase[axis]
            if INVERT[axis]:
                phase_index = (-phase_index) % 8
            self._phase(axis, phase_index)
            if HARDWARE:
                time.sleep(STEP_DELAY_S)
            with self.lock:
                self.steps[axis] += direction
        if HARDWARE:
            for coil in self.coils[axis]:
                coil.off()
 
    def _safe_move(self, targets: dict[str, int]) -> None:
        # Collision-prevention order *assumes* Y=0 is a safe parked position.
        # Verify this physically before enabling real motors.
        self._move_axis("GEN_Y", 0)
        self._move_axis("MEAS_Y", 0)
        self._move_axis("GEN_X", targets["GEN_X"])
        self._move_axis("MEAS_X", targets["MEAS_X"])
        self._move_axis("GEN_Y", targets["GEN_Y"])
        self._move_axis("MEAS_Y", targets["MEAS_Y"])
        self._event("waypoint_reached")
 
    def _targets(self, request: dict) -> dict[str, int]:
        # x_mm, y_mm control both separate probe stages together; four
        # axis-specific target values can override them individually.
        if "x_mm" in request and "y_mm" in request:
            common = {"GEN_X": request["x_mm"], "MEAS_X": request["x_mm"],
                      "GEN_Y": request["y_mm"], "MEAS_Y": request["y_mm"]}
        else:
            common = {a: self.steps[a] / STEPS_PER_MM for a in PINS}
        for axis in PINS:
            field = axis.lower() + "_mm"
            if field in request:
                common[axis] = request[field]
        return {axis: self._to_steps(axis, float(common[axis])) for axis in PINS}
 
    def start(self, kind: str, request: dict | None = None) -> dict:
        request = request or {}
        with self.lock:
            if self.running:
                raise ValueError("A motor operation is already running")
            if not self.referenced:
                raise ValueError("Reference origin physically, then POST /motion/reference")
            targets = self._targets(request) if kind == "move" else None
            if kind not in ("move", "reset", "run"):
                raise ValueError("Unknown motion job")
            if kind == "run" and ("count" in request and int(request["count"]) != 5):
                raise ValueError("This scan routine uses exactly five points")
            self.running = True
            self.last_error = ""
            self.stop_event.clear()
            self.job_id += 1
            job_id = self.job_id
        def worker() -> None:
            self._event("job_started", {"kind": kind})
            try:
                if kind == "move":
                    assert targets is not None
                    self._safe_move(targets)
                elif kind == "reset":
                    self._safe_move({axis: 0 for axis in PINS})
                elif kind == "run":
                    self._event("scan_start", {"requested_points": 5})
                    rng = random.Random(request.get("seed"))
                    for index in range(1, 6):
                        x = rng.randint(0, 1850) / 10.0
                        y = rng.randint(0, 75) / 10.0
                        self._safe_move(self._targets({"x_mm": x, "y_mm": y}))
                        self._event("scan_point", {"index": index, "x_mm": x, "y_mm": y})
                    self._safe_move({axis: 0 for axis in PINS})
                    self._event("scan_returned_to_default_origin")
                self._event("job_completed", {"kind": kind})
            except Exception as exc:
                with self.lock:
                    self.last_error = f"{type(exc).__name__}: {exc}"
                    self.referenced = False  # Missing switch feedback: location untrusted after fault
                self._event("job_failed", {"kind": kind, "error": self.last_error})
            finally:
                self.release_all()
                with self.lock:
                    self.running = False
        threading.Thread(target=worker, name=f"specter-{kind}-{job_id}", daemon=True).start()
        return {"accepted": True, "job_id": job_id, "kind": kind}
 
 
controller = MotionController()
 
 
class Handler(BaseHTTPRequestHandler):
    def send_json(self, code: int, payload: dict | list) -> None:
        encoded = json.dumps(payload).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(encoded)))
        self.end_headers()
        self.wfile.write(encoded)
 
    def do_GET(self) -> None:
        url = urlsplit(self.path)
        if url.path in ("/health", "/motion/status"):
            self.send_json(200, controller.status())
        elif url.path == "/motion/history":
            try:
                n = int(parse_qs(url.query).get("limit", [100])[0])
            except ValueError:
                self.send_json(400, {"error": "limit must be integer"})
                return
            self.send_json(200, controller.history(n))
        else:
            self.send_json(404, {"error": "Unknown endpoint"})
 
    def do_POST(self) -> None:
        try:
            size = int(self.headers.get("Content-Length", "0"))
            if not (0 <= size <= 8192):
                raise ValueError("Request too large")
            body = self.rfile.read(size)
            data = json.loads(body.decode("utf-8")) if body else {}
            if not isinstance(data, dict):
                raise ValueError("Request body must be JSON object")
            path = urlsplit(self.path).path
            if path == "/motion/reference":
                result = controller.reference_at_current_physical_origin()
            elif path == "/motion/stop":
                result = controller.emergency_stop()
            elif path == "/motion/move":
                result = controller.start("move", data)
            elif path == "/motion/run":
                result = controller.start("run", data)
            elif path == "/motion/reset":
                result = controller.start("reset", data)
            else:
                self.send_json(404, {"error": "Unknown endpoint"})
                return
            self.send_json(202 if result.get("accepted") else 200, result)
        except (ValueError, TypeError, KeyError, json.JSONDecodeError) as exc:
            self.send_json(400, {"error": str(exc)})
 
    def log_message(self, fmt: str, *args) -> None:
        print(f"{datetime.now(timezone.utc).isoformat()} {self.address_string()} {fmt % args}")
 
 
if __name__ == "__main__":
    print("SPECTER MOTION", controller.mode, "on", f"http://{HOST}:{PORT}")
    if not HARDWARE:
        print("SIMULATION ONLY. To drive pins, verify hardware then set SPECTER_GPIO_CONFIRMED=YES")
    print("CAUTION: /motion/reference ONLY labels the physical current position as zero.")
    server = ThreadingHTTPServer((HOST, PORT), Handler)
    try:
        server.serve_forever(poll_interval=0.1)
    except KeyboardInterrupt:
        pass
    finally:
        controller.emergency_stop()
        server.server_close()
