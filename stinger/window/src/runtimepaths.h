#pragma once
#include "windowtarget.h"
#include <QSettings>

// Personal adapters and task storage are supplied only by checkout-local sources.
// The public build has no legacy helper discovery or task-state defaults.
namespace RuntimePaths {
#ifdef STINGER_RELEASE
inline QString taskDatabase() { return {}; }
inline QString workerState() { return {}; }
inline QSettings workerRequests() { return QSettings("Stinger", "disabled-jobs"); }
inline QString python() { return "/usr/bin/python3"; }
inline QString client() { return {}; }
inline QString tasks() { return {}; }
inline QString jobs() { return {}; }
#else
QString taskDatabase();
QString workerState();
QSettings workerRequests();
QString python();
QString client();
QString tasks();
QString jobs();
#endif
}
