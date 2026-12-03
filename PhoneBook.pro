QT += widgets sql
CONFIG += c++17
TEMPLATE = app
TARGET = PhoneBook
INCLUDEPATH += core gui
SOURCES += core/phonebook.cpp gui/main.cpp gui/postgresstorage.cpp
HEADERS += core/phonebook.h core/unicode_letters.h gui/postgresstorage.h
msvc: QMAKE_CXXFLAGS += /utf-8
DISTFILES += phonebook.ini sql/schema.sql

# Use the local development database when configured on this machine.
exists($$PWD/.local-db/phonebook.ini) {
    DEFINES += PHONEBOOK_LOCAL_CONFIG=\\\"$$PWD/.local-db/phonebook.ini\\\"
}
