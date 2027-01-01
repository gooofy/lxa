/*
 * Test: graphics/area_fill
 * Tests AreaMove(), AreaDraw(), and AreaEnd() functions
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <inline/dos.h>

extern struct DosLibrary *DOSBase;
extern struct ExecBase *SysBase;
extern struct GfxBase *GfxBase;

#define AREA_MAX_VECTORS 100

static void print(const char *s)
{
    BPTR out = Output();
    LONG len = 0;
    const char *p = s;
    while (*p++) len++;
    Write(out, (CONST APTR)s, len);
}

static void print_num(LONG n)
{
    char buf[16];
    char *p = buf + 15;
    BOOL neg = FALSE;
    *p = '\0';
    if (n < 0)
    {
        neg = TRUE;
        n = -n;
    }
    do
    {
        *(--p) = '0' + (n % 10);
        n /= 10;
    } while (n > 0);
    if (neg) *(--p) = '-';
    print(p);
}

static int errors = 0;

static void fail(const char *s)
{
    errors++;
    print(s);
}

/* Helper to check if a pixel is set (non-zero) */
static BOOL is_pixel_set(struct RastPort *rp, LONG x, LONG y)
{
    ULONG pen = ReadPixel(rp, x, y);

    if (pen == (ULONG)-1)
        fail("  FAIL: ReadPixel found no pixel\n");
    return (pen != 0);
}

