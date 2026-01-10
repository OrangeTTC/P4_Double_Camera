#default, basic name
CCOMPILER=gcc
CXXCOMPILER=g++
PACKER=ar
LINKER=$(CCOMPILER)

#########################################################
ifeq ($(ARCH),gk710x)
CROSS=$(TOOLCHAINSTOP)/Goke/4.6.1/bin/arm-goke-linux-uclibcgnueabi-

else ifeq ($(ARCH),gk720x)
CROSS=arm-gk720x-linux-uclibcgnueabi-

else ifeq ($(ARCH),gk7205v200)
CROSS=$(TOOLCHAINSTOP)/Goke/arm-gcc6.3-linux-uclibceabi/bin/arm-gcc6.3-linux-uclibceabi-

else ifeq ($(ARCH),gk7205v500)
#xm72020300=gk7205v500
#gk7202v300
CROSS=$(TOOLCHAINSTOP)/Goke/arm-gcc7.3-linux-musleabi/bin/arm-gcc7.3-linux-musleabi-

else ifeq ($(ARCH),gk7205v500_uclibc)
#xm72020300=gk7205v500
#gk7202v300
CROSS=$(TOOLCHAINSTOP)/Goke/arm-gcc7.3-linux-uclibceabi/bin/arm-gcc7.3-linux-uclibceabi-

else ifeq ($(ARCH),gk7201v300)
#hisi3516dv500
CROSS=$(TOOLCHAINSTOP)/Goke/aarch64-v01c01-linux-musl-gcc/bin/aarch64-v01c01-linux-musl-

else ifeq ($(ARCH),gk7202_liteos)
#CROSS=$(TOOLCHAINSTOP)/Goke/arm-gcc7.3-rtos-musleabi/bin/arm-gkmix100-linux-
#指定全路径的方式无效，config.mk修改了CROSS为 arm-gkmix100-linux-, 程序要加到搜索路径.
CROSS=arm-gkmix100-linux-
#needed in libusrsctp
CFLAGS+=-DPTHREAD_MUTEX_RECURSIVE_NP=PTHREAD_MUTEX_RECURSIVE

else ifeq ($(ARCH),hi3516dv300_liteos)
CROSS=arm-himix410-linux-

else ifeq ($(ARCH),hi3516cv610)
#CROSS=$(TOOLCHAINSTOP)/Hisi/arm-v01c02-linux-musleabi-gcc/bin/arm-linux-musleabi-
CROSS=$(TOOLCHAINSTOP)/Hisi/arm-v01c02-linux-musleabi-gcc/bin/arm-v01c02-linux-musleabi-

else ifeq ($(ARCH),mstar)
#TOOLPACKAGE=arm-buildroot-linux-uclibcgnueabihf-4.9.4
CROSS=arm-buildroot-linux-uclibcgnueabihf-

else ifeq ($(ARCH),ms336d)
CROSS=$(TOOLCHAINSTOP)/MStar/gcc-sigmastar-9.1.0-2019.11-x86_64_arm-linux-gnueabihf/bin/arm-linux-gnueabihf-9.1.0-
#CROSS=arm-linux-gnueabihf-9.1.0-

else ifeq ($(ARCH),ssa222d)
CROSS=$(TOOLCHAINSTOP)/MStar/gcc-sigmastar-9.1.0-2020.07-x86_64_arm-linux-gnueabihf/bin/arm-linux-gnueabihf-sigmastar-9.1.0-

else ifeq ($(ARCH),hi3518ev200)
CROSS=arm-hisiv300-linux-

else ifeq ($(ARCH),hi3518ev300)
CROSS=arm-himix100-linux-

else ifeq ($(ARCH),hi3861)
CROSS=riscv32-unknown-elf-

else ifeq ($(ARCH),aiw4211) # mcu/
CROSS=riscv32-unknown-elf-

else ifeq ($(ARCH),aiw626x) # mcu/
CROSS=$(TOOLCHAINSTOP)/Aich/Xuantie-900-gcc-elf-newlib-x86_64-V2.10.2/bin/riscv64-unknown-elf-

else ifeq ($(ARCH),novatek)
CROSS=mipsel-24kec-linux-gnu-

else ifeq ($(ARCH),novatek_uclibc)
CROSS=mipsel-24kec-linux-uclibc-

