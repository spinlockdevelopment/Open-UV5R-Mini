# made by tools/mkapi.py from modules.def: do not edit
# the modules: where each is linked, its sources and its switch
MODULE_LIST :=
MODULE_SRC :=

MODULE_SRC += src/app/weather.c 
ifneq ($(ENABLE_APP_WEATHER),0)
MODULE_LIST += weather
endif
$(BUILD)/mod/weather.elf: MOD_ARGS := --defsym=APP_DEF=APP_WEATHER --defsym=APP_AT=0x01E39000 --defsym=APP_UNITS=1 --defsym=APP_RAM=0x0002A900 --defsym=APP_RAM_LEN=1536 --defsym=APP_ID=1 --defsym=APP_FLAGS=4 --defsym=APP_VER=0x0103
$(BUILD)/mod/weather.elf: $(BUILD)/src/app/weather.o
MOD_OBJ_weather := $(BUILD)/src/app/weather.o

MODULE_SRC += src/app/heard.c 
ifneq ($(ENABLE_APP_HEARD),0)
MODULE_LIST += heard
endif
$(BUILD)/mod/heard.elf: MOD_ARGS := --defsym=APP_DEF=APP_HEARD --defsym=APP_AT=0x01E39800 --defsym=APP_UNITS=1 --defsym=APP_RAM=0x0002A900 --defsym=APP_RAM_LEN=1536 --defsym=APP_ID=2 --defsym=APP_FLAGS=4 --defsym=APP_VER=0x0100
$(BUILD)/mod/heard.elf: $(BUILD)/src/app/heard.o
MOD_OBJ_heard := $(BUILD)/src/app/heard.o

MODULE_SRC += src/app/fmradio.c 
ifneq ($(ENABLE_APP_FM),0)
MODULE_LIST += fmradio
endif
$(BUILD)/mod/fmradio.elf: MOD_ARGS := --defsym=APP_DEF=APP_FM --defsym=APP_AT=0x01E50000 --defsym=APP_UNITS=4 --defsym=APP_RAM=0x0002B0C0 --defsym=APP_RAM_LEN=512 --defsym=APP_ID=0 --defsym=APP_FLAGS=0 --defsym=APP_VER=0x0202
$(BUILD)/mod/fmradio.elf: $(BUILD)/src/app/fmradio.o
MOD_OBJ_fmradio := $(BUILD)/src/app/fmradio.o

MODULE_SRC += src/app/radioapp.c 
ifneq ($(ENABLE_APP_RADIO),0)
MODULE_LIST += radioapp
endif
$(BUILD)/mod/radioapp.elf: MOD_ARGS := --defsym=APP_DEF=APP_RADIO --defsym=APP_AT=0x01E4D000 --defsym=APP_UNITS=2 --defsym=APP_RAM=0x0002B7E0 --defsym=APP_RAM_LEN=320 --defsym=APP_ID=42 --defsym=APP_FLAGS=0 --defsym=APP_VER=0x0101
$(BUILD)/mod/radioapp.elf: $(BUILD)/src/app/radioapp.o
MOD_OBJ_radioapp := $(BUILD)/src/app/radioapp.o

MODULE_SRC += src/app/pager.c 
ifneq ($(ENABLE_APP_PAGER),0)
MODULE_LIST += pager
endif
$(BUILD)/mod/pager.elf: MOD_ARGS := --defsym=APP_DEF=APP_PAGER --defsym=APP_AT=0x01E4B000 --defsym=APP_UNITS=4 --defsym=APP_RAM=0x0002BA60 --defsym=APP_RAM_LEN=224 --defsym=APP_ID=41 --defsym=APP_FLAGS=0 --defsym=APP_VER=0x0207
$(BUILD)/mod/pager.elf: $(BUILD)/src/app/pager.o
MOD_OBJ_pager := $(BUILD)/src/app/pager.o

MODULE_SRC += src/app/help.c 
ifneq ($(ENABLE_APP_HELP),0)
MODULE_LIST += help
endif
$(BUILD)/mod/help.elf: MOD_ARGS := --defsym=APP_DEF=APP_HELP --defsym=APP_AT=0x01E49000 --defsym=APP_UNITS=4 --defsym=APP_RAM=0x0002A900 --defsym=APP_RAM_LEN=1536 --defsym=APP_ID=45 --defsym=APP_FLAGS=4 --defsym=APP_VER=0x0104
$(BUILD)/mod/help.elf: $(BUILD)/src/app/help.o
MOD_OBJ_help := $(BUILD)/src/app/help.o

MODULE_SRC += src/app/sysinfo.c 
ifneq ($(ENABLE_APP_SYSINFO),0)
MODULE_LIST += sysinfo
endif
$(BUILD)/mod/sysinfo.elf: MOD_ARGS := --defsym=APP_DEF=APP_SYSINFO --defsym=APP_AT=0x01E3F000 --defsym=APP_UNITS=1 --defsym=APP_RAM=0x0002A900 --defsym=APP_RAM_LEN=1536 --defsym=APP_ID=18 --defsym=APP_FLAGS=6 --defsym=APP_VER=0x0102
$(BUILD)/mod/sysinfo.elf: $(BUILD)/src/app/sysinfo.o
MOD_OBJ_sysinfo := $(BUILD)/src/app/sysinfo.o

MODULE_SRC += src/app/launch.c 
ifneq ($(ENABLE_APP_LAUNCH),0)
MODULE_LIST += launch
endif
$(BUILD)/mod/launch.elf: MOD_ARGS := --defsym=APP_DEF=APP_LAUNCH --defsym=APP_AT=0x01E3F800 --defsym=APP_UNITS=1 --defsym=APP_RAM=0x0002A900 --defsym=APP_RAM_LEN=1536 --defsym=APP_ID=44 --defsym=APP_FLAGS=6 --defsym=APP_VER=0x0100
$(BUILD)/mod/launch.elf: $(BUILD)/src/app/launch.o
MOD_OBJ_launch := $(BUILD)/src/app/launch.o

MODULE_SRC += src/app/emerg.c 
ifneq ($(ENABLE_APP_EMERG),0)
MODULE_LIST += emerg
endif
$(BUILD)/mod/emerg.elf: MOD_ARGS := --defsym=APP_DEF=APP_EMERG --defsym=APP_AT=0x01E47000 --defsym=APP_UNITS=4 --defsym=APP_RAM=0x0002A900 --defsym=APP_RAM_LEN=1536 --defsym=APP_ID=43 --defsym=APP_FLAGS=4 --defsym=APP_VER=0x0101
$(BUILD)/mod/emerg.elf: $(BUILD)/src/app/emerg.o
MOD_OBJ_emerg := $(BUILD)/src/app/emerg.o

MODULE_SRC += src/app/taskman.c 
ifneq ($(ENABLE_APP_TASKS),0)
MODULE_LIST += taskman
endif
$(BUILD)/mod/taskman.elf: MOD_ARGS := --defsym=APP_DEF=APP_TASKS --defsym=APP_AT=0x01E46000 --defsym=APP_UNITS=2 --defsym=APP_RAM=0x0002A900 --defsym=APP_RAM_LEN=1536 --defsym=APP_ID=40 --defsym=APP_FLAGS=6 --defsym=APP_VER=0x0100
$(BUILD)/mod/taskman.elf: $(BUILD)/src/app/taskman.o
MOD_OBJ_taskman := $(BUILD)/src/app/taskman.o
