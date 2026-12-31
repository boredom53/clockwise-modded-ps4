TC := $(OO_PS4_TOOLCHAIN)
FSELF := $(shell find $(TC)/bin/linux -name create-fself -type f | head -1)
GP4 := $(shell find $(TC)/bin/linux -name create-gp4 -type f | head -1)
PKGTOOL := $(shell find $(TC)/bin/linux -name PkgTool.Core -type f | head -1)
SRC := ps4/main.c src/frames_data.c src/art_blobs.c src/puff.c src/lua_all.c ps4/setjmp.S
CFLAGS := --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -O2 -fshort-wchar -isysroot $(TC) -isystem $(TC)/include -Isrc
LIBS := -lc -lkernel -lSceVideoOut -lScePad -lSceUserService -lSceSystemService -lSceAudioOut
ID := IV0000-CLKW00001_00-CLOCKWISE0000000
SFO := $(PKGTOOL) sfo_setentry sce_sys/param.sfo

pkg:
	mkdir -p build sce_sys/about sce_module
	@ls $(TC)/bin/linux
	@test -n "$(FSELF)" -a -n "$(GP4)" -a -n "$(PKGTOOL)" || { echo "packaging tools not found"; exit 1; }
	for f in $(SRC); do clang $(CFLAGS) -c $$f -o build/$$(basename $$f .c).o || exit 1; done
	ld.lld -m elf_x86_64 -pie --wrap=realloc --script $(TC)/link.x --eh-frame-hdr -L$(TC)/lib -o build/app.elf $(TC)/lib/crt1.o build/*.o $(LIBS)
	$(FSELF) -in=build/app.elf -out=build/app.oelf --eboot eboot.bin --paid 0x3800000000000011
	for f in right.sprx libc.prx libSceFios2.prx icon0.png; do s=$$(find oo/repo/samples $(TC)/samples $(TC) -name "$$f" -type f 2>/dev/null | head -1); [ -n "$$s" ] || { echo "missing $$f"; exit 1; }; d=sce_module; [ $$f = right.sprx ] && d=sce_sys/about; [ $$f = icon0.png ] && d=sce_sys; cp "$$s" $$d/ || exit 1; done
	cp ps4/icon0.png sce_sys/icon0.png
	$(PKGTOOL) sfo_new sce_sys/param.sfo
	$(SFO) APP_TYPE --type Integer --maxsize 4 --value 1
	$(SFO) APP_VER --type Utf8 --maxsize 8 --value 01.00
	$(SFO) ATTRIBUTE --type Integer --maxsize 4 --value 0
	$(SFO) CATEGORY --type Utf8 --maxsize 4 --value gd
	$(SFO) CONTENT_ID --type Utf8 --maxsize 48 --value $(ID)
	$(SFO) DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	$(SFO) SYSTEM_VER --type Integer --maxsize 4 --value 0
	$(SFO) TITLE --type Utf8 --maxsize 128 --value Clockwise
	$(SFO) TITLE_ID --type Utf8 --maxsize 12 --value CLKW00001
	$(SFO) VERSION --type Utf8 --maxsize 8 --value 01.00
	$(GP4) -out app.gp4 --content-id=$(ID) --files "eboot.bin sce_sys/about/right.sprx sce_sys/param.sfo sce_sys/icon0.png sce_module/libc.prx sce_module/libSceFios2.prx"
	$(PKGTOOL) pkg_build app.gp4 .
