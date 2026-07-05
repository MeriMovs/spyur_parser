
parser: main.cpp
	g++ -o parser main.cpp -lcurl

clean:
	rm -f parser *.csv
