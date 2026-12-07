#include <time.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <vector>
#include <sstream>
#include <cstdint>
#include <cstdlib>
#include <cstring> 

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"

#include "request.hpp"
#include "sample_data.h"

#define POST_CHUNK_SIZE 512  // can adjust to 256–1024 depending on testing

static void post_err(void *arg, err_t err) {
    PostState *st = (PostState*)arg;
    if (st) {
        // lwIP frees the pcb before invoking the err callback
        st->pcb = nullptr;
        st->result = err ? err : -1;
        st->complete = true;
    }
}

static err_t post_recv(void *arg, struct altcp_pcb *pcb, struct pbuf *p, err_t err) {
    PostState *st = (PostState*)arg;
    if (!st) { if (p) pbuf_free(p); return ERR_OK; }
    if (err != ERR_OK) { if (p) pbuf_free(p); st->result = err; st->complete = true; return err; }
    if (!p) { // FIN
        st->complete = true;
        return ERR_OK;
    }
    // accumulate
    u16_t to_copy = p->tot_len;
    size_t space = sizeof(st->resp->body) - st->resp->len - 1;
    if (space > 0) {
        if (to_copy > space) to_copy = (u16_t)space;
        pbuf_copy_partial(p, st->resp->body + st->resp->len, to_copy, 0);
        st->resp->len += to_copy;
        st->resp->body[st->resp->len] = '\0';
    }
    altcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}

static void dns_found_cb(const char *name, const ip_addr_t *ipaddr, void *arg) {
    (void)name;
    PostState *st = (PostState *)arg;
    if (!st) return;
    if (ipaddr) {
        st->addr = *ipaddr;
        st->resolved = true;
    } else {
        st->resolved = true; // but addr remains zero
        st->result = -1;
    }
}

static err_t post_connected(void *arg, struct altcp_pcb *pcb, err_t err) {
    PostState *st = (PostState*)arg;
    if (err != ERR_OK) { st->result = err; st->complete = true; return err; }
    st->connected = true;
    // Build request
    char hdr[256];
    int n = snprintf(hdr, sizeof(hdr),
                     "POST %s HTTP/1.1\r\nHost: %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nConnection: close\r\n\r\n",
                     st->url, st->host, st->ctype ? st->ctype : "application/octet-stream", (unsigned)st->body_len);
    if (n <= 0) { st->result = -1; st->complete = true; return ERR_VAL; }
    err_t e = altcp_write(pcb, hdr, (u16_t)n, TCP_WRITE_FLAG_COPY);
    if (e != ERR_OK) { st->result = e; st->complete = true; return e; }
    if (st->body && st->body_len) {
        printf("Header: %.*s", n, hdr);
        printf("POST body length: %zu\n", st->body_len);
        // printf("body: %.*s\n", (int)st->body_len, st->body);
        e = altcp_write(pcb, st->body, (u16_t)st->body_len, TCP_WRITE_FLAG_COPY);
        if (e != ERR_OK) {
            printf("altcp_write(body) failed: %d (%s)\n", e, lwip_strerr(e));
            st->result = e;
            st->complete = true;
            return e;
        }
    }
    altcp_output(pcb);
    return ERR_OK;
}

static err_t post_send_next_chunk(struct altcp_pcb *pcb, PostState *st) {
    if (!st || !pcb) return ERR_VAL;

    // All data queued?
    if (st->sent_offset >= st->body_len) {
        // Everything queued; make sure it’s pushed out
        altcp_output(pcb);
        return ERR_OK;
    }

    bool queued_any = false;
    while (st->sent_offset < st->body_len) {
        size_t remaining = st->body_len - st->sent_offset;
        size_t chunk_len = remaining > POST_CHUNK_SIZE ? POST_CHUNK_SIZE : remaining;

        err_t e = altcp_write(pcb,
                              st->body + st->sent_offset,
                              (u16_t)chunk_len,
                              TCP_WRITE_FLAG_COPY);
        if (e == ERR_OK) {
            st->sent_offset += chunk_len;
            queued_any = true;
        } else if (e == ERR_MEM) {
            // No room right now—wait for ACK/poll to try again
            if (queued_any) {
                altcp_output(pcb);
            }
            return ERR_OK;
        } else {
            // Fatal send error
            st->result = e;
            st->complete = true;
            return e;
        }
    }

    if (queued_any) {
        altcp_output(pcb);
    }
    return ERR_OK;
}

static err_t post_sent_cb(void *arg, struct altcp_pcb *pcb, u16_t acked) {
    PostState *st = (PostState*)arg;
    // printf("ACKed %u bytes\n", acked);
    // After ACK freed space, try to queue more
    return post_send_next_chunk(pcb, st);
}

