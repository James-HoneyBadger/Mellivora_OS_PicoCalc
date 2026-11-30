# HB Link — live PicoCalc connectivity

HB Link is an optional local-first host companion for Mellivora OS. A PicoCalc remains a fully independent computer; neither HB Link nor HB Continuum is required. No account, network service, telemetry or automatic synchronization is involved.

## Physical proof of concept — 29 November 2026

Hardware: Clockwork PicoCalc with Raspberry Pi Pico 2 (RP2350), Mellivora OS v2.7.0 hardware-review firmware, Mac host, USB-to-UART console at 115200 baud.

Demonstrated without firmware replacement or SD removal:

- Host-to-device shell command: `version`, returning the actual Mellivora version and build date.
- Device-to-host YMODEM transfer of `/bifdiag.bas` (423 bytes).
- Byte-for-byte comparison with an existing host backup: identical; SHA-256 `17b011e3cec634e54d7fcb7db79723992a7157ab6ddbf0bda9b82f426558fb11`.
- Host-to-device YMODEM transfer of a new 33-byte test file, followed by a device-to-host retrieval and successful exact byte comparison.
- Both directions used the existing firmware transfer implementation and returned to the shell.

These results demonstrate a working serial development and data-preservation channel. They do not establish interoperability with every terminal program, every board or every file size.

## Install and use

From the repository root (macOS/Linux):

```sh
python3 -m venv tools/hb-link/.venv
tools/hb-link/.venv/bin/pip install -r tools/hb-link/requirements.txt
tools/hb-link/.venv/bin/python tools/hb-link/hblink.py ports
```

Use the actual serial device name from your host. In the examples below, substitute your port for the hardware-test port:

```sh
python tools/hb-link/hblink.py --port /dev/cu.usbserial-11220 exec version
python tools/hb-link/hblink.py --port /dev/cu.usbserial-11220 shell
python tools/hb-link/hblink.py --port /dev/cu.usbserial-11220 diagnose
python tools/hb-link/hblink.py --port /dev/cu.usbserial-11220 get /bifdiag.bas backup.bas
python tools/hb-link/hblink.py --port /dev/cu.usbserial-11220 put local.bas /NEW.BAS
python tools/hb-link/hblink.py --port /dev/cu.usbserial-11220 archive /bifdiag.bas ./preservation
```

Activate the virtual environment before using the abbreviated `python` commands. Exit the command-oriented shell with `:quit`. Close other serial terminal programs first. Uploads require a new destination; downloads refuse to overwrite local files. The `usb` transport option uses the firmware merged stdio wrapper and worked over the USB-to-UART cable. HB Link deliberately paces command and packet bytes for this firmware. Windows support and other serial configurations remain unverified.

## Optional Continuum bridge

The archive command creates a timestamped directory with the received original and a JSON manifest containing its remote path, UTC capture time, byte length and SHA-256 digest. This bundle is portable independently of Continuum. With a separate Continuum installation, users may explicitly import the bundle using its documented object-ingestion command:

```sh
python3 dispatch.py --archive ~/HB_Continuum_Archive objects ingest /path/to/preservation --kind export
```

The archive command and end-to-end Continuum ingestion have not yet been physically validated. No automatic ingest or modification of existing Continuum archives is performed.

## Arcade and extensibility

HB Tetris and HB Galaga are new graphical firmware applications on the development branch. Both compile for Pico 2; the existing 1,594 host checks pass. Physical gameplay is not yet verified. The existing SDK supports native relocatable .mapp executables and indexed graphics; the next milestone is delivering standalone games through HB Link, without reflashing.

ZMODEM, resumable transfers, standalone app deployment, cross-platform qualification, session logging and further integration are future work, not claims about the current release. Native modules are not sandboxed; install only trusted code.

**Integration without dependency:** users choose whether to connect, transfer, or archive. Each component remains useful on its own.
