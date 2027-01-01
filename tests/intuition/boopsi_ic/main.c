/*
 * boopsi_ic/main.c - BOOPSI Inter-Object Communication Tests
 *
 * Tests:
 *   1. propgclass creation with PGA_Top/PGA_Visible/PGA_Total tags
 *   2. strgclass creation with STRINGA_LongVal/STRINGA_MaxChars tags
 *   3. GetAttr() verification for propgclass attributes
 *   4. GetAttr() verification for strgclass attributes
 *   5. ICA_TARGET / ICA_MAP setup and SetGadgetAttrs
 *   6. icclass creation and disposal
 *   7. modelclass creation and disposal
 *   8. A slider and a number that pass their value on in a ring, one way through an icclass object
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <utility/tagitem.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/icclass.h>

#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>

#include <stdio.h>
#include <string.h>

struct Library *IntuitionBase;

static int test_count = 0;
static int pass_count = 0;
static int fail_count = 0;

#define TEST_START(name) \
    do { test_count++; printf("--- Test %d: %s\n", test_count, name); } while(0)

#define TEST_PASS(msg) \
    do { pass_count++; printf("PASS: %s\n", msg); } while(0)

#define TEST_FAIL(msg) \
    do { fail_count++; printf("FAIL: %s\n", msg); } while(0)

#define TEST_CHECK(cond, pass_msg, fail_msg) \
    do { if (cond) { TEST_PASS(pass_msg); } else { TEST_FAIL(fail_msg); } } while(0)

static void test_propgclass_creation(void)
{
    Object *prop;
    ULONG val = 0;

    TEST_START("propgclass creation with PGA tags");

    prop = NewObject(NULL, (CONST_STRPTR)"propgclass",
        GA_Left,     10,
        GA_Top,      20,
        GA_Width,    15,
        GA_Height,   80,
        GA_ID,       1,
        PGA_Total,   100,
        PGA_Top,     25,
        PGA_Visible, 10,
        PGA_NewLook, TRUE,
        TAG_END);

    TEST_CHECK(prop != NULL, "propgclass object created", "propgclass creation failed");
    if (!prop) return;

    /* Verify PGA_Top */
    if (GetAttr(PGA_Top, prop, &val))
    {
        printf("  PGA_Top = %lu (expected 25)\n", val);
        TEST_CHECK(val == 25, "PGA_Top correct", "PGA_Top incorrect");
    }
    else
    {
        TEST_FAIL("GetAttr(PGA_Top) failed");
    }

    /* AmigaOS 3.1 reference: propgclass OM_GET supports PGA_Top (and
     * PGA_Freedom) but not PGA_Visible, PGA_Total or the GA_* attributes */
    TEST_CHECK(!GetAttr(PGA_Visible, prop, &val), "GetAttr(PGA_Visible) not supported",
               "GetAttr(PGA_Visible) unexpectedly supported");
    TEST_CHECK(!GetAttr(PGA_Total, prop, &val), "GetAttr(PGA_Total) not supported",
               "GetAttr(PGA_Total) unexpectedly supported");
    TEST_CHECK(!GetAttr(GA_ID, prop, &val), "GetAttr(GA_ID) not supported",
               "GetAttr(GA_ID) unexpectedly supported");

    DisposeObject(prop);
    TEST_PASS("propgclass disposed");
}

