/*
    ######################################################
    ##             SHORK UTILITY - SHORKSET             ##
    ######################################################
    ## VESA BIOS Extensions (VBE) mode probing via      ##
    ## Linux Real Mode Interface/vm86                   ##
    ######################################################
    ## Licence: GNU GENERAL PUBLIC LICENSE Version 3    ##
    ######################################################
    ## Kali (links.sharktastica.co.uk)                  ##
    ######################################################

    Reference: https://www.phatcode.net/res/221/files/vbe20.pdf
*/



#include "lrmi.h"
#include "vbe.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <errno.h>
#include <unistd.h>
#include <sys/io.h>



// VBE error message buffer
static char LAST_ERROR[ERR_MSG_BUFFER_LEN] = "";
// Real-mode scratch buffer
static char *REAL_MODE_SCRATCH = NULL;
// Flags if the VBE system is initialised
static int VBE_INITIALISED = 0;
// VBE mode numbers buffer
static uint16_t VBE_MODES[MAX_VBE_MODES];
// VBE mode numbers buffer current count
static int VBE_MODES_COUNT = 0;



/**
 * qsort comparator for uint16_t values.
 */
static int cmpU16(const void *a, const void *b)
{
    return (int)*(const uint16_t *)a - (int)*(const uint16_t *)b;
}

/**
 * qsort comparator for VBEMode entries.
 */
static int cmpVBEMode(const void *a, const void *b)
{
    const VBEMode *ma = a;
    const VBEMode *mb = b;

    if (ma->x != mb->x)
        return (ma->x > mb->x) ? 1 : -1;
    if (ma->y != mb->y)
        return (ma->y > mb->y) ? 1 : -1;
    if (ma->bpp != mb->bpp)
        return (ma->bpp > mb->bpp) ? 1 : -1;
    if (ma->vga != mb->vga)
        return (ma->vga > mb->vga) ? 1 : -1;
    return 0;
}

/**
 * Converts a real-mode segment:offset far pointer into a flat pointer.
 * Address = (segment * 16) + offset
 * @param segoff 32-bit far pointer
 * @return Pointer into the low 1MB
 */
static void *segOffToPtr(uint32_t segoff)
{
    // High word = segment
    uint32_t seg = segoff >> 16;
    // Low word  = offset
    uint32_t off = segoff & 0xFFFF;
    return (void *)(uintptr_t)((seg << 4) + off);
}

/**
 * Issues a VBE function call via INT 10h through LRMI.
 * @param buffer Buffer for the BIOS to read/fill
 * @param eax EAX register value (e.g. for VBE function number)
 * @param ecx ECX register value (e.g. for mode number to query)
 * @return 0 if successful; -1 if failed or BIOS reported error
 */
static int vbeCall(void *buffer, uint16_t eax, unsigned ecx)
{
    struct LRMI_regs regs;
    memset(&regs, 0, sizeof regs);
    regs.eax = eax;
    regs.ecx = ecx;
    regs.es = (unsigned)(uintptr_t)buffer >> 4;
    regs.edi = (unsigned)(uintptr_t)buffer & 0xF;

    if (!LRMI_int(0x10, &regs))
        return -1;
    return ((regs.eax & 0xFFFF) == 0x004F) ? 0 : -1;
}

/**
 * Records an error message into the LAST_ERROR buffer, releases any allowed
 * VBE resources, and returns -1 so it can be used as the return value.
 * @param format printf-style format string
 * @param ... Arguments for format string
 * @return Always -1
 */
static int vbeFail(const char *format, ...)
{
    va_list ap;
    va_start(ap, format);
    vsnprintf(LAST_ERROR, ERR_MSG_BUFFER_LEN, format, ap);
    va_end(ap);

    if (REAL_MODE_SCRATCH)
    {
        LRMI_free_real(REAL_MODE_SCRATCH);
        REAL_MODE_SCRATCH = NULL;
    }
    iopl(0);
    VBE_INITIALISED = 0;
    return -1;
}



/**
 * Returns a sorted list of VBE modes for the given type.
 * @param target VBE mode type to fetch
 * @param count Return list size; -1 on error
 * @return Sorted list if successful; NULL if no modes found or error
 */
