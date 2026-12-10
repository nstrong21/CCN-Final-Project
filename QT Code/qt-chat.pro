QT += widgets network
CONFIG += c++17
TEMPLATE = app
TARGET = qt_chat
SOURCES += src/main.cpp src/ChatConnection.cpp src/Whiteboard.cpp
HEADERS += src/TestPattern.h src/Measurements.h src/ChatConnection.h src/Whiteboard.h
