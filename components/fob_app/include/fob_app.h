/*
 * fob_app.h - 应用入口
 */
#ifndef FOB_APP_H
#define FOB_APP_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t fob_app_init(void);
void fob_app_tick(void);

#ifdef __cplusplus
}
#endif

#endif /* FOB_APP_H */
