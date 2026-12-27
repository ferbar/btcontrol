.SUFFIXES:
.PHONY: tags stdtags clean help

SHELL:=/bin/bash
CFLAGS=-g -O0 -Wall -Wformat -DSERVER -DDEBUG_MUTEX -DLOG_FILENAME
CFLAGS_DEP=-MMD -MF $(dir $@).$(notdir $(basename $@)).d

# clock_gettime will -lrt
# -rdynamic für schönere backtraces
LDFLAGS=-g -lpthread -lstdc++ -lrt -rdynamic

CPP=g++

all: btserver

help:
	@echo -e "***** Bluetooth Server Help *****\n" \
		"\n" \
		"clean:\t cleanup object + dependencies + config\n" \
		"all (default) rebuild\n" \
		"tags:\t c-tags generieren\n" \
		"config:\t rebuild config, auto generated if it doesn't exist\n" \
		"loop:\t wait for changes and rebuild if a file has been changed\n" \
		"install:\t setup systemd scripts, setup hostapd accesspoint config, etc\n" \
		"\n"


# extra config: - Vorsicht: -include führt dazu dass bei einem Fehler nicht abgebrochen wird!
-include Makefile.config

Makefile.config:
	@echo -e "##### no Makefile.config - generating new config for you \n" \
	       " use make clean to update the config\n"
	@echo "checking gcc >=4.9 (colored error messages)"
	@if [ $$( (echo "4.9" ; gcc -dumpversion ) | sort -V | head -n1 ) == "4.9" ] ; then \
		echo "CPP:=g++ -fdiagnostics-color" >> Makefile.config ; \
	fi
	@echo -e "checking libusb-dev for velleman_usb_k8055 board / digispark:"
	@usblibs=$$(pkg-config --libs libusb-1.0) ;\
		if [ $$? = 0 ] ; then \
			echo "found" ;\
			echo "LDFLAGS+=$$usblibs -lm" >> Makefile.config	;\
			echo "CFLAGS+=-DHAVE_LIBUSB" >> Makefile.config	;\
			echo "btserver: ../jodersky_k8055/src/k8055.o K8055.o USBDigispark.o" >> Makefile.config   ;\
		else						\
			echo "not found - velleman_usb_k8055 board disabled"	;\
		fi
	@echo .
	
	@echo -e "checking libqrencode (qrencode-devel)"
	@qrcodelibs=$$(pkg-config --libs libqrencode) ;\
		if [ $$? = 0 ] ; then \
			echo "found" ;\
			echo "LDFLAGS+=$$qrcodelibs" >> Makefile.config	;\
			echo "CFLAGS+=-DINCL_QRCODE" >> Makefile.config	;\
			echo "btserver: qrcode.o" >> Makefile.config ;\
		else						\
			echo "not found - qrcode disabled"	;\
		fi
	@echo .
	
	@echo -e "checking blueZ:"
	@bluezlibs=$$(pkg-config --libs bluez) ;\
		if [ $$? = 0 ] ; then \
			echo "found" ;\
			echo "LDFLAGS+=$$bluezlibs" >> Makefile.config	;\
			echo "CFLAGS+=-DINCL_BT" >> Makefile.config	;\
			echo "btserver: BTUtils.o btserver.o" >> Makefile.config   ;\
		else						\
			echo "not found - BT disabled"	;\
		fi
	@echo .
	
	@# -std=c++11 für zsp.cpp,  -std=gnu++0x für gcc <= 6.3
	@echo -e "checking alsa:"
	@alsalibs=$$(pkg-config --libs alsa) ;\
		if [ $$? = 0 ] ; then \
			echo "found" ;\
			echo "LDFLAGS+=$$alsalibs" >> Makefile.config	;\
			echo "CFLAGS+=-DHAVE_ALSA -std=gnu++11" >> Makefile.config	;\
			echo "btserver: sound.o zsp.o" >> Makefile.config   ;\
		else						\
			echo "not found - alsa sound disabled"	;\
		fi
	@echo .
	
	@# -lwiringPi HAVE_RASPI_ACT_LED | HAVE_RASPI_WIRINGPI
	@echo -e "checking raspi:"
	@if grep -q ID=raspbian /etc/os-release ; then \
		echo "found" ; \
		echo "checking ACT led"; \
		if [ -f "/sys/class/leds/led0/brightness" ] ; then \
			echo "CFLAGS+=-DRASPI_ACT_LED=/sys/class/leds/led0/brightness" >> Makefile.config ; \
		elif [ -f /sys/class/leds/ACT/brightness ] ; then \
			echo "CFLAGS+=-DRASPI_ACT_LED=/sys/class/leds/ACT/brightness" >> Makefile.config ; \
		else \
			echo "error: not found!" ; \
			exit 1; \
		fi ; \
		echo -e "checking for wiringPI:" ; \
		if [ -f "/usr/local/lib/libwiringPi.so" -o -f "/usr/lib/libwiringPi.so" ] ; then \
			echo "found" ;		\
			echo "CFLAGS+=-DHAVE_RASPI_WIRINGPI" >> Makefile.config ; \
			echo "LDFLAGS+=-lwiringPi" >> Makefile.config;			\
			echo "btserver: RaspiPWM.o" >> Makefile.config;			\
		elif [ -f /usr/include/pigpio.h ] ; then \
			echo "found pigpio" ; 	\
			if lsmod | grep -q i2s ; then \
				echo "!!!!!!!!!!!!!!!!!!!!!!!!!! I2S soundcard + pigpio doesn't work !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!"; \
				echo " you have to install wiringpi sry";		\
				rm Makefile.config ; 					\
				exit 1 ;						\
			fi; 								\
			echo "CFLAGS+=-DHAVE_RASPI_PIGPIO" >> Makefile.config ; 	\
			echo "LDFLAGS+=-lpigpio" >> Makefile.config ;			\
			echo "btserver: RaspiPWM.o" >> Makefile.config ;		\
		else					\
			echo "not found - RaspiPWM disabled"	;\
		fi ; 					\
	else						\
		echo "not found - raspi ACT led disabled"	;\
	fi
	@echo .
	
	@echo -e "checking libsndfile:"
	@sndfilelibs=$$(pkg-config --libs sndfile) ;\
		if [ $$? = 0 ] ; then \
			echo "found" ;\
			echo "all: zpp2zsp" >> Makefile.config   ;\
		else						\
			echo "not found - zpp2zsp disabled"	;\
		fi
	@echo .

	@echo -e "checking boost >= 1.71 (beast base64/sha1) for the browser client (websocket + json, port 3031):"
	@# nur der preprocessor (-E): kompilieren der boost header braucht viel RAM (raspi a+ ...)
	@if printf '#include <boost/version.hpp>\n#include <boost/beast/core/detail/base64.hpp>\n#include <boost/beast/core/detail/sha1.hpp>\n#if BOOST_VERSION < 107100\n#error boost too old\n#endif\n' | ${CPP} -x c++ -E - >/dev/null 2>&1 ; then \
		echo "found" ;\
		echo "CFLAGS+=-DHAVE_WEBSOCKET" >> Makefile.config ;\
		echo "btserver: WScommClient.o websocketclient.o jsonmessage.o" >> Makefile.config ;\
	else \
		echo "not found - browser client (websocket) disabled" ;\
	fi
	@echo .

	@# gibts unter linux immer (am esp32 nicht)
	@if echo '#include <backtrace.h>' | $(CXX) -E -x c++ - >/dev/null 2>&1 ; then \
		echo "found libbacktrace "; \
		echo -e "CFLAGS+=-DHAVE_BACKTRACE\nLDFLAGS+=-lbacktrace -ldl" >> Makefile.config ; \
	else \
		echo "CFLAGS+=-DHAVE_EXECINFO" >> Makefile.config ;\
	fi

