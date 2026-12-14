# SPDX-License-Identifier: GPL-3.0-or-later
# The beveled tray lab's two programs (README.md). `make`, then ./tray_lab --help.
CXX ?= c++
CXXFLAGS ?= -std=c++23 -O2 -Wall -Wextra -pthread

all: tray_lab tray_brute box_lab box_brute

tray_lab: tray_lab.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

tray_brute: tray_brute.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

box_lab: box_lab.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

box_brute: box_brute.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

clean:
	rm -f tray_lab tray_brute box_lab box_brute

.PHONY: all clean
