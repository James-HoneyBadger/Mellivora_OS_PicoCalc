#
# Pico/OS Build System
#
# Root build entry for the Raspberry Pi Pico and Pico 2 Clockwork PicoCalc targets.
#

PICO_DIR = picocalc
PICO_SDK_TAG = 2.3.1
PICO_SDK_COMMIT = 079c6f39023649b154152db30f1d781e884879bc
PICO_BUILD_DIR ?= $(PICO_DIR)/build
PICO_BOARD ?= pico
PICO_PLATFORM ?= rp2040
PICO_UF2_FAMILY ?= rp2040
PICO_ELF = $(PICO_BUILD_DIR)/PicoOS.elf
PICO_UF2 = $(PICO_BUILD_DIR)/PicoOS.uf2
PICOTOOL = $(PICO_BUILD_DIR)/_deps/picotool/picotool

.PHONY: all all-targets picocalc picocalc-pico2 pico2 picocalc-pico2w pico2w picocalc-sdk picocalc-config picocalc-build picocalc-uf2 picocalc-clean picocalc-pico2-clean picocalc-pico2w-clean baseline-report doc-consistency-check command-registry-report command-registry-check quality-check test lint format-check size-report size-baseline size-gate starter-pack flasher-check sim sim-check mdev-test hub-test hub-index clean

all: picocalc

# Build every supported firmware variant (used by CI release).
# Use recursive sub-makes because the intermediate targets
# (picocalc-config, picocalc-build, picocalc-uf2) are phony and would
# otherwise be considered "already built" after the first variant.
all-targets:
	@$(MAKE) --no-print-directory picocalc
	@$(MAKE) --no-print-directory pico2
	@$(MAKE) --no-print-directory pico2w
	@echo "=== All firmware targets built ==="

picocalc: picocalc-sdk picocalc-config picocalc-build picocalc-uf2
	@echo "=== PicoCalc UF2 ready ==="
	@echo "  $(PICO_UF2)"

picocalc-pico2: PICO_BOARD = pico2
picocalc-pico2: PICO_PLATFORM = rp2350
picocalc-pico2: PICO_UF2_FAMILY = rp2350-arm-s
picocalc-pico2: PICO_BUILD_DIR = $(PICO_DIR)/build-pico2
picocalc-pico2: PICO_ELF = $(PICO_BUILD_DIR)/PicoOS.elf
picocalc-pico2: PICO_UF2 = $(PICO_BUILD_DIR)/PicoOS_pico2.uf2
picocalc-pico2: PICOTOOL = $(PICO_BUILD_DIR)/_deps/picotool/picotool
picocalc-pico2: picocalc-sdk picocalc-config picocalc-build picocalc-uf2
	@echo "=== PicoCalc Pico 2 UF2 ready ==="
	@echo "  $(PICO_UF2)"

pico2: picocalc-pico2

picocalc-pico2w: PICO_BOARD = pico2_w
picocalc-pico2w: PICO_PLATFORM = rp2350
picocalc-pico2w: PICO_UF2_FAMILY = rp2350-arm-s
picocalc-pico2w: PICO_BUILD_DIR = $(PICO_DIR)/build-pico2w
picocalc-pico2w: PICO_ELF = $(PICO_BUILD_DIR)/PicoOS.elf
picocalc-pico2w: PICO_UF2 = $(PICO_BUILD_DIR)/PicoOS_pico2w.uf2
picocalc-pico2w: PICOTOOL = $(PICO_BUILD_DIR)/_deps/picotool/picotool
picocalc-pico2w: picocalc-sdk picocalc-config picocalc-build picocalc-uf2
	@echo "=== PicoCalc Pico 2W (WiFi) UF2 ready ==="
	@echo "  $(PICO_UF2)"

pico2w: picocalc-pico2w