else ifeq ($(ARCH),nt98568)
CROSS=$(TOOLCHAINSTOP)/Novatek/arm-ca7-linux-uclibcgnueabihf-10.4.0/bin/arm-ca7-linux-uclibcgnueabihf-

else ifeq ($(ARCH),nt9856x)
CROSS=$(TOOLCHAINSTOP)/Novatek/arm-ca9-linux-uclibcgnueabihf-8.4.01/bin/arm-ca9-linux-uclibcgnueabihf-
#CROSS=arm-ca9-linux-uclibcgnueabihf-

else ifeq ($(ARCH),nt96562)
#version 6.5
CROSS=$(TOOLCHAINSTOP)/Novatek/arm-ca9-linux-uclibcgnueabihf-6.5/bin/arm-ca9-linux-uclibcgnueabihf-

else ifeq ($(ARCH),nt96580)
#glibc
CROSS=$(TOOLCHAINSTOP)/Novatek/arm-ca9-linux-gnueabihf-6.5/bin/arm-ca9-linux-gnueabihf-

else ifeq ($(ARCH),fh8626)
TOOLPACKAGE=arm-fullhanv3-linux-uclibcgnueabi-b5
CROSS=$(TOOLCHAINSTOP)//FullHan/arm-fullhanv3-linux-uclibcgnueabi-b5/bin/arm-fullhanv3-linux-uclibcgnueabi-
COMPILERVER+=-b5

else ifeq ($(ARCH),fh885x)
#工具链与fh8626v200是一样的，只是编译参数不同
#TOOLPACKAGE=arm-fullhanv3-linux-uclibcgnueabi-b6
TOOLPACKAGE=arm-fullhanv3-linux-uclibcgnueabi-b6.2
CROSS=$(TOOLCHAINSTOP)/FullHan/arm-fullhanv3-linux-uclibcgnueabi-b6.2/bin/arm-fullhanv3-linux-uclibcgnueabi-
COMPILERVER+=-b6.5

else ifeq ($(ARCH),fh8626v200)
TOOLPACKAGE=arm-fullhanv3-linux-uclibcgnueabi-b6.2__hard-mfloat-abi
CROSS=$(TOOLCHAINSTOP)/FullHan/arm-fullhanv3-linux-uclibcgnueabi-b6.2/bin/arm-fullhanv3-linux-uclibcgnueabi-
COMPILERVER+=-b6.5(20200924)
CFLAGS+=-mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard
LDFLAGS+=-mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard

else ifeq ($(ARCH),qg2101)
CROSS=arm-openwrt-linux-muslgnueabi-

else ifeq ($(ARCH),gp329x)
CROSS=arm-buildroot-linux-musleabi-

else ifeq ($(ARCH),T30)
TOOLPACKAGE=mips-gcc472-glibc216-32bit-r2.3.3
CROSS=$(TOOLCHAINSTOP)/Ingenic/mips-gcc472-glibc216-64bit/bin/mips-linux-uclibc-gnu-

else ifeq ($(ARCH),T31)
TOOLPACKAGE=mips-gcc540-glibc222-64bit-r3.3.0
CROSS=$(TOOLCHAINSTOP)/Ingenic/mips-gcc540-glibc222-64bit-r3.3.0/bin/mips-linux-uclibc-gnu-

else ifeq ($(ARCH),T40)
TOOLPACKAGE=mips-gcc720-glibc226
CROSS=$(TOOLCHAINSTOP)/Ingenic/mips-gcc720-glibc226/bin/mips-linux-uclibc-gnu-

else ifeq ($(ARCH),T40_glibc)
TOOLPACKAGE=mips-gcc720-glibc226
CROSS=$(TOOLCHAINSTOP)/Ingenic/mips-gcc720-glibc226/bin/mips-linux-gnu-

else ifeq ($(ARCH),T23)
TOOLPACKAGE=mips-gcc540-uclibc0.9.33.2-64bit-r3.3.0.smaller
CROSS=$(TOOLCHAINSTOP)/Ingenic/mips-gcc540-uclibc0.9.33.2-64bit-r3.3.0.smaller/bin/mips-linux-uclibc-

else ifeq ($(ARCH),T23N)
TOOLPACKAGE=mips-gcc540-glibc222-64bit-r3.3.0.smaller
CROSS=$(TOOLCHAINSTOP)/Ingenic/mips-gcc540-glibc222-64bit-r3.3.0.smaller/bin/mips-linux-uclibc-gnu-

