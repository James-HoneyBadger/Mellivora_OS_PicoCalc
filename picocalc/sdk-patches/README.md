# Pico/OS 3.0.0 SDK preparation

Use a dedicated checkout of Raspberry Pi pico-sdk at `079c6f39023649b154152db30f1d781e884879bc` (2.3.1), with recursive submodules initialized. The consolidated patch supersedes the older DMA-only patch; do not apply both.

```sh
git clone https://github.com/raspberrypi/pico-sdk.git pico-sdk-picoos
cd pico-sdk-picoos
git checkout 079c6f39023649b154152db30f1d781e884879bc
git submodule update --init --recursive
patch --dry-run -p1 < /path/to/PicoOS/picocalc/sdk-patches/pico-sdk-2.3.1-picoos.patch
patch -p1 < /path/to/PicoOS/picocalc/sdk-patches/pico-sdk-2.3.1-picoos.patch
```

From the Pico/OS checkout, configure with CMake and Ninja using Arm GNU Toolchain 14.3.Rel1:

```sh
cmake -S picocalc -B build-release -G Ninja -DPICO_SDK_PATH=/absolute/path/to/pico-sdk-picoos -DPICO_BOARD=pico2_w -DCMAKE_BUILD_TYPE=Release -DMELLIVORA_CYW43_BACKGROUND=OFF -DMELLIVORA_SD_READ_ONLY=OFF
cmake --build build-release
```

The hardware-qualified configuration is Pico 2 W, single core, polling Wi-Fi. The patch preserves the tested SDK changes, including some DHCP diagnostic output. A reproducible source build is not a guarantee of byte-identical UF2 output across toolchains or build paths. Other boards require separate qualification.
