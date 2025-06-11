LINUX_SRC ?= /
LINUX_VERSION ?= `uname -r`
# LINUX_VERSION=5.15.176
KDIR ?= $(LINUX_SRC)/lib/modules/$(LINUX_VERSION)/build
FAKEXANIC_VERSION ?= 1.0

obj-m := fakexanic.o
fakexanic-objs := fakexanic-main.o
CFLAGS_fakexanic-main.o := -DFAKEXANIC_VERSION=\"${FAKEXANIC_VERSION}\"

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
