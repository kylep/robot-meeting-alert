# robot-prime: run from this folder.
PY := .venv/bin/python

.PHONY: setup models run test
setup:
	uv venv --python 3.12 .venv
	uv pip install --python $(PY) -r requirements.txt
	$(MAKE) models

# Face models (InsightFace buffalo_l: SCRFD finder + ArcFace fingerprints; non-commercial use)
HF := https://huggingface.co/public-data/insightface/resolve/main/models/buffalo_l
models:
	mkdir -p models
	test -f models/det_10g.onnx || curl -fL -o models/det_10g.onnx $(HF)/det_10g.onnx
	test -f models/w600k_r50.onnx || curl -fL -o models/w600k_r50.onnx $(HF)/w600k_r50.onnx

run:
	$(PY) prime.py

test:
	$(PY) -m unittest discover -s tests
