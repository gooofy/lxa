MODULE Rosette;

(* Joins every corner of a polygon to every other one. *)

FROM SYSTEM     IMPORT ADR;
FROM Arts       IMPORT Assert;
FROM ExecL      IMPORT GetMsg, ReplyMsg, WaitPort;
FROM GraphicsL  IMPORT Draw, Move, SetAPen;
FROM IntuitionD IMPORT IDCMPFlags, IDCMPFlagSet, NewWindow, ScreenFlags,
                       ScreenFlagSet, WindowFlags, WindowFlagSet, WindowPtr;
FROM IntuitionL IMPORT CloseWindow, OpenWindow;
FROM MathLib0   IMPORT cos, pi, sin;

CONST
  corners = 17;

VAR
  window: WindowPtr;
  x, y: ARRAY [0..corners-1] OF INTEGER;

PROCEDURE Open(x, y, w, h: INTEGER);
VAR
  new: NewWindow;
BEGIN
  WITH new DO
    leftEdge := x; topEdge := y; width := w; height := h;
    detailPen := 0; blockPen := 1;
    idcmpFlags := IDCMPFlagSet{closeWindow};
    flags := WindowFlagSet{windowDrag, windowDepth, windowClose, activate};
    firstGadget := NIL; checkMark := NIL;
    title := ADR("Rosette");
    screen := NIL; bitMap := NIL;
    type := ScreenFlagSet{wbenchScreen}
  END;
  window := OpenWindow(new);
  Assert(window # NIL, ADR("no window"))
END Open;

PROCEDURE Corners(midX, midY, radiusX, radiusY: INTEGER);
VAR
  i: INTEGER;
  angle: REAL;
BEGIN
  FOR i := 0 TO corners-1 DO
    angle := 2.0 * pi * REAL(i) / REAL(corners);
    x[i] := midX + INTEGER(REAL(radiusX) * sin(angle));
    y[i] := midY - INTEGER(REAL(radiusY) * cos(angle))
  END
END Corners;

PROCEDURE Lines;
VAR
  i, step: INTEGER;
BEGIN
  FOR step := 1 TO corners DIV 2 DO
    SetAPen(window^.rPort, 1 + step MOD 3);
    FOR i := 0 TO corners-1 DO
      Move(window^.rPort, x[i], y[i]);
      Draw(window^.rPort, x[(i + step) MOD corners], y[(i + step) MOD corners])
    END
  END
END Lines;

BEGIN
  Open(300, 60, 300, 160);
  Corners(150, 84, 136, 68);
  Lines;
  WaitPort(window^.userPort);
  ReplyMsg(GetMsg(window^.userPort));
  CloseWindow(window)
END Rosette.
