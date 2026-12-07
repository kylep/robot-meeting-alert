# Timer Camera X firmware: password-protected MJPEG stream over Wi-Fi.
# See README.md. Needs arduino-cli with esp32:esp32@2.0.17 and Timer-CAM@1.0.1.

SKETCH := timercam_web
# This board's USB chip only flashes reliably at 115200.
FQBN   := esp32:esp32:m5stack-timer-cam:UploadSpeed=115200
PORT   ?= $(firstword $(wildcard /dev/cu.usbserial-*))

.PHONY: all setup firmware flash monitor clean

all: firmware

setup:
	arduino-cli core update-index
	arduino-cli core install esp32:esp32@2.0.17
	arduino-cli lib install "Timer-CAM@1.0.1"

$(SKETCH)/secrets.h:
	@echo "Missing $(SKETCH)/secrets.h: copy $(SKETCH)/secrets.h.example and fill it in." >&2
	@false

firmware: $(SKETCH)/secrets.h
	arduino-cli compile --fqbn $(FQBN) --output-dir build $(SKETCH)

flash: firmware
	@test -n "$(PORT)" || { echo "Camera not found on USB (no /dev/cu.usbserial-*)." >&2; false; }
	arduino-cli upload -p $(PORT) --fqbn $(FQBN) --input-dir build $(SKETCH)

# Opening the port resets the camera, so this shows a fresh boot log.
monitor:
	@test -n "$(PORT)" || { echo "Camera not found on USB (no /dev/cu.usbserial-*)." >&2; false; }
	arduino-cli monitor -p $(PORT) -c baudrate=115200

clean:
	rm -rf build
