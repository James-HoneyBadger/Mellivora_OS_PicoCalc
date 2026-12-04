#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* 0: authenticated data; 1: empty; -1: storage/validation error. */
int credential_vault_load(void *data, size_t len);
bool credential_vault_save(const void *data, size_t len);
bool credential_vault_reset(void);
