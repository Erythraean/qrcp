CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -pedantic -std=c11
PREFIX  ?= /usr/local
BINDIR  ?= $(PREFIX)/bin

TARGET   = qrcp
SRC      = qrcp.c

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $(TARGET) $(SRC)

install: $(TARGET)
	install -d $(DESTDIR)$(BINDIR)
	install -m 755 $(TARGET) $(DESTDIR)$(BINDIR)/$(TARGET)

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(TARGET)

clean:
	rm -f $(TARGET)

.PHONY: all install uninstall clean