picocalc-sdk:
	@if [ -z "$(PICO_SDK_PATH)" ]; then \
		SDK_DIR="$(PICO_DIR)/pico-sdk"; \
		if [ ! -d "$$SDK_DIR/external" ]; then \
			echo "=== Fetching Pico SDK $(PICO_SDK_TAG) ==="; \
			git clone --depth 1 --branch "$(PICO_SDK_TAG)" https://github.com/raspberrypi/pico-sdk "$$SDK_DIR"; \
		fi; \
		SDK_COMMIT=$$(git -C "$$SDK_DIR" rev-parse HEAD 2>/dev/null) || { echo "Invalid Pico SDK checkout at $$SDK_DIR" >&2; exit 1; }; \
		if [ "$$SDK_COMMIT" != "$(PICO_SDK_COMMIT)" ]; then \
			echo "Pico SDK revision mismatch: expected $(PICO_SDK_TAG) ($(PICO_SDK_COMMIT)), found $$SDK_COMMIT." >&2; \
			echo "Remove $$SDK_DIR and rebuild, or set PICO_SDK_PATH to use another SDK." >&2; \
			exit 1; \
		fi; \
		if [ ! -f "$$SDK_DIR/lib/cyw43-driver/src/cyw43.h" ]; then \
			echo "=== Fetching Pico SDK submodules (cyw43-driver, lwip, tinyusb, ...) ==="; \
			git -C "$$SDK_DIR" submodule update --init --recursive --depth 1; \
		fi; \
		PATCH="$(CURDIR)/$(PICO_DIR)/sdk-patches/pico-sdk-2.3.1-picoos.patch"; \
		if (cd "$$SDK_DIR" && patch --dry-run -R -p1 < "$$PATCH" >/dev/null 2>&1); then :; \
		elif (cd "$$SDK_DIR" && patch --dry-run -p1 < "$$PATCH" >/dev/null 2>&1); then (cd "$$SDK_DIR" && patch -p1 < "$$PATCH") || exit 1; \
		else echo "SDK patch state invalid" >&2; exit 1; fi; \
	fi

picocalc-config:
	@echo "=== Configuring PicoCalc target (board: $(PICO_BOARD), platform: $(PICO_PLATFORM)) ==="
	@EXPECTED_SRC="$(CURDIR)/$(PICO_DIR)"; \
	if [ -f "$(PICO_BUILD_DIR)/CMakeCache.txt" ] && ! grep -Fq "CMAKE_HOME_DIRECTORY:INTERNAL=$$EXPECTED_SRC" "$(PICO_BUILD_DIR)/CMakeCache.txt"; then \
		echo "=== Removing stale PicoCalc build cache ==="; \
		rm -rf "$(PICO_BUILD_DIR)"; \
	fi
	@cmake -S "$(PICO_DIR)" -B "$(PICO_BUILD_DIR)" -DPICO_BOARD=$(PICO_BOARD) -DPICO_PLATFORM=$(PICO_PLATFORM)

picocalc-build:
	@echo "=== Building PicoCalc target ==="
	@cmake --build "$(PICO_BUILD_DIR)" -j

picocalc-uf2:
	@echo "=== Generating PicoCalc UF2 ==="
	@test -f "$(PICO_ELF)" || { echo "Missing ELF: $(PICO_ELF)"; exit 1; }
	@test -x "$(PICOTOOL)" || { echo "Missing picotool: $(PICOTOOL)"; exit 1; }
	@"$(PICOTOOL)" uf2 convert --quiet "$(PICO_ELF)" "$(PICO_UF2)" --family "$(PICO_UF2_FAMILY)"

picocalc-clean:
	@echo "=== Cleaning PicoCalc build directory ==="
	@rm -rf "$(PICO_BUILD_DIR)"

picocalc-pico2-clean:
	@echo "=== Cleaning PicoCalc Pico 2 build directory ==="
	@rm -rf "$(PICO_DIR)/build-pico2"

picocalc-pico2w-clean:
	@echo "=== Cleaning PicoCalc Pico 2W build directory ==="
	@rm -rf "$(PICO_DIR)/build-pico2w"

baseline-report:
	@echo "=== Generating baseline quality report ==="
	@chmod +x tools/quality/baseline_report.sh
	@tools/quality/baseline_report.sh reports/baseline-latest.md

