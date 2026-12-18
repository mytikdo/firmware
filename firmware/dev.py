#!/usr/bin/env python3
"""Project-local development commands; never chooses an upload device for you."""
import argparse
import configparser
import os
from pathlib import Path
import shutil
import subprocess
import sys
import venv

ROOT = Path(__file__).resolve().parent
DEV = ROOT / ".dev"
PYTHON = DEV / "venv" / "bin" / "python"
PIO = DEV / "venv" / "bin" / "pio"
def build_profiles():
    config = configparser.ConfigParser(interpolation=None)
    with (ROOT / "platformio.ini").open(encoding="utf-8") as source:
        config.read_file(source)
    profiles = tuple(section[4:] for section in config.sections() if section.startswith("env:"))
    default = config.get("platformio", "default_envs").strip()
    if default not in profiles:
        raise ValueError("Exactly one valid default_envs profile is required")
    return profiles, default


PROFILES, DEFAULT_PROFILE = build_profiles()
ENV = dict(os.environ, PLATFORMIO_CORE_DIR=str(DEV / "platformio"),
           PIP_CACHE_DIR=str(DEV / "pip-cache"), PLATFORMIO_SETTING_ENABLE_TELEMETRY="no")


def run(args):
    subprocess.run([str(x) for x in args], cwd=ROOT, env=ENV, check=True)


def pio(args):
    if not PIO.is_file():
        raise SystemExit("Zuerst: python3 firmware/dev.py setup")
    run([PIO, *args])


def native(name, source):
    compiler = shutil.which("clang++") or shutil.which("g++")
    if not compiler:
        raise SystemExit("C++17-Compiler fehlt. Unter macOS: xcode-select --install")
    target = DEV / "bin" / name
    target.parent.mkdir(parents=True, exist_ok=True)
    run([compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-pedantic", "-g",
         "-Iinclude", "-Ilib/FlipDoCore/src", "lib/FlipDoCore/src/FlipDoCore.cpp", "lib/FlipDoCore/src/FlipDoSetup.cpp", "lib/FlipDoCore/src/FlipDoNetwork.cpp", source, "-o", target])
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("setup", help="PlatformIO lokal installieren (keine globale Installation)")
    commands.add_parser("test", help="Gemeinsame Firmware-Logik auf dem Rechner testen")
    commands.add_parser("test-web", help="HTTP-Schnittstelle mit isoliertem Rechnerzustand testen")
    sim = commands.add_parser("sim", help="Sechs Aufgaben ohne Hardware bedienen")
    sim.add_argument("--state", type=Path, default=DEV / "sim-state.bin")
    commands.add_parser("ports", help="Serielle Geraete anzeigen")
    web = commands.add_parser("web", help="Lokale Einrichtungsoberflaeche mit echter Aufgabenlogik am Rechner testen")
    web.add_argument("--port", type=int, default=8787)
    web.add_argument("--state", type=Path, default=DEV / "web-state.bin")
    build = commands.add_parser("build", help="Firmware kompilieren, kein Upload")
    build.add_argument("--env", choices=PROFILES, default=DEFAULT_PROFILE)
    upload = commands.add_parser("upload", help="Firmware auf das explizit gewaehlte Board schreiben")
    upload.add_argument("--env", choices=PROFILES, required=True)
    upload.add_argument("--port", required=True)
    monitor = commands.add_parser("monitor", help="Serielle Konsole, Ende mit Ctrl+C")
    monitor.add_argument("--port", required=True)
    args = parser.parse_args()
    if args.command == "setup":
        DEV.mkdir(exist_ok=True)
        if not PYTHON.is_file():
            venv.EnvBuilder(with_pip=True).create(DEV / "venv")
        run([PYTHON, "-m", "pip", "install", "-r", ROOT / "requirements-dev.txt"])
        pio(["--version"])
    elif args.command == "test":
        run([native("core_tests", "tests/core_tests.cpp")])
        run([native("setup_tests", "tests/setup_tests.cpp")])
        run([native("network_tests", "tests/network_tests.cpp")])
        run([native("display_state_tests", "tests/display_state_tests.cpp")])
        run([native("lato_text_tests", "tests/lato_text_tests.cpp")])
        run([native("epaper_view_tests", "tests/epaper_view_tests.cpp")])
        run([native("feather_button_tests", "tests/feather_button_tests.cpp")])
        run([native("refresh_plan_tests", "tests/refresh_plan_tests.cpp")])
        run([native("battery_tests", "tests/battery_tests.cpp")])
        run([native("sleep_policy_tests", "tests/sleep_policy_tests.cpp")])
        run([native("product_sleep_tests", "tests/product_sleep_tests.cpp")])
    elif args.command == "web":
        native("web-backend", "native/web_backend.cpp")
        run([sys.executable, ROOT / "scripts/web_preview.py", "--port", args.port, "--state", args.state.expanduser().resolve()])
    elif args.command == "test-web":
        native("web-backend", "native/web_backend.cpp")
        run([sys.executable, ROOT / "tests/web_api_tests.py"])
    elif args.command == "sim":
        path = args.state.expanduser().resolve()
        path.parent.mkdir(parents=True, exist_ok=True)
        run([native("flipdo-sim", "native/main.cpp"), path])
    elif args.command == "ports":
        pio(["device", "list"])
    elif args.command == "build":
        pio(["run", "-e", args.env])
    elif args.command == "upload":
        pio(["run", "-e", args.env, "-t", "upload", "--upload-port", args.port])
    elif args.command == "monitor":
        pio(["device", "monitor", "--port", args.port, "--baud", "115200",
             "--echo", "--eol", "LF", "--filter", "direct", "--filter", "log2file"])


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as exc:
        raise SystemExit(exc.returncode)
    except KeyboardInterrupt:
        raise SystemExit(130)
