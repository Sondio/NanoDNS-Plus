PS5_HOST ?= ps5
PS5_PORT ?= 9021
PS4_HOST ?= ps4
PS4_PORT ?= 9021

PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
PS4_PAYLOAD_SDK ?= /opt/ps4-payload-sdk

PS5_ELF := NanoDNS+_PS5.elf
PS4_ELF := NanoDNS+_PS4.elf

.PHONY: all ps5 ps4 clean test test-ps5 test-ps4

all: ps5 ps4

ps5:
	$(MAKE) -f Makefile.ps5 PS5_PAYLOAD_SDK="$(PS5_PAYLOAD_SDK)" ELF="$(PS5_ELF)" all

ps4:
	$(MAKE) -f Makefile.ps4 PS4_PAYLOAD_SDK="$(PS4_PAYLOAD_SDK)" ELF="$(PS4_ELF)" all

clean:
	$(MAKE) -f Makefile.ps5 PS5_PAYLOAD_SDK="$(PS5_PAYLOAD_SDK)" ELF="$(PS5_ELF)" clean
	$(MAKE) -f Makefile.ps4 PS4_PAYLOAD_SDK="$(PS4_PAYLOAD_SDK)" ELF="$(PS4_ELF)" clean

test: test-ps5 test-ps4

test-ps5: ps5
	$(MAKE) -f Makefile.ps5 PS5_PAYLOAD_SDK="$(PS5_PAYLOAD_SDK)" ELF="$(PS5_ELF)" PS5_HOST="$(PS5_HOST)" PS5_PORT="$(PS5_PORT)" test

test-ps4: ps4
	$(MAKE) -f Makefile.ps4 PS4_PAYLOAD_SDK="$(PS4_PAYLOAD_SDK)" ELF="$(PS4_ELF)" PS4_HOST="$(PS4_HOST)" PS4_PORT="$(PS4_PORT)" test