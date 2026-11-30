# Thin wrappers around the CMake projects. See docs/design.md.

PICO_TOOLCHAIN_PATH ?= $(wildcard $(HOME)/.local/arm-gnu-toolchain/arm-gnu-toolchain-15.3.rel2-darwin-arm64-arm-none-eabi)
PICO_SDK_TAG ?= 2.3.1

.PHONY: all test firmware flash monitor clean

all: test firmware

test:
	cmake -S tests -B build/tests -G Ninja
	cmake --build build/tests
	ctest --test-dir build/tests --output-on-failure

firmware:
	cmake -S firmware -B build/firmware -G Ninja \
		-DPICO_SDK_FETCH_FROM_GIT=ON -DPICO_SDK_FETCH_FROM_GIT_TAG:STRING=$(PICO_SDK_TAG) \
		$(if $(PICO_TOOLCHAIN_PATH),-DPICO_TOOLCHAIN_PATH=$(PICO_TOOLCHAIN_PATH))
	cmake --build build/firmware

# If project 3's firmware is running, silence its buzzer before the reboot.
flash: firmware
	-../project-3/build/mac/rmactl stop > /dev/null 2>&1
	picotool load -x -f build/firmware/rma4_firmware.uf2

clean:
	rm -rf build