// Optional safety net: if no ACKs arrive but window opens, poll will try again.
static err_t post_poll_cb(void *arg, struct altcp_pcb *pcb) {
    PostState *st = (PostState*)arg;
    return post_send_next_chunk(pcb, st);
}

static err_t post_connected_by_chunk(void *arg, struct altcp_pcb *pcb, err_t err) {
    PostState *st = (PostState*)arg;
    if (!st) return ERR_ARG;
    if (err != ERR_OK) {
        st->result = err;
        st->complete = true;
        return err;
    }
    st->connected = true;
    st->sent_offset = 0;
    st->header_queued = false;

    // Make sure callbacks know our state
    altcp_arg(pcb, st);
    altcp_sent(pcb, post_sent_cb);
    altcp_poll(pcb, post_poll_cb, 8);

    // Build and send headers
    char hdr[256];
    int n = snprintf(hdr, sizeof(hdr),
                     "POST %s HTTP/1.1\r\n"
                     "Host: %s\r\n"
                     "Content-Type: %s\r\n"
                     "Content-Length: %u\r\n"
                     "Connection: close\r\n\r\n",
                     st->url,
                     st->host,
                     st->ctype ? st->ctype : "application/octet-stream",
                     (unsigned)st->body_len);
    if (n <= 0) {
        st->result = ERR_VAL;
        st->complete = true;
        return ERR_VAL;
    }

    err_t e = altcp_write(pcb, hdr, (u16_t)n, TCP_WRITE_FLAG_COPY);
    if (e != ERR_OK) {
        // If headers can’t be queued, abort.
        // (ERR_MEM here is unusual at connect time; treat as fatal to simplify.)
        st->result = e;
        st->complete = true;
        return e;
    }
    st->header_queued = true;

    if (st->body && st->body_len) {
        printf("Header queued. Body length: %zu\n", st->body_len);
        e = post_send_next_chunk(pcb, st);
        if (e != ERR_OK) {
            // Only fatal errors bubble up here.
            return e;
        }
    }

    // Ensure whatever is queued gets pushed
    altcp_output(pcb);
    return ERR_OK;
}


static err_t get_connected(void *arg, struct altcp_pcb *pcb, err_t err) {
    PostState *st = (PostState*)arg;
    if (err != ERR_OK) { st->result = err; st->complete = true; return err; }
    st->connected = true;
    // Build request
    char hdr[128];
    int n = snprintf(hdr, sizeof(hdr),
                     "GET %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", st->url, st->host);
    if (n <= 0) { st->result = -1; st->complete = true; return ERR_VAL; }
    err_t e = altcp_write(pcb, hdr, (u16_t)n, TCP_WRITE_FLAG_COPY);
    if (e != ERR_OK) { st->result = e; st->complete = true; return e; }
    if (st->body && st->body_len) {
        e = altcp_write(pcb, st->body, (u16_t)st->body_len, TCP_WRITE_FLAG_COPY);
        if (e != ERR_OK) { st->result = e; st->complete = true; return e; }
    }
    altcp_output(pcb);
    return ERR_OK;
}

// request.cpp
HttpRequest::HttpRequest(const std::string& url)
    : url_(url),
      host_(HOST),                 // make sure HOST and PORT are defined macros or constants
      ctype_("application/json")
{
    // Wire PostState to our backing strings/buffers
    st_.url   = url_.c_str();
    st_.host  = host_.c_str();
    st_.port  = PORT;
    st_.ctype = ctype_.c_str();

    st_.resp     = &ctx_;
    st_.body     = nullptr;
    st_.body_len = 0;

    this->ctx = cyw43_arch_async_context();   // DO NOT deinit in dtor

    printf("HTTP request created for URL: %s:%d%s\n", st_.host, st_.port, st_.url);
}

HttpRequest::~HttpRequest() {}

void HttpRequest::reinitialize() {
    body_.clear();
    body_bin_.clear();
    raw_body_.clear();
    raw_body_.shrink_to_fit();  // free memory

    // Clear response context
    ctx_.len = 0;
    ctx_.body[0] = '\0';
    ctx_.ok = false;

    // Reset state
    st_.body = nullptr;
    st_.body_len = 0;
    st_.result = 0;
    st_.complete = false;
    st_.connected = false;
    st_.resolved = false;
    st_.sent_offset = 0;
    st_.header_queued = false;
    ip_addr_set_zero(&st_.addr);
    
    // PCB should already be closed by post()/get(), but ensure it's nulled
    st_.pcb = nullptr;
}

