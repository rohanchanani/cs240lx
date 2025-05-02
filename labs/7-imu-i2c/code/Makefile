PROGS = driver-gyro.c
#PROGS = driver-accel.c
#PROGS = tester.c

# when you build yours swap this.
COMMON_SRC = mpu-6050.c my_i2c.c
#STAFF_OBJS += staff-mpu-6050.o

# set to 0 if you don't want it to automatically run.
RUN=1

# define this if you need to give the device for your pi
TTYUSB = 
BOOTLOADER = my-install

# for division
LGCC ?= $(CS240LX_2025_PATH)/lib/libgcc.a

LIBS += $(LGCC)
LIBS += $(LIBM)
CFLAGS += $(LIBM_INC)
LIB_POST := $(LGCC)
include $(CS240LX_2025_PATH)/libpi/mk/Makefile.robust-v2
