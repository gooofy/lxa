MODULE Reihe;

(* 1/2 + 1/6 + 1/12 + ...: three modules for m2make. *)

FROM Bruch IMPORT Bruch, Schreibe, Summe;
FROM InOut IMPORT WriteLn;

VAR
  i: CARDINAL;
  summe, glied: Bruch;

BEGIN
  summe.zaehler := 0; summe.nenner := 1;
  FOR i := 1 TO 9 DO
    glied.zaehler := 1; glied.nenner := i * (i + 1);
    Summe(summe, glied, summe);
    Schreibe(summe); WriteLn
  END
END Reihe.
