/* SPDX-License-Identifier: MPL-2.0 */
// Fixed firmware mode output through public 68k resources. No mode setting or
// GPU register programming belongs to this simple framebuffer backend.
#include "internal/framebuffer.h"

#include <exec/execbase.h>
#include <exec/memory.h>
#include "internal/framebuffer_tree.h"
#define __NOLIBBASE__
#include <proto/devicetree.h>
#include <proto/exec.h>

BOOL pcOpenGraphicsFramebuffer(struct GraphicsFramebuffer* framebuffer, struct ExecBase* SysBase)
{
    if (!framebuffer || framebuffer->pixels) {
        return FALSE;
    }

    APTR DeviceTreeBase = OpenResource("devicetree.resource");

    if (!DeviceTreeBase) {
        return FALSE;
    }

    APTR chosen = DT_OpenKey((CONST_STRPTR)"/chosen");

    if (!chosen) {
        return FALSE;
    }

    struct FramebufferMode mode;
    APTR key = pcGraphicsFindCompatible(DeviceTreeBase, chosen, NULL, "simple-framebuffer");
    BOOL valid = key && pcReadGraphicsFramebuffer(DeviceTreeBase, key, &mode) &&
        !pcGraphicsFindCompatible(DeviceTreeBase, chosen, key, "simple-framebuffer");

    DT_CloseKey(chosen);

    if (!valid) {
        return FALSE;
    }

    // pcReadGraphicsFramebuffer checked the firmware pitch and complete interval. The
    // staging image needs only visible pixels, without firmware row padding.
    ULONG stride = mode.width * mode.pixel_bytes;
    ULONG size = stride * mode.height;
    UBYTE* pixels = AllocMem(size, MEMF_PUBLIC | MEMF_CLEAR);

    if (!pixels) {
        return FALSE;
    }

    framebuffer->mode = mode;
    framebuffer->pixels = pixels;
    framebuffer->stride = stride;
    framebuffer->size = size;

    return TRUE;
}

BOOL pcCloseGraphicsFramebuffer(struct GraphicsFramebuffer* framebuffer, struct ExecBase* SysBase)
{
    if (!framebuffer) {
        return FALSE;
    }

    if (framebuffer->pixels) {
        FreeMem(framebuffer->pixels, framebuffer->size);
    }

    *framebuffer = (struct GraphicsFramebuffer){0};

    return TRUE;
}

typedef ULONG FramebufferWord __attribute__((may_alias));

static void transferRow(volatile UBYTE* destination, const UBYTE* source, ULONG bytes)
{
    ULONG x = 0;

    // The display is device memory: whole longwords only when both rows are
    // aligned, which 16- and 32-bit formats always are.
    if (!(((ULONG)destination | (ULONG)source) & 3)) {
        volatile FramebufferWord* output = (volatile FramebufferWord*)destination;
        const FramebufferWord* input = (const FramebufferWord*)source;

        for (ULONG count = bytes >> 2; count; --count) {
            *output++ = *input++;
        }

        x = bytes & ~3UL;
    }

    for (; x < bytes; ++x) {
        destination[x] = source[x];
    }
}

BOOL pcPresentGraphicsFramebufferRows(struct GraphicsFramebuffer* framebuffer, ULONG first, ULONG count)
{
    if (!framebuffer || !framebuffer->pixels) {
        return FALSE;
    }

    ULONG height = framebuffer->mode.height;

    if (first >= height) {
        return TRUE;
    }

    if (count > height - first) {
        count = height - first;
    }

    // Offsets instead of advancing pointers: nothing points past the display.
    for (ULONG y = first; y < first + count; ++y) {
        transferRow((volatile UBYTE*)framebuffer->mode.address + y * framebuffer->mode.stride,
            framebuffer->pixels + y * framebuffer->stride, framebuffer->stride);
    }

    return TRUE;
}

BOOL pcPresentGraphicsFramebuffer(struct GraphicsFramebuffer* framebuffer)
{
    return framebuffer && pcPresentGraphicsFramebufferRows(framebuffer, 0, framebuffer->mode.height);
}