size-report:
	@echo "=== Capturing firmware size baseline ==="
	@chmod +x tools/quality/size_baseline.sh
	@tools/quality/size_baseline.sh reports

size-baseline:
	@echo "=== Updating committed size baselines ==="
	@test -f picocalc/build/PicoOS.elf || { echo "Missing Pico ELF; run 'make all-targets' first"; exit 1; }
	@test -f picocalc/build-pico2/PicoOS.elf || { echo "Missing Pico 2 ELF; run 'make all-targets' first"; exit 1; }
	@test -f picocalc/build-pico2w/PicoOS.elf || { echo "Missing Pico 2 W ELF; run 'make all-targets' first"; exit 1; }
	@chmod +x tools/quality/size_baseline.sh
	@tools/quality/size_baseline.sh reports --update-baseline

size-gate:
	@echo "=== Checking firmware size budgets and regressions ==="
	@chmod +x tools/quality/size_gate.sh
	@tools/quality/size_gate.sh $(SIZE_GATE_TARGETS)

test:
	@echo "=== Running host unit tests ==="
	@$(MAKE) --no-print-directory -C picocalc/tests

# Validate the self-contained browser installer page.
flasher-check:
	@echo "=== Checking docs/flasher/index.html ==="
	@python3 tools/quality/flasher_check.py

# SD card starter pack: sample programs, themes, and offline documentation.
starter-pack:
	@echo "=== Building SD card starter pack ==="
	@chmod +x tools/sdcard/build_starter_pack.py
	@python3 tools/sdcard/build_starter_pack.py --out build/sd_starter_pack.zip

lint:
	@echo "=== Running static analysis ==="
	@chmod +x tools/quality/static_analysis.sh
	@tools/quality/static_analysis.sh

format-check:
	@echo "=== Checking formatting ==="
	@chmod +x tools/quality/format_check.sh
	@tools/quality/format_check.sh

doc-consistency-check:
	@echo "=== Checking documentation consistency ==="
	@chmod +x tools/quality/doc_consistency_check.sh
	@tools/quality/doc_consistency_check.sh

command-registry-report:
	@echo "=== Building command registry artifacts ==="
	@python3 tools/commands/build_registry.py

command-registry-check:
	@echo "=== Checking command documentation coverage ==="
	@chmod +x tools/quality/command_registry_check.sh
	@tools/quality/command_registry_check.sh

# Host simulator and the deploy tool: no hardware needed, so they run on
# every quality pass and in CI.
sim:
	@$(MAKE) -C tools/sim APP=$(APP) $(if $(SIM_AUTOQUIT_MS),MAPP_AUTOQUIT_MS=$(SIM_AUTOQUIT_MS))

sim-check:
	@echo "=== Running host simulator checks ==="
	@$(MAKE) -C tools/sim APP=hello run=0
	@$(MAKE) -C tools/sim APP=plasma run=1
	@python3 -c "import struct; d=open('tools/sim/shots/plasma.png','rb').read(); assert d[:8]==bytes([137,80,78,71,13,10,26,10]); w,h=struct.unpack('>II',d[16:24]); assert (w,h)==(160,160); print('sim-check: plasma screenshot valid')"

mdev-test:
	@echo "=== Testing the mdev XMODEM sender ==="
	@python3 tools/mdev/test_mdev.py

hub-test:
	@echo "=== Testing the Hub indexer against the firmware parser ==="
	@python3 tools/hub/test_hub.py

# Build a repository index for the community hub. Needs network access and,
# for a useful rate limit, GITHUB_TOKEN.
hub-index:
	@echo "=== Building the community package index ==="
	@python3 tools/hub/indexer.py --out build/index.json

quality-check: baseline-report doc-consistency-check command-registry-check size-report test sim-check mdev-test hub-test
	@echo "=== Quality checks passed ==="

clean: picocalc-clean picocalc-pico2-clean picocalc-pico2w-clean
	@find . -maxdepth 1 -name "*.lst" -delete
	@rm -rf build
