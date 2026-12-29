# Compiles the Tracker+ code for the Mac app, as WebAssembly (32-bit, like the Tracker+, so
# projects and settings have the same layout in memory).
#   source <emsdk>/emsdk_env.sh && make
include ../../version.mk

CORE  := ../../core
BUILD ?= build
OUT   := $(BUILD)/tracker.js
OPT   ?= -O2

# The ARM-only files, replaced by src/SynthStub.cpp
LEFT_OUT := $(CORE)/libs/Audio/synth_PolySynth.cpp $(CORE)/effector/ptfx_loader.cpp
CORE_SRC := $(filter-out $(LEFT_OUT), \
  $(shell find $(addprefix $(CORE)/,source libs interface effector FileManager Exporter AudioEngine) \
    -name '*.cpp' -o -name '*.c'))
APP_SRC  := $(wildcard src/*.cpp)

CORE_OBJ := $(CORE_SRC:$(CORE)/%=$(BUILD)/core/%.o)
APP_OBJ  := $(APP_SRC:src/%=$(BUILD)/app/%.o)

DEFINES := -DPLATFORM_DESKTOP -DPLATFORM_IMX -DFEATURE_SYNTH -D__MK66FX1M0__ -DKINETISK \
  -DF_CPU=180000000 -D__NEWLIB__ -DNDEBUG -DTINY_OPTIONAL_x86 -D__INTEL__ \
  "-D_GLIBCXX_THROW_OR_ABORT(x)=abort()" -DFW_EDITION_NAME=\"CE\" \
  -DFW_VER_MAJOR=$(PLUS_VER_MAJOR) -DFW_VER_MINOR=$(PLUS_VER_MINOR) \
  -DFW_VER_PATCH=$(PLUS_VER_PATCH) -DFW_VER_BETA=$(PLUS_VER_BETA)

INCLUDES := -Iinclude $(addprefix -I$(CORE)/,include config source synth libs libs/Audio \
  libs/ElapsedMillis libs/Audio/utility libs/FT812 libs/fonts libs/NewDisplay interface effector \
  FileManager Exporter AudioEngine libs/Audio/Polyverb AudioEngine/ConstantValues \
  AudioEngine/MasterEnhancer) -I../../util/include -I../../util/3rdparty -I../../synth/include

# Same language rules as the ARM build: unsigned char, small enums
FLAGS := -include desktop_prefix.h $(OPT) -funsigned-char -fshort-enums -fno-strict-aliasing \
  -fwrapv -mnontrapping-fptoint -msimd128 -MMD -MP $(DEFINES) $(INCLUDES)
CXXFLAGS := -std=gnu++20 -include cstdint -fno-rtti -fno-exceptions

LINK := $(OPT) -sMODULARIZE -sEXPORT_NAME=createTracker -sENVIRONMENT=node,worker -sNODERAWFS \
  -sINITIAL_MEMORY=1610612736 -sSTACK_SIZE=1048576 -sEXIT_RUNTIME=0 -sINVOKE_RUN=0 --no-entry \
  -sEXPORTED_RUNTIME_METHODS=stringToNewUTF8,HEAPU8,HEAP16,HEAP32,HEAPU32 \
  -sEXPORTED_FUNCTIONS=_malloc,_free $(LINK_EXTRA)

all: $(OUT) $(BUILD)/screen.js
	@mkdir -p app/engine && cp $(BUILD)/*.js $(BUILD)/*.wasm app/engine/
	@"`command -v node`" tools/version.js > app/engine/version.json

# The window's picture is drawn in a module of its own, so it never holds up the sound
$(BUILD)/screen.js: src/screen/screen.cpp src/Ft812.cpp src/Ft812.h
	@mkdir -p $(dir $@)
	@em++ -O3 -std=gnu++20 -msimd128 -mnontrapping-fptoint -fno-rtti -fno-exceptions -w -Isrc $(INCLUDES) \
	  -sMODULARIZE -sEXPORT_NAME=createScreen -sENVIRONMENT=node,worker -sALLOW_MEMORY_GROWTH \
	  --no-entry -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPU32 -o $@ src/screen/screen.cpp src/Ft812.cpp

$(OUT): $(CORE_OBJ) $(APP_OBJ) tools/arm_division.js
	@em++ $(LINK) -o $@ $(CORE_OBJ) $(APP_OBJ)
	@"`command -v node`" tools/arm_division.js $(@:.js=.wasm) $(DIVISION_EXTRA)

$(BUILD)/core/%.cpp.o: $(CORE)/%.cpp
	@mkdir -p $(dir $@)
	@echo $*.cpp
	@em++ $(FLAGS) $(CXXFLAGS) -w -c -o $@ $<
$(BUILD)/core/%.c.o: $(CORE)/%.c
	@mkdir -p $(dir $@)
	@echo $*.c
	@emcc $(FLAGS) -w -c -o $@ $<
$(BUILD)/app/%.cpp.o: src/%.cpp
	@mkdir -p $(dir $@)
	@echo $*.cpp
	@em++ $(FLAGS) $(CXXFLAGS) -DBUILD_ID=\"$(BUILD_TAG)\" -Wall -Wno-unknown-pragmas -Wno-pragma-clang-attribute -Wno-unused-variable -Wno-unused-private-field -c -o $@ $<

clean:
	rm -rf $(BUILD)

-include $(CORE_OBJ:.o=.d) $(APP_OBJ:.o=.d)
.PHONY: all clean
.DELETE_ON_ERROR:
