
import argparse
import json
import re
import time
import urllib.request
import urllib.error

import serial


STATUS_PATTERN = re.compile(
    r"STATUS\s*\|\s*Time:\s*(\d+)\s*us"
    r"\s*\|\s*PIR:\s*([01])"
    r"\s*\|\s*MIC:\s*([01])"
    r"\s*\|\s*REED:\s*([01])"
)

EVENT_PATTERN = re.compile(
    r"EVENT\s*\|\s*Seq:\s*(\d+)"
    r"\s*\|\s*Sensor:\s*(PIR|MIC|REED)"
    r"\s*\|\s*State:\s*([01])"
    r"\s*\|\s*Time:\s*(\d+)\s*us"
)


def publish(url, payload):

    body = json.dumps(payload).encode("utf-8")

    request = urllib.request.Request(
        url,
        data=body,
        headers={
            "Content-Type": "application/json"
        },
        method="POST"
    )

    try:

        with urllib.request.urlopen(
            request,
            timeout=2
        ) as response:

            return response.status == 200

    except (
        urllib.error.URLError,
        TimeoutError,
        OSError
    ) as error:

        print(f"HTTP error: {error}")

        return False


def run(args):

    with serial.Serial(
        args.port,
        args.baud,
        timeout=1
    ) as connection, open(
        args.events,
        "a",
        encoding="utf-8",
        buffering=1
    ) as event_file:

        print(f"Serial port: {args.port}")
        print(f"Dashboard: {args.url}")
        print(f"Region: {args.region}")
        print("Waiting for ESP32 data...")

        while True:

            line = connection.readline().decode(
                "utf-8",
                errors="replace"
            ).strip()

            if not line:
                continue

            event_match = EVENT_PATTERN.search(line)

            if event_match:

                seq, sensor, state, timestamp = (
                    event_match.groups()
                )

                event = {
                    "node_id": args.node,
                    "seq": int(seq),
                    "sensor": sensor,
                    "state": int(state),
                    "timestamp_us": int(timestamp),
                    "received_unix_ns": time.time_ns()
                }

                event_file.write(
                    json.dumps(event) + "\n"
                )

                print("EVENT:", event)

                continue

            status_match = STATUS_PATTERN.search(line)

            if not status_match:
                continue

            timestamp, pir, mic, reed = (
                status_match.groups()
            )

            payload = {
                "gateway": "serial_bridge",
                "nodos": {
                    args.region: {
                        "node_id": args.node,
                        "conectado": True,
                        "timestamp_us": int(timestamp),
                        "sensores": {
                            "PIR": int(pir),
                            "MIC": int(mic),
                            "REED": int(reed)
                        },
                        "alerta": None
                    }
                }
            }

            success = publish(
                args.url,
                payload
            )

            if success:
                print("STATUS sent:", payload)


if __name__ == "__main__":

    parser = argparse.ArgumentParser()

    parser.add_argument(
        "--port",
        default="/dev/ttyUSB0"
    )

    parser.add_argument(
        "--baud",
        type=int,
        default=115200
    )

    parser.add_argument(
        "--url",
        default="http://localhost:8000/gateway"
    )

    parser.add_argument(
        "--region",
        default="Sala"
    )

    parser.add_argument(
        "--node",
        default="esp32-01"
    )

    parser.add_argument(
        "--events",
        default="events.jsonl"
    )

    try:

        run(parser.parse_args())

    except KeyboardInterrupt:

        print("\nBridge stopped.")
