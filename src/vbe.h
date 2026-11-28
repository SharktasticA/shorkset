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



#ifndef VBE
#define VBE

#include <stdint.h>



// VBE error message buffer size
#define ERR_MSG_BUFFER_LEN      128
// Maximum number of VBE modes we'll try to collect
#define MAX_VBE_MODES           256
// ModeInfoBlock's size
#define MODE_INFO_BLOCK_SIZE    256
// VbeInfoBlock's size
#define VBE_INFO_BLOCK_SIZE     512
// Earliest VBE mode we can start counting from
#define VIDEO_FIRST_VBE         0x200



// Types of VBE mode we can try to collect
typedef enum
{
    // Colour text mode (x=cols, y=rows, bpp=0)
    VMT_TEXT,
    // Graphics mode with LFB (x=width, y=height, bpp=colour depth)
    VMT_LFB
} VBE_MODE_TYPE;



// Details of a given VBE mode that the host program would want to know
typedef struct {
    VBE_MODE_TYPE type;
    // Columns/width
    int x;
    // Rows/height
    int y;
    // Colour depth
    int bpp;
    // Decimal mode number vga= would expect
    int vga;
} VBEMode;

#pragma pack(push, 1)
// VBE Controller Information block (returned from VBE Function 00h (4F00h))
typedef struct {
    // Signature (should be "VESA")
    char VbeSignature[4];
    // VBE version (e.g. 0x0200 for VBE 2.0)
    uint16_t VbeVersion;
    // OEM string (vendor name, VBE version, copyright, etc.)
    uint32_t OemStringPtr;
    // Capabilities flag bitfield
    uint32_t Capabilities;
    // To video mode numbers (0xFFFF‑terminated)
    uint32_t VideoModePtr;
    // Total video memory in 64KB blocks
    uint16_t TotalMemory;
    // Ignore
    uint8_t Rest[VBE_INFO_BLOCK_SIZE - 20];
} VbeInfoBlock;

// VBE Mode Information block (returned from VBE Function 01h (4F01h))
typedef struct {
    uint16_t ModeAttributes;
    uint8_t WinAAttributes;
    uint8_t WinBAttributes;
    uint16_t WinGranularity;
    uint16_t WinSize;
    uint16_t WinASegment;
    uint16_t WinBSegment;
    uint32_t WinFuncPtr;
    uint16_t BytesPerScanLine;
    uint16_t XResolution;
    uint16_t YResolution;
    uint8_t XCharSize;
    uint8_t YCharSize;
    uint8_t NumberOfPlanes;
    uint8_t BitsPerPixel;
    uint8_t NumberOfBanks;
    uint8_t MemoryModel;
    uint8_t BankSize;
    uint8_t NumberOfImagePages;
    uint8_t Reserved;
    uint8_t RedMaskSize;
    uint8_t RedFieldPosition;
    uint8_t GreenMaskSize;
    uint8_t GreenFieldPosition;
    uint8_t BlueMaskSize;
    uint8_t BlueFieldPosition;
    uint8_t RsvdMaskSize;
    uint8_t RsvdFieldPosition;
    uint8_t DirectColorModeInfo;
    uint32_t PhysBasePtr;
    uint8_t Rest[MODE_INFO_BLOCK_SIZE - 0x2C];
} ModeInfoBlock;
#pragma pack(pop)



VBEMode *getVBEModes(VBE_MODE_TYPE, int*);
const char *vbeGetError(void);
int vbeInit(void);
void vbeShutdown(void);

#endif