static void test_strgclass_creation(void)
{
    Object *str;
    ULONG val = 0;

    TEST_START("strgclass creation with STRINGA tags");

    str = NewObject(NULL, (CONST_STRPTR)"strgclass",
        GA_Left,           50,
        GA_Top,            50,
        GA_Width,          100,
        GA_Height,         15,
        GA_ID,             2,
        STRINGA_LongVal,   42,
        STRINGA_MaxChars,  10,
        TAG_END);

    TEST_CHECK(str != NULL, "strgclass object created", "strgclass creation failed");
    if (!str) return;

    /* Verify STRINGA_LongVal */
    if (GetAttr(STRINGA_LongVal, str, &val))
    {
        printf("  STRINGA_LongVal = %lu (expected 42)\n", val);
        TEST_CHECK(val == 42, "STRINGA_LongVal correct", "STRINGA_LongVal incorrect");
    }
    else
    {
        TEST_FAIL("GetAttr(STRINGA_LongVal) failed");
    }

    /* Verify STRINGA_TextVal */
    val = 0;
    if (GetAttr(STRINGA_TextVal, str, &val))
    {
        printf("  STRINGA_TextVal = '%s' (expected '42')\n", val ? (char *)val : "(null)");
        TEST_CHECK(val && strcmp((char *)val, "42") == 0, "GetAttr(STRINGA_TextVal) returned", "STRINGA_TextVal incorrect");
    }
    else
    {
        TEST_FAIL("GetAttr(STRINGA_TextVal) failed");
    }

    /* AmigaOS 3.1 reference: strgclass OM_GET does not support GA_ID */
    TEST_CHECK(!GetAttr(GA_ID, str, &val), "GetAttr(GA_ID) not supported",
               "GetAttr(GA_ID) unexpectedly supported");

    DisposeObject(str);
    TEST_PASS("strgclass disposed");
}

static void test_icclass(void)
{
    Object *ic;

    TEST_START("icclass creation and disposal");

    ic = NewObject(NULL, (CONST_STRPTR)"icclass",
        ICA_TARGET, NULL,
        TAG_END);

    TEST_CHECK(ic != NULL, "icclass object created", "icclass creation failed");
    if (!ic) return;

    DisposeObject(ic);
    TEST_PASS("icclass disposed");
}

static void test_modelclass(void)
{
    Object *model;

    TEST_START("modelclass creation and disposal");

    model = NewObject(NULL, (CONST_STRPTR)"modelclass",
        TAG_END);

    TEST_CHECK(model != NULL, "modelclass object created", "modelclass creation failed");
    if (!model) return;

    DisposeObject(model);
    TEST_PASS("modelclass disposed");
}

/* Test 5: slider -> number -> relay -> slider.  Each translates what it passes on, the
 * relay (icclass) a second time: what the number sends has been translated already. */
static struct TagItem level_to_number[] = { { PGA_Top, STRINGA_LongVal }, { TAG_DONE, 0 } };
static struct TagItem number_to_level[] = { { STRINGA_LongVal, PGA_Top }, { TAG_DONE, 0 } };

static void show_values(const char *when, Object *slider, Object *number)
{
    ULONG level = 999, value = 999;

    GetAttr(PGA_Top, slider, &level);
    GetAttr(STRINGA_LongVal, number, &value);
    printf("  %s: slider %lu, number %lu\n", when, level, value);
}

static BOOL gadget_in(struct Window *win, struct Gadget *wanted)
{
    struct Gadget *gadget = win->FirstGadget;

    while (gadget && gadget != wanted)
        gadget = gadget->NextGadget;
    return gadget != NULL;
}

/* the gadget tells its target of a value, as it does when the user has changed it */
static void notify(struct Window *win, Object *gadget, ULONG attribute, ULONG value)
{
    struct TagItem news[] = { { attribute, value }, { TAG_DONE, 0 } };
    struct opUpdate message = { OM_NOTIFY, news, NULL, 0 };

    DoGadgetMethodA((struct Gadget *)gadget, win, NULL, (Msg)&message);
}

