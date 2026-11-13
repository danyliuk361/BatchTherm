BUILD_ID ?= $(shell git rev-parse --short HEAD)
IMAGE ?= batchtherm-build:lab3
BUILD_DIR ?= build
RTOS ?= 1
BT_TICK_HZ ?= 1000
BT_DIAG ?= 0
BT_HEAP_BYTES ?= 512
BT_STACK_CHECK ?= 2

.PHONY: image build clean

image:
	docker build -t $(IMAGE) docker

build: image
	docker run --rm -v "$(CURDIR):/workspace" -w /workspace \
		--user "$(shell id -u):$(shell id -g)" $(IMAGE) \
		make -C firmware all BUILD_ID="$(BUILD_ID)" BUILD_DIR="$(BUILD_DIR)" RTOS=$(RTOS) BT_TICK_HZ=$(BT_TICK_HZ) BT_DIAG=$(BT_DIAG) BT_HEAP_BYTES=$(BT_HEAP_BYTES) BT_STACK_CHECK=$(BT_STACK_CHECK)

clean:
	$(MAKE) -C firmware clean

.PHONY: test check
check:
	python3 tools/check_layers.py

test: image
	docker run --rm -v "$(CURDIR):/workspace" -w /workspace --user "$(shell id -u):$(shell id -g)" $(IMAGE) sh tools/test_host.sh
