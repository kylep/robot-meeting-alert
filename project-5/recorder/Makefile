# All-day recorder for the radar, the laptop mic and the camera. See record.py.
REC := ../../recordings
PID := $(REC)/recorder.pid
LOG := $(REC)/recorder.log

.PHONY: record start stop status

record:
	python3 record.py

# In the background, surviving the terminal that started it.
start:
	@if [ -f $(PID) ] && kill -0 $$(cat $(PID)) 2>/dev/null; then \
	  echo "already recording (pid $$(cat $(PID)))"; \
	else \
	  nohup python3 record.py >> $(LOG) 2>&1 & echo $$! > $(PID); \
	  sleep 6; tail -n 2 $(LOG); \
	fi

stop:
	@if [ -f $(PID) ] && kill -0 $$(cat $(PID)) 2>/dev/null; then \
	  kill -TERM $$(cat $(PID)); \
	  while kill -0 $$(cat $(PID)) 2>/dev/null; do sleep 0.5; done; \
	  echo "stopped"; \
	else \
	  echo "not recording"; \
	fi

status:
	@if [ -f $(PID) ] && kill -0 $$(cat $(PID)) 2>/dev/null; then \
	  tail -n 3 $(LOG); \
	else \
	  echo "not recording"; tail -n 2 $(LOG) 2>/dev/null; \
	fi
