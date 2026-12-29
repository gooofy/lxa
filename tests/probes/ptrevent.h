/* Pointer and button events through input.device, relative to the window w;
 * inp is an open request of input.device (probes intuition/latemove,
 * console/pointer). */
static struct Window *w;
static struct IOStdReq *inp;

static void event(UBYTE class, UWORD code, UWORD qual, WORD x, WORD y)
{
    static struct InputEvent ie;
    static struct IEPointerPixel pp;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    ie.ie_X = x;
    ie.ie_Y = y;
    if (class == IECLASS_NEWPOINTERPOS) {
        pp.iepp_Screen = w->WScreen;
        pp.iepp_Position.X = w->LeftEdge + x;
        pp.iepp_Position.Y = w->TopEdge + y;
        ie.ie_SubClass = IESUBCLASS_PIXEL;
        ie.ie_EventAddress = (APTR)&pp;
    }
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ie;
    inp->io_Length = sizeof(ie);
    DoIO((struct IORequest *)inp);
    Delay(2);
}

static void go(WORD x, WORD y)
{
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, x, y);
}

static void button(BOOL down)
{
    event(IECLASS_RAWMOUSE, down ? IECODE_LBUTTON : IECODE_LBUTTON | IECODE_UP_PREFIX,
          down ? IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON : IEQUALIFIER_RELATIVEMOUSE, 0, 0);
}
