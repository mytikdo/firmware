# SPDX-License-Identifier: GPL-3.0-only
"""App-only update or verified USB restart for the documented Feather profile."""
import argparse
import hashlib
from pathlib import Path

import esptool
from esptool import cmds
from serial.tools import list_ports

TABLE = "48558625a6e1830373113b0afec542752420284730eae278c743a85ebdb804bd"
OTA = "f94c5d786a7a8fab06ac5d10e33bf37711a6697636dc037559ea19cc410a17f0"
APP = 0x10000
JTAG = (0x303A, 0x1001)


def require(ok, message):
    if not ok:
        raise SystemExit("Stopped. " + message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def image(path, expected, alpha):
    data = path.read_bytes()
    require(288 <= len(data) <= 0x160000 and sha(data) == expected
            and data[0] == 0xe9 and data[12:14] == b"\x09\x00"
            and data[32:36].hex() == "3254cdab"
            and hashlib.sha256(data[:-32]).digest() == data[-32:],
            "Check app type, size and SHA-256.")
    if alpha:
        require(data[48:80].rstrip(b"\0") == b"0.4.0-alpha.1"
                and data[80:112].rstrip(b"\0") == b"TikDo", "Wrong app or version.")
    return data


def apply(board, target, previous):
    require(board.CHIP_NAME == "ESP32-S3" and not board.secure_download_mode
            and not board.get_flash_encryption_enabled() and not board.get_secure_boot_enabled(),
            "Unsupported chip or security settings.")
    esp = cmds.run_stub(board)
    cmds.attach_flash(esp)
    require(cmds.detect_flash_size(esp) == "4MB", "Expected 4 MB flash.")

    def read(address, size):
        return cmds.read_flash(esp, address, size, no_progress=True)

    require(sha(read(0x8000, 0xc00)) == TABLE, "Unexpected partition table.")
    require(sha(read(0xe000, 0x2000)) == OTA, "Unexpected OTA selection.")
    if previous is not None:
        require(read(APP, len(previous)) == previous, "Installed image differs from backup.")
        print("Write ota_0 only. SHA-256", sha(target))
        require(input("Type TikDo to write this Feather: ") == "TikDo", "Cancelled.")
        cmds.write_flash(esp, [(APP, target)])
    require(read(APP, len(target)) == target, "App mismatch. Do not retry blindly.")
    print("App verified byte for byte. Requesting watchdog reset.")
    cmds.reset_chip(esp, "watchdog-reset")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["restart", "update"])
    parser.add_argument("port")
    parser.add_argument("app", type=Path)
    parser.add_argument("sha256")
    parser.add_argument("--previous", type=Path)
    parser.add_argument("--previous-sha256")
    args = parser.parse_args()
    require(esptool.__version__ == "5.4.0", "Use esptool 5.4.0.")
    target = image(args.app, args.sha256, True)
    previous = None
    if args.action == "update":
        require(args.previous and args.previous_sha256, "Supply the previous app and its hash.")
        previous = image(args.previous, args.previous_sha256, False)
    else:
        require(args.previous is None and args.previous_sha256 is None, "Restart takes one app.")
    ids = [(p.vid, p.pid) for p in list_ports.comports() if p.device == args.port]
    require(len(ids) == 1 and ids[0] in (JTAG, (0x239A, 0x811B)), "Recheck the USB port.")
    jtag = ids[0] == JTAG
    require(jtag or args.action == "update", "Restart requires USB Serial/JTAG in download mode.")
    with cmds.connect_esp(port=args.port, chip="esp32s3", initial_baud=115200,
                          before="no-reset" if jtag else "default-reset",
                          connect_attempts=2 if jtag else 7) as board:
        apply(board, target, previous)


if __name__ == "__main__":
    main()
