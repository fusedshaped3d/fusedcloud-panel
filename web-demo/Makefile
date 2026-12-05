W=/tmp/wasi-sdk-25.0-x86_64-linux
CC=$(W)/bin/clang --target=wasm32-wasip1 --sysroot=$(W)/share/wasi-sysroot
CXX=$(W)/bin/clang++ --target=wasm32-wasip1 --sysroot=$(W)/share/wasi-sysroot
F=/home/claude/panel-firmware
INC=-DLV_CONF_INCLUDE_SIMPLE -I$(F)/include -I/home/claude/vendor/lvgl -I/home/claude/vendor/stubs -I/home/claude/vendor -I$(F)/src -I$(F)/src/core -I$(F)/src/ui -I$(F)/src/net -I/home/claude/web
CFLAGS=-O2 -MMD -MP $(INC) -D_WASI_EMULATED_SIGNAL -D_WASI_EMULATED_PROCESS_CLOCKS
LVSRC=$(shell find /home/claude/vendor/lvgl/src -name '*.c')
LVOBJ=$(patsubst /home/claude/vendor/lvgl/src/%.c,obj/lv/%.o,$(LVSRC))
obj/lv/%.o: /home/claude/vendor/lvgl/src/%.c
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@
liblvgl.a: $(LVOBJ)
	$(W)/bin/llvm-ar rcs $@ $^
APPSRC=$(wildcard $(F)/src/ui/*.cpp) $(wildcard $(F)/src/core/*.cpp) $(F)/src/printers.cpp $(F)/src/thumbnail.cpp $(F)/src/net/file_service_core.cpp
APPOBJ=$(patsubst $(F)/src/%.cpp,obj/app/%.o,$(APPSRC)) obj/app/web_main.o obj/app/font_mono_15.o
CXXFLAGS=$(CFLAGS) -std=gnu++17 -fno-exceptions -Wno-c++11-narrowing
obj/app/%.o: $(F)/src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@
obj/app/web_main.o: web_main.cpp web_files_data.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@
obj/app/font_mono_15.o: $(F)/src/fonts/font_mono_15.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@
demo.wasm: $(APPOBJ) liblvgl.a
	$(CXX) -O2 -mexec-model=reactor -Wl,--export=malloc -Wl,--initial-memory=33554432 -Wl,-z,stack-size=1048576 $(APPOBJ) liblvgl.a -o $@ -lwasi-emulated-signal -lwasi-emulated-process-clocks
-include $(shell find obj -name "*.d" 2>/dev/null)