# Makefile.config brauch ma damit build abbricht wenn Makefile.config nicht angelegt werden kann
btserver: Makefile.config fbtctl_message.o BTcommClient.o message_layout.o server.o tcpclient.o clientthread.o lokdef.o main.o srcp.o backtrace.o utils.o ParseExpr.o Thread.o USBPlatine.o CommProxy.o ControlClientThread.o remoteLokdef.o
	${CPP} $(filter %.o, $+) ${LDFLAGS} -o btserver

# Hilfsprogramm für den Hub: findet Loks per Avahi und meldet sie über die Pipe an den btserver (braucht libavahi-client-dev, nicht Teil von "all")
btavahi: btavahi.cpp CommProxy.cpp
	# hack: von der CommProxy.cpp nur die eine funktion nehmen die auch wirklich gebraucht wird, $^ alle abhängigkeiten, nur ein einziges mal
	${CPP} ${CFLAGS} -DBTAVAHI -ffunction-sections -fdata-sections $^ -Wl,--gc-sections -Wl,--unresolved-symbols=ignore-in-object-files -o $@ -lavahi-client -lavahi-common

digispark_test: USBDigispark.cpp utils.o
	${CPP} ${CFLAGS} ${LDFLAGS} $+ -DDIGISPARK_TEST -o digispark_test

