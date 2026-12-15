# src/drivers/Makefile.inc

rel := src/drivers

DIRS += $(rel)
DIST += $(rel)/Makefile.inc

CLN  += $(rel)/options.o
DIST += $(rel)/options.c $(rel)/options.h

$(rel)/options.o:	$(rel)/options.c

CLN  += $(rel)/net-udp.o $(rel)/net-tap.o $(rel)/net-vmnet.o
DIST += $(rel)/net-udp.c $(rel)/net-tap.c $(rel)/net-vmnet.c $(rel)/net.h

$(rel)/net-tap.o: $(rel)/net-tap.c $(rel)/net.h $(rel)/options.h src/config.h src/lib/log.h src/lib/tun.h
$(rel)/net-udp.o: $(rel)/net-udp.c $(rel)/net.h $(rel)/options.h src/config.h src/lib/log.h

$(rel)/net-vmnet.o: $(rel)/net-vmnet.c $(rel)/net.h src/config.h src/lib/log.h
	$(QP)echo "  CC     $@"
	$(QR)$(CC) -c $(CFLAGS_DEFAULT) -fblocks -o $@ $<
