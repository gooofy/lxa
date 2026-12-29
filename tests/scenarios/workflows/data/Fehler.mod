MODULE Fehler;

(* Two mistakes for the compiler to find: a comma that is missing and a
   variable that nobody declared. *)

FROM InOut IMPORT WriteInt WriteLn;

VAR
  i: INTEGER;

BEGIN
  FOR i := 1 TO 5 DO
    WriteInt(i * faktor, 6)
  END;
  WriteLn
END Fehler.