zsptest: zsptest.cpp sound.cpp
	${CPP} ${CFLAGS} ${LDFLAGS} -lasound $+ -g 

zpp2zsp: zpp2zsp.cpp utils.o backtrace.o Thread.o zsp.o sound.o lokdef.o
	${CPP} ${CFLAGS} ${LDFLAGS} -lsndfile -lboost_locale $+ -g -o zpp2zsp

# !!! this is for esp32 only !!!
protocol.h: protocol.dat
	echo '// !!! AUTOGENERATED BY make protocol.h !!!' > protocol.h
	echo -n 'const char *protocol_dat="' >> protocol.h
	cat protocol.dat | python3 -c "import sys; sys.stdout.write(sys.stdin.read().replace('\n','\\\\n\"\n\"').replace('???','??\" \"'))" >> protocol.h
	echo '";' >> protocol.h


loop:
	@if ! which inotifywait ; then \
		echo "please install inotify-tools" ; \
		exit 1 ; \
	fi
	@reset
	@echo "$$BASH_VERSION" 
	@echo "starting make after file changes"
	#script -q --return -c "make" /dev/null | head -n $$(tput lines) ; 
	@while inotifywait -q *.cpp *.h ; do \
		reset; \
		make | head -n $$(tput lines) ; \
		if [ $${PIPESTATUS[0]} != 0 ] ; then echo -e "\b" ; fi; \
	done ;

install_lighttpd:
	@echo "########### setting lighttpd config ###########" ; \
	{ [[ -d /etc/lighttpd/conf-enabled/ ]] && LIGHTTPD_CONF="/etc/lighttpd/conf-enabled/"; } || { [[ -d /etc/lighttpd/vhosts.d ]] && LIGHTTPD_CONF="/etc/lighttpd/vhosts.d"; } || LIGHTTPD_CONF="" ; \
	if [ "$$LIGHTTPD_CONF" ] ; then \
			cp etc/lighttpd/capture-portal.conf $$LIGHTTPD_CONF ; \
			{ [[ -d /srv/www/htdocs ]] && HTTP_ROOT="/srv/www/htdocs"; } || { [[ -d /var/www/html ]] && HTTP_ROOT="/var/www/html"; } || { echo "http root not found!" >&2; exit 1 ; } ; \
			if [ ! -f $$HTTP_ROOT/index.html ] ; then \
				cp ../control-web/index.html $$HTTP_ROOT/ ; \
				cp ../control-web/btsocket.js $$HTTP_ROOT/ ; \
			else \
				echo "$$HTTP_ROOT/index.html already created, delete to recreate" ; \
			fi ; \
			mkdir -p $$HTTP_ROOT/xml/decoders/ ; \
			cp -r etc/lighttpd/www/ $$HTTP_ROOT/xml/decoders/ ; \
			cp ../control-android/app/build/intermediates/apk/debug/app-debug.apk $$HTTP_ROOT/btcontrol.apk ; \
			echo "setup done" ; \
	else \
		echo "not installed / permission denied, skipped" ; \
	fi ;