int main(void)
{
    struct RastPort *rp;
    struct BitMap *bm;
    struct AreaInfo *areainfo;
    struct TmpRas *tmpras;
    WORD *areabuffer;
    BYTE *raster;
    LONG result;
    
    print("Testing AreaMove, AreaDraw, and AreaEnd...\n\n");
    
    /* Create bitmap and rastport */
    bm = AllocBitMap(100, 100, 1, BMF_CLEAR, NULL);
    if (!bm) {
        print("ERROR: Could not allocate bitmap\n");
        return 1;
    }
    
    rp = (struct RastPort *)AllocMem(sizeof(struct RastPort), MEMF_CLEAR);
    if (!rp) {
        print("ERROR: Could not allocate rastport\n");
        FreeBitMap(bm);
        return 1;
    }
    
    InitRastPort(rp);
    rp->BitMap = bm;
    
    /* Allocate AreaInfo and buffer */
    areainfo = (struct AreaInfo *)AllocMem(sizeof(struct AreaInfo), MEMF_CLEAR);
    if (!areainfo) {
        print("ERROR: Could not allocate AreaInfo\n");
        FreeMem(rp, sizeof(struct RastPort));
        FreeBitMap(bm);
        return 1;
    }
    
    areabuffer = (WORD *)AllocMem(AREA_MAX_VECTORS * 5 * sizeof(WORD), MEMF_CLEAR);
    if (!areabuffer) {
        print("ERROR: Could not allocate area buffer\n");
        FreeMem(areainfo, sizeof(struct AreaInfo));
        FreeMem(rp, sizeof(struct RastPort));
        FreeBitMap(bm);
        return 1;
    }
    
    /* Allocate TmpRas */
    tmpras = (struct TmpRas *)AllocMem(sizeof(struct TmpRas), MEMF_CLEAR);
    if (!tmpras) {
        print("ERROR: Could not allocate TmpRas\n");
        FreeMem(areabuffer, AREA_MAX_VECTORS * 5 * sizeof(WORD));
        FreeMem(areainfo, sizeof(struct AreaInfo));
        FreeMem(rp, sizeof(struct RastPort));
        FreeBitMap(bm);
        return 1;
    }
    
    /* Allocate raster buffer for TmpRas */
    raster = (BYTE *)AllocMem(RASSIZE(100, 100), MEMF_CHIP);
    if (!raster) {
        print("ERROR: Could not allocate raster buffer\n");
        FreeMem(tmpras, sizeof(struct TmpRas));
        FreeMem(areabuffer, AREA_MAX_VECTORS * 5 * sizeof(WORD));
        FreeMem(areainfo, sizeof(struct AreaInfo));
        FreeMem(rp, sizeof(struct RastPort));
        FreeBitMap(bm);
        return 1;
    }
    
    InitTmpRas(tmpras, (PLANEPTR)raster, RASSIZE(100, 100));
    rp->TmpRas = tmpras;
    
    /* Initialize AreaInfo */
    InitArea(areainfo, areabuffer, AREA_MAX_VECTORS);
    rp->AreaInfo = areainfo;
    
    /* Set APen for drawing */
    SetAPen(rp, 1);
    
    print("OK: Resources allocated\n\n");
    
    /* Test 1: Simple triangle */
    print("Test 1: Draw a triangle with AreaMove/AreaDraw/AreaEnd...\n");
    {
        result = AreaMove(rp, 10, 10);
        if (result != 0) {
            fail("  FAIL: AreaMove returned error\n");
        } else {
            result = AreaDraw(rp, 40, 10);
            if (result != 0) {
                fail("  FAIL: AreaDraw 1 returned error\n");
            } else {
                result = AreaDraw(rp, 25, 30);
                if (result != 0) {
                    fail("  FAIL: AreaDraw 2 returned error\n");
                } else {
                    result = AreaEnd(rp);
                    if (result != 0) {
                        fail("  FAIL: AreaEnd returned error\n");
                    } else {
                        /* Check that outline pixels are drawn */
                        BOOL has_pixels = is_pixel_set(rp, 10, 10) ||
                                        is_pixel_set(rp, 40, 10) ||
                                        is_pixel_set(rp, 25, 30);
                        
                        if (has_pixels) {
                            print("  OK: Triangle outline drawn\n");
                        } else {
                            fail("  FAIL: No pixels detected\n");
                        }
                    }
                }
            }
        }
    }
    print("\n");
    
    /* Clear bitmap for next test */
    SetRast(rp, 0);
    
    /* Test 2: Check AreaInfo state after AreaEnd */
    print("Test 2: AreaInfo should be reset after AreaEnd...\n");
    {
        AreaMove(rp, 5, 5);
        AreaDraw(rp, 15, 5);
        AreaDraw(rp, 15, 15);
        AreaEnd(rp);
        
        /* AreaInfo should be reset */
        if (areainfo->Count == 0 &&
            areainfo->VctrPtr == areainfo->VctrTbl &&
            areainfo->FlagPtr == areainfo->FlagTbl) {
            print("  OK: AreaInfo reset correctly\n");
        } else {
            fail("  FAIL: AreaInfo not reset\n");
            print("    Count = ");
            print_num(areainfo->Count);
            print(" (expected 0)\n");
        }
    }
    print("\n");
    
    /* Test 3: Multiple AreaMove replaces previous move */
    print("Test 3: Multiple AreaMove should replace previous...\n");
    {
        AreaMove(rp, 10, 10);
        AreaMove(rp, 20, 20);  /* Should replace first move */
        
        if (areainfo->Count == 1) {
            print("  OK: Only one entry after two AreaMove calls\n");
        } else {
            fail("  FAIL: Count = ");
            print_num(areainfo->Count);
            print(" (expected 1)\n");
        }
        
        /* Clear for next test */
        AreaEnd(rp);
    }
    print("\n");
    
    /* Test 4: Drawing without AreaMove */
    print("Test 4: AreaDraw without AreaMove should work...\n");
    {
        result = AreaDraw(rp, 30, 30);
        if (result == 0 && areainfo->Count == 1) {
            print("  OK: AreaDraw without AreaMove succeeded\n");
        } else {
            fail("  FAIL: AreaDraw without AreaMove failed\n");
        }
        
        AreaEnd(rp);
    }
    print("\n");
    
    /* Test 5: Multiple polygons in sequence */
    print("Test 5: Draw two triangles in sequence...\n");
    {
        /* First triangle */
        AreaMove(rp, 50, 50);
        AreaDraw(rp, 60, 50);
        AreaDraw(rp, 55, 60);
        result = AreaEnd(rp);
        
        if (result != 0) {
            fail("  FAIL: First triangle failed\n");
        } else {
            /* Second triangle */
            AreaMove(rp, 70, 50);
            AreaDraw(rp, 80, 50);
            AreaDraw(rp, 75, 60);
            result = AreaEnd(rp);
            
            if (result != 0) {
                fail("  FAIL: Second triangle failed\n");
            } else {
                print("  OK: Two triangles drawn in sequence\n");
            }
        }
    }
    print("\n");
    
    /* Test 6: AreaEnd with no TmpRas should fail gracefully */
    print("Test 6: AreaEnd with no TmpRas...\n");
    {
        struct TmpRas *saved_tmpras = rp->TmpRas;
        rp->TmpRas = NULL;
        
        AreaMove(rp, 10, 10);
        AreaDraw(rp, 20, 10);
        result = AreaEnd(rp);
        
        if (result == 0) {
            print("  OK: AreaEnd handled missing TmpRas (returned ");
            print_num(result);
            print(")\n");
        } else {
            fail("  FAIL: Unexpected return value\n");
        }
        
        rp->TmpRas = saved_tmpras;
    }
    print("\n");
    
    /* Test 7: Rectangle fill verification */
    print("Test 7: Rectangle fill - interior pixels should be filled...\n");
    {
        SetRast(rp, 0);
        AreaMove(rp, 10, 70);
        AreaDraw(rp, 30, 70);
        AreaDraw(rp, 30, 90);
        AreaDraw(rp, 10, 90);
        result = AreaEnd(rp);
        
        if (result == 0) {
            /* Check interior pixels are filled */
            BOOL interior_ok = TRUE;
            LONG x, y;
            for (y = 72; y <= 88; y += 4)
            {
                for (x = 12; x <= 28; x += 4)
                {
                    if (!is_pixel_set(rp, x, y))
                    {
                        interior_ok = FALSE;
                    }
                }
            }
            if (interior_ok) {
                print("  OK: Rectangle interior is filled\n");
            } else {
                fail("  FAIL: Rectangle interior has unfilled pixels\n");
            }
            
            /* Check outside is not filled */
            if (!is_pixel_set(rp, 5, 80) && !is_pixel_set(rp, 35, 80)) {
                print("  OK: Outside rectangle is clear\n");
            } else {
                fail("  FAIL: Pixels outside rectangle are set\n");
            }
        } else {
            fail("  FAIL: Rectangle drawing failed\n");
        }
    }
    print("\n");
    
    /* Test 8: Triangle fill verification */
    print("Test 8: Triangle fill - interior pixels should be filled...\n");
    {
        SetRast(rp, 0);
        /* Wide triangle: (10,10) - (90,10) - (50,50) */
        AreaMove(rp, 10, 10);
        AreaDraw(rp, 90, 10);
        AreaDraw(rp, 50, 50);
        result = AreaEnd(rp);
        
        if (result == 0) {
            /* Check center of triangle is filled */
            if (is_pixel_set(rp, 50, 20)) {
                print("  OK: Triangle center is filled\n");
            } else {
                fail("  FAIL: Triangle center is not filled\n");
            }
            
            /* Check a point outside triangle is clear */
            if (!is_pixel_set(rp, 15, 45)) {
                print("  OK: Outside triangle is clear\n");
            } else {
                fail("  FAIL: Pixel outside triangle is set\n");
            }
        } else {
            fail("  FAIL: Triangle drawing failed\n");
        }
    }
    print("\n");

    /* Test 9: Even-odd fill rule for self-overlapping paths */
    print("Test 9: Even-odd fill should cancel a double-traced rectangle...\n");
    {
        SetRast(rp, 0);

        AreaMove(rp, 10, 10);
        AreaDraw(rp, 30, 10);
        AreaDraw(rp, 30, 30);
        AreaDraw(rp, 10, 30);
        AreaDraw(rp, 10, 10);
        AreaDraw(rp, 30, 10);
        AreaDraw(rp, 30, 30);
        AreaDraw(rp, 10, 30);
        result = AreaEnd(rp);

        if (result != 0) {
            fail("  FAIL: Double-traced rectangle drawing failed\n");
        } else if (is_pixel_set(rp, 20, 20)) {
            fail("  FAIL: Even-odd fill left the rectangle interior filled\n");
        } else if (!is_pixel_set(rp, 10, 20) || !is_pixel_set(rp, 30, 20)) {
            fail("  FAIL: Rectangle outline was not preserved\n");
        } else {
            print("  OK: Even-odd fill cancels the overlapped interior\n");
        }
    }
    print("\n");
    
    /* Cleanup */
    FreeMem(raster, RASSIZE(100, 100));
    FreeMem(tmpras, sizeof(struct TmpRas));
    FreeMem(areabuffer, AREA_MAX_VECTORS * 5 * sizeof(WORD));
    FreeMem(areainfo, sizeof(struct AreaInfo));
    FreeMem(rp, sizeof(struct RastPort));
    FreeBitMap(bm);
    
    if (errors) {
        print("FAIL: area_fill had errors\n");
        return 10;
    }
    print("PASS: area_fill all tests passed\n");
    return 0;
}
