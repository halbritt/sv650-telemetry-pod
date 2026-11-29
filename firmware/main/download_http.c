#include "download_http.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#ifndef POD_CARD_ROOT
#define POD_CARD_ROOT "/sd"
#endif

static esp_err_t unavailable(httpd_req_t *req)
{
    httpd_resp_set_status(req, "503 Service Unavailable");
    return httpd_resp_sendstr(req, "Storage unavailable");
}

esp_err_t pod_list_logs(httpd_req_t *req)
{
    if (!pod_can_read()) return unavailable(req);
    DIR *dir = opendir(POD_CARD_ROOT);
    if (!dir) return unavailable(req);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr_chunk(req, "<!doctype html><meta name=viewport content='width=device-width'><title>SV650 logs</title><h1>Closed log files</h1><p>Refresh after connecting to see the latest closed segment.</p><ul>");
    while (err == ESP_OK) {
        if (!pod_can_read()) { err = ESP_FAIL; break; }
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) { if (errno) err = ESP_FAIL; break; }
        int n = pod_log_number(entry->d_name);
        if (n < 0 || !pod_log_visible(n)) continue;
        char link[100];
        snprintf(link, sizeof(link), "<li><a download href='/logs/L%07d.BIN'>L%07d.BIN</a></li>", n, n);
        err = httpd_resp_sendstr_chunk(req, link);
    }
    closedir(dir);
    if (err == ESP_OK) err = httpd_resp_sendstr_chunk(req, "</ul>");
    return err == ESP_OK ? httpd_resp_sendstr_chunk(req, NULL) : err;
}

esp_err_t pod_get_log(httpd_req_t *req)
{
    const char *name = req->uri + strlen("/logs/");
    int n = pod_log_number(name);
    if (!pod_can_read()) return unavailable(req);
    if (n < 0 || !pod_log_visible(n)) return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "No closed log");
    char path[32];
    snprintf(path, sizeof(path), POD_CARD_ROOT "/L%07d.BIN", n);
    int fd = open(path, O_RDONLY);
    if (fd < 0) return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Cannot open log");
    httpd_resp_set_type(req, "application/octet-stream");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char chunk[2048];
    esp_err_t err = ESP_FAIL;
    while (pod_can_read()) {
        ssize_t count = read(fd, chunk, sizeof(chunk));
        if (count < 0 || !pod_can_read()) break;
        if (httpd_resp_send_chunk(req, chunk, count) != ESP_OK) break;
        if (count == 0) { err = ESP_OK; break; }
    }
    close(fd);
    return err;
}