install: install_lighttpd
	# raspi setup or srcpd setup?
	@if grep -q ID=raspbian /etc/os-release ; then \
		echo "Raspi install" ; \
		btout=$$(bluetoothctl --version) ; \
		regex='([0-9])\.[0-9]' ; \
		if [[ "$$btout" =~ $$regex ]] ; then \
			echo "########### setting bluez config ###########" ; \
			echo "blutoothctl version: $${BASH_REMATCH[1]}" ; \
			v="$${BASH_REMATCH[1]}" ; \
			if [ $$v -ge 5 ] ; then \
				if grep -q -e '--compat' /etc/systemd/system/dbus-org.bluez.service ; then \
					echo "bluez compat mode already enabled" ; \
				else \
					echo "!!! modification of /etc/systemd/system/dbus-org.bluez.service required !!!" ; \
					echo "change ExecStart=/usr/libexec/bluetooth/bluetoothd to ExecStart=/usr/libexec/bluetooth/bluetoothd --compat" ; \
					echo "reload systemd afterwards: systemctl daemon-reload; systemctl restart bluetooth" ; \
					exit 1 ; \
				fi ; \
			fi ; \
		else \
			echo "########### skipping bluez config (not found) ###########" ; \
		fi ; \
		if [ ! -f ~/.bashrc-save-btcontrol -a -f ~/.bashrc ] ; then \
			mv ~/.bashrc ~/.bashrc-save-btcontrol ; \
			ln -s $$PWD/etc/bashrc ~/.bashrc ; \
		fi ; \
		if [ ! -f ~/.inputrc ] ; then \
			ln -s $$PWD/etc/inputrc ~/.inputrc ; \
		fi ; \
		echo "########### setting udev AP config ###########" ; \
		regex='addr ([0-9a-f:]{17})' ; if [[ "$$(iw wlan0 info)" =~ $$regex ]] ; then \
			WLAN0_MAC="$${BASH_REMATCH[1]}"; \
       		else \
			echo "error getting wifi mac"; exit 1; \
	       	fi ; \
		CONF="$$(cat $$PWD/etc/udev/rules.d/70-persistent-net-ap.rules)" ; \
		eval "echo \"$${CONF//\"/\\\"}\"" > /etc/udev/rules.d/70-persistent-net-ap.rules ; \
		echo 'done' ; \
		if [ ! -f /etc/network/interfaces.d/ap0.conf ] ; then \
			cp etc/network/interfaces.d/ap0.conf /etc/network/interfaces.d/ ; \
		else \
			echo "/etc/network/interfaces.d/ap0.conf already created, remove to recreate" ; \
		fi ; \
		echo "default accesspoint IP$$(grep address /etc/network/interfaces.d/ap0.conf)" ; \
		if grep -q ap0 /etc/network/interfaces ; then \
			echo "Error: remove ap0 config from /etc/network/interfaces!" ; \
			exit 1; \
		fi ; \
		echo "########### setting dnsmasq config ###########" ; \
		if [ -d /etc/dnsmasq.d/ ] ; then \
			if [ ! -f /etc/dnsmasq.d/btcontrol.conf ] ; then \
				ln -s $$PWD/etc/dnsmasq.conf /etc/dnsmasq.d/btcontrol.conf ; \
			else \
				echo "/etc/dnsmasq.d/btcontrol.conf already creaded, remove to recreate" ; \
			fi ; \
		else \
			echo "Error: not installed, skipped" ; \
		fi ; \
		echo "########### setting hostapd config ###########" ; \
		if [ -d /etc/hostapd/ ] ; then \
			if [ ! -f /etc/hostapd/hostapd.conf ] ; then \
				eval "echo \"$$(cat $$PWD/etc/hostapd/hostapd.conf)\"" > /etc/hostapd/hostapd.conf ; \
				echo "DAEMON_CONF=\"/etc/hostapd/hostapd.conf\"" > /etc/default/hostapd ; \
			else \
				echo "/etc/hostapd/hostapd.conf already created remove to recreate" ; \
			fi ; \
			echo "hostap config: ssid: $${HOSTNAME} $$(grep wpa_passphrase /etc/hostapd/hostapd.conf)" ; \
		else \
			echo "Error: nor installed, skipped" ; \
		fi ; \
	else \
		cp ../ussp-push-0.11/src/ussp-push \
			../MidpBluetoothExample2/MobileApplication/dist/btcontrol.jar \
			btserver \
			protocol.dat \
			~/download/lgb/srcpd_trunk/srcpd/src/srcpd \
			~/download/lgb/srcpd_trunk/srcpd/init.d.suse \
			~/download/lgb/srcpd_trunk/clients/nmra-programmer/nmra-programmer \
			initbtrail.sh \
			~/bin/ ; \
	fi
	cp etc/avahi/services/btcontrol.service /etc/avahi/services/
	cp etc/systemd/system/btcontrol.service /etc/systemd/system/ && systemctl enable btcontrol.service
	cp etc/systemd/system/btcontrol-btavahi.service /etc/systemd/system/ && systemctl enable btcontrol-btavahi.service
	if [ ! -f /etc/systemd/system/systemd-timesyncd.service.d/override.conf ] ; then mkdir -p /etc/systemd/system/systemd-timesyncd.service.d/ && \
		cp etc/systemd/system/systemd-timesyncd.service.d/override.conf /etc/systemd/system/systemd-timesyncd.service.d/ ; fi
	if [ ! -f /etc/modprobe.d/99-blacklist-btcontrol.conf ] ; then cp etc/modprobe.d/99-blacklist-btcontrol.conf /etc/modprobe.d/ ; fi
	@if bluetoothctl --version ; then \
		cp etc/systemd/system/btcontrol-initbt.service /etc/systemd/system/ ; \
		echo "checking bluetooth discoverable on boot" ; \
		if grep '^DiscoverableTimeout' /etc/bluetooth/main.conf ; then \
			echo "already set!" ;			\
		else					\
			echo "adding DiscoverableTimeout = 0" ;	\
			sed -i 's/\[General\]/[General]\n# config by btcontrol\nDiscoverableTimeout = 0/' /etc/bluetooth/main.conf ; \
		fi ; \
	fi

