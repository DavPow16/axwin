include ../../build/kdriver.mk

OUT := ../../out/hello

all: $(OUT)/axhello.sys

$(OUT)/axhello.sys: hello.c
	@mkdir -p $(OUT)
	$(KCC) $(KCFLAGS) $(KLDFLAGS) -o $@ $< $(KLIBS)
	$(PECHECK) --target $(WINVER) --fix-checksum $@

clean:
	rm -rf $(OUT)

.PHONY: all clean
