all: compile

compile: main.cpp multiwatch.cpp terminal.cpp
	g++ multiwatch.cpp -o multiwatch
	g++ terminal.cpp -o terminal
	g++ main.cpp -o myTerm -lX11

clean:
	rm -f myTerm
	rm -f terminal
	rm -f multiwatch