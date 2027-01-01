#pragma once

void initEEPROM();

bool validEEPROM();

void loadStateFromEEPROM();

void eraseStateFromEEPROM();

void saveStateToEEPROM();

#if defined(ESP32)
/* A second copy of the state, only written and read on request. It is stored apart from the
 * normal one, which stays valid whatever happens to it. */
bool backupState();

bool restoreStateFromBackup();
#endif
