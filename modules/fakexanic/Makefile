obj-m := fakexanic-main.o

LINUX_SRC ?= /
LINUX_VERSION ?= `uname -r`
# LINUX_VERSION=5.15.176
KDIR ?= $(LINUX_SRC)/lib/modules/$(LINUX_VERSION)/build

default:
	$(MAKE) $(makeFlags) -C $(KDIR) M=$$PWD modules
install:
	$(MAKE) -C $(KDIR) M=$$PWD modules_install
clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR_MAKEFILE): $(BUILD_DIR)
	touch "$@"
