program scale;

{ Plays a scale of one octave on each of the four sound channels in turn,
  then a chord on all four, through audio.device.  About 20 seconds;
  Escape ends it. }

uses ExecSupport, ExecIO;

{$incl 'devices/audio.h', 'exec/memory.h', 'libraries/dos.h' }

const
  WAVELEN = 32;                 { bytes of one wave }
  ESCAPE = $75;                 { its code in the keyboard register }

type
  wave = array[0..31] of short;

var
  port: ^MsgPort;
  io: array[0..3] of ^IOAudio;
  w: ^wave;
  mem: long;
  key: ^byte;
  masks: array[0..3] of byte;
  period, rate: array[1..8] of integer;
  i, c, e: integer;
  opened, stop: boolean;

procedure note(channel, nr, tenths: integer);
{ starts note nr of the scale }
begin
  with io[channel]^, ioa_Request do
    begin
      io_Command := CMD_WRITE;
      io_Flags := ADIOF_PERVOL;
      ioa_Data := w;
      ioa_Length := WAVELEN;
      ioa_Period := period[nr];
      ioa_Volume := 48;
      ioa_Cycles := rate[nr] div 10 * tenths
    end;
  BeginIO(io[channel])
end;

procedure finish(channel: integer);
{ waits for the end of the note, or for Escape }
begin
  while (CheckIO(io[channel]) = 0) and not stop do
    begin
      _Delay(1);
      if key^ = ESCAPE then stop := true
    end;
  if CheckIO(io[channel]) = 0 then AbortIO(io[channel]);
  e := WaitIO(io[channel])
end;

procedure side(channel: integer);
begin
  if (channel = 0) or (channel = 3) then writeln('left')
  else writeln('right')
end;

begin
  { 3546895 / (32 * frequency): c' d' e' f' g' a' h' c'' }
  period[1] := 424;  rate[1] := 262;
  period[2] := 377;  rate[2] := 294;
  period[3] := 336;  rate[3] := 330;
  period[4] := 317;  rate[4] := 349;
  period[5] := 283;  rate[5] := 392;
  period[6] := 252;  rate[6] := 440;
  period[7] := 224;  rate[7] := 494;
  period[8] := 212;  rate[8] := 523;

  key := ptr($bfec01);
  stop := false;
  opened := false;
  port := CreatePort('', 0);
  for c := 0 to 3 do io[c] := CreateExtIO(port, SizeOf(IOAudio));
  mem := AllocMem(WAVELEN, MEMF_CHIP);
  if mem <> 0 then
    begin
      w := ptr(mem);
      for i := 0 to 31 do
        if i < 8 then w^[i] := i * 12
        else if i < 24 then w^[i] := 192 - i * 12
        else w^[i] := i * 12 - 384;

      { opening the device with a list of channels allocates them: all four }
      masks[0] := 15;
      io[0]^.ioa_Data := ^masks;
      io[0]^.ioa_Length := 1;
      Open_Device(AUDIONAME, 0, io[0], 0);
      opened := io[0]^.ioa_Request.io_Error = 0
    end;

  if not opened then writeln('No sound channels.')
  else
    begin
      for c := 1 to 3 do
        begin
          io[c]^.ioa_Request.io_Device := io[0]^.ioa_Request.io_Device;
          io[c]^.ioa_AllocKey := io[0]^.ioa_AllocKey
        end;
      for c := 0 to 3 do io[c]^.ioa_Request.io_Unit := ptr(1 shl c);

      for c := 0 to 3 do
        if not stop then
          begin
            write('Channel ', c, ': a scale, ');
            side(c);
            for i := 1 to 8 do
              if not stop then
                begin
                  note(c, i, 5);
                  finish(c)
                end
          end;

      if not stop then
        begin
          writeln('All channels: a chord, left and right');
          note(0, 1, 30);
          note(1, 3, 30);
          note(2, 5, 30);
          note(3, 8, 30);
          for c := 0 to 3 do finish(c)
        end;

      if stop then writeln('Stopped.') else writeln('Done.');
      Close_Device(io[0])
    end;

  if mem <> 0 then FreeMem(mem, WAVELEN);
  for c := 0 to 3 do DeleteExtIO(io[c]);
  DeletePort(port)
end.
