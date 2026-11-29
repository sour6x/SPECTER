import argparse
import csv
from datetime import datetime, timezone
from decimal import Decimal, InvalidOperation
from pathlib import Path
import re
import select
import sys
import time
 
try:
    import serial
except ImportError as exc:
    raise SystemExit("Install PySerial: sudo apt install python3-serial") from exc
 
FIELDS = ["utc_time", "mode", "requested", "measured", "error", "frequency_hz",
          "pot_step", "adc_rms_v", "adc_code", "adc_range", "sample_rate",
          "voltage_calibration", "raw_line"]
HELP = """SPECTER measurement controls:
  p                  Ping ESP32 through STM32
  v 3.30             Request nominal 3.30 V (0..9 V)
  i 25               Request nominal 25 mA DC (0..500 mA)
  a 1000 8           Request AC at 1000 Hz, control step 8 (0..32)
  0                  STOP both output/measurement switching paths
  vcal?              Display voltage-calibration status
  vzero              Capture zero after verified v 0
  vcal 4.97          Apply 2-point calibration using DMM-measured volts
  vreset             Restore nominal voltage calibration in STM32 RAM
  ?                  STM32 help
  quit               STOP then exit
AC control step is NOT calibrated mA. Never substitute ADC RMS voltage for AC mA.
"""
 
 
def validate_command(raw: str) -> str | None:
    s = raw.strip()
    p = s.split()
    if not p:
        return None
    c = p[0].lower()
    if c in ("quit", "exit", "q") and len(p) == 1:
        return "__QUIT__"
    if c in ("0", "stop", "s") and len(p) == 1:
        return "0"
    if c in ("p", "ping") and len(p) == 1:
        return "p"
    if c in ("?", "help") and len(p) == 1:
        return "?"
    if c in ("vzero", "vcal?", "vreset") and len(p) == 1:
        return c
    if c == "vcal" and len(p) == 2:
        n = positive_decimal(p[1], Decimal("0.2"), Decimal("9.0"))
        return f"vcal {n}"
    if c in ("v", "i") and len(p) == 2:
        upper = Decimal("9") if c == "v" else Decimal("500")
        n = positive_decimal(p[1], Decimal("0"), upper)
        return f"{c} {n}"
    if c == "a" and len(p) == 3:
        try:
            hz, step = int(p[1]), int(p[2])
        except ValueError as exc:
            raise ValueError("AC expects integer frequency and step") from exc
        if not 100 <= hz <= 50000 or not 0 <= step <= 32:
            raise ValueError("AC permits 100..50000 Hz and step 0..32")
        return f"a {hz} {step}"
    raise ValueError("Invalid command; enter ? for help")
 
 
def positive_decimal(value: str, lo: Decimal, hi: Decimal) -> Decimal:
    try:
        n = Decimal(value)
    except InvalidOperation as exc:
        raise ValueError("Not a valid number") from exc
    if not n.is_finite() or not lo <= n <= hi:
        raise ValueError(f"Allowed range {lo}..{hi}")
    return n
 
 
def parse_measurement(line: str) -> dict[str, str] | None:
    if not line.startswith("MEASURE "):
        return None
    parts = [p.strip() for p in line.split("|")]
    mode = parts[0].replace("MEASURE", "", 1).strip()
    if mode not in ("V", "I", "A"):
        return None
    row = dict.fromkeys(FIELDS, "")
    row["utc_time"] = datetime.now(timezone.utc).isoformat()
    row["mode"] = mode
    row["raw_line"] = line
    keys = {"Requested": "requested", "Measured": "measured", "Error": "error",
            "Frequency": "frequency_hz", "Pot Step": "pot_step", "ADC RMS": "adc_rms_v",
            "ADC": "adc_code", "Range": "adc_range", "Sample Rate": "sample_rate",
            "V-cal": "voltage_calibration"}
    for part in parts[1:]:
        if ":" not in part:
            continue
        key, value = (v.strip() for v in part.split(":", 1))
        if key in keys:
            row[keys[key]] = value
    return row
 
 
def main() -> None:
    ap = argparse.ArgumentParser(description="SPECTER STM32 USB measurement console")
    ap.add_argument("--port", default="/dev/ttyACM0", help="Verify with ls /dev/ttyACM*")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--csv", type=Path, default=Path.home() / "specter_measurements.csv")
    ap.add_argument("--text-log", type=Path, default=Path.home() / "specter_serial_log.txt")
    args = ap.parse_args()
 
    print(HELP)
    with serial.Serial(args.port, args.baud, timeout=0.1, write_timeout=1) as stm, \
         args.csv.open("a", encoding="utf-8", newline="") as csv_file, \
         args.text_log.open("a", encoding="utf-8") as text_file:
        writer = csv.DictWriter(csv_file, fieldnames=FIELDS)
        if csv_file.tell() == 0:
            writer.writeheader()
        def send(cmd: str) -> None:
            stm.write((cmd + "\n").encode("ascii"))
            stm.flush()
        print(f"Connected to STM32 USB on {args.port} at {args.baud} baud")
        send("p")
        try:
            while True:
                data = stm.readline()
                if data:
                    line = data.decode("utf-8", errors="replace").strip()
                    if line:
                        print("[STM32]", line)
                        text_file.write(f"{datetime.now(timezone.utc).isoformat()} {line}\n")
                        text_file.flush()
                        entry = parse_measurement(line)
                        if entry:
                            writer.writerow(entry)
                            csv_file.flush()
                readable, _, _ = select.select([sys.stdin], [], [], 0)
                if readable:
                    raw = sys.stdin.readline()
                    if not raw:
                        break
                    try:
                        cmd = validate_command(raw)
                    except ValueError as exc:
                        print("INPUT ERROR:", exc)
                        continue
                    if cmd == "__QUIT__":
                        break
                    if cmd:
                        send(cmd)
                time.sleep(0.01)
        except KeyboardInterrupt:
            pass
        finally:
            try:
                send("0")
                print("Sent STOP (0) to STM32")
            except serial.SerialException:
                print("WARNING: serial link unavailable; verify physical output shutdown")
 
 
if __name__ == "__main__":
    main()
