#include "support/gcc8_c_support.h"
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <graphics/gfxbase.h>
#include <graphics/view.h>
#include <exec/execbase.h>
#include <graphics/gfxmacros.h>
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#include <hardware/intbits.h>
#include "amiga_registers.h"

// config
#define MUSIC_OFF

struct ExecBase *SysBase;
volatile struct Custom *custom;
struct DosLibrary *DOSBase;
struct GfxBase *GfxBase;

// backup
static UWORD SystemInts;
static UWORD SystemDMA;
static UWORD SystemADKCON;
static volatile APTR VBR = 0;
static APTR SystemIrq;

struct View *ActiView;

#define DIWSTRT_VALUE 0x2c81
#define DIWSTOP_VALUE_PAL 0x2cc1
#define DIWSTOP_VALUE_NTSC 0xf4c1

// Data fetch
#define DDFSTRT_VALUE 0x0038
#define DDFSTOP_VALUE 0x00d0

// copper instruction macros
#define COP_MOVE(addr, data) addr, data
#define COP_WAIT_END 0xffff, 0xfffe

#define TASK_PRIORITY (20)
#define PRA_FIR0_BIT (1 << 6)
#define BPLCON0_COMPOSITE_COLOR (1 << 9)
#define BPLCON0_DUALPF (1 << 10)
#define BPLCON0_NUM_BITPLANES(n) (((n) & 7) << 12)

// playfield control
// single playfield, 3 bitplanes (8 colors)
#define BPLCON0_VALUE (0x3200)
// We have single playfield, so priority is determined in bits
// 5-3 and we need to set the playfield 2 priority bit (bit 6)
#define BPLCON2_VALUE (0x0048)

// copper list indexes
#define COPLIST_IDX_SPR0_PTH_VALUE (3)
#define COPLIST_IDX_DIWSTOP_VALUE (COPLIST_IDX_SPR0_PTH_VALUE + 32 + 6)
#define COPLIST_IDX_BPL1MOD_VALUE (COPLIST_IDX_DIWSTOP_VALUE + 6)
#define COPLIST_IDX_BPL2MOD_VALUE (COPLIST_IDX_BPL1MOD_VALUE + 2)
#define COPLIST_IDX_COLOR00_VALUE (COPLIST_IDX_BPL2MOD_VALUE + 2)
#define COPLIST_IDX_BPL1PTH_VALUE (COPLIST_IDX_COLOR00_VALUE + 64)

const UWORD colorRed = 0xf00;
const UWORD colorBlue = 0x00f;
const UWORD colorWhite = 0xfff;

#define __chip __attribute__((section(".MEMF_CHIP")))

const UWORD nemo_palette[] = {
	0x0672, 0x0100, 0x0fff, 0x0d40};

