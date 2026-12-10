TARGET := LED_PingPong_F401
SCALE_BACKUP := Backups/DoReMi/LED_PingPong_F401.elf
F103_TARGET := LED_PingPong_F103
LEGACY_TARGET := LED_PingPong
ADC_PROBE := ADC_PA0_Probe
CUBEIDE_PLUGINS := /opt/st/stm32cubeide_1.19.0/plugins
TOOLCHAIN ?= $(dir $(firstword $(wildcard $(CUBEIDE_PLUGINS)/com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.*/tools/bin/arm-none-eabi-gcc)))
CROSS := $(if $(TOOLCHAIN),$(patsubst %/,%,$(TOOLCHAIN))/)arm-none-eabi-
CUBE_PROGRAMMER := $(firstword $(wildcard $(CUBEIDE_PLUGINS)/com.st.stm32cube.ide.mcu.externaltools.cubeprogrammer.*/tools/bin/STM32_Programmer_CLI))
PROGRAMMER ?= $(or $(CUBE_PROGRAMMER),STM32_Programmer_CLI)
SWD_FREQ ?= 400
CC := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE := $(CROSS)size

CFLAGS := -std=c11 -Og -g3 -gdwarf-4 -Wall -Wextra -Werror -ffreestanding -ffunction-sections -fdata-sections -Wa,--noexecstack
LDFLAGS := -nostdlib -Wl,-z,noexecstack,--gc-sections,--print-memory-usage
F103_CPU := -mcpu=cortex-m3 -mthumb -mfloat-abi=soft
F401_CPU := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft
CMSIS := Drivers/CMSIS
F1_DEVICE := $(CMSIS)/Device/ST/STM32F1xx
F103_DEFINES := -DSTM32F103xB -DUSER_VECT_TAB_ADDRESS
F103_CPPFLAGS := $(F103_DEFINES) -I$(CMSIS)/Include -I$(F1_DEVICE)/Include
F103_OBJECTS := Debug/startup_f103.o Debug/main_f103.o Debug/system_stm32f1xx.o
F401_OBJECTS := Debug/startup_f401_melody.o Debug/main_f401_melody.o Debug/oled_ui.o
LEGACY_OBJECTS := Debug/startup.o Debug/main.o

.PHONY: all flash f401 flash-f401 f103 flash-f103 flash-f401-legacy adc-probe flash-adc-probe
.PHONY: melody-test flash-melody-test flash-do-re-mi-backup
all: Debug/$(TARGET).elf Debug/$(TARGET).bin

Debug:
	mkdir -p $@

Debug/startup_f401_polling.o: startup.S Makefile | Debug
	$(CC) $(F401_CPU) -g3 -DTIM2_IRQHandler=Default_Handler -c $< -o $@

Debug/startup_f401_melody.o: startup.S Makefile | Debug
	$(CC) $(F401_CPU) -g3 -DTIM2_IRQHandler=Default_Handler -DF401_LED_PWM -c $< -o $@

Debug/oled_ui.o: oled_ui.c oled_ui.h Makefile | Debug
	$(CC) $(F401_CPU) $(CFLAGS) -c $< -o $@

Debug/main_f401_melody.o: main.c oled_ui.h potentiometer.h Makefile | Debug
	$(CC) $(F401_CPU) $(CFLAGS) -c $< -o $@

Debug/$(TARGET).elf: $(F401_OBJECTS) STM32F401.ld Makefile
	$(CC) $(F401_CPU) $(LDFLAGS) -T STM32F401.ld -Wl,-Map=$(@:.elf=.map) $(F401_OBJECTS) -lgcc -o $@
	$(SIZE) $@

Debug/startup_f103.o: startup.S Makefile | Debug
	$(CC) $(F103_CPU) $(F103_DEFINES) -g3 -c $< -o $@

Debug/main_f103.o: main_f103.c Makefile | Debug
	$(CC) $(F103_CPU) $(F103_CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

Debug/system_stm32f1xx.o: $(F1_DEVICE)/Source/Templates/system_stm32f1xx.c Makefile | Debug
	$(CC) $(F103_CPU) $(F103_CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

Debug/$(F103_TARGET).elf: $(F103_OBJECTS) STM32F103.ld Makefile
	$(CC) $(F103_CPU) $(LDFLAGS) -T STM32F103.ld -Wl,-Map=$(@:.elf=.map) $(F103_OBJECTS) -lgcc -o $@
	$(SIZE) $@

Debug/%.bin: Debug/%.elf
	$(OBJCOPY) -O binary $< $@

define program_target
	@set -e; \
	probe=$$("$(PROGRAMMER)" -c port=SWD mode=HOTPLUG freq=$(SWD_FREQ) -r32 0xE0042000 4 2>&1) || { printf '%s\n' "$$probe"; exit 1; }; \
	printf '%s\n' "$$probe"; \
	if ! printf '%s\n' "$$probe" | grep -Eiq 'Device ID[[:space:]]*:[[:space:]]*0x0*$(1)([^[:xdigit:]]|$$)'; then \
		printf '%s\n' 'Target SWD tidak cocok. Sambungkan $(2) sebelum flash.' >&2; exit 1; \
	fi; \
	"$(PROGRAMMER)" -c port=SWD mode=NORMAL freq=$(SWD_FREQ) -d "$<" -v -rst -run -score
endef

flash: Debug/$(TARGET).elf Debug/$(TARGET).bin
	$(call program_target,4(23|33),STM32F401)

melody-test: all

flash-melody-test: flash

flash-do-re-mi-backup: $(SCALE_BACKUP)
	$(call program_target,4(23|33),STM32F401)

f401: all

flash-f401: flash

f103: Debug/$(F103_TARGET).elf Debug/$(F103_TARGET).bin

flash-f103: Debug/$(F103_TARGET).elf Debug/$(F103_TARGET).bin
	$(call program_target,410,STM32F103 medium-density)

Debug/startup.o: startup.S Makefile | Debug
	$(CC) $(F401_CPU) -g3 -c $< -o $@

Debug/main.o: main_f401.c potentiometer.h Makefile | Debug
	$(CC) $(F401_CPU) $(CFLAGS) -c $< -o $@

Debug/$(LEGACY_TARGET).elf: $(LEGACY_OBJECTS) STM32F401.ld Makefile
	$(CC) $(F401_CPU) $(LDFLAGS) -T STM32F401.ld -Wl,-Map=$(@:.elf=.map) $(LEGACY_OBJECTS) -lgcc -o $@
	$(SIZE) $@

flash-f401-legacy: Debug/$(LEGACY_TARGET).elf Debug/$(LEGACY_TARGET).bin
	$(call program_target,4(23|33),STM32F401)

adc-probe: Debug/$(ADC_PROBE).elf Debug/$(ADC_PROBE).bin

Debug/adc_probe.o: adc_probe.c Makefile | Debug
	$(CC) $(F401_CPU) $(CFLAGS) -c $< -o $@

Debug/$(ADC_PROBE).elf: Debug/startup_f401_polling.o Debug/adc_probe.o STM32F401.ld Makefile
	$(CC) $(F401_CPU) $(LDFLAGS) -T STM32F401.ld -Wl,-Map=$(@:.elf=.map) $(filter %.o,$^) -o $@
	$(SIZE) $@

flash-adc-probe: Debug/$(ADC_PROBE).elf
	$(call program_target,4(23|33),STM32F401)

-include $(F103_OBJECTS:.o=.d)
