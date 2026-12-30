/*
Copyright (©) 2024-2026  Frosty515

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#include "debug.h"
#include "kernel.hpp"
#include "limine.h"

#include <Graphics/Framebuffer.hpp>

#include <Memory/MemoryMap.hpp>

extern "C" {

volatile uint64_t limine_base_revision[] = LIMINE_BASE_REVISION(5);

static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST_ID,
    .revision = 0,
    .response = nullptr
};

static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 1,
    .response = nullptr
};

#ifdef __x86_64__
static volatile struct limine_paging_mode_request paging_mode_request = {
    .id = LIMINE_PAGING_MODE_REQUEST_ID,
    .revision = 1,
    .response = nullptr,
    .mode = LIMINE_PAGING_MODE_X86_64_5LVL,
    .max_mode = LIMINE_PAGING_MODE_X86_64_5LVL,
    .min_mode = LIMINE_PAGING_MODE_X86_64_4LVL
};
#endif

static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID,
    .revision = 0,
    .response = nullptr
};

static volatile struct limine_rsdp_request rsdp_request = {
    .id = LIMINE_RSDP_REQUEST_ID,
    .revision = 0,
    .response = nullptr
};

static volatile struct limine_executable_address_request executable_address_request = {
    .id = LIMINE_EXECUTABLE_ADDRESS_REQUEST_ID,
    .revision = 0,
    .response = nullptr
};

static volatile struct limine_module_request module_request = {
    .id = LIMINE_MODULE_REQUEST_ID,
    .revision = 0,
    .response = nullptr,
    .internal_module_count = 0,
    .internal_modules = nullptr
};

static void limine_request_fail(const char* request_name) {
    debug_puts("limine_request_fail: ");
    debug_puts(request_name);
    debug_puts("\n");
    while (true) {}
}

static PixelFormat BuildPixform(limine_framebuffer* fb) {
#define PXF_CHECK(_bpp, rshift, rmask, gshift, gmask, bshift, bmask, format) if (fb->bpp == _bpp && fb->red_mask_shift == rshift && fb->red_mask_size == rmask && fb->green_mask_shift == gshift && fb->green_mask_size == gmask && fb->blue_mask_shift == bshift && fb->blue_mask_size == bmask) return format

    // clang-format off
    PXF_CHECK(16, 11, 5,  5, 6,  0, 5, PixelFormat::RGB565);
    PXF_CHECK(32, 16, 8,  8, 8,  0, 8, PixelFormat::XRGB8888);
    PXF_CHECK(32, 16, 8,  8, 8,  0, 8, PixelFormat::ARGB8888);
    PXF_CHECK(32,  8, 8, 16, 8, 24, 8, PixelFormat::BGRX8888);
    PXF_CHECK(32,  8, 8, 16, 8, 24, 8, PixelFormat::BGRA8888);
    PXF_CHECK(32, 24, 8, 16, 8,  8, 8, PixelFormat::RGBX8888);
    PXF_CHECK(32, 24, 8, 16, 8,  8, 8, PixelFormat::RGBA8888);
    // clang-format on

#undef PXF_CHECK
    return PixelFormat::UNKNOWN;
}

void _start() {
    if (hhdm_request.response == nullptr)
        limine_request_fail("hhdm_request");
    if (framebuffer_request.response == nullptr)
        limine_request_fail("framebuffer_request");
    if (memmap_request.response == nullptr)
        limine_request_fail("memmap_request");
    if (rsdp_request.response == nullptr)
        limine_request_fail("rsdp_request");
    if (executable_address_request.response == nullptr)
        limine_request_fail("executable_address_request");

#ifdef __x86_64__
    if (paging_mode_request.response == nullptr)
        limine_request_fail("paging_mode_request");
#endif

    if (framebuffer_request.response->framebuffer_count == 0)
        limine_request_fail("framebuffer_count");

    limine_framebuffer* fb = framebuffer_request.response->framebuffers[0];

    g_KernelParams.HHDMStart = hhdm_request.response->offset;
    g_KernelParams.framebuffer = {
        fb->address,
        fb->width,
        fb->height,
        fb->pitch,
        BuildPixform(fb)
    };
    g_KernelParams.edid = fb->edid;
    g_KernelParams.edidSize = fb->edid_size;
    g_KernelParams.MemoryMap = (MemoryMapEntry**)memmap_request.response->entries;
    g_KernelParams.MemoryMapEntryCount = memmap_request.response->entry_count;
    g_KernelParams.RSDP = rsdp_request.response->address;
    g_KernelParams.kernelPhysical = executable_address_request.response->physical_base;
    g_KernelParams.kernelVirtual = executable_address_request.response->virtual_base;
    switch (paging_mode_request.response->mode) {
#ifdef __x86_64__
    case LIMINE_PAGING_MODE_X86_64_4LVL:
        g_KernelParams.pagingMode = PagingMode::_4LVL;
        break;
    case LIMINE_PAGING_MODE_X86_64_5LVL:
        g_KernelParams.pagingMode = PagingMode::_5LVL;
        break;
#endif
    default:
        limine_request_fail("paging_mode");
    }

    if (module_request.response != nullptr && module_request.response->module_count > 0) {
        g_KernelParams.symbolTable = module_request.response->modules[0]->address;
        g_KernelParams.symbolTableSize = module_request.response->modules[0]->size;
        g_KernelParams.initramfs = module_request.response->modules[1]->address;
        g_KernelParams.initramfsSize = module_request.response->modules[1]->size;
    } else {
        g_KernelParams.symbolTable = nullptr;
        g_KernelParams.symbolTableSize = 0;
        g_KernelParams.initramfs = nullptr;
        g_KernelParams.initramfsSize = 0;
    }

    StartKernel();
    while (true) {}
}

} // extern "C"