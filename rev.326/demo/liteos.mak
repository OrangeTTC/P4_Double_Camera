#
# liteos 3.2.3 + hi3518ev300 + hi1131
# gk7202 + liteos
# hi3516dv300 + liteos
#

include $(LITEOSTOPDIR)/config.mk

# Only /liteos/(hi3518ev300+hi1131) can build demo
ifeq ($(ARCH),liteos)

DEVICE_TYPE=sdio_hi1131sv100
ROOTOUT=$(WIFIBOTHWAYDIR)/out/hi3518ev300

SAMPLE_INCLUDE := -I $(WIFIBOTHWAYDIR)/drv/$(DEVICE_TYPE)/ \
			-I $(WIFIBOTHWAYDIR)/drv/$(DEVICE_TYPE)/driver/include/common/hisi_wifi_api \
                        -I $(WIFIBOTHWAYDIR)/drv/$(DEVICE_TYPE)/hisi_app/include/hilink \
                        -I $(WIFIBOTHWAYDIR)/drv/$(DEVICE_TYPE)/hisi_app/include/hisilink \
                        -I $(WIFIBOTHWAYDIR)/sample/sdio_hi1131sv100/mcu_uart \
                        -I $(WIFIBOTHWAYDIR)/tools/wpa_supplicant-2.2/include \
			-I $(WIFIBOTHWAYDIR)/tools/wpa_supplicant-2.2/include/src \
                        -I $(LITEOSTOPDIR)/platform/bsp/board/hi3518ev300/include/

LITEOS_CFLAGS += -DCONFIG_DRIVER_HI1131
LITEOS_CFLAGS += -D_PRE_WLAN_FEATURE_DATA_BACKUP
LITEOS_CFLAGS += -DCONFIG_NO_CONFIG_WRITE
LITEOS_CFLAGS += -D_PRE_WLAN_PM_FEATURE_MCU
LITEOS_CFLAGS +=-D_HI113X_SW_DEBUG=1
LITEOS_CFLAGS +=-D_HI113X_SW_RELEASE=2

LITEOS_CFLAGS +=-D_HI113X_SW_VERSION=_HI113X_SW_DEBUG
#LITEOS_CFLAGS +=-D_HI113X_SW_VERSION=_HI113X_SW_RELEASE

LITEOS_CFLAGS += -D_TYPE_UART_MSG

LITEOS_LIBDEP += -lwpa -lhi1131wifi -lhilink_adapt -lhilinksmartlink -lhisidata_backup -lhisilink #-liperf
LITEOS_LDFLAGS += -L$(ROOTOUT)/lib
LITEOS_CFLAGS += $(SAMPLE_INCLUDE)


SAMPLEDIR=$(WIFIBOTHWAYDIR)/sample/sdio_hi1131sv100
EXTRAOBJS= \
    $(SAMPLEDIR)/mcu_uart/kfifo.o \
    $(SAMPLEDIR)/mcu_uart/hi_uartmsg.o \
    $(SAMPLEDIR)/mcu_uart/hi_hal_uartmsg.o \
    $(SAMPLEDIR)/hi1131_wifi/hisi_app_demo/aplink_demo.o \
    $(SAMPLEDIR)/hi1131_wifi/hisi_app_demo/hisi_wifi_shell.o \
    $(SAMPLEDIR)/hi1131_wifi/hisi_app_demo/keepalive_demo.o \
    $(SAMPLEDIR)/hi1131_wifi/hisi_app_demo/hisilink_demo.o

LITEOS_LIBDEP += $(EXTRAOBJS)

endif

###############################################
#  Exported Variables
###############################################
EXTRA_CFLAGS=$(LITEOS_CFLAGS) -Wno-error
EXTRA_LDFLAGS=$(LITEOS_LDFLAGS) $(LITEOS_LD_PATH) 
DEPLIBS = $(LITEOS_LIBDEP) $(LITEOS_TABLES_LDFLAGS)

