# src/devices/Makefile.inc

rel := src/devices

DIRS += $(rel)
DIST += $(rel)/Makefile.inc

DEV_BAS := \
	wd1003 \
	ata \
	cassette \
	device \
	fdc \
	hdc \
	memory \
	ne2000 \
	nvram \
	parport \
	pci \
	pci-ata \
	serport \
	slip \
	speaker

DEV_SRC := $(foreach f,$(DEV_BAS),$(rel)/$(f).c)
DEV_OBJ := $(foreach f,$(DEV_BAS),$(rel)/$(f).o)
DEV_HDR := $(foreach f,$(DEV_BAS),$(rel)/$(f).h)

CLN  += $(DEV_OBJ)
DIST += $(DEV_SRC) $(DEV_HDR)

$(rel)/ata.o:		$(rel)/ata.c
$(rel)/cassette.o:	$(rel)/cassette.c
$(rel)/device.o:	$(rel)/device.c
$(rel)/fdc.o:		$(rel)/fdc.c
$(rel)/hdc.o:		$(rel)/hdc.c
$(rel)/memory.o:	$(rel)/memory.c
$(rel)/ne2000.o:	$(rel)/ne2000.c $(rel)/ne2000.h $(rel)/memory.h
$(rel)/nvram.o:		$(rel)/nvram.c
$(rel)/parport.o:	$(rel)/parport.c
$(rel)/pci.o:		$(rel)/pci.c
$(rel)/pci-ata.o:	$(rel)/pci-ata.c
$(rel)/serport.o:	$(rel)/serport.c
$(rel)/slip.o:		$(rel)/slip.c
$(rel)/speaker.o:	$(rel)/speaker.c

$(rel)/wd1003.o: $(rel)/wd1003.c $(rel)/wd1003.h

$(rel)/fdc.o: $(rel)/fdc.h src/chipset/82xx/e8272.h
