MODULE Absturz;

(* Leaves its array: for the debugger. *)

FROM InOut IMPORT WriteInt, WriteLn;

TYPE
  Zahlen = ARRAY [0..4] OF INTEGER;

VAR
  zahlen: Zahlen;
  name: ARRAY [0..15] OF CHAR;

PROCEDURE Fuelle(bis: INTEGER);
VAR
  i, wert: INTEGER;
BEGIN
  wert := 100;
  FOR i := 0 TO bis DO
    zahlen[i] := wert;
    INC(wert, 11)
  END
END Fuelle;

BEGIN
  name := "fuenf Felder";
  WriteInt(5, 4); WriteLn;
  Fuelle(7)
END Absturz.
