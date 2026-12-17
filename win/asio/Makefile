# SPDX-License-Identifier: GPL-3.0-or-later
CXX64 = x86_64-w64-mingw32-g++-posix
CXX32 = i686-w64-mingw32-g++-posix
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0601 -DWIN32_LEAN_AND_MEAN
INCLUDES = -Isdk -I. -I../common
LIBS = -lole32 -loleaut32 -luuid -ladvapi32 -lshell32 -lwinusb -lsetupapi -lwinmm -static -Wl,--no-undefined
OUT = ../build

all: $(OUT)/PureCoreASIO.dll $(OUT)/PureCoreASIO32.dll $(OUT)/PureCoreCPL.exe

$(OUT):
	mkdir -p $(OUT)

$(OUT)/PureCoreASIO.dll: purecore_asio.cpp dllmain.cpp win_device.cpp monitor_publisher.cpp purecore_asio.h device.h monitor_publisher.h purecore_asio.def ../common/purecore_monitor.h | $(OUT)
	$(CXX64) $(CXXFLAGS) $(INCLUDES) -shared -o $@ purecore_asio.cpp dllmain.cpp win_device.cpp monitor_publisher.cpp \
		purecore_asio.def $(LIBS)

$(OUT)/PureCoreASIO32.dll: purecore_asio.cpp dllmain.cpp win_device.cpp monitor_publisher.cpp purecore_asio.h device.h monitor_publisher.h purecore_asio.def ../common/purecore_monitor.h | $(OUT)
	$(CXX32) $(CXXFLAGS) $(INCLUDES) -shared -o $@ purecore_asio.cpp dllmain.cpp win_device.cpp monitor_publisher.cpp \
		purecore_asio.def $(LIBS)

$(OUT)/PureCoreASIO_mock.dll: purecore_asio.cpp dllmain.cpp monitor_publisher.cpp ../tests/mock_device.cpp purecore_asio.h device.h monitor_publisher.h purecore_asio.def ../common/purecore_monitor.h | $(OUT)
	$(CXX64) $(CXXFLAGS) $(INCLUDES) -shared -o $@ purecore_asio.cpp dllmain.cpp monitor_publisher.cpp \
		../tests/mock_device.cpp purecore_asio.def $(LIBS)

$(OUT)/asio_test.exe: ../tests/asio_test.cpp | $(OUT)
	$(CXX64) $(CXXFLAGS) $(INCLUDES) -o $@ ../tests/asio_test.cpp -lole32 -loleaut32 -luuid -static

$(OUT)/PureCoreCPL.exe: ../tools/PureCoreCPL.cpp ../tools/PureCoreCPL.rc ../tools/purecore.ico ../common/purecore_monitor.h | $(OUT)
	x86_64-w64-mingw32-windres -I ../tools ../tools/PureCoreCPL.rc -O coff -o $(OUT)/PureCoreCPL.res
	$(CXX64) $(CXXFLAGS) -DUNICODE -D_UNICODE -I../common -mwindows -o $@ ../tools/PureCoreCPL.cpp $(OUT)/PureCoreCPL.res \
		-luser32 -lgdi32 -lshell32 -ladvapi32 -lwinmm -static -Wl,--no-undefined

tests: $(OUT)/PureCoreASIO_mock.dll $(OUT)/asio_test.exe

clean:
	rm -f $(OUT)/PureCoreASIO.dll $(OUT)/PureCoreASIO32.dll $(OUT)/PureCoreASIO_mock.dll $(OUT)/PureCoreCPL.exe $(OUT)/PureCoreCPL.res $(OUT)/asio_test.exe

.PHONY: all tests clean