VBEMode *getVBEModes(VBE_MODE_TYPE target, int *count)
{
    if (!count)
        return NULL;
    *count = -1;

    if (!VBE_INITIALISED)
    {
        snprintf(LAST_ERROR, ERR_MSG_BUFFER_LEN, "ERROR: VBE system not"
            "initialised");
        return NULL;
    }

    VBEMode *out = malloc((VBE_MODES_COUNT ? VBE_MODES_COUNT : 1) *
        sizeof *out);
    if (!out)
    {
        snprintf(LAST_ERROR, ERR_MSG_BUFFER_LEN, "ERROR: could not allocate "
            "memory for VBEMode list");
        return NULL;
    }

    ModeInfoBlock *mi = (ModeInfoBlock *)(REAL_MODE_SCRATCH +
        VBE_INFO_BLOCK_SIZE);

    int noModes = 0;
    for (int i = 0; i < VBE_MODES_COUNT; i++)
    {
        memset(mi, 0, MODE_INFO_BLOCK_SIZE);
        if (vbeCall(mi, 0x4F01, VBE_MODES[i]))
            // BIOS rejected this mode
            continue;

        // Same filter as kernel's vesa_probe() - allows VBE text and
        // graphics with LFB through
        int text = (mi->ModeAttributes & 0x15) == 0x05;
        int graphics = !text && (mi->ModeAttributes & 0x99) == 0x99 &&
            (mi->MemoryModel == 4 || mi->MemoryModel == 6) &&
            mi->NumberOfPlanes == 1;
        if (!graphics && !text)
            continue;

        VBE_MODE_TYPE type = text ? VMT_TEXT : VMT_LFB;
        if (type != target)
            continue;

        out[noModes].type = type;
        out[noModes].x = mi->XResolution;
        out[noModes].y = mi->YResolution;
        out[noModes].bpp = text ? 0 : mi->BitsPerPixel;
        out[noModes].vga = VBE_MODES[i] + VIDEO_FIRST_VBE;
        noModes++;
    }

    if (noModes == 0)
    {
        free(out);
        *count = 0;
        return NULL;
    }
    qsort(out, noModes, sizeof *out, cmpVBEMode);

    VBEMode *tmp = realloc(out, noModes * sizeof *out);
    if (tmp)
        out = tmp;
    *count = noModes;
    return out;
}

/**
 * @return The last VBE system error message (is never NULL)
 */
const char *vbeGetError(void)
{
    return LAST_ERROR;
}

/**
 * Prepare for BIOS calls by gaining I/O port access, setups LRMI, and reads
 * possible VBE modes into a buffer.
 * @return 0 if successful; -1 if not
 */
int vbeInit(void)
{
    if (VBE_INITIALISED)
        return 0;
    if (iopl(3))
        return vbeFail("ERROR: iopl(3): %s", strerror(errno));
    if (!LRMI_init())
        return vbeFail("ERROR: LRMI_init failed");
    REAL_MODE_SCRATCH = LRMI_alloc_real(
        VBE_INFO_BLOCK_SIZE + MODE_INFO_BLOCK_SIZE);
    if (!REAL_MODE_SCRATCH)
        return vbeFail("ERROR: could not allocate real-mode memory");

    VbeInfoBlock *vi;
    vi = (VbeInfoBlock*)REAL_MODE_SCRATCH;
    memset(REAL_MODE_SCRATCH, 0, VBE_INFO_BLOCK_SIZE);

    // Ask for VBE2+ info (if available)
    memcpy(vi->VbeSignature, "VBE2", 4);
    if (vbeCall(vi, 0x4F00, 0) || memcmp(vi->VbeSignature, "VESA", 4))
        return vbeFail("WARNING: VBE not supported");

    // We need 1.2+
    if (vi->VbeVersion < 0x0102)
        return vbeFail("WARNING: VBE too old (need >= 1.2)"); 

    // Get the VBE mode
    VBE_MODES_COUNT = 0;
    uint16_t *p = segOffToPtr(vi->VideoModePtr);
    // Stop walking at 0xFFFF (BIOS' end-of-list market) or MAX_VBE_MODES
    while (*p != 0xFFFF && VBE_MODES_COUNT < MAX_VBE_MODES)
    {
        // ~0x1FF masks off everything above bit 8
        if (!(*p & ~0x1FF))
            VBE_MODES[VBE_MODES_COUNT++] = *p;
        p++;
    }
    qsort(VBE_MODES, VBE_MODES_COUNT, sizeof VBE_MODES[0], cmpU16);

    LAST_ERROR[0] = '\0';
    VBE_INITIALISED = 1;
    return 0;
}

/**
 * Releases the real-mode scratch buffer and drops I/O port access.
 */
void vbeShutdown(void)
{
    if (!VBE_INITIALISED)
        return;

    if (REAL_MODE_SCRATCH)
    {
        LRMI_free_real(REAL_MODE_SCRATCH);
        REAL_MODE_SCRATCH = NULL;
    }
    iopl(0);
    VBE_MODES_COUNT = 0;
    VBE_INITIALISED = 0;
}
