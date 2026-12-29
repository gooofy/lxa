IMPLEMENTATION MODULE Teiler;

PROCEDURE Ggt(a, b: CARDINAL): CARDINAL;
VAR
  rest: CARDINAL;
BEGIN
  WHILE b # 0 DO
    rest := a MOD b;
    a := b;
    b := rest
  END;
  RETURN a
END Ggt;

END Teiler.