static UWORD __chip coplist[] = {
	// COP_MOVE(FMODE, 0), // set fetch mode = 0
	COP_MOVE(BPLCON0, BPLCON0_COMPOSITE_COLOR | BPLCON0_NUM_BITPLANES(5)),

	// sprites first
	COP_MOVE(SPR0PTH, 0), COP_MOVE(SPR0PTL, 0),
	COP_MOVE(SPR1PTH, 0), COP_MOVE(SPR1PTL, 0),
	COP_MOVE(SPR2PTH, 0), COP_MOVE(SPR2PTL, 0),
	COP_MOVE(SPR3PTH, 0), COP_MOVE(SPR3PTL, 0),
	COP_MOVE(SPR4PTH, 0), COP_MOVE(SPR4PTL, 0),
	COP_MOVE(SPR5PTH, 0), COP_MOVE(SPR5PTL, 0),
	COP_MOVE(SPR6PTH, 0), COP_MOVE(SPR6PTL, 0),
	COP_MOVE(SPR7PTH, 0), COP_MOVE(SPR7PTL, 0),

	// COP_MOVE(DDFSTRT, DDFSTRT_VALUE),
	// COP_MOVE(DDFSTOP, DDFSTOP_VALUE),
	// COP_MOVE(DIWSTRT, DIWSTRT_VALUE),
	// COP_MOVE(DIWSTOP, DIWSTOP_VALUE_PAL),
	// COP_MOVE(BPLCON0, BPLCON0_VALUE),
	// COP_MOVE(BPLCON2, BPLCON2_VALUE),
	// COP_MOVE(BPL1MOD, 0),
	// COP_MOVE(BPL2MOD, 0),

	// set up the display colors
	// COP_MOVE(COLOR00, 0x000), COP_MOVE(COLOR01, 0x000),
	// COP_MOVE(COLOR02, 0x000), COP_MOVE(COLOR03, 0x000),
	// COP_MOVE(COLOR04, 0x000), COP_MOVE(COLOR05, 0x000),
	// COP_MOVE(COLOR06, 0x000), COP_MOVE(COLOR07, 0x000),
	// COP_MOVE(COLOR08, 0x000), COP_MOVE(COLOR09, 0x000),
	// COP_MOVE(COLOR10, 0x000), COP_MOVE(COLOR11, 0x000),
	// COP_MOVE(COLOR12, 0x000), COP_MOVE(COLOR13, 0x000),
	// COP_MOVE(COLOR14, 0x000), COP_MOVE(COLOR15, 0x000),
	// COP_MOVE(COLOR16, 0x000), COP_MOVE(COLOR17, 0x000),
	// COP_MOVE(COLOR18, 0x000), COP_MOVE(COLOR19, 0x000),
	// COP_MOVE(COLOR20, 0x000), COP_MOVE(COLOR21, 0x000),
	// COP_MOVE(COLOR22, 0x000), COP_MOVE(COLOR23, 0x000),
	// COP_MOVE(COLOR24, 0x000), COP_MOVE(COLOR25, 0x000),
	// COP_MOVE(COLOR26, 0x000), COP_MOVE(COLOR27, 0x000),
	// COP_MOVE(COLOR28, 0x000), COP_MOVE(COLOR29, 0x000),
	// COP_MOVE(COLOR30, 0x000), COP_MOVE(COLOR31, 0x000),

	// COP_MOVE(BPL1PTH, 0), COP_MOVE(BPL1PTL, 0),
	// COP_MOVE(BPL2PTH, 0), COP_MOVE(BPL2PTL, 0),
	// COP_MOVE(BPL3PTH, 0), COP_MOVE(BPL3PTL, 0),

	// Sprite color register mapping:
	// Sprite 0 & 1 use: COLOR16(transparent), COLOR17, COLOR18, COLOR19
	// Sprite 2 & 3 use: COLOR20(transparent), COLOR21, COLOR22, COLOR23
	// Sprite 4 & 5 use: COLOR24(transparent), COLOR25, COLOR26, COLOR27
	// Sprite 6 & 7 use: COLOR28(transparent), COLOR29, COLOR30, COLOR31
	// Each sprite has 2 bitplanes = 4 colors (00=transparent, 01, 10, 11)

	// Set colors for sprite 0 (nemo)
	// COP_MOVE(COLOR17, nemo_palette[1]),
	// COP_MOVE(COLOR18, nemo_palette[2]),
	// COP_MOVE(COLOR19, nemo_palette[3]),

	// Set colors for sprite 2 (nemo2) - without these, sprite 2 uses undefined colors
	// COP_MOVE(COLOR21, nemo_palette[1]),
	// COP_MOVE(COLOR22, nemo_palette[2]),
	// COP_MOVE(COLOR23, nemo_palette[3]),

	COP_MOVE(COLOR00, colorRed),
	0x7c07, 0xfffe, // wait for 1/3 (0x07, 0x7c)
	COP_MOVE(COLOR00, colorWhite),
	0xda07, 0xfffe, // wait for 2/3 (0x07, 0xda)
	COP_MOVE(COLOR00, colorBlue),

	// change background color so it's not so plain
	// 0x5c07, 0xfffe,
	// COP_MOVE(COLOR00, 0x237),
	// 0x9c07, 0xfffe,
	// COP_MOVE(COLOR00, 0x236),
	// 0xda07, 0xfffe,
	// COP_MOVE(COLOR00, 0x235),

	// COP_WAIT_END,
	COP_WAIT_END};

