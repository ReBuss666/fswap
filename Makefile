CXX ?= g++
CXXFLAGS ?= -O3
ALL_CXXFLAGS = -std=c++17 -Wall -Wextra -Wpedantic $(CXXFLAGS)
LDFLAGS ?=

PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
DATADIR ?= $(PREFIX)/share
BASH_COMPLETION_DIR ?= $(DATADIR)/bash-completion/completions
ZSH_COMPLETION_DIR ?= $(DATADIR)/zsh/site-functions

TARGET = fswap
SRC = src/fswap.cpp

.PHONY: all clean test install uninstall

all: $(TARGET)

$(TARGET): $(SRC)
	$(CXX) $(ALL_CXXFLAGS) $(SRC) -o $(TARGET) $(LDFLAGS)

test: $(TARGET)
	@./tests/test_fswap.sh ./$(TARGET)

clean:
	rm -f $(TARGET)

install: $(TARGET)
	install -Dm755 $(TARGET) $(DESTDIR)$(BINDIR)/$(TARGET)
	install -Dm644 completions/fswap.bash $(DESTDIR)$(BASH_COMPLETION_DIR)/$(TARGET)
	install -Dm644 completions/_fswap $(DESTDIR)$(ZSH_COMPLETION_DIR)/_$(TARGET)

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(TARGET)
	rm -f $(DESTDIR)$(BASH_COMPLETION_DIR)/$(TARGET)
	rm -f $(DESTDIR)$(ZSH_COMPLETION_DIR)/_$(TARGET)
