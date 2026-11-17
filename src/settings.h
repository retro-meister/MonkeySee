#ifndef MONKEYSEE_SETTINGS_H
#define MONKEYSEE_SETTINGS_H

#include "library.h"

void settings_load(Library *library, int cards);
void settings_save(const Library *library);

#endif
