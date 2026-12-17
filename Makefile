BUILD_TYPE ?= Release
# Unix Makefiles keep one configuration per build directory, so switching the
# type in place rebuilds everything. Debug keeps the plain build/ directory that
# editor setups point at; every other type gets its own, e.g. build-release.
BUILD_DIR ?= $(if $(filter Debug,$(BUILD_TYPE)),build,build-$(shell echo '$(BUILD_TYPE)' | tr '[:upper:]' '[:lower:]'))
# A bare --parallel gives Unix Makefiles an unlimited -j, so pass a job count.
JOBS ?= 4

.PHONY: configure test emulator-tests emulator clean

configure:
	cmake -S . -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=$(BUILD_TYPE)

test: configure
	cmake --build $(BUILD_DIR) --target UnitTestsRunner EmulatorTests --config $(BUILD_TYPE) --parallel $(JOBS)
	ctest --test-dir $(BUILD_DIR) --build-config $(BUILD_TYPE) --output-on-failure

emulator-tests: configure
	cmake --build $(BUILD_DIR) --target EmulatorTests --config $(BUILD_TYPE) --parallel $(JOBS)
	ctest --test-dir $(BUILD_DIR) --build-config $(BUILD_TYPE) --output-on-failure -R '^EmulatorTests$$'

emulator: configure
	cmake --build $(BUILD_DIR) --target HeadlessEmulator --config $(BUILD_TYPE) --parallel $(JOBS)
	$(BUILD_DIR)/tests/HeadlessEmulator_artefacts/$(BUILD_TYPE)/inlay-juce-emulator --run-dir $(RUN_DIR)

clean:
	cmake -E rm -rf $(BUILD_DIR)