%.o : %.cpp %.h
	${CPP} ${CFLAGS_DEP} ${CFLAGS} -c -o $@  $<
main.o : main.cpp main.h
	${CPP} ${CFLAGS_DEP} ${CFLAGS} -c -o $@  $< -DSVNVERSION="git$$(git log --oneline | wc -l)"

config: Makefile.config
	echo "done"

STD_IGN := _GLIBCXX_NODISCARD,_GLIBCXX20_CONSTEXPR,_GLIBCXX_NOEXCEPT,_GLIBCXX_CONSTEXPR,_GLIBCXX14_CONSTEXPR,_GLIBCXX17_CONSTEXPR,_GLIBCXX23_CONSTEXPR,_GLIBCXX_USE_NOEXCEPT,_GLIBCXX_NOTHROW,_GLIBCXX_BEGIN_NAMESPACE_VERSION,_GLIBCXX_END_NAMESPACE_VERSION,_GLIBCXX_BEGIN_NAMESPACE_CXX11,_GLIBCXX_END_NAMESPACE_CXX11,_GLIBCXX_BEGIN_NAMESPACE_CONTAINER,_GLIBCXX_END_NAMESPACE_CONTAINER,_GLIBCXX_ABI_TAG_CXX11
STD_INC := $(shell ls -d /usr/include/c++/* | sort -V | tail -n 1)
TAGDIR  := $(HOME)/.vim/tags


tags: stdtags *.cpp *.h
	# Wichtig: unversal-ctags installieren
	# ctags -R --languages=C,C++ --c++-kinds=+p+m+l+x --fields=+iaS-Z --extras=+q .
	# +l => das macht omnicppcomplete schon, daher raus
	ctags -R --languages=C,C++ --kinds-C++=+p --fields=+iaS-Z --extras=+q .

stdtags: $(TAGDIR)/cpp_std_small
.PHONY: $(TAGDIR)/cpp_std_small

STD_CLASSES := basic_string|vector|map|_Vector_base
$(TAGDIR)/cpp_std_small:
	mkdir -p $(TAGDIR)
	ctags -R --languages=C++ --kinds-C++=+p --fields=+iaS-Z --extras=+q \
	  -I $(STD_IGN) -f $(TAGDIR)/cpp_std $(STD_INC)
	{ \
	  printf '!_TAG_FILE_FORMAT\t2\t//\n!_TAG_FILE_SORTED\t0\t//\n'; \
	  { \
	    grep -P '^std::($(STD_CLASSES))(::|\t)' $(TAGDIR)/cpp_std ; \
	    grep -P '^std::string\t' $(TAGDIR)/cpp_std | sed -E 's/\ttyperef:[^\t]*//; s/typedef basic_string<char> +string;/typedef std::basic_string string;/' ; \
	    grep -P '^std\t.*\tn(\t|$$)' $(TAGDIR)/cpp_std ; \
	  } | grep -v -e 'cow_string\.h' -e 'stl_bvector\.h' | LC_ALL=C sort -u ; \
	} > $@

$(TAGDIR)/cpp_std_small_string:
	mkdir -p $(TAGDIR)
	ctags -R --languages=C++ --kinds-C++=+p --fields=+iaS-Z --extras=+q \
	  -I $(STD_IGN) -f $(TAGDIR)/cpp_std $(STD_INC)
	{ \
	  printf '!_TAG_FILE_FORMAT\t2\t//\n!_TAG_FILE_SORTED\t0\t//\n'; \
	  { \
	    grep -P '^std::($(STD_CLASSES))(::|\t)' $(TAGDIR)/cpp_std ; \
	    grep -P '^std\t.*\tn(\t|$$)' $(TAGDIR)/cpp_std ; \
	  } | grep -v -e 'cow_string\.h' -e 'stl_bvector\.h' \
	    | awk -F'\t' -v OFS='\t' '{ sub(/::basic_string$$/,"::string",$$1); sub(/^std::basic_string/,"std::string",$$1); for(i=4;i<=NF;i++) gsub(/class:std::basic_string/,"class:std::string",$$i); print }' \
	    | LC_ALL=C sort -u ; \
	} > $@



clean:
	rm -f *.o .*.d Makefile.config

-include .*.d
