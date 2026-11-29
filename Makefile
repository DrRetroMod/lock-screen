# SPDX-License-Identifier: GPL-3.0-only
main_SOURCES := main.c screen.c face.c clock.c color.c shared.c thumb.c
# art.c calls Apple's artwork routines: ARM, so their return can't land in Thumb.
main_ARM_SOURCES := art.c
editor_SOURCES := editor.c face.c clock.c color.c shared.c
include $(or $(SDK),$(error set SDK to the RepriseOS RVX SDK))/rv.mk

# The RVX loader applies only relocations the linker emitted, and ARM/Thumb
# interworking stubs it generates carry none, so a stub jumps to an
# unrelocated address on the iPod (Lock Screen 0.3.0's OS PANIC). Refuse them.
all: no-stubs
.PHONY: no-stubs
no-stubs: build/lock-screen.rvx
	@if $(CROSS_COMPILE)nm build/*.elf | grep -E '_from_(arm|thumb)|_veneer'; then \
	    echo "error: linker interworking stubs found (see art.c)" >&2; exit 1; fi
