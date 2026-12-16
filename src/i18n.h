#ifndef DEFENDER_TRAY_I18N_H
#define DEFENDER_TRAY_I18N_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "i18n_gen.h"

void i18n_init(void);
const wchar_t *i18n_str(StrId id);
size_t i18n_count(void);
const wchar_t *i18n_locale_name(size_t idx);
size_t i18n_current_index(void);
BOOL i18n_is_auto(void);
void i18n_set_auto(void);
void i18n_set_locale(size_t idx);

#endif