static UWORD __chip nemo_data[] = {
	0x0008, 0x0000,
	0x0300, 0x0000,
	0x1f80, 0x1fe0,
	0x6f30, 0x7ff0,
	0xec78, 0xdff8,
	0x6e78, 0x7dfc,
	0x1ef7, 0x1bfe,
	0x0ee7, 0x07fe,
	0x0466, 0x0004,
	0x0000, 0x0000};

static UWORD __chip nemo_data2[] = {
	0x0008, 0x0000,
	0x0300, 0x0000,
	0x1f80, 0x1fe0,
	0x6f30, 0x7ff0,
	0xec78, 0xdff8,
	0x6e78, 0x7dfc,
	0x1ef7, 0x1bfe,
	0x0ee7, 0x07fe,
	0x0466, 0x0004,
	0x0000, 0x0000};

static UWORD __chip nemo_data3[] = {
	0x0008, 0x0000,
	0x0300, 0x0000,
	0x1f80, 0x1fe0,
	0x6f30, 0x7ff0,
	0xec78, 0xdff8,
	0x6e78, 0x7dfc,
	0x1ef7, 0x1bfe,
	0x0ee7, 0x07fe,
	0x0466, 0x0004,
	0x0000, 0x0000};

// null sprite data for sprites that are supposed to be inactive
static UWORD __chip NULL_SPRITE_DATA[] = {
	0x0000, 0x0000,
	0x0000, 0x0000};

// Format a string with %d placeholder replaced by integer value
void formatString(char *output, const char *format, int value)
{
	int outIdx = 0;
	int fmtIdx = 0;

	// Copy format string until we find %d
	while (format[fmtIdx] != '\0')
	{
		if (format[fmtIdx] == '%' && format[fmtIdx + 1] == 'd')
		{
			// Convert integer to string
			char numBuf[12];
			int numIdx = 0;

			if (value == 0)
			{
				numBuf[numIdx++] = '0';
			}
			else
			{
				int temp = value;
				int digits = 0;
				int isNegative = 0;

				if (temp < 0)
				{
					isNegative = 1;
					temp = -temp;
				}

				while (temp > 0)
				{
					temp /= 10;
					digits++;
				}

				if (isNegative)
				{
					numBuf[0] = '-';
					numIdx = 1;
					digits++;
				}

				temp = value < 0 ? -value : value;
				for (int i = digits - 1; i >= (isNegative ? 1 : 0); i--)
				{
					numBuf[i] = (temp % 10) + '0';
					temp /= 10;
				}
				numIdx = digits;
			}

			// Copy number to output
			for (int i = 0; i < numIdx; i++)
			{
				output[outIdx++] = numBuf[i];
			}

			// Skip %d in format string
			fmtIdx += 2;
		}
		else
		{
			output[outIdx++] = format[fmtIdx++];
		}
	}

	output[outIdx] = '\0';
}

static void set_sprite_pos(UWORD *sprite_data, UWORD hstart, UWORD vstart, UWORD vstop)
{
	sprite_data[0] = ((vstart & 0xff) << 8) | ((hstart >> 1) & 0xff);
	// vstop + high bit of vstart + low bit of hstart
	sprite_data[1] = ((vstop & 0xff) << 8) |	// vstop 8 low bits
					 ((vstart >> 8) & 1) << 2 | // vstart high bit
					 ((vstop >> 8) & 1) << 1 |	// vstop high bit
					 (hstart & 1) |				// hstart low bit
					 sprite_data[1] & 0x80;		// preserve attach bit
}

static APTR GetVBR(void)
{
	APTR vbr = 0;
	UWORD getvbr[] = {0x4e7a, 0x0801, 0x4e73}; // MOVEC.L VBR,D0 RTE

	if (SysBase->AttnFlags & AFF_68010)
		vbr = (APTR)Supervisor((ULONG (*)())getvbr);

	return vbr;
}

void SetInterruptHandler(APTR interrupt)
{
	*(volatile APTR *)(((UBYTE *)VBR) + 0x6c) = interrupt;
}

APTR GetInterruptHandler()
{
	return *(volatile APTR *)(((UBYTE *)VBR) + 0x6c);
}

