#pragma once
// For tests that need the desktop of somebody who is signed in. They skip only without one, so that the gate, which runs on a desktop,
// never skips them unseen.
#include <QtGlobal>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

// Windows shows a window only in the session of somebody who is signed in at its desktop. A program that is started over SSH or by a
// service can make windows, but they never show, and nothing is ever drawn in them. It asks for the session and not whether something
// was drawn, so that on a desktop, where the gate runs, a window that stays empty is a failure.
[[maybe_unused]] static bool hasDesktop() {
#ifdef Q_OS_WIN
    DWORD session = 0; USEROBJECTFLAGS station{};
    return ProcessIdToSessionId(GetCurrentProcessId(), &session) && session != 0
        && GetUserObjectInformationW(GetProcessWindowStation(), UOI_FLAGS, &station, sizeof(station), nullptr) && (station.dwFlags & WSF_VISIBLE);
#else
    return true; // a test that needs a display there starts one of its own
#endif
}
