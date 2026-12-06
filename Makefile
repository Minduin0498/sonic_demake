# Makefile minimo para 3DS (devkitARM + libctru + citro2d/citro3d)
ifeq ($(strip $(DEVKITARM)),)
$(error "Defina DEVKITARM (instale o devkitPro)")
endif
ifeq ($(strip $(DEVKITPRO)),)
$(error "Defina DEVKITPRO (instale o devkitPro)")
endif

TARGET  := sonic_demake
CTRULIB := $(DEVKITPRO)/libctru
TOOLS   := $(DEVKITPRO)/tools/bin
CC      := $(DEVKITARM)/bin/arm-none-eabi-gcc

ARCH    := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS  := -g -Wall -O2 -mword-relocations -ffunction-sections $(ARCH) -D__3DS__ -I$(CTRULIB)/include
LDFLAGS := -specs=3dsx.specs -g $(ARCH) -L$(CTRULIB)/lib
LIBS    := -lcitro2d -lcitro3d -lctru -lm

SRC := $(wildcard source/*.c)
OBJ := $(SRC:.c=.o)

all: $(TARGET).3dsx

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET).elf: $(OBJ)
	$(CC) $(LDFLAGS) $(OBJ) $(LIBS) -o $@

$(TARGET).smdh:
	$(TOOLS)/smdhtool --create "Sonic Demake" "Ato 1 de teste" "Fan project" $(CTRULIB)/default_icon.png $@

$(TARGET).3dsx: $(TARGET).elf $(TARGET).smdh
	$(TOOLS)/3dsxtool $(TARGET).elf $@ --smdh=$(TARGET).smdh

clean:
	rm -f source/*.o $(TARGET).elf $(TARGET).smdh $(TARGET).3dsx

.PHONY: all clean
