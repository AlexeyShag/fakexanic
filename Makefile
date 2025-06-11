BUILD_DIR=$(PWD)/build

modules:
	make -C modules/fakexanic BUILD_OUTPUT=$(BUILD_DIR)
install-modules:
	make -C modules/fakexanic install
clean-modules:
	make -C modules/fakexanic BUILD_OUTPUT=$(BUILD_DIR) clean

.PHONY: modules clean-modules