// vblank begins at vpos 312 hpos 1 and ends at vpos 25 hpos 1
// vsync begins at line 2 hpos 132 and ends at vpos 5 hpos 18
void WaitVbl()
{
	debug_start_idle();
	while (1)
	{
		volatile ULONG vpos = *(volatile ULONG *)0xDFF004;
		vpos &= 0x1ff00;
		if (vpos != (311 << 8))
			break;
	}
	while (1)
	{
		volatile ULONG vpos = *(volatile ULONG *)0xDFF004;
		vpos &= 0x1ff00;
		if (vpos == (311 << 8))
			break;
	}
	debug_stop_idle();
}

void WaitLine(USHORT line)
{
	while (1)
	{
		volatile ULONG vpos = *(volatile ULONG *)0xDFF004;
		if (((vpos >> 8) & 511) == line)
			break;
	}
}

__attribute__((always_inline)) inline void WaitBlt()
{
	UWORD tst = *(volatile UWORD *)&custom->dmaconr; // for compatiblity a1000
	(void)tst;
	while (*(volatile UWORD *)&custom->dmaconr & (1 << 14))
	{
	} // blitter busy wait
}

void TakeSystem()
{
	Forbid();
	// Save current interrupts and DMA settings so we can restore them upon exit.
	SystemADKCON = custom->adkconr;
	SystemInts = custom->intenar;
	SystemDMA = custom->dmaconr;
	ActiView = GfxBase->ActiView; // store current view

	LoadView(0);
	WaitTOF();
	WaitTOF();

	WaitVbl();
	WaitVbl();

	OwnBlitter();
	WaitBlit();
	Disable();

	custom->intena = 0x7fff; // disable all interrupts
	custom->intreq = 0x7fff; // Clear any interrupts that were pending

	custom->dmacon = 0x7fff; // Clear all DMA channels

	// set all colors black
	for (int a = 0; a < 32; a++)
		custom->color[a] = 0;

	WaitVbl();
	WaitVbl();

	VBR = GetVBR();
	SystemIrq = GetInterruptHandler(); // store interrupt register
}

void FreeSystem()
{
	WaitVbl();
	WaitBlit();
	custom->intena = 0x7fff; // disable all interrupts
	custom->intreq = 0x7fff; // Clear any interrupts that were pending
	custom->dmacon = 0x7fff; // Clear all DMA channels

	// restore interrupts
	SetInterruptHandler(SystemIrq);

	/*Restore system copper list(s). */
	custom->cop1lc = (ULONG)GfxBase->copinit;
	custom->cop2lc = (ULONG)GfxBase->LOFlist;
	custom->copjmp1 = 0x7fff; // start coppper

	/*Restore all interrupts and DMA settings. */
	custom->intena = SystemInts | 0x8000;
	custom->dmacon = SystemDMA | 0x8000;
	custom->adkcon = SystemADKCON | 0x8000;

	WaitBlit();
	DisownBlitter();
	Enable();

	LoadView(ActiView);
	WaitTOF();
	WaitTOF();

	Permit();
}

__attribute__((always_inline)) inline short MouseLeft() { return !((*(volatile UBYTE *)0xbfe001) & 64); }
__attribute__((always_inline)) inline short MouseRight() { return !((*(volatile UWORD *)0xdff016) & (1 << 10)); }

// DEMO - INCBIN
volatile short frameCounter = 0;
INCBIN(colors, "image.pal")
INCBIN_CHIP(image, "image.bpl") // load image into chipmem so we can use it without copying
INCBIN_CHIP(bob, "bob.bpl")

