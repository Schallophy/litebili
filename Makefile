HOMEBREW_PREFIX ?= /opt/homebrew
BUILD ?= build
CMAKE ?= $(HOMEBREW_PREFIX)/bin/cmake
CTEST ?= $(HOMEBREW_PREFIX)/bin/ctest
NINJA ?= $(HOMEBREW_PREFIX)/bin/ninja
GENERATOR ?= Ninja
BUILD_TYPE ?= RelWithDebInfo

.PHONY: configure build run test clean

configure:
	$(CMAKE) -S . -B $(BUILD) -G $(GENERATOR) -DCMAKE_MAKE_PROGRAM=$(NINJA) -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) -DCMAKE_PREFIX_PATH=$(HOMEBREW_PREFIX)

build: configure
	$(CMAKE) --build $(BUILD)

run: build
	open $(BUILD)/litebili.app

test: configure
	$(CMAKE) --build $(BUILD) --target litebili_tests
	$(CTEST) --test-dir $(BUILD) --output-on-failure

clean:
	rm -rf $(BUILD)
