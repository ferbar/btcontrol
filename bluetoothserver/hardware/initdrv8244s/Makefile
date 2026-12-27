all:
	cp btcontrol-initdrv8244s.service /etc/systemd/system/
	systemctl enable btcontrol-initdrv8244s.service
	g++ -o initdrv8244s initdrv8244s.cpp -lwiringPi