// put copperlist into chip mem so we can use it without copying
// const UWORD copper2[] __attribute__((section(".MEMF_CHIP"))) = {
static UWORD __chip copper2[] = {
	offsetof(struct Custom, color[0]), 0x0000,
	0x4101, 0xff00, offsetof(struct Custom, color[0]), 0x0111, // line 0x41
	0x4201, 0xff00, offsetof(struct Custom, color[0]), 0x0222, // line 0x42
	0x4301, 0xff00, offsetof(struct Custom, color[0]), 0x0333, // line 0x43
	0x4401, 0xff00, offsetof(struct Custom, color[0]), 0x0444, // line 0x44
	0x4501, 0xff00, offsetof(struct Custom, color[0]), 0x0555, // line 0x45
	0x4601, 0xff00, offsetof(struct Custom, color[0]), 0x0666, // line 0x46
	0x4701, 0xff00, offsetof(struct Custom, color[0]), 0x0777, // line 0x47
	0x4801, 0xff00, offsetof(struct Custom, color[0]), 0x0888, // line 0x48
	0x4901, 0xff00, offsetof(struct Custom, color[0]), 0x0999, // line 0x49
	0x4a01, 0xff00, offsetof(struct Custom, color[0]), 0x0aaa, // line 0x4a
	0x4b01, 0xff00, offsetof(struct Custom, color[0]), 0x0bbb, // line 0x4b
	0x4c01, 0xff00, offsetof(struct Custom, color[0]), 0x0ccc, // line 0x4c
	0x4d01, 0xff00, offsetof(struct Custom, color[0]), 0x0ddd, // line 0x4d
	0x4e01, 0xff00, offsetof(struct Custom, color[0]), 0x0eee, // line 0x4e
	0x4f01, 0xff00, offsetof(struct Custom, color[0]), 0x0fff, // line 0x4e
	0xffff, 0xfffe											   // end copper list
};

void *doynaxdepack(const void *input, void *output)
{ // returns end of output data, input needs to be 16-bit aligned!
	register volatile const void *_a0 ASM("a0") = input;
	register volatile void *_a1 ASM("a1") = output;
	__asm volatile(
		"movem.l %%d0-%%d7/%%a2-%%a6,-(%%sp)\n"
		"jsr _doynaxdepack_vasm\n"
		"movem.l (%%sp)+,%%d0-%%d7/%%a2-%%a6"
		: "+rf"(_a0), "+rf"(_a1)
		:
		: "cc", "memory");
	return (void *)_a1;
}

#ifdef MUSIC
// Demo - Module Player - ThePlayer 6.1a: https://www.pouet.net/prod.php?which=19922
// The Player® 6.1A: Copyright © 1992-95 Jarno Paananen
// P61.testmod - Module by Skylord/Sector 7
INCBIN(player, "player610.6.no_cia.bin")
INCBIN_CHIP(module, "testmod.p61")

int p61Init(const void *module)
{ // returns 0 if success, non-zero otherwise
	register volatile const void *_a0 ASM("a0") = module;
	register volatile const void *_a1 ASM("a1") = NULL;
	register volatile const void *_a2 ASM("a2") = NULL;
	register volatile const void *_a3 ASM("a3") = player;
	register int _d0 ASM("d0"); // return value
	__asm volatile(
		"movem.l %%d1-%%d7/%%a4-%%a6,-(%%sp)\n"
		"jsr 0(%%a3)\n"
		"movem.l (%%sp)+,%%d1-%%d7/%%a4-%%a6"
		: "=r"(_d0), "+rf"(_a0), "+rf"(_a1), "+rf"(_a2), "+rf"(_a3)
		:
		: "cc", "memory");
	return _d0;
}

void p61Music()
{
	register volatile const void *_a3 ASM("a3") = player;
	register volatile const void *_a6 ASM("a6") = (void *)0xdff000;
	__asm volatile(
		"movem.l %%d0-%%d7/%%a0-%%a2/%%a4-%%a5,-(%%sp)\n"
		"jsr 4(%%a3)\n"
		"movem.l (%%sp)+,%%d0-%%d7/%%a0-%%a2/%%a4-%%a5"
		: "+rf"(_a3), "+rf"(_a6)
		:
		: "cc", "memory");
}

void p61End()
{
	register volatile const void *_a3 ASM("a3") = player;
	register volatile const void *_a6 ASM("a6") = (void *)0xdff000;
	__asm volatile(
		"movem.l %%d0-%%d1/%%a0-%%a1,-(%%sp)\n"
		"jsr 8(%%a3)\n"
		"movem.l (%%sp)+,%%d0-%%d1/%%a0-%%a1"
		: "+rf"(_a3), "+rf"(_a6)
		:
		: "cc", "memory");
}
#endif // MUSIC