else ifeq ($(ARCH),T23N_glibc)
TOOLPACKAGE=mips-gcc540-glibc222-64bit-r3.3.0.smaller
CROSS=$(TOOLCHAINSTOP)/Ingenic/mips-gcc540-glibc222-64bit-r3.3.0.smaller/bin/mips-linux-gnu-

else ifeq ($(ARCH),X2000)
#r5.1.0
TOOLPACKAGE=mips-gcc720-glibc229
CROSS=$(TOOLCHAINSTOP)/Ingenic/mips-gcc720-glibc229/bin/mips-linux-gnu-

else ifeq ($(ARCH),T41) #uclibc
#r5.1.9
TOOLPACKAGE=mips-gcc720-glibc229-r5.1.9
CROSS=$(TOOLCHAINSTOP)/Ingenic/mips-gcc720-glibc229-r5.1.9/bin/mips-linux-gnu-
CFLAGS += -muclibc

else ifeq ($(ARCH),ak3918v200)
#Anyka 3918v200
CROSS=$(TOOLCHAINSTOP)/Anyka/arm-2009q3/bin/arm-none-linux-gnueabi-

else ifeq ($(ARCH),ak3918ev200)
#Anyka 3918ev200
Tmp123=$(TOOLCHAINSTOP)/Anyka/arm-anykav200-crosstool/usr/bin
CROSS=LD_LIBRARY_PATH=$(Tmp123)/../lib $(Tmp123)/arm-anykav200-linux-uclibcgnueabi-

else ifeq ($(ARCH),ak3918ev300)
#Anyka 3918ev300, AK3761D, ak3760e
Tmp123=$(TOOLCHAINSTOP)/Anyka/arm-anykav500-linux-uclibcgnueabi/bin
CROSS=LD_LIBRARY_PATH=$(Tmp123)/../lib $(Tmp123)/arm-anykav500-linux-uclibcgnueabi-
PACKER=ar

else ifeq ($(ARCH),ak3918ev331)
#Anyka 3918ev331L up to 4M
Tmp123=$(TOOLCHAINSTOP)/Anyka/arm-anycloud-linux-uclibcgnueabi/bin
CROSS=LD_LIBRARY_PATH=$(Tmp123)/../lib $(Tmp123)/arm-anycloud-linux-uclibcgnueabi-

else ifeq ($(ARCH),ak37e)
#ak3760e  AK37E series, AliOS
CROSS=arm-none-eabi-
LINKER=ld

else ifeq ($(ARCH),v853)
#AllWinner
CROSS=arm-openwrt-linux-muslgnueabi-

else ifeq ($(ARCH),cv182x)
#CviTech 北京晶视智能.  晶视(CviTech)/算能(Sophgo) 是一家
CROSS=arm-cvitek-linux-uclibcgnueabihf-

else ifeq ($(ARCH),cv1835)
#CviTech
TOOLPACKAGE=gcc-linaro-6.3.1-2017.05-x86_64_aarch64-linux-gnu
CROSS=$(TOOLCHAINSTOP)/CviTech/gcc-linaro-6.3.1-2017.05-x86_64_aarch64-linux-gnu/bin/aarch64-linux-gnu-

else ifeq ($(ARCH),cv181x)
CROSS=$(TOOLCHAINSTOP)/CviTech/riscv64-linux-musl-x86_64/bin/riscv64-unknown-linux-musl-

else ifeq ($(ARCH),rk1126)
#rv1109
TOOLPACKAGE=gcc-arm-8.3-2019.03-x86_64-arm-linux-gnueabihf
CROSS=$(TOOLCHAINSTOP)/RockChip/gcc-arm-8.3-2019.03-x86_64-arm-linux-gnueabihf/bin/arm-linux-gnueabihf-

else ifeq ($(ARCH),rk3566)
CROSS=$(TOOLCHAINSTOP)/RockChip/gcc-linaro-6.3.1-2017.05-x86_64_aarch64-linux-gnu/bin/aarch64-linux-gnu-

else ifeq ($(ARCH),rv1103)
#RV1103/RV1106
CROSS=$(TOOLCHAINSTOP)/RockChip/arm-rockchip830-linux-uclibcgnueabihf/bin/arm-rockchip830-linux-uclibcgnueabihf-

else ifeq ($(ARCH),eeasy823)
#EEasyTech 822D sv823c
TOOLPACKAGE=gcc-linaro-7.5.0-2019.12-x86_64_arm-linux-gnueabihf
CROSS=$(TOOLCHAINSTOP)/EEasyTech/gcc-linaro-7.5.0-2019.12-x86_64_arm-linux-gnueabihf/bin/arm-linux-gnueabihf-

