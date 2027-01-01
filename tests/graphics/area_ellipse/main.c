/*
 * Test: graphics/area_ellipse
 * Tests AreaEllipse() function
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

#define AREA_MAX_VECTORS 500

#ifndef AreaCircle
#define AreaCircle(rp, cx, cy, r) AreaEllipse((rp), (cx), (cy), (r), (r))
#endif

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
    
    print("Testing AreaEllipse...\n\n");
    
    /* Create bitmap and rastport */
    bm = AllocBitMap(200, 200, 1, BMF_CLEAR, NULL);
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
    raster = (BYTE *)AllocMem(RASSIZE(200, 200), MEMF_CHIP);
    if (!raster) {
        print("ERROR: Could not allocate raster buffer\n");
        FreeMem(tmpras, sizeof(struct TmpRas));
        FreeMem(areabuffer, AREA_MAX_VECTORS * 5 * sizeof(WORD));
        FreeMem(areainfo, sizeof(struct AreaInfo));
        FreeMem(rp, sizeof(struct RastPort));
        FreeBitMap(bm);
        return 1;
    }
    
    InitTmpRas(tmpras, (PLANEPTR)raster, RASSIZE(200, 200));
    rp->TmpRas = tmpras;
    
    /* Initialize AreaInfo */
    InitArea(areainfo, areabuffer, AREA_MAX_VECTORS);
    rp->AreaInfo = areainfo;
    
    /* Set APen for drawing */
    SetAPen(rp, 1);
    
    print("OK: Resources allocated\n\n");
    
    /* Test 1: Simple circle using AreaEllipse */
    print("Test 1: Draw a circle with AreaEllipse...\n");
    {
        result = AreaEllipse(rp, 100, 100, 30, 30);
        if (result != 0) {
            fail("  FAIL: AreaEllipse returned error: ");
            print_num(result);
            print("\n");
        } else {
            result = AreaEnd(rp);
            if (result != 0) {
                fail("  FAIL: AreaEnd returned error: ");
                print_num(result);
                print("\n");
            } else {
                /* Check that some outline pixels are drawn */
                BOOL has_pixels = is_pixel_set(rp, 130, 100) ||  /* right */
                                is_pixel_set(rp, 70, 100) ||   /* left */
                                is_pixel_set(rp, 100, 70) ||   /* top */
                                is_pixel_set(rp, 100, 130);    /* bottom */
                
                if (has_pixels) {
                    print("  OK: Circle outline drawn\n");
                } else {
                    fail("  FAIL: No pixels detected\n");
                }
            }
        }
    }
    print("\n");
    
    /* Clear bitmap for next test */
    SetRast(rp, 0);
    
    /* Test 2: Ellipse (wider than tall) */
    print("Test 2: Draw an ellipse (horizontal)...\n");
    {
        result = AreaEllipse(rp, 100, 100, 50, 30);
        if (result != 0) {
            fail("  FAIL: AreaEllipse returned error\n");
        } else {
            result = AreaEnd(rp);
            if (result != 0) {
                fail("  FAIL: AreaEnd returned error\n");
            } else {
                /* Check horizontal extent is wider */
                BOOL has_wide = is_pixel_set(rp, 150, 100) ||   /* far right */
                              is_pixel_set(rp, 50, 100);        /* far left */
                
                if (has_wide) {
                    print("  OK: Horizontal ellipse drawn\n");
                } else {
                    fail("  FAIL: The ellipse does not reach its extent\n");
                }
            }
        }
    }
    print("\n");
    
    /* Clear bitmap for next test */
    SetRast(rp, 0);
    
    /* Test 3: Ellipse (taller than wide) */
    print("Test 3: Draw an ellipse (vertical)...\n");
    {
        result = AreaEllipse(rp, 100, 100, 30, 50);
        if (result != 0) {
            fail("  FAIL: AreaEllipse returned error\n");
        } else {
            result = AreaEnd(rp);
            if (result != 0) {
                fail("  FAIL: AreaEnd returned error\n");
            } else {
                /* Check vertical extent is taller */
                BOOL has_tall = is_pixel_set(rp, 100, 150) ||   /* far bottom */
                              is_pixel_set(rp, 100, 50);        /* far top */
                
                if (has_tall) {
                    print("  OK: Vertical ellipse drawn\n");
                } else {
                    fail("  FAIL: The ellipse does not reach its extent\n");
                }
            }
        }
    }
    print("\n");
    
    /* Clear bitmap for next test */
    SetRast(rp, 0);
    
    /* Test 4: Degenerate case - point (a=0, b=0) */
    print("Test 4: Degenerate case - point (a=0, b=0)...\n");
    {
        result = AreaEllipse(rp, 50, 50, 0, 0);
        if (result != 0) {
            fail("  FAIL: AreaEllipse returned error\n");
        } else {
            result = AreaEnd(rp);
            if (result == 0) {
                print("  OK: Degenerate point handled\n");
            } else {
                fail("  FAIL: AreaEnd returned error\n");
            }
        }
    }
    print("\n");
    
    /* Clear bitmap for next test */
    SetRast(rp, 0);
    
    /* Test 5: Small ellipse */
    print("Test 5: Small ellipse...\n");
    {
        result = AreaEllipse(rp, 50, 50, 5, 3);
        if (result != 0) {
            fail("  FAIL: AreaEllipse returned error\n");
        } else {
            result = AreaEnd(rp);
            if (result == 0) {
                print("  OK: Small ellipse drawn\n");
            } else {
                fail("  FAIL: AreaEnd returned error\n");
            }
        }
    }
    print("\n");
    
    /* Clear bitmap for next test */
    SetRast(rp, 0);
    
    /* Test 6: Multiple ellipses in sequence */
    print("Test 6: Draw two ellipses in sequence...\n");
    {
        /* First ellipse */
        result = AreaEllipse(rp, 50, 50, 20, 20);
        if (result != 0) {
            fail("  FAIL: First AreaEllipse failed\n");
        } else {
            result = AreaEnd(rp);
            if (result != 0) {
                fail("  FAIL: First AreaEnd failed\n");
            } else {
                /* Second ellipse */
                result = AreaEllipse(rp, 150, 150, 25, 15);
                if (result != 0) {
                    fail("  FAIL: Second AreaEllipse failed\n");
                } else {
                    result = AreaEnd(rp);
                    if (result != 0) {
                        fail("  FAIL: Second AreaEnd failed\n");
                    } else {
                        print("  OK: Two ellipses drawn in sequence\n");
                    }
                }
            }
        }
    }
    print("\n");
    
    /* Clear bitmap for next test */
    SetRast(rp, 0);
    
    /* Test 7: AreaEllipse with NULL RastPort should fail */
    print("Test 7: AreaEllipse with NULL RastPort...\n");
    {
        result = AreaEllipse(NULL, 100, 100, 20, 20);
        if (result == -1) {
            print("  OK: NULL RastPort rejected (returned -1)\n");
        } else {
            fail("  FAIL: Expected -1, got ");
            print_num(result);
            print("\n");
        }
    }
    print("\n");
    
    /* Test 8: AreaInfo state after AreaEllipse */
    print("Test 8: AreaInfo should contain vertices after AreaEllipse...\n");
    {
        result = AreaEllipse(rp, 100, 100, 30, 30);
        if (result != 0) {
            fail("  FAIL: AreaEllipse failed\n");
        } else {
            /* AreaInfo should contain some vertices */
            if (areainfo->Count > 0) {
                print("  OK: AreaInfo contains ");
                print_num(areainfo->Count);
                print(" vertices\n");
            } else {
                fail("  FAIL: AreaInfo has no vertices\n");
            }
            
            /* Clean up */
            AreaEnd(rp);
        }
    }
    print("\n");

    /* Test 9: AreaCircle shorthand should match AreaEllipse(r,r) */
    print("Test 9: AreaCircle shorthand should draw a circle...\n");
    {
        SetRast(rp, 0);
        result = AreaCircle(rp, 60, 60, 12);
        if (result != 0) {
            fail("  FAIL: AreaCircle returned error\n");
        } else if (areainfo->Count != 2) {
            fail("  FAIL: AreaCircle did not record the expected ellipse marker pair\n");
        } else {
            result = AreaEnd(rp);
            if (result != 0) {
                fail("  FAIL: AreaEnd after AreaCircle returned error\n");
            } else if (!is_pixel_set(rp, 72, 60) || !is_pixel_set(rp, 48, 60) ||
                       !is_pixel_set(rp, 60, 48) || !is_pixel_set(rp, 60, 72)) {
                fail("  FAIL: AreaCircle did not render the expected circle extents\n");
            } else {
                print("  OK: AreaCircle shorthand matches AreaEllipse(r,r)\n");
            }
        }
    }
    print("\n");
    
    /* Cleanup */
    FreeMem(raster, RASSIZE(200, 200));
    FreeMem(tmpras, sizeof(struct TmpRas));
    FreeMem(areabuffer, AREA_MAX_VECTORS * 5 * sizeof(WORD));
    FreeMem(areainfo, sizeof(struct AreaInfo));
    FreeMem(rp, sizeof(struct RastPort));
    FreeBitMap(bm);
    
    if (errors) {
        print("FAIL: area_ellipse had errors\n");
        return 10;
    }
    print("PASS: area_ellipse all tests passed\n");
    return 0;
}