__attribute__((always_inline)) inline USHORT *copSetPlanes(UBYTE bplPtrStart, USHORT *copListEnd, const UBYTE **planes, int numPlanes)
{
	for (USHORT i = 0; i < numPlanes; i++)
	{
		ULONG addr = (ULONG)planes[i];
		*copListEnd++ = offsetof(struct Custom, bplpt[0]) + (i + bplPtrStart) * sizeof(APTR);
		*copListEnd++ = (UWORD)(addr >> 16);
		*copListEnd++ = offsetof(struct Custom, bplpt[0]) + (i + bplPtrStart) * sizeof(APTR) + 2;
		*copListEnd++ = (UWORD)addr;
	}
	return copListEnd;
}

__attribute__((always_inline)) inline USHORT *copWaitXY(USHORT *copListEnd, USHORT x, USHORT i)
{
	*copListEnd++ = (i << 8) | (x << 1) | 1; // bit 1 means wait. waits for vertical position x<<8, first raster stop position outside the left
	*copListEnd++ = 0xfffe;
	return copListEnd;
}

__attribute__((always_inline)) inline USHORT *copWaitY(USHORT *copListEnd, USHORT i)
{
	*copListEnd++ = (i << 8) | 4 | 1; // bit 1 means wait. waits for vertical position x<<8, first raster stop position outside the left
	*copListEnd++ = 0xfffe;
	return copListEnd;
}

__attribute__((always_inline)) inline USHORT *copSetColor(USHORT *copListCurrent, USHORT index, USHORT color)
{
	*copListCurrent++ = offsetof(struct Custom, color) + sizeof(UWORD) * index;
	*copListCurrent++ = color;
	return copListCurrent;
}

UWORD *scroll = NULL;

static __attribute__((interrupt)) void interruptHandler()
{
	custom->intreq = (1 << INTB_VERTB);
	custom->intreq = (1 << INTB_VERTB); // reset vbl req. twice for a4000 bug.

	// modify scrolling in copper list
	if (scroll)
	{
	}

#ifdef MUSIC
	// DEMO - ThePlayer
	p61Music();
#endif
	// DEMO - increment frameCounter
	frameCounter++;
}

#ifdef __cplusplus
class TestClass
{
public:
	TestClass(int y)
	{
		static int x = 7;
		i = y + x;
	}
	~TestClass()
	{
		KPrintF("~TestClass()");
	}

	int i;
};

TestClass staticClass(4);
#endif

// set up a 320x256 lowres display
__attribute__((always_inline)) inline USHORT *screenScanDefault(USHORT *copListEnd)
{
	const USHORT x = 129;
	const USHORT width = 320;
	const USHORT height = 256;
	const USHORT y = 44;
	const USHORT RES = 8; // 8=lowres,4=hires
	USHORT xstop = x + width;
	USHORT ystop = y + height;
	USHORT fw = (x >> 1) - RES;

	*copListEnd++ = offsetof(struct Custom, ddfstrt);
	*copListEnd++ = fw;
	*copListEnd++ = offsetof(struct Custom, ddfstop);
	*copListEnd++ = fw + (((width >> 4) - 1) << 3);
	*copListEnd++ = offsetof(struct Custom, diwstrt);
	*copListEnd++ = x + (y << 8);
	*copListEnd++ = offsetof(struct Custom, diwstop);
	*copListEnd++ = (xstop - 256) + ((ystop - 256) << 8);
	return copListEnd;
}

static void Wait10() { WaitLine(0x10); }
static void Wait11() { WaitLine(0x11); }
static void Wait12() { WaitLine(0x12); }
static void Wait13() { WaitLine(0x13); }

