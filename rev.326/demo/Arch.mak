ARCH ?=
#RELEASE?=n

ifeq ($(TCI_ROOT),)
	PRJROOT:=$(shell while `true`; do if [ -f Arch.mak ]; then pwd; exit; else cd ..; fi; done)
else
	PRJROOT:=$(TCI_ROOT)
endif

#Customize
include $(PRJROOT)/make.priv
#include $(PRJROOT)/Env.priv

include $(PRJROOT)/ToolChain.mak

PLATFORM=__LINUX__
__OS__=linux

ifneq (,$(findstring liteos, $(ARCH)))
include $(PRJROOT)/liteos.mak
PLATFORM=__LITEOS__
__OS__=liteos

else ifeq ($(ARCH),ak37e)
PLATFORM=__ALI_OS__
__OS__=alios
include $(PRJROOT)/ak37e.mak

else ifeq ($(ARCH),ac57)
PLATFORM=__JL_AC57__
__OS__=freertos
# {plat_mak}: Select the version of JieLi's SDK:
# * jlac57.mak     -- v2.5
# * jlac57v31.mak  -- v3.1
plat_mak?=jlac57.mak
include $(PRJROOT)/$(plat_mak)

else ifeq ($(ARCH),ac79)
PLATFORM=__JL_AC79__
__OS__=freertos
include $(PRJROOT)/jlac79.mak

else ifeq ($(ARCH),hi3861)
PLATFORM=__HI3861__
__OS__=none
include $(PRJROOT)/hi3861.mak

else ifeq ($(ARCH),aiw4211)
PLATFORM=__AIW4211__
__OS__=none
include $(PRJROOT)/aiw4211.mak

else ifeq ($(ARCH),aiw626x)
PLATFORM=__AIW62XX__
__OS__=none
include $(PRJROOT)/aiw626x.mak

else ifeq ($(ARCH),aarch64)
PLATFROM=__ANDROID__
__OS__=android

#else ifeq ($(ARCH),freertos)
#PLATFORM=__FREERTOS__
#__OS__=freertos
#include $(PRJROOT)/freertos.mak

else ifeq ($(ARCH),txw81x)
PLATFORM=__TXW81X__
__OS__=unknown
include $(PRJROOT)/txw81x.mak

else ifeq ($(ARCH),)
	ifeq ($(shell uname -s),Cygwin)
		ARCH=cygwin
		PLATFORM=__CYGWIN__
		pc=y
	else ifeq ($(shell uname -m),i686)
		ARCH=x86
	else
		ARCH=x64
		#cmds:=gcc --version | awk -F')' 'NR==1{print $$2}' | awk -F'.' '{print $$1}'
		#gccver:=$(strip $(shell $(cmds)))
		#ifeq ($(findstring($(gccver),"56")),)
		#	DIREXT=.gcc$(gccver)
		#endif
	endif
endif

ifeq ($(ARCH),x64)
	pc=y
endif
ifeq ($(ARCH),x86)
	pc=y
endif

#CFLAGS += -D__OS__=$(__OS__)

ifeq (ld,$(LINKER))
	STARTGROUP=--start-group
	ENDGROUP=--end-group
	LDFLAGS += --gc-sections
else
	STARTGROUP=-Wl,--start-group
	ENDGROUP=-Wl,--end-group
	LDFLAGS += -Wl,--gc-sections
endif

ifeq ($(RELEASE),y)
CFLAGS+=-Os -DNDEBUG
else
CFLAGS+=-g -D_DEBUG
ifneq ($(pc),y)
CFLAGS += -O2
endif
endif
 
CFLAGS := -D$(PLATFORM) -D__PLATFORM_$(ARCH)__ -DARCH=$(ARCH) -fPIC -fdata-sections -ffunction-sections $(CFLAGS) -Wno-unused-function #-Wpointer-sign


export ARCH CROSS CC CXX LD CFLAGS CXXFLAGS LDFLAGS AR STRIP STARTGROUP ENDGROUP V PKGPOSTFIX PLATFORM

export __OS__

export PRJROOT INST_LIBDIR INST_INCDIR BINDIR DEPLIBS


