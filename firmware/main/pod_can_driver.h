#pragma once
#include "esp_twai.h"

esp_err_t pod_tx_init(twai_node_handle_t node);
bool pod_tx_done(twai_node_handle_t node,const twai_tx_done_event_data_t *info,void *ctx);