int main()
{
	SysBase = *((struct ExecBase **)4UL);
	custom = (struct Custom *)0xdff000;

	// We will use the graphics library only to locate and restore the system copper list once we are through.
	GfxBase = (struct GfxBase *)OpenLibrary((CONST_STRPTR) "graphics.library", 0);
	if (!GfxBase)
		Exit(0);

	// used for printing
	DOSBase = (struct DosLibrary *)OpenLibrary((CONST_STRPTR) "dos.library", 0);
	if (!DOSBase)
		Exit(0);

#ifdef __cplusplus
	KPrintF("Hello debugger from Amiga: %ld!\n", staticClass.i);
#else
	KPrintF("Hello debugger from Amiga!\n");
#endif
	Write(Output(), (APTR) "Hello console!\n", 15);
	Delay(50);

	warpmode(1);
	// TODO: precalc stuff here
#ifdef MUSIC
	if (p61Init(module) != 0)
		KPrintF("p61Init failed!\n");
#endif
	warpmode(0);

	TakeSystem();
	WaitVbl();

	char *test = (char *)AllocMem(2502, MEMF_ANY);
	memset(test, 0xcd, 2502);
	memclr(test + 2, 2502 - 4);
	FreeMem(test, 2502);

	USHORT *copper1 = (USHORT *)AllocMem(1024, MEMF_CHIP);
	USHORT *copPtr = copper1;

	// register graphics resources with WinUAE for nicer gfx debugger experience
	debug_register_bitmap(image, "image.bpl", 320, 256, 5, debug_resource_bitmap_interleaved);
	debug_register_bitmap(bob, "bob.bpl", 32, 96, 5, debug_resource_bitmap_interleaved | debug_resource_bitmap_masked);
	debug_register_palette(colors, "image.pal", 32, 0);
	debug_register_copperlist(copper1, "copper1", 1024, 0);
	debug_register_copperlist(copper2, "copper2", sizeof(copper2), 0);
	debug_register_copperlist(coplist, "coplist", sizeof(coplist), 0);

	copPtr = screenScanDefault(copPtr);
	// enable bitplanes
	*copPtr++ = offsetof(struct Custom, bplcon0);
	*copPtr++ = (0 << 10) /*dual pf*/ | (1 << 9) /*color*/ | ((5) << 12) /*num bitplanes*/;
	*copPtr++ = offsetof(struct Custom, bplcon1); // scrolling
	scroll = copPtr;
	*copPtr++ = 0;
	*copPtr++ = offsetof(struct Custom, bplcon2); // playfield priority
	*copPtr++ = 0x0024;							  // Sprites in front of playfield (including blitted bob)
	// *copPtr++ = 0x0040;						  // Sprites behind playfield (sprite goes behind blitted bob)

	const USHORT lineSize = 320 / 8;

	// set bitplane modulo
	*copPtr++ = offsetof(struct Custom, bpl1mod); // odd planes   1,3,5
	*copPtr++ = 4 * lineSize;
	*copPtr++ = offsetof(struct Custom, bpl2mod); // even  planes 2,4
	*copPtr++ = 4 * lineSize;

	// set bitplane pointers
	const UBYTE *planes[5];
	for (int a = 0; a < 5; a++)
		planes[a] = (UBYTE *)image + lineSize * a;
	copPtr = copSetPlanes(0, copPtr, planes, 5);

	// set colors
	for (int a = 0; a < 32; a++)
		copPtr = copSetColor(copPtr, a, ((USHORT *)colors)[a]);

	// jump to copper2
	*copPtr++ = offsetof(struct Custom, copjmp2);
	*copPtr++ = 0x7fff;

	// point sprites 0-7 to nothing
	for (int i = 0; i < 8; i++)
	{
		coplist[COPLIST_IDX_SPR0_PTH_VALUE + i * 4] = (((ULONG)NULL_SPRITE_DATA) >> 16) & 0xffff;
		coplist[COPLIST_IDX_SPR0_PTH_VALUE + i * 4 + 2] = ((ULONG)NULL_SPRITE_DATA) & 0xffff;
	}

	// Set SPRITE DATA START
	// now point sprite 0 to the nemo data
	coplist[COPLIST_IDX_SPR0_PTH_VALUE] = (((ULONG)nemo_data) >> 16) & 0xffff;
	coplist[COPLIST_IDX_SPR0_PTH_VALUE + 2] = ((ULONG)nemo_data) & 0xffff;

	// now point sprite 1 to the nemo_data3
	coplist[COPLIST_IDX_SPR0_PTH_VALUE + 1 * 4] = (((ULONG)nemo_data2) >> 16) & 0xffff;
	coplist[COPLIST_IDX_SPR0_PTH_VALUE + 1 * 4 + 2] = ((ULONG)nemo_data3) & 0xffff;

	// now point sprite 2 to the nemo_data2
	coplist[COPLIST_IDX_SPR0_PTH_VALUE + 2 * 4] = (((ULONG)nemo_data2) >> 16) & 0xffff;
	coplist[COPLIST_IDX_SPR0_PTH_VALUE + 2 * 4 + 2] = ((ULONG)nemo_data2) & 0xffff;

	// set sprite color
	// for (int i = 1; i < 4; i++)
	// {
	// 	coplist[COPLIST_IDX_COLOR00_VALUE + ((16 + i) << 1)] = nemo_palette[i];
	// }

	// and set the sprite positions
	UWORD nemo_x = 180, nemo_y = 160, nemo_height = 8;
	set_sprite_pos(nemo_data, nemo_x, nemo_y, nemo_y + nemo_height);

	UWORD nemo2_x = 180, nemo2_y = 180;
	set_sprite_pos(nemo_data2, nemo2_x, nemo2_y, nemo2_y + nemo_height);

	UWORD nemo3_x = 180, nemo3_y = 200;
	set_sprite_pos(nemo_data3, nemo3_x, nemo3_y, nemo3_y + nemo_height);
	// SET SPRITE DATA END

	custom->cop1lc = (ULONG)copper1;
	// custom->cop2lc = (ULONG)copper2;
	custom->cop2lc = (ULONG)coplist;

	custom->dmacon = DMAF_BLITTER; // disable blitter dma for copjmp bug
	custom->copjmp1 = 0x7fff;	   // start coppper
	custom->dmacon = DMAF_SETCLR | DMAF_MASTER | DMAF_RASTER | DMAF_COPPER | DMAF_BLITTER | DMAF_SPRITE;

	// DEMO
	SetInterruptHandler((APTR)interruptHandler);
	custom->intena = INTF_SETCLR | INTF_INTEN | INTF_VERTB;
#ifdef MUSIC
	custom->intena = INTF_SETCLR | INTF_EXTER; // ThePlayer needs INTF_EXTER
#endif

	custom->intreq = (1 << INTB_VERTB); // reset vbl req
	int f3 = 1;

	while (!MouseLeft())
	{
		Wait10();
		int f = frameCounter & 255;

		// clear
		WaitBlit();
		custom->bltcon0 = A_TO_D | DEST;
		custom->bltcon1 = 0;
		custom->bltadat = 0;
		custom->bltdpt = (UBYTE *)image + 320 / 8 * 200 * 5;
		custom->bltdmod = 0;
		custom->bltafwm = custom->bltalwm = 0xffff;
		custom->bltsize = ((56 * 5) << HSIZEBITS) | (320 / 16);

		// blit
		for (short i = 0; i < 16; i++)
		{
		}

		// WinUAE debug overlay test
		// debug_clear();
		// debug_filled_rect(f + 100, 200 * 2, f + 400, 220 * 2, 0x0000ff00); // 0x00RRGGBB
		// debug_rect(f + 90, 190 * 2, f + 400, 220 * 2, 0x000000ff);		   // 0x00RRGGBB
		// debug_text(f + 130, 209 * 2, "This is a WinUAE debug overlay", 0x00ff00ff);

		int f2 = f % 2;
		int f4 = f * 2;
		if (f4 > 200)
		{
			f4 = 1;
		}

		if (f2 == 0)
		{
			set_sprite_pos(nemo_data, nemo_x + f3, nemo_y, nemo_y + nemo_height);
			f3 += 1;
			if (f3 > 200)
			{
				f3 = 1;
			}
		}

		set_sprite_pos(nemo_data2, nemo2_x + f, nemo2_y, nemo2_y + nemo_height);
		set_sprite_pos(nemo_data3, nemo3_x + f4, nemo3_y, nemo3_y + nemo_height);
	}

#ifdef MUSIC
	p61End();
#endif

	// END
	FreeSystem();

	CloseLibrary((struct Library *)DOSBase);
	CloseLibrary((struct Library *)GfxBase);
}
