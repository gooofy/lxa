MODULE Hallo;

FROM InOut IMPORT WriteString, WriteInt, WriteLn;

VAR
  i, summe: INTEGER;

BEGIN
  summe := 0;
  FOR i := 1 TO 10 DO
    summe := summe + i;
    WriteInt(i, 4); WriteInt(summe, 6); WriteLn
  END;
  WriteString("Fertig."); WriteLn
END Hallo.
