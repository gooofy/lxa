hallo: hallo.o
	ln -o hallo hallo.o /Lib/c.lib
	hallo

hallo.o: hallo.c
	cc -I/Include -o hallo.o hallo.c
