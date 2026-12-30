TARGET = smashhit
BUILD_PRX = 1
OBJS = main.o world.o script.o gfx.o audio.o
CFLAGS = -O2 -G0 -Wall -Wno-misleading-indentation -Wno-unused-value -ffast-math -fsingle-precision-constant $(EXTRA)
LIBS = -llua -lvorbisfile -lvorbis -logg -lpspgum -lpspgu -lpspaudio -lpsppower -lm
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Smash Hit
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
