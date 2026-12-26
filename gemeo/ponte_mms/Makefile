# Ponte MMS -> JSON do gêmeo digital. Compile depois da biblioteca (make na raiz).
LIBIEC_HOME = ../..
CFLAGS = -O2 -I$(LIBIEC_HOME)/config -I$(LIBIEC_HOME)/hal/inc -I$(LIBIEC_HOME)/src/common/inc \
         -I$(LIBIEC_HOME)/src/mms/inc -I$(LIBIEC_HOME)/src/iec61850/inc -I$(LIBIEC_HOME)/src/logging
LDFLAGS = -L$(LIBIEC_HOME)/build
LDLIBS = -liec61850 -lpthread -lm

ponte_mms: ponte_mms.c
	gcc $(CFLAGS) -o $@ $< $(LDFLAGS) $(LDLIBS)

clean:
	rm -f ponte_mms
