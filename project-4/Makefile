# Thin wrappers around the CMake projects. See docs/design.md.

PICO_TOOLCHAIN_PATH ?= $(wildcard $(HOME)/.local/arm-gnu-toolchain/arm-gnu-toolchain-15.3.rel2-darwin-arm64-arm-none-eabi)
PICO_SDK_TAG ?= 2.3.1

.PHONY: all test firmware flash monitor clean mictest mictest-flash mictest-run servotest servotest-flash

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

# Push-to-talk mic + radar test (mictest/). Flashing it replaces the buddy firmware;
# `make flash` puts the buddy back.
mictest:
	cmake -S mictest/firmware -B build/mictest -G Ninja \
		-DPICO_SDK_FETCH_FROM_GIT=ON -DPICO_SDK_FETCH_FROM_GIT_TAG:STRING=$(PICO_SDK_TAG) \
		$(if $(PICO_TOOLCHAIN_PATH),-DPICO_TOOLCHAIN_PATH=$(PICO_TOOLCHAIN_PATH))
	cmake --build build/mictest

mictest-flash: mictest
	-../project-3/build/mac/rmactl stop > /dev/null 2>&1
	picotool load -x -f build/mictest/rma4_mictest.uf2

# Power-switch load test (servotest/): both servos swing end to end every 1.5 s.
servotest:
	cmake -S servotest/firmware -B build/servotest -G Ninja \
		-DPICO_SDK_FETCH_FROM_GIT=ON -DPICO_SDK_FETCH_FROM_GIT_TAG:STRING=$(PICO_SDK_TAG) \
		$(if $(PICO_TOOLCHAIN_PATH),-DPICO_TOOLCHAIN_PATH=$(PICO_TOOLCHAIN_PATH))
	cmake --build build/servotest

servotest-flash: servotest
	-../project-3/build/mac/rmactl stop > /dev/null 2>&1
	picotool load -x -f build/servotest/rma4_servotest.uf2

mictest-run:
	python3 mictest/mictest.py

clean:
	rm -rf build