void HttpRequest::set_body(const uint8_t* data, size_t len) {
    body_.clear();
    body_.reserve(len * 3 + len + 32);

    body_.append("{\"x\": \"");
    for (size_t i = 0; i < len; ++i) {
        char numbuf[4];
        int n = snprintf(numbuf, sizeof(numbuf), "%u", data[i]);
        body_.append(numbuf, n);

        if (i < len - 1)
            body_ += ',';
    }
    body_.append("\"}");

    st_.body = body_.c_str();
    st_.body_len = body_.size();
    st_.ctype = "application/json";
}

void HttpRequest::set_body_raw(const char* data, size_t len) {
    body_.clear();
    body_.reserve(len);
    body_.append(data, len);
    st_.body = body_.c_str();
    st_.body_len = body_.size();
    st_.ctype = "application/json";

    printf("Body length: %zu bytes\n", st_.body_len);
}

void HttpRequest::set_body_binary(const uint8_t* data, size_t len) {
    // Directly set the body pointer and length, no copying.
    st_.body = reinterpret_cast<const char*>(data);
    st_.body_len = len;
    st_.ctype = "application/octet-stream";

    printf("Set binary body of length %zu\n", st_.body_len);
}

std::string HttpRequest::get_body() const {
    return body_;
}

void HttpRequest::parse_response_data(const char *json, size_t len, ResponseDataStr *out) {

    if (!json || !out) return;
    out->status_ok = false;
    
    // DO NOT free out->y here - it's the caller's responsibility!
    // The ResponseDataStr is created fresh on the stack each time.
    out->y = NULL;

    printf("Response JSON (%zu bytes): %.*s\n", len, (int)len, json);
    // Ensure NUL terminated for strstr/strtof. Our buffer is NUL-terminated by construction.
    const char *key = strstr(json, "\"data\"");
    if (!key) return;

    const char *colon = strchr(key, ':');
    if (!colon) return;

    const char *start = strchr(colon, '"');
    if (!start) return;
    start++; // move past the quote

    const char *end = strchr(start, '"');
    if (!end) return;

    size_t value_len = (size_t)(end - start);
    printf("Parsed string value length: %zu\n", value_len);

    // allocate memory for string + null terminator (allow empty "" OCR response as valid HTTP response)
    char *buf = (char *)malloc(value_len + 1);
    if (!buf) return;

    if (value_len > 0) {
        memcpy(buf, start, value_len);
    }
    buf[value_len] = '\0';

    out->y = buf;
    out->status_ok = true;
    return;
}


void HttpRequest::set_dummy_mnist_data() {
    body_.clear();
    body_.assign("{\"x\": \"");
    body_.append(TEST_DATA);
    body_.append("\"}");
    st_.body = body_.c_str();
    st_.body_len = body_.size();
}

void HttpRequest::set_dummy_image_data() { set_dummy_mnist_data(); }

void HttpRequest::set_dummy_imu_data() { set_dummy_mnist_data(); }

static void safe_close_pcb(PostState *st) {
    if (!st || !st->pcb) return;
    struct altcp_pcb *pcb = st->pcb;
    st->pcb = nullptr;
    altcp_arg(pcb, nullptr);
    altcp_err(pcb, nullptr);
    altcp_recv(pcb, nullptr);
    altcp_sent(pcb, nullptr);
    altcp_poll(pcb, nullptr, 0);
    if (altcp_close(pcb) != ERR_OK) {
        altcp_abort(pcb);
    }
}

