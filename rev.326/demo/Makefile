include Arch.mak

ctp?=n
rec?=n

#webrtc
p2p?=

#img
qrcode?=

#caller
caller?=


CFLAGS += -I../include -I../include/extra -I. -Isimulator

#LDFLAGS += -L../lib/$(ARCH) -ltgcloud -leyecloud -lhttpclt -lPPCS_API -laiclient -lzbar -luuid -liconv -lcjson -lrt -lmbedtls -lmbedx509 -lmbedcrypto -lpthread -lstdc++
#libzbar.a is not merged into libtgCloud.a
LDFLAGS += -L../lib/$(ARCH)

ifeq ($(ARCH),aarch64)
DEPLIBS += -llog
else
DEPLIBS += -lzbar #-liconv
endif

ifneq ($(ARCH),ak37e)
DEPLIBS += -lstdc++
endif

ifneq (,$(findstring liteos, $(ARCH)))
#WRAPS = --wrap=malloc --wrap=calloc --wrap=realloc --wrap=free 
else
#WRAPS = -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free 
ifeq ($(findstring $(ARCH),ak37e aarch64),)
DEPLIBS += -lpthread -lrt
endif
endif

ifeq ($(qrcode),img)
	LDFLAGS += -lMagickWand -ljpeg -lopenmp
endif


OBJS:= $(patsubst %.c,%.o, $(wildcard simulator/*.c)) ipc_tool.o inifile.o
STARTHERE_OBJS = START_HERE.o

ifeq ($(ctp),y)
	TGEXTRALIB += -lctp
	CFLAGS += -DTG_MFGR_TOOL
endif
ifeq ($(rec),y)
	TGEXTRALIB += -lrec
	CFLAGS += -DTG_SD_REC  #in demo.c
	demo_CFLAGS += -DTANGE_SDC_STORAGE #in PlaybackSdc.c
	OBJS += demo_PlaybackSdc.o

	CFLAGS += -DTG_PLAYBACK #for START_HERE.c
	STARTHERE_OBJS += start_PlaybackSdc.o
else
	OBJS += PlaybackSim.o
endif

ifeq (webrtc,$(p2p))
	DEPLIBS += -ltgCloud-tgwebrtc -lm
	BINNAME=webrtc_demo
else
	DEPLIBS += -ltgCloud
	BINNAME=tg_demo
endif

ifeq ($(caller),y)
CFLAGS += -DCALLER_TEST -I../include/Caller -Iinclude
DEPLIBS += -ltgCallerP2p
endif

CXXFLAGS = $(CFLAGS)


.PHONY: clean

all: tg_demo START_HERE

demo_PlaybackSdc.o: PlaybackSdc.c
	$(CC) $(CFLAGS) $(demo_CFLAGS) -c -o $@ $^

start_PlaybackSdc.o: PlaybackSdc.c
	$(CC) $(CFLAGS) $(start_CFLAGS) -c -o $@ $^

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $^

%.o: %.cpp
	$(CXX) $(CFLAGS) -c -o $@ $^

wxvoip_demo.o: wxvoip_demo.c
	$(CC) $(CFLAGS) -I../include/Vdp -c -o $@ $^

tg_demo: demo.o $(OBJS)
	$(LD) $(WRAPS) -o $@ $(STARTGROUP) $^ $(DEPLIBS) $(LDFLAGS) $(TGEXTRALIB) $(ENDGROUP)

START_HERE: $(STARTHERE_OBJS)
	$(LD) $(WRAPS) -o $@ $(STARTGROUP) $^ $(DEPLIBS) $(LDFLAGS) $(TGEXTRALIB) $(ENDGROUP) #-fsanitize=address

wxvoip_demo: wxvoip_demo.o $(OBJS)
	$(LD) $(WRAPS) -o $@ $(STARTGROUP) $^ $(DEPLIBS) $(LDFLAGS) -ltgWxVoip -lwxcloudvoip_client $(ENDGROUP)

clean:
	rm -f *.o simulator/*.o tg_demo wxvoip_demo