else ifeq ($(ARCH),sv830c)
#SV830C
#TOOLPACKAGE=gcc-7.4.0-x86_64_arm-ez-linux-uclibcgnueabihf
Tmp123=$(TOOLCHAINSTOP)/EEasyTech/gcc-7.4.0-x86_64_arm-ez-linux-uclibcgnueabihf/
CROSS=LD_LIBRARY_PATH=$(Tmp123)/lib $(Tmp123)/bin/arm-ez-linux-uclibcgnueabihf-

else ifeq ($(ARCH),hc1703)
CROSS=$(TOOLCHAINSTOP)/Augentix/arm-augentix-linux-uclibcgnueabihf/bin/arm-augentix-linux-uclibcgnueabihf-

else ifeq ($(ARCH),hc1705)
#glibc
TOOLPACKAGE=gcc-linaro-4.9-2016.02-x86_64_arm-linux-gnueabihf
CROSS=$(TOOLCHAINSTOP)/Augentix/gcc-linaro-4.9-2016.02-x86_64_arm-linux-gnueabihf/bin/arm-linux-gnueabihf-

else ifeq ($(ARCH),xm533)
#xm533,xm650v200
CROSS=LD_LIBRARY_PATH=$(TOOLCHAINSTOP)/XMSilicon/arm-xm-linux/lib $(TOOLCHAINSTOP)/XMSilicon/arm-xm-linux/bin/arm-xm-linux-uclibcgnueabi-

else ifeq ($(ARCH),ax620q)
TOOLPACKAGE=gcc-arm-9.2-2019.12-x86_64
CROSS=$(TOOLCHAINSTOP)/AXera/gcc-arm-9.2-2019.12-x86_64-aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-

else ifeq ($(ARCH),tx5112cv300)
CROSS=$(TOOLCHAINSTOP)/TsingMicro/gcc-ts-10.3-2023.10-x86_64-arm-none-linux-uclibcgnueabihf/bin/arm-ts-linux-uclibcgnueabihf-

else ifeq ($(ARCH),gsg3082)
CROSS=$(TOOLCHAINSTOP)/GsgMicro/arm-gsgmicro-linux/bin/arm-gsgmicro-linux-gnueabi-

else ifeq ($(ARCH),mc6630)
#上海眸芯
CROSS=$(TOOLCHAINSTOP)/MolChip/molchipv500-armgcc-uclibc/bin/arm-mol-linux-uclibcgnueabihf-
CFLAGS += -mcpu=cortex-a7 -mfloat-abi=hard -mfpu=neon-vfpv4 -mno-unaligned-access -fno-aggressive-loop-optimizations -fstack-protector

# liteos/liteos_3_3_1
else ifneq (,$(findstring liteos, $(ARCH)))
CROSS=arm-himix100-linux-
LINKER=ld

else ifeq ($(ARCH),aarch64)
CROSS=$(ANDROID_NDK_TOP)/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android21-
CCOMPILER=clang
F_PACKER=$(shell dirname $(CROSS))/llvm-ar

else ifeq ($(ARCH),ac57)
CCOMPILER=clang
CXXCOMPILER=clang++
PACKER=lto-ar
STRIP=strip

else ifeq ($(ARCH),ac79)
CCOMPILER=clang
PACKER=lto-ar

else ifeq ($(ARCH),txw81x)
#泰芯 TXW81x
#Run in cygwin
CROSS=/mnt/d/C-Sky/CDKRepo/Toolchain/CKV2ElfMinilib/V3.10.29/R/bin/csky-elfabiv2-

else ifeq ($(ARCH),x64)
CROSS=
#CFLAGS+=
else ifeq ($(ARCH),)

else
$(error "Not supported ARCH: $(ARCH) !!!")

endif


CC := $(TOOLPATH)$(CROSS)$(CCOMPILER)
CXX := $(TOOLPATH)$(CROSS)$(CXXCOMPILER)
F_PACKER ?= $(TOOLPATH)$(CROSS)$(PACKER)
AR=$(F_PACKER) $(PACKER_PARAM)
STRIP ?= $(TOOLPATH)$(CROSS)strip
LD := $(TOOLPATH)$(CROSS)$(LINKER)


export TOOLPACKAGE