ResponseDataStr HttpRequest::get() {
    ResponseDataStr data{};
    data.status_ok = false;
    data.y = NULL;

    ip_addr_t tmp;
    cyw43_arch_lwip_begin();
    err_t er = dns_gethostbyname(st_.host, &tmp, dns_found_cb, &st_);
    if (er == ERR_OK) {
        st_.addr = tmp;
        st_.resolved = true;
    } else if (er != ERR_INPROGRESS) {
        st_.result = er;
        st_.resolved = true;
    }
    cyw43_arch_lwip_end();

    absolute_time_t dns_deadline = make_timeout_time_ms(10000);
    while (!st_.resolved && !time_reached(dns_deadline)) {
        async_context_wait_for_work_ms(this->ctx, 50);
    }

    if (!st_.resolved || ip_addr_isany_val(st_.addr)) {
        printf("DNS resolution failed (GET)\n");
        return data;
    }

    cyw43_arch_lwip_begin();
    st_.pcb = altcp_new_ip_type(NULL, IPADDR_TYPE_ANY);
    if (!st_.pcb) {
        cyw43_arch_lwip_end();
        printf("Failed to create PCB (GET)\n");
        return data;
    }

    altcp_arg(st_.pcb, &st_);
    altcp_err(st_.pcb, post_err);
    altcp_recv(st_.pcb, post_recv);

    err_t ce = altcp_connect(st_.pcb, &st_.addr, st_.port, get_connected);
    if (ce != ERR_OK) {
        printf("altcp_connect failed: %d\n", ce);
        struct altcp_pcb *pcb = st_.pcb;
        st_.pcb = nullptr;
        altcp_arg(pcb, nullptr);
        altcp_abort(pcb);
        cyw43_arch_lwip_end();
        return data;
    }
    cyw43_arch_lwip_end();

    absolute_time_t io_deadline = make_timeout_time_ms(8000);
    while (!st_.complete && !time_reached(io_deadline)) {
        async_context_wait_for_work_ms(this->ctx, 50);
    }
    if (!st_.complete) {
        st_.result = ERR_TIMEOUT;
    }

    // Strip headers
    if (st_.resp && st_.resp->len > 0) {
        char* sep = strstr(st_.resp->body, "\r\n\r\n");
        if (sep) {
            size_t header_len = (size_t)(sep + 4 - st_.resp->body);
            size_t body_only = st_.resp->len > header_len ? st_.resp->len - header_len : 0;
            if (body_only > 0) {
                memmove(st_.resp->body, sep + 4, body_only);
            }
            st_.resp->len = body_only;
            st_.resp->body[st_.resp->len] = '\0';
        }
    }

    cyw43_arch_lwip_begin();
    safe_close_pcb(&st_);
    cyw43_arch_lwip_end();

    if (st_.result != 0) {
        printf("Failed: result=%d\n", st_.result);
        if (st_.resp && st_.resp->len) printf("Partial data:\n%.*s\n", (int)st_.resp->len, st_.resp->body);
        return data;
    }

    parse_response_data(st_.resp->body, st_.resp->len, &data);
    return data;
}

ResponseDataStr HttpRequest::post() {
    ResponseDataStr data{};
    data.status_ok = false;
    data.y = NULL;

    ip_addr_t tmp;
    cyw43_arch_lwip_begin();
    err_t er = dns_gethostbyname(st_.host, &tmp, dns_found_cb, &st_);
    if (er == ERR_OK) {
        st_.addr = tmp;
        st_.resolved = true;
    } else if (er != ERR_INPROGRESS) {
        st_.result = er;
        st_.resolved = true;
    }
    cyw43_arch_lwip_end();

    absolute_time_t dns_deadline = make_timeout_time_ms(10000);
    while (!st_.resolved && !time_reached(dns_deadline)) {
        async_context_wait_for_work_ms(this->ctx, 50);
    }

    if (!st_.resolved || ip_addr_isany_val(st_.addr)) {
        printf("DNS resolution failed (POST)\n");
        return data;
    }

    cyw43_arch_lwip_begin();
    st_.pcb = altcp_new_ip_type(NULL, IPADDR_TYPE_ANY);
    if (!st_.pcb) {
        cyw43_arch_lwip_end();
        printf("Failed to create PCB (POST)\n");
        return data;
    }

    altcp_arg(st_.pcb, &st_);
    altcp_err(st_.pcb, post_err);
    altcp_recv(st_.pcb, post_recv);

    err_t ce = altcp_connect(st_.pcb, &st_.addr, st_.port, post_connected_by_chunk);
    if (ce != ERR_OK) {
        printf("altcp_connect failed: %d\n", ce);
        struct altcp_pcb *pcb = st_.pcb;
        st_.pcb = nullptr;
        altcp_arg(pcb, nullptr);
        altcp_abort(pcb);
        cyw43_arch_lwip_end();
        return data;
    }
    cyw43_arch_lwip_end();

    absolute_time_t io_deadline = make_timeout_time_ms(8000);
    while (!st_.complete && !time_reached(io_deadline)) {
        async_context_wait_for_work_ms(this->ctx, 50);
    }
    if (!st_.complete) {
        st_.result = ERR_TIMEOUT;
    }

    // Strip headers
    if (st_.resp && st_.resp->len > 0) {
        char* sep = strstr(st_.resp->body, "\r\n\r\n");
        if (sep) {
            size_t header_len = (size_t)(sep + 4 - st_.resp->body);
            size_t body_only = st_.resp->len > header_len ? st_.resp->len - header_len : 0;
            if (body_only > 0) {
                memmove(st_.resp->body, sep + 4, body_only);
            }
            st_.resp->len = body_only;
            st_.resp->body[st_.resp->len] = '\0';
        }
    }

    cyw43_arch_lwip_begin();
    safe_close_pcb(&st_);
    cyw43_arch_lwip_end();

    if (st_.result != 0) {
        printf("Failed: result=%d\n", st_.result);
        if (st_.resp && st_.resp->len) printf("Partial data:\n%.*s\n", (int)st_.resp->len, st_.resp->body);
        return data;
    }
    
    parse_response_data(st_.resp->body, st_.resp->len, &data);
    return data;
}