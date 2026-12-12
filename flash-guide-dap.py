
"""Read or program a Guide board using a single attached CMSIS-DAP probe."""
import argparse
from datetime import datetime
from pathlib import Path

from pyocd.core.helpers import ConnectHelper
from pyocd.flash.file_programmer import FileProgrammer

FLASH_BASE = 0x08000000
PAGE_SIZE = 2048

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", type=Path, required=True)
    parser.add_argument("--backup-dir", type=Path, required=True)
    parser.add_argument("--probe-only", action="store_true")
    args = parser.parse_args()

    probes = ConnectHelper.get_all_connected_probes(blocking=False)
    if len(probes) != 1:
        raise SystemExit(f"Expected one SWD probe, found {len(probes)}.")
    firmware = args.image.read_bytes()
    session = ConnectHelper.session_with_chosen_probe(
        unique_id=probes[0].unique_id,
        blocking=False,
        # pyOCD uses this high-density F103 target for the 512 KiB / 2 KiB page layout.
        target_override="stm32f103rc",
        frequency=1000000,
        options={"connect_mode": "attach" if args.probe_only else "halt"},
    )
    if session is None:
        raise SystemExit("Unable to open the selected SWD probe.")
    with session:
        target = session.target
        chip = target.read32(0xE0042000) & 0xFFF
        capacity = target.read16(0x1FFFF7E0)
        if chip != 0x414 or capacity != 512:
            raise SystemExit(f"Unexpected target: ID 0x{chip:03X}, Flash {capacity} KiB.")
        print(f"SWD: STM32F103 high density, ID 0x{chip:03X}, Flash {capacity} KiB.")
        if args.probe_only:
            print("Probe only; flash was not erased or written.")
            return

        backup_length = ((len(firmware) + PAGE_SIZE - 1) // PAGE_SIZE) * PAGE_SIZE
        backup = bytes(target.read_memory_block8(FLASH_BASE, backup_length))
        args.backup_dir.mkdir(parents=True, exist_ok=True)
        now = datetime.now().strftime("%Y%m%d-%H%M%S-%f")
        backup_path = args.backup_dir / f"previous-SWD-{now}.bin"
        with backup_path.open("xb") as handle:
            handle.write(backup)
        print(f"Backed up affected flash pages to {backup_path}.")

        programmer = FileProgrammer(session, chip_erase="sector", no_reset=True)
        programmer.program(str(args.image), base_address=FLASH_BASE)
        written = bytes(target.read_memory_block8(FLASH_BASE, len(firmware)))
        if written != firmware:
            raise SystemExit("SWD flash verification failed. Backup is retained.")
        print(f"Verified {len(firmware)} bytes by readback.")
        session.options.set("resume_on_disconnect", False)
        target.reset_and_halt()
        target.resume()
        print("Application started.")

if __name__ == "__main__":
    main()
