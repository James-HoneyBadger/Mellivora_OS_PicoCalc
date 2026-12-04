CC = arm-none-eabi-gcc
PYTHON ?= python3
# `make` builds every sample; `make APP=plasma` builds just one.
APPS ?= hello plasma abi_layout_probe abi_cap_probe abi_import_probe
APP ?= $(firstword $(APPS))
# Set APP_SRC to build a .c file from outside this directory (the Hub app
# template does this), in which case only $(APP) is built.
APP_SRC ?=
# Set APP_NAME to override the packed launcher title (defaults to the
# source stem, e.g. "plasma" for plasma.c).
APP_NAME ?=
BUILD_DIR ?= build
APP_CFLAGS ?=

INCLUDES := -I../../picocalc/src -I.
CFLAGS := -std=c11 -Os -mcpu=cortex-m0plus -mthumb -mfloat-abi=soft \
	-ffreestanding -fno-builtin -fno-common -fno-pic -fno-unwind-tables \
	-fno-asynchronous-unwind-tables -Wall -Wextra -Werror $(APP_CFLAGS)
LDFLAGS := -nostdlib -Wl,--build-id=none,--emit-relocs,--no-undefined \
	-Wl,-T,app.ld

.PHONY: all bite mapp clean

ifeq ($(APP_SRC),)
all: $(addprefix $(BUILD_DIR)/,$(addsuffix .bite,$(APPS)))
else
all: $(BUILD_DIR)/$(APP).bite
endif

# Single-app shorthand: `make APP=plasma`
bite: $(BUILD_DIR)/$(APP).bite

# Legacy SDK target keeps the old suffix for existing external Makefiles.
mapp: $(BUILD_DIR)/$(APP).mapp

$(BUILD_DIR)/%.mapp: $(BUILD_DIR)/%.bite
	cp $< $@

# In-tree samples compile by pattern rule; an out-of-tree source gets an
# explicit rule so `APP_SRC` works from another checkout.
ifeq ($(APP_SRC),)
$(BUILD_DIR)/%.elf: %.c app.ld probe_util.h ../../picocalc/src/mapp.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(INCLUDES) $(CFLAGS) $(LDFLAGS) -o $@ $<
else
$(BUILD_DIR)/$(APP).elf: $(APP_SRC) app.ld probe_util.h ../../picocalc/src/mapp.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(INCLUDES) $(CFLAGS) $(LDFLAGS) -o $@ $(APP_SRC)
endif

$(BUILD_DIR)/%.bite: $(BUILD_DIR)/%.elf mapp_pack.py
	$(PYTHON) mapp_pack.py --name "$(if $(APP_NAME),$(APP_NAME),$*)" $< $@
	@echo "Built $@"

clean:
	rm -rf $(BUILD_DIR)
