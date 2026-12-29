IMPLEMENTATION MODULE Bruch;

FROM InOut  IMPORT WriteCard, WriteString;
FROM Teiler IMPORT Ggt;

PROCEDURE Summe(a, b: Bruch; VAR c: Bruch);
VAR
  t: CARDINAL;
BEGIN
  c.zaehler := a.zaehler * b.nenner + b.zaehler * a.nenner;
  c.nenner := a.nenner * b.nenner;
  t := Ggt(c.zaehler, c.nenner);
  c.zaehler := c.zaehler DIV t;
  c.nenner := c.nenner DIV t
END Summe;

PROCEDURE Schreibe(a: Bruch);
BEGIN
  WriteCard(a.zaehler, 4); WriteString(" /"); WriteCard(a.nenner, 4)
END Schreibe;

END Bruch.