static void use_ring(struct Window *win, Object *slider, Object *number, Object *relay)
{
    struct Gadget *first = (struct Gadget *)number, *second = (struct Gadget *)slider;
    struct TagItem news[] = { { STRINGA_LongVal, 12 }, { TAG_DONE, 0 } };
    ULONG level = 0, value = 0;

    SetAttrs(relay, ICA_TARGET, (ULONG)slider, ICA_MAP, (ULONG)number_to_level, TAG_DONE);
    SetGadgetAttrs(second, win, NULL, ICA_TARGET, (ULONG)number, TAG_DONE);
    TEST_CHECK(first->NextGadget == second, "GA_Previous has put the slider behind the number",
               "GA_Previous has not linked the gadgets");
    AddGList(win, first, (UWORD)~0, -1, NULL);
    RefreshGList(first, win, NULL, -1);
    show_values("in the window", slider, number);
    TEST_CHECK(GetAttr(PGA_Top, slider, &level) && level == 40, "the window has not changed the level",
               "the level is another one in the window");

    DoMethod(relay, OM_UPDATE, (ULONG)news, NULL, 0);
    show_values("the number 12 sent to the relay", slider, number);
    TEST_CHECK(GetAttr(PGA_Top, slider, &level) && level == 12, "the slider got it, as its level",
               "the slider did not get it");

    notify(win, number, STRINGA_LongVal, 21);
    show_values("the number tells of 21", slider, number);
    TEST_CHECK(GetAttr(PGA_Top, slider, &level) && level == 21, "the slider got it through the relay",
               "the slider did not get it from the number");

    notify(win, slider, PGA_Top, 33);
    show_values("the slider tells of 33", slider, number);
    TEST_CHECK(GetAttr(STRINGA_LongVal, number, &value) && value == 33, "the number got it, as its value",
               "the number did not get it from the slider");

    RemoveGList(win, first, 2);
    TEST_CHECK(!gadget_in(win, first) && !gadget_in(win, second), "both gadgets have left the window",
               "a gadget is still in the window");
}

static void test_ring(void)
{
    Object *relay, *number = NULL, *slider = NULL;
    struct Window *win = NULL;

    TEST_START("values passed on with ICA_TARGET and ICA_MAP");

    relay = NewObject(NULL, (CONST_STRPTR)"icclass", TAG_DONE);
    if (relay)
        number = NewObject(NULL, (CONST_STRPTR)"strgclass",
                           ICA_TARGET, (ULONG)relay, ICA_MAP, (ULONG)number_to_level,
                           STRINGA_MaxChars, 4, STRINGA_LongVal, 40,
                           GA_Left, 180, GA_Top, 40, GA_Width, 50, GA_Height, 12, TAG_DONE);
    TEST_CHECK(number != NULL, "number with map and target", "no number");
    if (number)
        slider = NewObject(NULL, (CONST_STRPTR)"propgclass",
                           PGA_Freedom, FREEHORIZ, PGA_Total, 64, PGA_Visible, 8, PGA_Top, 40, PGA_NewLook, TRUE,
                           ICA_MAP, (ULONG)level_to_number, GA_Previous, (ULONG)number,
                           GA_Left, 20, GA_Top, 40, GA_Width, 140, GA_Height, 12, TAG_DONE);
    TEST_CHECK(slider != NULL, "slider with map", "no slider");
    if (slider)
        win = OpenWindowTags(NULL, WA_Title, (ULONG)"Ring", WA_Width, 250, WA_Height, 70,
                             WA_DragBar, TRUE, WA_CloseGadget, TRUE, WA_IDCMP, IDCMP_CLOSEWINDOW, TAG_DONE);
    TEST_CHECK(win != NULL, "window", "no window");
    if (win)
    {
        use_ring(win, slider, number, relay);
        CloseWindow(win);
    }

    if (slider)
        DisposeObject(slider);
    if (number)
        DisposeObject(number);
    if (relay)
        DisposeObject(relay);
    TEST_PASS("all gone");
}

