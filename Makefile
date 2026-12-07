TARGET = lavender
OBJS = src/psp_main.o src/game.o src/mp3_stream.o
CFLAGS = -O2 -G0 -Wall -Wextra -std=gnu11
CXXFLAGS = $(CFLAGS)
ASFLAGS = $(CFLAGS)
LIBS = -lpspge -lpspaudio -lpsppower -lpsputility -lm
BUILD_PRX = 1
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = Escape From Lavender Town
PSP_EBOOT_ICON = ICON0.PNG
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
