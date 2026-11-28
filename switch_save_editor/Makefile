#---------------------------------------------------------------------------------
# 龙之皇冠 Pro 存档修改器（Switch homebrew nro）
# 标准 devkitPro / libnx 模板：make 后生成 $(TARGET).nro
#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------
ifeq ($(strip $(DEVKITPRO)),)
$(error "请设置 DEVKITPRO 环境变量（如在 devkitPro msys2 里运行 make）")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules

# 某些容器环境里 $(LD) 会解析成宿主机的 x86_64 ld，链接时报
# "ld: unrecognised emulation mode: tp=soft"（Supported emulations: elf_x86_64 ...）。
# 这里强制用 devkitA64 的 gcc 驱动链接。
LD := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-gcc

#---------------------------------------------------------------------------------
TARGET      :=  DragonCrownSaveEditor
BUILD       :=  build
SOURCES     :=  source
# 图标不参与编译：只用 elf2nro --icon 直接读取文件。
# 若把 data 放进 DATA，Makefile 会生成 icon.jpg.o 目标，而 %.o: %.jpg 规则
# 对 icon.jpg.o 会去找 icon.jpg.jpg，导致 "No rule to make target"。
DATA        :=
INCLUDES    :=  source

#---------------------------------------------------------------------------------
ARCH    :=  -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE

CFLAGS  :=  -g -Wall -O2 -ffunction-sections -fdata-sections \
            $(ARCH) $(DEFINES)

CFLAGS  +=  $(INCLUDE) -D__SWITCH__

CXXFLAGS :=  $(CFLAGS) -fno-rtti -fno-exceptions

ASFLAGS :=  -g $(ARCH)
LDFLAGS =   -specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map) -L$(DEVKITPRO)/libnx/lib

LIBS    :=  -lnx

#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------
export OUTPUT   :=  $(CURDIR)/$(TARGET)
export TOPDIR   :=  $(CURDIR)

export VPATH    :=  $(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
                    $(foreach dir,$(DATA),$(CURDIR)/$(dir))

export DEPSDIR  :=  $(CURDIR)/$(BUILD)

CFILES      :=  $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES    :=  $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES      :=  $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
BINFILES    :=  $(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

export NROFLAGS += --icon=$(CURDIR)/data/icon.jpg

export OFILES_BIN   :=  $(addsuffix .o,$(BINFILES))
export OFILES_SRC   :=  $(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)
export OFILES       :=  $(OFILES_BIN) $(OFILES_SRC)
export HFILES       :=  $(addsuffix .h,$(subst .,_,$(BINFILES)))

export INCLUDE  :=  $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
                    $(foreach dir,$(DATA),-I$(CURDIR)/$(dir)) \
                    -I$(CURDIR)/$(BUILD) \
                    -I$(DEVKITPRO)/libnx/include

.PHONY: all clean

all: $(BUILD)

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@echo clean ...
	@rm -fr $(BUILD) $(TARGET).nro $(TARGET).nsp $(TARGET).nso $(TARGET).elf

else
.PHONY: all

DEPENDS :=  $(OFILES:.o=.d)

all :   $(OUTPUT).nro

$(OUTPUT).nro   :   $(OUTPUT).elf

$(OUTPUT).elf   :   $(OFILES)

%.o: %.png
	@echo $(notdir $<)
	$(SILENTCMD)bin2s -a $< | $(AS) -o $@

%.o: %.jpg
	@echo $(notdir $<)
	$(SILENTCMD)bin2s -a $< | $(AS) -o $@

-include $(DEPENDS)

endif
