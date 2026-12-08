# robot-prime: run from this folder.
PY := .venv/bin/python

.PHONY: setup run test
setup:
	uv venv --python 3.12 .venv
	uv pip install --python $(PY) -r requirements.txt

run:
	$(PY) prime.py

test:
	python3 -m unittest discover -s tests