static void test_dogadgetmethod_and_setgadgetattrs(void)
{
    struct Window *w;
    struct Gadget *prop;
    struct opGet opg;
    ULONG value = 0;

    TEST_START("SetGadgetAttrs and DoGadgetMethodA dispatch through gadget class");

    w = OpenWindowTags(NULL,
        WA_Width,  220,
        WA_Height, 120,
        WA_Flags,  WFLG_CLOSEGADGET | WFLG_DRAGBAR,
        WA_Title,  (ULONG)"BOOPSI Gadget Method Test",
        TAG_END);

    TEST_CHECK(w != NULL, "Window opened", "Window open failed");
    if (!w) return;

    prop = (struct Gadget *)NewObject(NULL, (CONST_STRPTR)"propgclass",
        GA_ID,       7,
        GA_Left,     12,
        GA_Top,      12,
        GA_Width,    18,
        GA_Height,   70,
        PGA_Total,   100,
        PGA_Top,     10,
        PGA_Visible, 20,
        PGA_Freedom, FREEVERT,
        TAG_END);

    TEST_CHECK(prop != NULL, "propgclass object created", "propgclass creation failed");
    if (!prop)
    {
        CloseWindow(w);
        return;
    }

    AddGList(w, prop, (UWORD)~0, 1, NULL);
    RefreshGList(prop, w, NULL, 1);
    TEST_PASS("propgclass added to window");

    {
        ULONG r;

        opg.MethodID = OM_GET;
        opg.opg_AttrID = PGA_Top;
        opg.opg_Storage = &value;
        value = 0;
        r = DoGadgetMethodA(prop, w, NULL, (Msg)&opg);
        printf("  DoGadgetMethodA(OM_GET PGA_Top) on an enabled gadget returned %lu, value %lu\n", r, value);
        r = SetGadgetAttrs(prop, w, NULL, PGA_Top, 20, TAG_END);
        printf("  SetGadgetAttrs(PGA_Top) returned %lu\n", r);
        r = SetGadgetAttrs(prop, w, NULL, PGA_Top, 20, TAG_END);
        printf("  SetGadgetAttrs(PGA_Top, unchanged) returned %lu\n", r);
    }
    {
        ULONG r = SetGadgetAttrs(prop, w, NULL,
            GA_Disabled, TRUE,
            PGA_Top, 33,
            TAG_END);
        printf("  SetGadgetAttrs() returned %lu\n", r);
    }
    if (!(prop->Flags & GFLG_DISABLED))
    {
        TEST_FAIL("SetGadgetAttrs did not update GA_Disabled");
    }
    else if (!GetAttr(PGA_Top, (Object *)prop, &value) || value != 33)
    {
        TEST_FAIL("SetGadgetAttrs did not update PGA_Top");
    }
    else
    {
        TEST_PASS("SetGadgetAttrs updated gadget and class attributes");
    }

    opg.MethodID = OM_GET;
    opg.opg_AttrID = PGA_Top;
    opg.opg_Storage = &value;
    value = 0;
    {
        ULONG r = DoGadgetMethodA(prop, w, NULL, (Msg)&opg);
        printf("  DoGadgetMethodA(OM_GET PGA_Top) returned %lu, value %lu\n", r, value);
    }

    RemoveGList(w, prop, -1);
    DisposeObject(prop);
    TEST_PASS("propgclass disposed");
    CloseWindow(w);
    TEST_PASS("Window closed");
}

int main(void)
{
    printf("BOOPSI IC Test Suite\n");
    printf("====================\n\n");

    IntuitionBase = OpenLibrary((CONST_STRPTR)"intuition.library", 39);
    if (!IntuitionBase)
    {
        printf("FAIL: Failed to open intuition.library v39\n");
        return 1;
    }
    printf("Opened intuition.library v%d\n\n", (int)IntuitionBase->lib_Version);

    test_propgclass_creation();
    printf("\n");
    test_strgclass_creation();
    printf("\n");
    test_icclass();
    printf("\n");
    test_modelclass();
    printf("\n");
    test_ring();
    printf("\n");
    test_dogadgetmethod_and_setgadgetattrs();
    printf("\n");

    printf("====================\n");
    printf("Results: %d tests, %d passed, %d failed\n", test_count, pass_count, fail_count);
    if (fail_count == 0)
        printf("All Tests Completed Successfully!\n");
    else
        printf("SOME TESTS FAILED!\n");

    CloseLibrary(IntuitionBase);
    return fail_count > 0 ? 1 : 0;
}
